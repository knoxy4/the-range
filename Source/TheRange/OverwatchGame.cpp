#include "OverwatchGame.h"
#include "OverwatchHdOpp.h"
#include "OverwatchLoadoutScreen.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "Tickable.h"
#include "UnrealClient.h"

#include "Components/StaticMeshComponent.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "Net/UnrealNetwork.h"
#include "OverwatchBallistics.h"
#include "OverwatchMaterials.h"
#include "OverwatchBulletCam.h"
#include "OverwatchPawn.h"
#include "OverwatchShotLog.h"
#include "RollCam.h"
#include "OverwatchTargets.h"
#include "RollGround.h"
#include "RollOpp.h"
#include "TheRange.h"
#include "OverwatchErosion.h"

namespace
{
	TAutoConsoleVariable<int32> CvRole(TEXT("ow.Role"), 0, TEXT("Force the host's own seat: 0 = first in shoots, second spots; 1 = sniper; 2 = spotter. Whoever joins takes the other seat."));
	TAutoConsoleVariable<float> CvHideZ(TEXT("ow.HideZ"), 20000.f, TEXT("Height of the hide above the valley floor, cm (200 m = 11 deg down at 1000 m, 6 deg at 1800 m)."));
	TAutoConsoleVariable<int32> CvSeed(TEXT("ow.Seed"), 1337, TEXT("Valley noise seed. Must match on host and client (it is the same build; it does)."));
	TAutoConsoleVariable<int32> CvDebug(TEXT("ow.Debug"), 0, TEXT("1 = the last round's numbers on both screens (validation only; the game is the spotter's eyes)."));
	TAutoConsoleVariable<float> CvCell(TEXT("ow.Cell"), 600.f, TEXT("Valley heightfield cell, cm (600 = 230k vertices, the washes and rises read at the near bay)."));
	TAutoConsoleVariable<int32> CvTerrainMat(TEXT("ow.TerrainMat"), 1, TEXT("1 = the code-built layered terrain material (dirt / rock by slope / dry grass in the wadi, macro tint); 0 = the flat block-master dirt."));
	TAutoConsoleVariable<float> CvGroundBright(TEXT("ow.GroundBright"), 1.f, TEXT("Terrain albedo scale."));
	TAutoConsoleVariable<int32> CvLookDev(TEXT("ow.LookDev"), 0, TEXT("1 = no HUD at all (readouts, turrets, feed, glass): clean frames for look development."));
	TAutoConsoleVariable<int32> CvValley(TEXT("ow.Valley"), 1, TEXT("1 = escarpment walls with spurs, side canyons, a second step and a canyon mouth at the far end; 0 = the old smooth bowl."));
	TAutoConsoleVariable<int32> CvTerraces(TEXT("ow.Terraces"), 1, TEXT("1 = the side and far walls are cut into sandstone benches, risers and gullies in the ground itself; 0 = the old smooth rise."));
	TAutoConsoleVariable<int32> CvMudBrick(TEXT("ow.MudBrick"), 1, TEXT("1 = compound walls, houses and towers use the slumped mud-brick modules (Content/Overwatch/Mud); 0 = plain boxes."));
	TAutoConsoleVariable<int32> CvOppCover(TEXT("ow.OppCover"), 1, TEXT("1 = two in three bodies past 950 m stand behind a low sandbag berm (legs and hips hidden); 0 = all in the open."));
	TAutoConsoleVariable<int32> CvErode(TEXT("ow.Erode"), 1, TEXT("1 = the side and far walls are weathered once at build (thermal slump past the talus angle, then rain-cut gullies and grit fans), deterministic on every machine; 0 = the walls as the noise draws them. The floor, lane, plates and compounds are never touched."));
	TAutoConsoleVariable<float> CvErodeTalus(TEXT("ow.ErodeTalus"), 55.f, TEXT("Erosion: steepest slope the walls keep, degrees (lower = softer, more scree)."));
	TAutoConsoleVariable<float> CvErodeRain(TEXT("ow.ErodeRain"), 0.5f, TEXT("Erosion: rain droplets per 8 m cell (0 = thermal only; more = deeper gullies, longer to build)."));
	TAutoConsoleVariable<float> CvWindRoll(TEXT("ow.WindRoll"), -1.f, TEXT("Session wind mean m/s to use instead of rolling 1-7 (direction still random). -1 = roll it."));

	const FColor DirtColor(142, 118, 86);
	const FColor RockColor(118, 110, 100);
	const FColor SteelColor(232, 104, 28);   // hi-vis orange paint: bare grey steel vanished into the haze at 1500-1800 m
	const FColor PostColor(70, 60, 48);
	const FColor BagColor(128, 112, 80);
	const FColor BermColor(96, 78, 56);
	const FColor BoardColor(235, 235, 228);

	const double RangeOriginX = -40000.0;   // the mesh starts 400 m behind the hide
	const double RangeOriginY = -110000.0;  // and 1100 m to each side
	const double RangeLenX = 370000.0;      // out to 3300 m: the far hills close the horizon from a 200 m hide
	const double RangeLenY = 220000.0;

	double Smooth01(double T) { T = FMath::Clamp(T, 0.0, 1.0); return T * T * (3.0 - 2.0 * T); }

	TAutoConsoleVariable<FString> CvCapture(TEXT("ow.Capture"), TEXT(""), TEXT("Showcase frames: 'secs:tag secs:tag ...' saves the screen (UI included) to Saved/Screenshots/Showcase/<tag>.png that many real seconds into the game."));
	TAutoConsoleVariable<float> CvCaptureQuit(TEXT("ow.CaptureQuit"), 0.f, TEXT("Showcase frames: quit this many real seconds into the game; 0 = stay."));

	/** ow.Capture / ow.CaptureQuit: timed frames for the README, taken by the game itself. */
	class FOwCaptureTicker : public FTickableGameObject
	{
	public:
		virtual void Tick(float) override
		{
			UWorld* W = nullptr;
			if (GEngine) { for (const FWorldContext& C : GEngine->GetWorldContexts()) { if (C.WorldType == EWorldType::Game || C.WorldType == EWorldType::PIE) { W = C.World(); break; } } }
			if (!W || !W->GetFirstPlayerController()) { return; }
			const float Now = W->GetRealTimeSeconds();
			TArray<FString> Shots;
			CvCapture.GetValueOnGameThread().ParseIntoArrayWS(Shots);
			for (const FString& S : Shots)
			{
				FString T, Tag;
				if (!S.Split(TEXT(":"), &T, &Tag) || Done.Contains(Tag) || Now < FCString::Atof(*T)) { continue; }
				Done.Add(Tag);
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Showcase") / (Tag + TEXT(".png")), true, false);
				UE_LOG(LogTheRange, Display, TEXT("OW capture: %s at %.1f s"), *Tag, Now);
			}
			const float Quit = CvCaptureQuit.GetValueOnGameThread();
			if (Quit > 0.f && Now >= Quit && !bQuit) { bQuit = true; GEngine->Exec(W, TEXT("quit")); }
		}
		virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FOwCaptureTicker, STATGROUP_Tickables); }
		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
	private:
		TSet<FString> Done;
		bool bQuit = false;
	};
	TUniquePtr<FOwCaptureTicker> GOwCapture;
	FDelayedAutoRegisterHelper GOwCaptureReg(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (IsRunningCommandlet()) { return; }
		GOwCapture = MakeUnique<FOwCaptureTicker>();
		FCoreDelegates::OnPreExit.AddLambda([]() { GOwCapture.Reset(); });
	});

	// A join that fails used to drop you on your own range as a lone sniper with nothing said (127.0.0.1 on THOR, 2026-12-18).
	FDelayedAutoRegisterHelper GOwNetFailReg(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (IsRunningCommandlet() || !GEngine) { return; }
		GEngine->OnNetworkFailure().AddLambda([](UWorld*, UNetDriver*, ENetworkFailure::Type Type, const FString& Why)
		{
			const FString Line = FString::Printf(TEXT("Connection failed (%s): %s. Join with the host's LAN address: join.cmd <ip>."), ENetworkFailure::ToString(Type), *Why);
			UE_LOG(LogTheRange, Warning, TEXT("OW %s"), *Line);
			if (GEngine) { GEngine->AddOnScreenDebugMessage(-1, 30.f, FColor::Orange, Line); }
		});
	});
}

// ------------------------------------------------------------------------------------------------------------------- range

AOverwatchRange::AOverwatchRange()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AOverwatchRange::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

void AOverwatchRange::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// The sock and the flags: they point where the air goes and lift with its speed, and they flutter in the gusts.
	float Speed = 0.f, Dir = 0.f, Gust = 1.f;
	OverwatchBallistics::GetWind(Speed, Dir, Gust);
	const float Now = GetWorld()->GetTimeSeconds();
	const float Now_ = Now;
	for (int32 I = 0; I < WindVanes.Num(); ++I)
	{
		USceneComponent* V = WindVanes[I];
		if (!V) { continue; }
		// each sock and flag shows the wind of its own stretch of the range (the hide is at X = 0, downrange is +X)
		float S = Speed * Gust;
		OverwatchBallistics::ZoneWind(V->GetComponentLocation().X * 0.01f, S, Dir);
		const float Flutter = FMath::Sin(Now_ * (6.f + S * 1.5f) + VanePhase[I]) * FMath::Clamp(S * 1.2f, 1.f, 9.f) + FMath::Sin(Now_ * 2.3f + VanePhase[I] * 2.f) * 3.f;
		// Lift: limp at 0, horizontal by ~6 m/s (a real sock stands out straight at about 15 kt).
		const float Lift = FMath::Clamp(S / 6.5f, 0.f, 1.f) * 85.f;
		V->SetWorldRotation(FRotator(-(90.f - Lift) + Flutter * 0.4f, Dir + Flutter, 0.f));
	}
	TickScenery(DeltaSeconds);
}

double AOverwatchRange::GroundZ(double X, double Y) const
{
	// Building sites are levelled the way people level them: the ground under each compound (and 30 m round it, feathered)
	// takes the height of its centre, so walls stand on the earth instead of on a plinth hanging over the slope.
	struct FSite { double X, Y, HalfX, HalfY; };
	TArray<FSite, TInlineAllocator<4>> Sites;
	Sites.Add({ OverwatchCompoundX, OverwatchCompoundY, 3300.0, 2600.0 });
	for (const FVector2D& S : SmallCompounds()) { Sites.Add({ S.X, S.Y, 2000.0, 1700.0 }); }
	for (const FSite& S : Sites)
	{
		const double Dx = FMath::Abs(X - S.X) - S.HalfX, Dy = FMath::Abs(Y - S.Y) - S.HalfY;
		const double Out = FMath::Max(Dx, Dy);
		if (Out < 3000.0)
		{
			const double W = 1.0 - Smooth01(Out / 3000.0);
			return FMath::Lerp(GroundZRaw(X, Y), GroundZRaw(S.X, S.Y), W);
		}
	}
	return GroundZRaw(X, Y);
}

double AOverwatchRange::GroundZRaw(double X, double Y) const
{
	const double Xm = X * 0.01, Ym = Y * 0.01;
	// The ridge: the hide pad sits on its lip. Past x = +3 m the ground falls away at once (~37 deg at the top, easing to the
	// floor by ~260 m) so every line down to the plates clears the dirt; behind the hide it climbs.
	const double Drop = FMath::Clamp((Xm - 1.0) / 262.0, 0.0, 1.0);
	const double Ridge = HideTopZ * FMath::Pow(1.0 - Drop, 1.6) + (Xm < -80.0 ? FMath::Square((-80.0 - Xm) / 60.0) * 3000.0 : 0.0);
	const double NoiseOn = Smooth01((Xm - 1.0) / 60.0);
	// The floor: real relief - broad swells of +-15 m, washes and rises of +-5 m, surface roughness - from the shared deterministic noise.
	const double Roll = RollGround::FBm(float(Xm * 0.0035), float(Ym * 0.0035), Seed, 4, 2.f, 0.5f) * 800.0 * NoiseOn;
	const double Mid = RollGround::FBm(float(Xm * 0.02), float(Ym * 0.02), Seed + 2, 3, 2.f, 0.5f) * 500.0 * NoiseOn;
	const double Rough = RollGround::FBm(float(Xm * 0.09), float(Ym * 0.09), Seed + 1, 3, 2.f, 0.5f) * 35.0 * NoiseOn;
	// Washes: shallow braided runnels across the floor from the walls toward the wadi (elongated across the valley), ~1 m deep.
	const double WashR = 1.0 - FMath::Abs(double(RollGround::FBm(float(Xm * 0.011), float(Ym * 0.0028), Seed + 31, 3, 2.f, 0.5f)));
	const double Washes = Smooth01((WashR - 0.9) / 0.08) * 110.0 * NoiseOn;
	// The valley's sides: escarpments, not a bowl. Each side wall is a cliff band rising from a foot line that wanders, with
	// spurs pushing out into the floor and side canyons cutting back into the plateau, then a bench, then a second, higher
	// step; the two sides differ. The far end is the same, with a canyon mouth where the valley carries on round a bend, so
	// the horizon is not closed by one even rim. (ow.Valley 0 = the old smooth bowl.)
	const double AbsY = FMath::Abs(Ym);
	double Side = 0.0, Far = 0.0;
	if (CvValley.GetValueOnGameThread() != 0)
	{
		auto N1 = [&](double U, int32 S) { return double(RollGround::FBm(float(U), float(S) * 0.37f, Seed + S, 3, 2.f, 0.5f)); };
		const int32 Sd = Ym > 0.0 ? 40 : 50;                                         // each side its own noise
		const double Canyon = FMath::Pow(FMath::Max(0.0, N1(Xm * 0.0016, Sd + 1) - 0.1), 1.4) * 900.0;   // re-entrant, m
		const double Spur = FMath::Pow(FMath::Max(0.0, -N1(Xm * 0.0016, Sd + 1) - 0.15), 1.4) * 160.0;
		const double Foot = (Ym > 0.0 ? 720.0 : 680.0) + N1(Xm * 0.004, Sd + 2) * 90.0 + Canyon - Spur;
		const double Dm = AbsY - Foot;
		// Bajada: the fans of grit the wall has shed, rising toward its foot over the last ~300 m of floor, lobed along the wall
		// where the gullies and side canyons dump their load. The floor is not a table that stops at a cliff.
		if (Dm > -320.0 && Dm < 40.0)
		{
			const double Lobe = 0.45 + 0.55 * FMath::Max(0.0, N1(Xm * 0.012, Sd + 8) + 0.3);
			Side += 1700.0 * FMath::Square(Smooth01((Dm + 320.0) / 340.0)) * Lobe;
		}
		if (Dm > -40.0)
		{
			const double W1 = 75.0 + 45.0 * N1(Xm * 0.003, Sd + 3);
			const double H1 = 15000.0 + 9000.0 * N1(Xm * 0.0025, Sd + 4);
			const double D2 = 230.0 + 90.0 * N1(Xm * 0.002, Sd + 5);
			const double H2 = 10000.0 + 6000.0 * N1(Xm * 0.0022, Sd + 6);
			const double A1 = Smooth01((Dm + 20.0) / W1), A2 = Smooth01((Dm - D2) / (W1 * 0.8));
			const double Crag = 1.0 - FMath::Abs(double(RollGround::FBm(float(Xm * 0.012), float(Ym * 0.012 + Dm * 0.006), Seed + Sd + 9, 3, 2.2f, 0.5f)));
			Side += (H1 * 4.0 * A1 * (1.0 - A1) + H2 * 4.0 * A2 * (1.0 - A2)) * 0.07 * (Crag - 0.5);   // broken rock on the steep band, not a sheet
			Side += H1 * Smooth01((Dm + 20.0) / W1) + H2 * Smooth01((Dm - D2) / (W1 * 0.8))
				+ RollGround::FBm(float(Xm * 0.01), float(Ym * 0.01), Seed + Sd + 7, 3, 2.f, 0.5f) * 1800.0 * Smooth01(Dm / W1);
		}
		const double Mouth = Smooth01((FMath::Abs(Ym + 150.0) - 120.0) / 140.0);    // 0 in the gap, 1 outside it
		const double FootF = 2150.0 + N1(Ym * 0.004, 61) * 140.0 + (1.0 - Mouth) * 450.0;
		const double Df = Xm - FootF;
		if (Df > -40.0)
		{
			const double W1 = 85.0 + 40.0 * N1(Ym * 0.003, 62);
			const double H1 = (19000.0 + 9000.0 * N1(Ym * 0.0025, 63)) * FMath::Lerp(0.25, 1.0, Mouth);
			const double Af = Smooth01((Df + 20.0) / W1);
			const double CragF = 1.0 - FMath::Abs(double(RollGround::FBm(float(Ym * 0.012), float(Xm * 0.012), Seed + 69, 3, 2.2f, 0.5f)));
			Far = H1 * 4.0 * Af * (1.0 - Af) * 0.07 * (CragF - 0.5);
			Far += H1 * Smooth01((Df + 20.0) / W1) + 14000.0 * Smooth01((Df - 320.0) / 90.0) * FMath::Lerp(0.4, 1.0, Mouth)
				+ RollGround::FBm(float(Xm * 0.01), float(Ym * 0.01), Seed + 64, 3, 2.f, 0.5f) * 2000.0 * Smooth01(Df / W1);
		}
	}
	else
	{
		Side = AbsY > 600.0 ? FMath::Square((AbsY - 600.0) / 500.0) * 40000.0 : 0.0;
		Far = Xm > 2100.0 ? FMath::Square((Xm - 2100.0) / 1200.0) * 50000.0 : 0.0;
	}
	const double HillNoise = 0.0;
	const double Strata = 0.0;
	// Where a side wall meets the far wall, the higher one wins (a corner, not a sum).
	{
		const double Hi = FMath::Max(Side, Far);
		Side = Hi; Far = 0.0;
	}	// The wadi bed, cut ~1.7 m into the floor with soft banks; the floor's own relief rides on top of it.
	const double Wadi = 260.0 * (1.0 - Smooth01((OverwatchWadi::Dist(X, Y) - 800.0) / 2200.0)) * OverwatchWadi::On(X);   // ~2.6 m deep, ~16 m bed   // ~2.2 m deep, ~10 m bed: a thin line from the hide at 170/250
	// The walls as rock, not a smooth sweep with rocks dropped on it: the rise is cut into sandstone benches and risers (each
	// bed 12-30 m, its lip wandering along the wall so no contour is ruled), gullies carved down the face, and a smooth talus
	// apron at the foot where the benches have shed. Continuous with the floor by construction - one surface, one collision.
	double Wall = Side + Far + HillNoise + Strata;
	if (Wall > 0.0 && CvTerraces.GetValueOnGameThread() != 0)
	{
		// Big form first: spurs and hollows across the face at two scales, domain-warped so they bend instead of lining up.
		const float Wx = float(Xm * 0.0045 + RollGround::FBm(float(Xm * 0.002), float(Ym * 0.002), Seed + 24, 2, 2.f, 0.5f) * 0.9);
		const float Wy = float(Ym * 0.0045 + RollGround::FBm(float(Xm * 0.002), float(Ym * 0.002), Seed + 25, 2, 2.f, 0.5f) * 0.9);
		Wall += RollGround::FBm(Wx, Wy, Seed + 26, 4, 2.1f, 0.5f) * 0.22 * FMath::Min(Wall, 32000.0);

		// Beds of uneven character: each has its own thickness, its own hardness (a hard bed stands as a sharp ledge, a soft
		// one weathers back to a plain slope) and its own riser line. No two steps alike, so the face stops reading as a stair.
		const double StepH = 2400.0 + 1500.0 * RollGround::FBm(float(Xm * 0.0021), float(Ym * 0.0021), Seed + 21, 3, 2.f, 0.5f);
		const double Warp = RollGround::FBm(float(Xm * 0.006), float(Ym * 0.006), Seed + 22, 3, 2.f, 0.5f) * StepH * 0.9;
		const double S = (Wall + Warp) / StepH;
		const double K = FMath::FloorToDouble(S), F = S - K;
		auto Hash = [](double V, double Salt) { const double H = FMath::Sin(V * 12.9898 + Salt * 78.233) * 43758.5453; return H - FMath::FloorToDouble(H); };
		const double Hard = Hash(K, 1.0);                                       // 0 soft .. 1 hard
		const double R0 = 0.35 + 0.35 * Hash(K, 2.0);                          // where in the bed the face starts
		const double Rw = FMath::Lerp(0.7, 0.45, Hard);   // 0.14 cut risers steeper than 3 m cells can draw: saw-tooth facets up close                         // soft beds: a long ramp; hard: a short face
		const double Riser = Smooth01((F - R0) / Rw);
		const double Terraced = (K + FMath::Lerp(F, Riser, FMath::Lerp(0.25, 1.0, Hard))) * StepH - Warp;
		const double Apron = Smooth01(Wall / 4500.0);
		double Shaped = FMath::Lerp(Wall, Terraced, Apron * 0.55);
		// Gullies: wide, soft, branching runnels at irregular spacing (two octaves of ridged noise, warped along the height),
		// not a row of identical flutes.
		const double Along = Xm < 2100.0 ? Xm : Ym;
		const double Up = Wall * 0.00004;
		const double R1 = 1.0 - FMath::Abs(double(RollGround::FBm(float(Along * 0.0065 + Up * 0.8), float(Up), Seed + 23, 2, 2.2f, 0.5f)));
		const double R2 = 1.0 - FMath::Abs(double(RollGround::FBm(float(Along * 0.019 - Up * 1.7), float(Up * 2.0), Seed + 27, 2, 2.2f, 0.5f)));
		Shaped -= (FMath::Pow(R1, 6.0) * 0.11 + FMath::Pow(R2, 9.0) * 0.04) * FMath::Min(Wall, 30000.0) * Apron;
		Wall = Shaped;
	}	return Ridge + Roll + Mid + Rough + Wall - Wadi - Washes + ErosionAt(X, Y);
}

namespace
{
	constexpr double ErodeCell = 800.0;   // 8 m: coarse enough to build in well under a second, fine enough for gullies
	/** Where weathering applies: 1 on the side and far walls, 0 on the floor, the lane, the plates and every compound. */
	double ErodeMask(double X, double Y)
	{
		const double Xm = X * 0.01, AbsYm = FMath::Abs(Y) * 0.01;
		return FMath::Max(Smooth01((AbsYm - 520.0) / 160.0), Smooth01((Xm - 1950.0) / 160.0));
	}
}

double AOverwatchRange::ErosionAt(double X, double Y) const
{
	if (bErodeBuilding || ErodeNx < 2 || ErodeNy < 2) { return 0.0; }
	const double Gx = (X - RangeOriginX) / ErodeCell, Gy = (Y - RangeOriginY) / ErodeCell;
	if (Gx < 0.0 || Gy < 0.0 || Gx > ErodeNx - 1 || Gy > ErodeNy - 1) { return 0.0; }
	const int32 X0 = FMath::Min(int32(Gx), ErodeNx - 2), Y0 = FMath::Min(int32(Gy), ErodeNy - 2);
	const double U = Gx - X0, V = Gy - Y0;
	const float* D = ErodeDelta.GetData();
	const double A = D[Y0 * ErodeNx + X0], B = D[Y0 * ErodeNx + X0 + 1], C = D[(Y0 + 1) * ErodeNx + X0], E = D[(Y0 + 1) * ErodeNx + X0 + 1];
	return (A * (1.0 - U) + B * U) * (1.0 - V) + (C * (1.0 - U) + E * U) * V;
}

void AOverwatchRange::BuildErosion()
{
	ErodeDelta.Reset(); ErodeNx = ErodeNy = 0;
	if (CvErode.GetValueOnGameThread() == 0) { return; }
	const double T0 = FPlatformTime::Seconds();
	const int32 Nx = int32(RangeLenX / ErodeCell) + 1, Ny = int32(RangeLenY / ErodeCell) + 1;
	std::vector<float> H(size_t(Nx) * Ny);
	bErodeBuilding = true;   // sample the ground as the noise draws it
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X) { H[size_t(Y) * Nx + X] = float(GroundZRaw(RangeOriginX + X * ErodeCell, RangeOriginY + Y * ErodeCell)); }
	}
	bErodeBuilding = false;
	OverwatchErosion::FParams P;
	P.CellCm = ErodeCell;
	P.TalusDeg = FMath::Clamp(double(CvErodeTalus.GetValueOnGameThread()), 25.0, 85.0);
	P.DropsPerCell = FMath::Clamp(double(CvErodeRain.GetValueOnGameThread()), 0.0, 4.0);
	P.Seed = uint32(Seed);
	const std::vector<float> Out = OverwatchErosion::Erode(H, Nx, Ny, P);
	ErodeDelta.SetNumUninitialized(Nx * Ny);
	double MaxCut = 0.0, MaxFill = 0.0;
	for (int32 Y = 0; Y < Ny; ++Y)
	{
		for (int32 X = 0; X < Nx; ++X)
		{
			const size_t I = size_t(Y) * Nx + X;
			const float D = float((double(Out[I]) - double(H[I])) * ErodeMask(RangeOriginX + X * ErodeCell, RangeOriginY + Y * ErodeCell));
			ErodeDelta[int32(I)] = D;
			MaxCut = FMath::Max(MaxCut, double(-D)); MaxFill = FMath::Max(MaxFill, double(D));
		}
	}
	ErodeNx = Nx; ErodeNy = Ny;
	UE_LOG(LogTheRange, Display, TEXT("OW range: walls eroded on a %dx%d grid (talus %.0f deg, %.2f drops/cell): deepest cut %.1f m, deepest fill %.1f m, %.0f ms."),
		Nx, Ny, P.TalusDeg, P.DropsPerCell, MaxCut * 0.01, MaxFill * 0.01, (FPlatformTime::Seconds() - T0) * 1000.0);
}

UMaterialInstanceDynamic* AOverwatchRange::Chip(const FColor& Color, const TCHAR* Tex, float Scale, float Strength, float Rough)
{
	UMaterialInterface* Parent = Master ? Master.Get() : BaseMaterial.Get();
	if (!Parent) { return nullptr; }
	UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Parent, this);
	Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
	Paint->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor::FromSRGBColor(Color));
	if (Master)
	{
		// Same parameter set RollRange::MakeChip drives: albedo texture + its TN_ normal, world-space tiling by TexScale.
		UTexture* T = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Roll/Block/Tex/%s.%s"), Tex, Tex));
		if (T) { Paint->SetTextureParameterValue(TEXT("Tex"), T); }
		Paint->SetScalarParameterValue(TEXT("TexScale"), Scale);
		Paint->SetScalarParameterValue(TEXT("TexStrength"), T ? Strength : 0.f);
		Paint->SetScalarParameterValue(TEXT("Rough"), Rough);
		Paint->SetScalarParameterValue(TEXT("RoughVar"), 0.4f);
		Paint->SetScalarParameterValue(TEXT("Metal"), 0.f);
		Paint->SetScalarParameterValue(TEXT("Emissive"), 0.f);
		const FString NName = FString(TEXT("T_fine")) == Tex ? FString(TEXT("TN_flat")) : (TEXT("TN_") + FString(Tex).Mid(2));
		UTexture* N = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Roll/Block/Tex/%s.%s"), *NName, *NName));
		if (N) { Paint->SetTextureParameterValue(TEXT("Nrm"), N); }
		Paint->SetScalarParameterValue(TEXT("NormStrength"), N ? 1.f : 0.f);
	}
	Paints.Add(Paint);
	return Paint;
}

UStaticMeshComponent* AOverwatchRange::Box(const TCHAR* Name, const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* Paint, bool bCollide, const FRotator& Rot)
{
	// Mud-brick buildings: the compound walls, houses and towers that were drawn as sharp boxes take the slumped, plastered
	// modules from tools/overwatch_blender/build_mudbrick.py (Content/Overwatch/Mud), scaled to the same box, when present
	// (ow.MudBrick). Their houses carry their own parapet, so the separate parapet box is dropped.
	UStaticMesh* Use = CubeMesh;
	FVector Ext(100.f);
	if (CvMudBrick.GetValueOnGameThread() != 0)
	{
		const FString N(Name);
		auto Load = [](const TCHAR* P) { return LoadObject<UStaticMesh>(nullptr, P); };
		static UStaticMesh* MWall = Load(TEXT("/Game/Overwatch/Mud/SM_OW_MudWall.SM_OW_MudWall"));
		static UStaticMesh* MHouse = Load(TEXT("/Game/Overwatch/Mud/SM_OW_MudHouse.SM_OW_MudHouse"));
		static UStaticMesh* MTower = Load(TEXT("/Game/Overwatch/Mud/SM_OW_MudTower.SM_OW_MudTower"));
		if (MHouse && (N == TEXT("Parapet") || N == TEXT("QParapet"))) { return nullptr; }
		UStaticMesh* Pick = nullptr;
		if (N.StartsWith(TEXT("Wall")) || N.StartsWith(TEXT("QWall")) || (N.StartsWith(TEXT("Ruin")) && !N.StartsWith(TEXT("RuinWin")))) { Pick = MWall; }
		else if (N == TEXT("House") || N == TEXT("QHouse")) { Pick = MHouse; }
		else if (N == TEXT("Tower") || N == TEXT("QTower")) { Pick = MTower; }
		if (Pick)
		{
			Use = Pick;
			Ext = Pick->GetBounds().BoxExtent * 2.0;
			// A run along Y (the boxes give walls as thin-in-X or thin-in-Y): the module is long in X, so turn it.
			if (Pick == MWall && Size.Y > Size.X) { return Box(Name, Center, FVector(Size.Y, Size.X, Size.Z), Paint, bCollide, Rot + FRotator(0.f, 90.f, 0.f)); }
		}
	}
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(Name)));
	C->SetupAttachment(RootComponent);
	C->SetStaticMesh(Use);
	C->SetRelativeLocation(Center);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(Size / Ext);
	C->SetCollisionEnabled(bCollide ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	if (bCollide) { C->SetCollisionProfileName(TEXT("BlockAll")); }
	C->SetCastShadow(true);
	if (Paint) { C->SetMaterial(0, Paint); }
	C->RegisterComponent();
	Parts.Add(C);
	return C;
}

FLinearColor AOverwatchRange::SurfaceMix(double X, double Y) const
{
	// R rock (by slope, broken by noise), G dry grass (the wadi band and the low washes), B the track. Shared by the
	// terrain paint and the impact dust, so a round into the rock face kicks grey and one into the wadi kicks pale straw.
	const double D = 300.0;
	const double Gx = (GroundZ(X + D, Y) - GroundZ(X - D, Y)) / (2.0 * D);
	const double Gy = (GroundZ(X, Y + D) - GroundZ(X, Y - D)) / (2.0 * D);
	const double SlopeDeg = FMath::RadiansToDegrees(FMath::Atan(FMath::Sqrt(Gx * Gx + Gy * Gy)));
	const double Xm = X * 0.01, Ym = Y * 0.01;
	const float Break = RollGround::FBm(float(Xm * 0.03), float(Ym * 0.03), Seed + 7, 3, 2.f, 0.5f);
	// Rock where the ground says rock: steep slopes first, then convex ground (ridge crests and spurs shed their soil; hollows
	// keep it), then height (the hillsides above the floor are stone with soil in the folds), broken by noise so no line is ruled.
	const double C = 600.0;
	const double Z0 = GroundZ(X, Y);
	const double Lap = (GroundZ(X + C, Y) + GroundZ(X - C, Y) + GroundZ(X, Y + C) + GroundZ(X, Y - C) - 4.0 * Z0) / (C * C);
	const double Convex = Smooth01(-Lap * 4000.0) * 0.35;
	const double High = Smooth01((Z0 - 3000.0) / 9000.0) * 0.45;
	const float RockW = FMath::Clamp(float(Smooth01((SlopeDeg - 12.0) / 28.0) + Convex + High) + Break * 0.3f, 0.f, 1.f);   // a long talus blend from floor to face, not a line
	// Green only where water reaches: the wadi's banks and the irrigated strips laid along them on the flat; a little dry
	// grass in the low washes elsewhere (the material keeps that one straw-coloured - its green comes from the wadi distance).
	const double On = OverwatchWadi::On(X);
	const double Wd = OverwatchWadi::Dist(X, Y);
	const double Bank = (1.0 - Smooth01((Wd - 1600.0) / 2600.0)) * On;
	double Plots = 0.0;
	if (On > 0.0 && Wd > 2000.0 && Wd < 8000.0 && SlopeDeg < 6.0)
	{
		// Strip fields: 24 m along the channel by 9 m across, about half of them worked this season.
		const int32 Ix = FMath::FloorToInt(X / 2400.0), Iy = FMath::FloorToInt((Wd - 2000.0) / 1200.0);
		const uint32 H = uint32(Ix * 73856093) ^ uint32(Iy * 19349663) ^ uint32(Seed * 83492791);
		double Fx = FMath::Fmod(X, 2400.0);
		if (Fx < 0.0) { Fx += 2400.0; }
		const double Fy = FMath::Fmod(Wd - 2000.0, 1200.0);
		const double InX = FMath::Min(Fx, 2400.0 - Fx), InY = FMath::Min(Fy, 1200.0 - Fy);
		Plots = ((H % 100u) < 55u ? 1.0 : 0.0) * Smooth01(FMath::Min(InX, InY) / 120.0) * On;   // a dry bund between plots
	}
	const float Roll = RollGround::FBm(float(Xm * 0.0035), float(Ym * 0.0035), Seed, 4, 2.f, 0.5f);
	const double Wash = Smooth01((-Roll - 0.25) / 0.4);
	const double Bed = (1.0 - Smooth01((Wd - 500.0) / 900.0)) * On;   // the bed itself is sand and gravel, not grass
	const float GrassW = FMath::Clamp(float(FMath::Max(Bank * 0.8, Plots * 0.95) * (1.0 - Bed) + Wash * 0.25) + Break * 0.15f, 0.f, 1.f) * (1.f - RockW) * float(Smooth01((Xm - 1.0) / 40.0));
	const float TrackW = float(FMath::Max(Smooth01((650.0 - TrackDistance(X, Y)) / 400.0), 0.7 * Smooth01((260.0 - PathDistance(X, Y)) / 160.0)));
	return FLinearColor(RockW, GrassW, TrackW, 1.f);
}

TArray<FVector2D> AOverwatchRange::SmallCompounds()
{
	// Off every shot line: one on the near floor right, one by the wadi on the left, one in the far foothills right.
	return { FVector2D(118000.0, 47000.0), FVector2D(176000.0, -52000.0), FVector2D(205000.0, 38000.0) };
}

double AOverwatchRange::PathDistance(double X, double Y) const
{
	// Each small compound's trail: one down to the wadi, one across to the main track. Wavering lines, not rulers.
	double Best = 1.0e18;
	for (const FVector2D& Cp : SmallCompounds())
	{
		const FVector2D Ends[2] = { FVector2D(Cp.X - 4000.0, OverwatchWadi::CentreY(Cp.X - 4000.0)), TrackPoint(FMath::Clamp(float((Cp.X - 24000.0) / (OverwatchCompoundX - 30000.0)), 0.05f, 0.95f)) };
		for (int32 E = 0; E < 2; ++E)
		{
			const FVector2D A = Cp, B = Ends[E];
			if (FMath::Abs(Y - 0.5 * (A.Y + B.Y)) > FMath::Abs(A.Y - B.Y) * 0.5 + 3000.0 || FMath::Abs(X - 0.5 * (A.X + B.X)) > FMath::Abs(A.X - B.X) * 0.5 + 3000.0) { continue; }
			const FVector2D N = FVector2D(-(B - A).Y, (B - A).X).GetSafeNormal();
			FVector2D Prev = A;
			for (int32 S = 1; S <= 12; ++S)
			{
				const double T = S / 12.0;
				const FVector2D P = A + (B - A) * T + N * (900.0 * FMath::Sin(T * PI * 2.0 + Cp.X * 0.001) * FMath::Sin(T * PI));
				const FVector2D Ab = P - Prev, Ap = FVector2D(X, Y) - Prev;
				const double L2 = FMath::Max(Ab.SizeSquared(), 1.0);
				const double U = FMath::Clamp(FVector2D::DotProduct(Ap, Ab) / L2, 0.0, 1.0);
				Best = FMath::Min(Best, (FVector2D(X, Y) - (Prev + Ab * U)).Size());
				Prev = P;
			}
		}
	}
	return Best;
}

void AOverwatchRange::Build()
{
	if (Parts.Num() > 0) { return; }
	HideTopZ = CvHideZ.GetValueOnGameThread();
	Seed = CvSeed.GetValueOnGameThread();
	BuildErosion();   // before anything samples the ground: the mesh, the plates, the scenery and the hit tests all read the weathered walls
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Roll/Block/M_RollBlock.M_RollBlock"));
	UE_LOG(LogTheRange, Display, TEXT("OW range: block master %s"), Master ? TEXT("loaded") : TEXT("MISSING, flat colour"));

	UMaterialInstanceDynamic* Dirt = Chip(DirtColor, TEXT("T_dirt"), 0.00357f, 1.0f, 0.95f);
	UMaterialInstanceDynamic* Rock = Chip(RockColor, TEXT("T_concrete"), 0.0025f, 0.9f, 0.9f);
	UMaterialInstanceDynamic* Bag = Chip(BagColor, TEXT("T_dirt"), 0.01f, 0.8f, 0.95f);
	UMaterialInstanceDynamic* Berm = Chip(BermColor, TEXT("T_dirt"), 0.004f, 1.0f, 0.95f);
	UMaterialInstanceDynamic* Steel = Chip(SteelColor, TEXT("T_fine"), 0.02f, 0.2f, 0.45f);
	UMaterialInstanceDynamic* Post = Chip(PostColor, TEXT("T_bark"), 0.0083f, 0.9f, 0.9f);
	UMaterialInstanceDynamic* Board = Chip(BoardColor, TEXT("T_boards"), 0.01f, 0.5f, 0.7f);
	UMaterialInstanceDynamic* Ink = Chip(FColor(8, 8, 8), TEXT("T_fine"), 0.02f, 0.f, 0.6f);

	// Valley floor: a vertex-coloured heightfield under the code-built layered terrain material. R rock (by slope, so the
	// drop below the hide and the far slopes turn to stone on their own), G dry grass (the wadi band and the low washes),
	// B the track. Falls back to the flat block-master dirt when the material is off or cannot be built.
	UMaterialInterface* TerrainMat = CvTerrainMat.GetValueOnGameThread() != 0 ? OverwatchMaterials::Terrain() : nullptr;
	UMaterialInstanceDynamic* Skin = nullptr;
	if (TerrainMat)
	{
		Skin = UMaterialInstanceDynamic::Create(TerrainMat, this);
		Skin->SetScalarParameterValue(TEXT("Bright"), CvGroundBright.GetValueOnGameThread());
		Paints.Add(Skin);
	}
	const TFunction<FLinearColor(double, double)> Paint = [this](double X, double Y) -> FLinearColor { return SurfaceMix(X, Y); };
	{
		const double Cell = FMath::Clamp(double(CvCell.GetValueOnGameThread()), 250.0, 5000.0);
		const int32 NX = int32(RangeLenX / Cell) + 1;
		const int32 NY = int32(RangeLenY / Cell) + 1;
		TArray<double> Xs, Ys;
		for (double X = RangeOriginX; X <= RangeOriginX + RangeLenX + 1.0; X += (X > 200000.0 ? FMath::Min(Cell, 300.0) : FMath::Min(Cell, 400.0))) { Xs.Add(X); }   // 4 m along the valley (6 m drew the wall bands as triangle facets), 3 m on the far wall
		for (double Y = RangeOriginY; Y <= RangeOriginY + RangeLenY + 1.0; Y += (FMath::Abs(Y) > 56000.0 ? FMath::Min(Cell, 300.0) : Cell)) { Ys.Add(Y); }   // and on the side walls
		TArray<int32> Keys;
		FVector Origin = FVector::ZeroVector;
		// No material on the mesh itself: StaticMesh::SetMaterial re-posts an editor build and SetStaticMesh then asserts on
		// uninitialised render data (RollRange::BuildBerm learned this). The component carries the paint.
		UStaticMesh* Mesh = RollGround::HeightfieldGrid(this, Xs, Ys, [this](double X, double Y) -> double { return GroundZ(X, Y); }, [](double, double) { return 0; }, Keys, true, true, Origin, Skin ? &Paint : nullptr);
		if (Mesh)
		{
			UStaticMeshComponent* G = NewObject<UStaticMeshComponent>(this, TEXT("Valley"));
			G->SetStaticMesh(Mesh);
			G->SetupAttachment(RootComponent);
			G->SetRelativeLocation(Origin);
			G->SetCollisionProfileName(TEXT("BlockAll"));
			G->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			G->SetCastShadow(true);
			for (int32 S = 0; S < FMath::Max(Keys.Num(), 1); ++S) { G->SetMaterial(S, Skin ? Skin : Dirt); }
			G->RegisterComponent();
			Parts.Add(G);
		}
		else
		{
			UE_LOG(LogTheRange, Warning, TEXT("OW range: heightfield failed, flat slab instead."));
			Box(TEXT("Slab"), FVector(RangeLenX * 0.5 + RangeOriginX, 0.f, -50.f), FVector(RangeLenX, RangeLenY, 100.f), Dirt, true);
		}
	}

	// The backdrop: a coarse 16 x 16 km skirt around the valley mesh, hidden just under it inside the footprint and rising
	// outside into a mountain rim 1.1 km above the floor with its own ridges, so there is horizon past every edge. No collision.
	{
		const double Cell = 10000.0;
		TArray<double> Xs, Ys;
		for (double X = -400000.0; X <= 1200000.0; X += Cell) { Xs.Add(X); }
		for (double Y = -800000.0; Y <= 800000.0; Y += Cell) { Ys.Add(Y); }
		auto Backdrop = [this](double X, double Y) -> double
		{
			const double Out = FMath::Max3(RangeOriginX + 500.0 - X, X - (RangeOriginX + RangeLenX - 500.0), FMath::Abs(Y) - (RangeLenY * 0.5 - 500.0));
			if (Out <= 0.0) { return GroundZ(X, Y) - 2500.0; }
			const double Base = FMath::Min(GroundZ(X, Y), 110000.0);
			const double F = Smooth01(Out / 150000.0);
			const double Ridges = RollGround::FBm(float(X * 0.0000125), float(Y * 0.0000125), Seed + 9, 4, 2.f, 0.55f) * 45000.0 + RollGround::FBm(float(X * 0.00005), float(Y * 0.00005), Seed + 10, 3, 2.f, 0.5f) * 10000.0;
			return Base + Ridges * F;
		};
		const TFunction<FLinearColor(double, double)> Stone = [](double, double) { return FLinearColor(0.9f, 0.f, 0.f, 1.f); };
		TArray<int32> Keys;
		FVector Origin = FVector::ZeroVector;
		if (UStaticMesh* Mesh = RollGround::HeightfieldGrid(this, Xs, Ys, Backdrop, [](double, double) { return 0; }, Keys, false, true, Origin, Skin ? &Stone : nullptr))
		{
			UStaticMeshComponent* G = NewObject<UStaticMeshComponent>(this, TEXT("Backdrop"));
			G->SetStaticMesh(Mesh);
			G->SetupAttachment(RootComponent);
			G->SetRelativeLocation(Origin);
			G->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			G->SetCastShadow(true);
			for (int32 S = 0; S < FMath::Max(Keys.Num(), 1); ++S) { G->SetMaterial(S, Skin ? Skin : Rock); }
			G->RegisterComponent();
			Parts.Add(G);
		}
	}

	// The hide: a flat pad at the ridge top and a sandbag parapet in front, low enough to shoot over prone.
	// The pad ends 1.1 m ahead of the eye - right under the brake - so the steep lines down to the near bay (20+ deg) clear it.
	// No front lip: a prone shooter on a cliff edge has the drop for cover. Sandbags either side.
	UStaticMesh* BermMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Overwatch/Meshes/SM_OW_SandbagBerm.SM_OW_SandbagBerm"));
	auto PlaceBerm = [&](const TCHAR* Name, const FVector& At, const FRotator& Rot, const FVector& Scale) -> bool
	{
		if (!BermMesh) { return false; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(Name)));
		C->SetupAttachment(RootComponent);
		C->SetStaticMesh(BermMesh);
		C->SetRelativeLocation(At);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		C->SetCollisionProfileName(TEXT("BlockAll"));
		C->RegisterComponent();
		Parts.Add(C);
		return true;
	};
	Box(TEXT("HidePad"), FVector(-200.f, 0.f, HideTopZ - 16.f), FVector(620.f, 400.f, 20.f), Dirt, true);   // packed dirt like the ridge it is cut into, not a grey slab (the terrain skin reads vertex colour; a box has none, so it went grass)
	if (!BermMesh)
	{
		Box(TEXT("ParapetL"), FVector(-100.f, -200.f, HideTopZ + 22.f), FVector(400.f, 40.f, 44.f), Bag, true);
		Box(TEXT("ParapetR"), FVector(-100.f, 200.f, HideTopZ + 22.f), FVector(400.f, 40.f, 44.f), Bag, true);
	}
	else
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float YPos = Side * 200.f;
			const FRotator Rot(0.f, Side < 0 ? 90.f : -90.f, 0.f);
			PlaceBerm(TEXT("Parapet"), FVector(-200.f, YPos, HideTopZ), Rot, FVector(1.25f, 1.35f, 1.45f));
			PlaceBerm(TEXT("Parapet"), FVector(0.f, YPos, HideTopZ), Rot, FVector(1.25f, 1.35f, 1.45f));
		}
	}

	// Plates: 60 x 100 cm steel on a post, facing the hide, each a known range from the sniper's eye along X. Behind each a 14 m
	// berm (the thing the naked eye finds), beside each a white board on a tall post (the thing the glass finds first).
	const int32 Ranges[] = { 1000, 1200, 1500, 1800 };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Ranges); ++I)
	{
		const float X = Ranges[I] * 100.f;
		const float Y = (I - 1.5f) * 2400.f;  // 24 m apart across the valley: four distinct bays
		const float G = float(GroundZ(X, Y));
		FPlate P; P.RangeM = Ranges[I]; P.Center = FVector(X, Y, G + 110.f);
		Box(*FString::Printf(TEXT("Post%d"), Ranges[I]), FVector(X + 6.f, Y, G + 30.f), FVector(8.f, 8.f, 60.f), Post, true);
		UStaticMeshComponent* Plate = Box(*FString::Printf(TEXT("Plate%d"), Ranges[I]), P.Center, FVector(4.f, P.Width, P.Height), Steel, true);
		Box(*FString::Printf(TEXT("Dot%d"), Ranges[I]), P.Center + FVector(-2.5f, 0.f, 0.f), FVector(1.f, 10.f, 10.f), Ink, false);
		const float GB = float(GroundZ(X + 1500.f, Y));
		Box(*FString::Printf(TEXT("Berm%d"), Ranges[I]), FVector(X + 1500.f, Y, GB + 120.f), FVector(300.f, 1400.f, 300.f), Berm, true, FRotator(0.f, 0.f, 0.f));
		Box(*FString::Printf(TEXT("BermCap%d"), Ranges[I]), FVector(X + 1500.f, Y, GB + 280.f), FVector(200.f, 1100.f, 80.f), Berm, true);
		const float GS = float(GroundZ(X, Y + 400.f));
		Box(*FString::Printf(TEXT("Mast%d"), Ranges[I]), FVector(X, Y + 400.f, GS + 200.f), FVector(10.f, 10.f, 400.f), Post, true);
		Box(*FString::Printf(TEXT("Board%d"), Ranges[I]), FVector(X, Y + 400.f, GS + 330.f), FVector(6.f, 150.f, 120.f), Board, true);
		// A flag on the mast top: a pivot the wind turns, a cloth box hanging off it along +X of the pivot.
		{
			USceneComponent* Pivot = NewObject<USceneComponent>(this, MakeUniqueObjectName(this, USceneComponent::StaticClass(), TEXT("Flag")));
			Pivot->SetupAttachment(RootComponent);
			Pivot->SetRelativeLocation(FVector(X, Y + 400.f, GS + 405.f));
			Pivot->RegisterComponent();
			UStaticMeshComponent* Cloth = Box(TEXT("FlagCloth"), FVector(45.f, 0.f, 0.f), FVector(90.f, 2.f, 40.f), Ink, false);
			Cloth->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
			if (UMaterialInstanceDynamic* Red = Chip(FColor(200, 30, 20), TEXT("T_fine"), 0.02f, 0.f, 0.8f)) { Cloth->SetMaterial(0, Red); }
			WindVanes.Add(Pivot);
			VanePhase.Add(I * 1.9f);
		}
		for (int32 S = 0; S < I + 1; ++S) { Box(*FString::Printf(TEXT("Stripe%d_%d"), Ranges[I], S), FVector(X - 4.f, Y + 400.f - 50.f + S * 35.f, GS + 330.f), FVector(1.f, 14.f, 90.f), Ink, false); }
		PlateList.Add(P);
		PlateParts.Add(Plate);
	}

	// The windsock: a 5 m pole at 480 m, 10 m right of the near line, orange, big enough to read at 5x.
	{
		const float SX = 48000.f, SY = 1000.f;
		const float G = float(GroundZ(SX, SY));
		Box(TEXT("SockPole"), FVector(SX, SY, G + 250.f), FVector(12.f, 12.f, 500.f), Post, true);
		USceneComponent* Pivot = NewObject<USceneComponent>(this, TEXT("SockPivot"));
		Pivot->SetupAttachment(RootComponent);
		Pivot->SetRelativeLocation(FVector(SX, SY, G + 500.f));
		Pivot->RegisterComponent();
		UMaterialInstanceDynamic* Orange = Chip(FColor(240, 120, 20), TEXT("T_fine"), 0.02f, 0.f, 0.85f);
		UMaterialInstanceDynamic* White = Chip(FColor(235, 235, 230), TEXT("T_fine"), 0.02f, 0.f, 0.85f);
		for (int32 K = 0; K < 5; ++K)
		{
			UStaticMeshComponent* Seg = Box(TEXT("Sock"), FVector(30.f + K * 60.f, 0.f, 0.f), FVector(60.f, 70.f - K * 9.f, 70.f - K * 9.f), Ink, false);
			Seg->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
			Seg->SetMaterial(0, (K & 1) ? White : Orange);
		}
		WindVanes.Add(Pivot);
		VanePhase.Add(0.7f);
	}

	// Rocks: scale and parallax across the floor, from the seed so host and client agree. None inside the plate bays.
	// Grey blockout boxes: only while no scanned rock is in the project (the Fab scatter in OverwatchScenery replaces them).
	if (OverwatchMaterials::FindFab(UStaticMesh::StaticClass(), { TEXT("Pile_Rock"), TEXT("Cluster_Rock") }).Num() == 0)
	{
		FRandomStream R(Seed * 7 + 3);
		int32 Made = 0;
		for (int32 N = 0; N < 400 && Made < 160; ++N)
		{
			const float X = R.FRandRange(25000.f, 200000.f);
			const float Y = R.FRandRange(-60000.f, 60000.f);
			bool bInBay = false;
			for (const FPlate& P : PlateList) { if (FMath::Abs(X - P.Center.X) < 2500.f && FMath::Abs(Y - P.Center.Y) < 1200.f) { bInBay = true; } }
			if (bInBay) { continue; }
			const float S = R.FRandRange(120.f, 520.f);
			const float G = float(GroundZ(X, Y));
			Box(TEXT("Rock"), FVector(X, Y, G + S * 0.25f), FVector(S * R.FRandRange(0.7f, 1.3f), S, S * 0.7f), Rock, true, FRotator(R.FRandRange(-8.f, 8.f), R.FRandRange(0.f, 180.f), R.FRandRange(-8.f, 8.f)));
			++Made;
		}
	}

	// The zoo (server only; the targets replicate and build themselves on every machine). Bays at 24 m spacing between the plates.
	OverwatchGround::Set([this](double X, double Y) { return GroundZ(X, Y); });
	// Every machine runs the list (the cover in front of a body is static scenery both ends need for the shot trace); only the
	// server spawns the bodies and targets, which replicate.
	{
		const bool bAuth = HasAuthority();
		UMaterialInstanceDynamic* Sandbag = Chip(BagColor, TEXT("T_dirt"), 0.01f, 0.8f, 0.95f);
		auto Spawn = [this, bAuth, Sandbag, &PlaceBerm](EOverwatchTargetKind K, float X, float Y, int32 S, float A = 0.f, float B = 0.f) -> AOverwatchTarget*
		{
			if (K == EOverwatchTargetKind::Dummy)
			{
				// Partial cover past 1 km: a man in the open, square to the glass, is a range target, not a fighter. Two in three far
				// bodies get a low sandbag berm on the hide side that takes the legs and hips out of the picture.
				if (CvOppCover.GetValueOnGameThread() != 0 && X >= 95000.f && (S * 2654435761u) % 3u != 0u)
				{
					const FVector Toward = (FVector::ZeroVector - FVector(X, Y, 0.f)).GetSafeNormal2D();
					const FVector C = FVector(X, Y, 0.f) + Toward * 160.f;
					const float Gz = float(GroundZ(C.X, C.Y));
					const float Hgt = 80.f + float((S * 40503u) % 30u);
					const float Yaw = Toward.Rotation().Yaw;
					if (!PlaceBerm(TEXT("OppCover"), FVector(C.X, C.Y, Gz - 6.f), FRotator(0.f, Yaw, 0.f), FVector(1.8f, 1.25f, Hgt / 29.f)))
					{
						Box(TEXT("OppCover"), FVector(C.X, C.Y, Gz + Hgt * 0.5f - 10.f), FVector(70.f, 150.f, Hgt), Sandbag, true, FRotator(0.f, Yaw, 0.f));
						Box(TEXT("OppCoverTop"), FVector(C.X, C.Y, Gz + Hgt - 4.f), FVector(55.f, 140.f, 22.f), Sandbag, true, FRotator(0.f, Yaw + 3.f, 2.f));
					}
				}
				// A silhouette is a real body: ROLL's MetaHuman opp, with its anatomy, its wounds and the kill-cam. Faces the hide.
				// Every machine builds its own from the seed (bodies don't replicate; the client had none to lase): RangeId ties
				// the copies together, and the server's shot report names it so the client's copy takes the same round.
				const FVector At(X, Y, float(GroundZ(X, Y)));
				const FTransform Tm(FRotator(0.f, (FVector::ZeroVector - FVector(X, Y, 0.f)).Rotation().Yaw, 0.f), At);
				if (ARollOpp* Opp = GetWorld()->SpawnActorDeferred<ARollOpp>(ARollOpp::StaticClass(), Tm, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
				{
					Opp->Build(4242 + S * 7919, CubeMesh, BaseMaterial);
					Opp->RangeId = S;
					Opp->FinishSpawning(Tm);
					if (UOverwatchHdOppComponent::Enabled()) { UOverwatchHdOppComponent::Upgrade(Opp, 4242 + S * 7919, S); }   // the MetaHuman GUY, dressed
				}
				return nullptr;
			}
			if (!bAuth) { return nullptr; }
			FTransform T(FRotator::ZeroRotator, FVector(X, Y, float(GroundZ(X, Y))));
			AOverwatchTarget* Tg = GetWorld()->SpawnActorDeferred<AOverwatchTarget>(AOverwatchTarget::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Tg) { return nullptr; }
			Tg->Init(K, S, A, B);
			Tg->FinishSpawning(T);
			return Tg;
		};
		// The near bay, 350-600 m, on the line you start looking down: everything a new shooter can find and hit with a 2-4 mil hold.
		Spawn(EOverwatchTargetKind::Gong, 35000.f, -800.f, 1);
		Spawn(EOverwatchTargetKind::Gong, 36000.f, 800.f, 2);
		for (int32 I = 0; I < 4; ++I) { Spawn(EOverwatchTargetKind::Bottle, 40000.f, -600.f + I * 400.f, 3 + I); }
		for (int32 I = 0; I < 5; ++I) { Spawn(EOverwatchTargetKind::Dummy, 45000.f, -1600.f + I * 800.f, 7 + I); }
		Spawn(EOverwatchTargetKind::Jug, 50000.f, -2400.f, 15);
		Spawn(EOverwatchTargetKind::Bottle, 50000.f, -2100.f, 16);
		Spawn(EOverwatchTargetKind::Dummy, 50000.f, -2750.f, 17);
		Spawn(EOverwatchTargetKind::Jug, 50000.f, 2400.f, 18);
		Spawn(EOverwatchTargetKind::Dummy, 50000.f, 2100.f, 19);
		Spawn(EOverwatchTargetKind::Dummy, 50000.f, 2750.f, 20);
		Spawn(EOverwatchTargetKind::Mover, 55000.f, 0.f, 24, 800.f, 220.f);
		Spawn(EOverwatchTargetKind::Dummy, 60000.f, -4000.f, 25);
		Spawn(EOverwatchTargetKind::Dummy, 60000.f, 4000.f, 26);
		// The far steel: gongs at 900 and 1100 m, a mover at 1050 m with 12 m of travel.
		Spawn(EOverwatchTargetKind::Gong, 90000.f, -6000.f, 11);
		Spawn(EOverwatchTargetKind::Gong, 110000.f, 6000.f, 12);
		Spawn(EOverwatchTargetKind::Mover, 105000.f, -1200.f, 13, 600.f, 180.f);
		// Reactive: three 2-liters on a shelf line at 950 m, binary jugs at 1000 and 1300 m with a bottle and a dummy near each.
		Spawn(EOverwatchTargetKind::Bottle, 95000.f, 1800.f, 21);
		Spawn(EOverwatchTargetKind::Bottle, 95000.f, 2000.f, 22);
		Spawn(EOverwatchTargetKind::Bottle, 95000.f, 2200.f, 23);
		Spawn(EOverwatchTargetKind::Jug, 100000.f, -2700.f, 31);      // the 1000 m plate is at y = -36 m: stay clear of its line
		Spawn(EOverwatchTargetKind::Bottle, 100000.f, -2400.f, 32);
		Spawn(EOverwatchTargetKind::Dummy, 100000.f, -3000.f, 33);
		Spawn(EOverwatchTargetKind::Jug, 130000.f, 3600.f, 34);
		Spawn(EOverwatchTargetKind::Dummy, 130000.f, 3300.f, 35);
		Spawn(EOverwatchTargetKind::Dummy, 130000.f, 3950.f, 36);
		// Silhouettes: a line of dummies at 1200 m and a pair out at 1600.
		for (int32 I = 0; I < 4; ++I) { Spawn(EOverwatchTargetKind::Dummy, 120000.f, -8000.f + I * 400.f, 40 + I); }
		Spawn(EOverwatchTargetKind::Dummy, 160000.f, 9000.f, 45);
		Spawn(EOverwatchTargetKind::Dummy, 160000.f, 9400.f, 46);
		// Rabbits: eight near (300-700 m), eight far (700-1400 m), each with a 10 m home range.
		FRandomStream R(Seed * 3 + 1);
		for (int32 I = 0; I < 8; ++I) { Spawn(EOverwatchTargetKind::Rabbit, R.FRandRange(30000.f, 70000.f), R.FRandRange(-6000.f, 6000.f), 60 + I, 1000.f); }
		for (int32 I = 0; I < 8; ++I) { Spawn(EOverwatchTargetKind::Rabbit, R.FRandRange(70000.f, 140000.f), R.FRandRange(-30000.f, 30000.f), 70 + I, 1000.f); }
	}

	Dress();
	UE_LOG(LogTheRange, Display, TEXT("OW range: hide %.0f m up, %d plates, %d parts, seed %d."), HideTopZ * 0.01f, PlateList.Num(), Parts.Num(), Seed);
}

FVector2D AOverwatchRange::TrackPoint(float T)
{
	const float X = 24000.f + T * (OverwatchCompoundX - 6000.f - 24000.f);
	const float Y = -9000.f + (OverwatchCompoundY + 9000.f) * T * T + 2800.f * FMath::Sin(T * 9.f);
	return FVector2D(X, Y);
}

double AOverwatchRange::TrackDistance(double X, double Y) const
{
	// Distance to the track polyline (70 segments). Cheap enough per vertex; the quick reject keeps most of the valley out of it.
	if (X < 20000.0 || X > OverwatchCompoundX || Y < -14000.0 || Y > OverwatchCompoundY + 4000.0) { return 1.0e9; }
	double Best = 1.0e18;
	FVector2D Prev = TrackPoint(0.f);
	const FVector2D P(X, Y);
	for (int32 I = 1; I <= 70; ++I)
	{
		const FVector2D Next = TrackPoint(float(I) / 70.f);
		const FVector2D D = Next - Prev;
		const double L2 = D.SizeSquared();
		const double U = L2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - Prev, D) / L2, 0.0, 1.0) : 0.0;
		Best = FMath::Min(Best, (P - (Prev + D * U)).SizeSquared());
		Prev = Next;
	}
	return FMath::Sqrt(Best);
}

FVector AOverwatchRange::SeatLocation(EOverwatchRole InSeat) const
{
	return FVector(0.f, InSeat == EOverwatchRole::Spotter ? 70.f : -70.f, HideTopZ);
}

int32 AOverwatchRange::PlateIndex(const UPrimitiveComponent* Comp) const
{
	for (int32 I = 0; I < PlateParts.Num(); ++I) { if (PlateParts[I] == Comp) { return I; } }
	return -1;
}

// ------------------------------------------------------------------------------------------------------------------ splash

AOverwatchSplash::AOverwatchSplash()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
}

void AOverwatchSplash::Start(const FVector& At, const FVector& Normal, float SizeCm, const FLinearColor& Color, float LifeSeconds)
{
	Base = At; Up = Normal.GetSafeNormal(); Size = SizeCm; Life = FMath::Max(LifeSeconds, 0.1f); Age = 0.f; Tint = Color;
	if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"))) { Mesh->SetStaticMesh(Sphere); }
	if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		Paint = UMaterialInstanceDynamic::Create(M, this);
		Paint->SetVectorParameterValue(TEXT("Color"), Tint);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), Tint);
		Mesh->SetMaterial(0, Paint);
	}
	SetActorLocation(Base);
	SetActorScale3D(FVector(0.05f));
}

void AOverwatchSplash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / Life, 0.f, 1.f);
	const float Grow = 1.f - FMath::Square(1.f - T);          // fast out, then it hangs
	const float S = Size * (0.2f + 0.8f * Grow) / 100.f;
	SetActorScale3D(FVector(S, S, S * 1.6f));
	SetActorLocation(Base + Up * (Size * 0.5f * Grow));
	if (Paint)
	{
		const FLinearColor C = FMath::Lerp(Tint, Tint * 0.35f, T);
		Paint->SetVectorParameterValue(TEXT("Color"), C);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), C);
	}
	if (Age >= Life) { Destroy(); }
}

// -------------------------------------------------------------------------------------------------------------- game state

AOverwatchGameState::AOverwatchGameState()
{
	PrimaryActorTick.bCanEverTick = true;
}

float AOverwatchGameState::Gust() const
{
	// A slow swell and a quicker flutter on top of the mean; never below 40 % of it, up to 1.5x in the gusts.
	const float T = GetServerWorldTimeSeconds();
	return FMath::Clamp(1.f + 0.3f * FMath::Sin(T * 0.37f) + 0.2f * FMath::Sin(T * 1.31f + 1.7f) + 0.1f * FMath::Sin(T * 3.1f + 0.4f), 0.4f, 1.5f);
}

void AOverwatchGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	OverwatchBallistics::SetWind(WindSpeed, WindDir, Gust());
	OverwatchBallistics::SetZones(WindZoneMul, WindZoneDir);
	CourseTick();
}

void AOverwatchGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AOverwatchGameState, WindSpeed);
	DOREPLIFETIME(AOverwatchGameState, WindDir);
	DOREPLIFETIME(AOverwatchGameState, WindZoneMul);
	DOREPLIFETIME(AOverwatchGameState, WindZoneDir);
	DOREPLIFETIME(AOverwatchGameState, SpotterCall);
	DOREPLIFETIME(AOverwatchGameState, SpotterCallAt);
	DOREPLIFETIME(AOverwatchGameState, RoundsFired);
	DOREPLIFETIME(AOverwatchGameState, PlateHits);
	DOREPLIFETIME(AOverwatchGameState, LastTof);
	DOREPLIFETIME(AOverwatchGameState, LastRangeM);
	DOREPLIFETIME(AOverwatchGameState, Score);
	DOREPLIFETIME(AOverwatchGameState, LastCall);
	DOREPLIFETIME(AOverwatchGameState, CoursePhase);
	DOREPLIFETIME(AOverwatchGameState, CourseStage);
	DOREPLIFETIME(AOverwatchGameState, CourseRoundsLeft);
	DOREPLIFETIME(AOverwatchGameState, CourseHits);
	DOREPLIFETIME(AOverwatchGameState, CourseScore);
	DOREPLIFETIME(AOverwatchGameState, CourseTotalHits);
	DOREPLIFETIME(AOverwatchGameState, CourseEndsAt);
	DOREPLIFETIME(AOverwatchGameState, CourseStages);
}

// --------------------------------------------------------------------------------------------------------------- game mode

AOverwatchGameMode::AOverwatchGameMode()
{
	GameStateClass = AOverwatchGameState::StaticClass();
	HUDClass = AOverwatchHUD::StaticClass();
	DefaultPawnClass = AOverwatchSniperPawn::StaticClass();
	bStartPlayersAsSpectators = false;
}

void AOverwatchGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		RangeActor = World->SpawnActor<AOverwatchRange>(AOverwatchRange::StaticClass(), FTransform::Identity, P);
		if (RangeActor) { RangeActor->Build(); }
	}
	const float Hide = CvHideZ.GetValueOnGameThread() * 0.01f;
	OverwatchBallistics::LogRangeCard(OverwatchBallistics::NormaMag338(), 100.f, Hide);
}

void AOverwatchGameMode::InitGameState()
{
	Super::InitGameState();
	// The session's wind: a breeze to a stiff one, from somewhere. The spotter reads it off the sock and the flags.
	if (AOverwatchGameState* GS = GetGameState<AOverwatchGameState>())
	{
		FRandomStream R(FMath::Rand());
		GS->WindSpeed = CvWindRoll.GetValueOnGameThread() >= 0.f ? CvWindRoll.GetValueOnGameThread() : R.FRandRange(1.f, 7.f);
		GS->WindDir = R.FRandRange(0.f, 360.f);
		// The valley doesn't carry one wind: each stretch gets its own strength and a few degrees of its own direction.
		GS->WindZoneMul = FVector(R.FRandRange(0.6f, 1.4f), R.FRandRange(0.6f, 1.4f), R.FRandRange(0.6f, 1.4f));
		GS->WindZoneDir = FVector(R.FRandRange(-25.f, 25.f), R.FRandRange(-25.f, 25.f), R.FRandRange(-25.f, 25.f));
		UE_LOG(LogTheRange, Display, TEXT("OW wind: %.1f m/s mean, air moving toward %.0f deg (0 = downrange, 90 = left to right). Zones near/mid/far x%.2f/%.2f/%.2f, %+.0f/%+.0f/%+.0f deg."),
			GS->WindSpeed, GS->WindDir, GS->WindZoneMul.X, GS->WindZoneMul.Y, GS->WindZoneMul.Z, GS->WindZoneDir.X, GS->WindZoneDir.Y, GS->WindZoneDir.Z);
	}
}

EOverwatchRole AOverwatchGameMode::RoleOf(const AController* C) const
{
	if (const EOverwatchRole* R = Seats.Find(const_cast<AController*>(C))) { return *R; }
	return EOverwatchRole::None;
}

EOverwatchRole AOverwatchGameMode::AssignRole(AController* C)
{
	if (const EOverwatchRole* R = Seats.Find(C)) { return *R; }
	EOverwatchRole Seat = EOverwatchRole::Sniper;
	// A forced seat is the host's own (the first local player); whoever joins takes the other one.
	const int32 Forced = C && C->IsLocalController() ? CvRole.GetValueOnGameThread() : 0;
	if (Forced == 1) { Seat = EOverwatchRole::Sniper; }
	else if (Forced == 2) { Seat = EOverwatchRole::Spotter; }
	else
	{
		bool bSniperTaken = false;
		for (const auto& Pair : Seats) { if (Pair.Key.IsValid() && Pair.Value == EOverwatchRole::Sniper) { bSniperTaken = true; } }
		Seat = bSniperTaken ? EOverwatchRole::Spotter : EOverwatchRole::Sniper;
	}
	Seats.Add(C, Seat);
	UE_LOG(LogTheRange, Display, TEXT("OW seat: %s -> %s"), *GetNameSafe(C), Seat == EOverwatchRole::Sniper ? TEXT("sniper") : TEXT("spotter"));
	return Seat;
}

void AOverwatchGameMode::PostLogin(APlayerController* NewPlayer)
{
	AssignRole(NewPlayer);
	Super::PostLogin(NewPlayer);
}

void AOverwatchGameMode::Logout(AController* Exiting)
{
	Seats.Remove(Exiting);
	Super::Logout(Exiting);
}

UClass* AOverwatchGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
	return AssignRole(InController) == EOverwatchRole::Spotter ? AOverwatchSpotterPawn::StaticClass() : AOverwatchSniperPawn::StaticClass();
}

APawn* AOverwatchGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	const EOverwatchRole Seat = AssignRole(NewPlayer);
	FTransform T = SpawnTransform;
	if (RangeActor)
	{
		RangeActor->Build();
		T = FTransform(FRotator::ZeroRotator, RangeActor->SeatLocation(Seat));
	}
	return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, T);
}

// --------------------------------------------------------------------------------------------------------------------- HUD

void AOverwatchHUD::DrawTube(float Cx, float Cy, float R)
{
	// The scope's body seen from the eye: a soft shadow inside the tube, the lens rim catching the sky, the eyepiece housing
	// and the rubber eye cup going out of focus into black. Was a stair-stepped black stencil with no scope in it (Knox:
	// "the scope frame/body is invisible" on the glass). Smooth rings of vertex-coloured triangles, light from above; canvas colours are linear, so the metal sits near 0.005.
	const float W = Canvas->SizeX, H = Canvas->SizeY;
	const float Px = FMath::Max(H / 1440.f, 0.5f);
	const int32 Seg = 160;
	const float Far = 4.f * FMath::Max(W, H);
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(Seg * 14);
	auto Lit = [](float A) { return FMath::Max(-FMath::Sin(A), 0.f); };   // 1 at the top of the ring (screen y runs down)
	// One ring band: radius and colour at its inner and outer edge, each colour a function of the angle.
	auto Band = [&](float R0, float R1, TFunctionRef<FLinearColor(float)> C0, TFunctionRef<FLinearColor(float)> C1)
	{
		for (int32 I = 0; I < Seg; ++I)
		{
			const float A0 = 2.f * PI * I / Seg, A1 = 2.f * PI * (I + 1) / Seg;
			const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0)), D1(FMath::Cos(A1), FMath::Sin(A1));
			const FVector2D O(Cx, Cy);
			FCanvasUVTri T;
			T.V0_Pos = O + D0 * R0; T.V0_Color = C0(A0);
			T.V1_Pos = O + D0 * R1; T.V1_Color = C1(A0);
			T.V2_Pos = O + D1 * R1; T.V2_Color = C1(A1);
			Tris.Add(T);
			T.V1_Pos = O + D1 * R1; T.V1_Color = C1(A1);
			T.V2_Pos = O + D1 * R0; T.V2_Color = C0(A1);
			Tris.Add(T);
		}
	};
	auto Flat = [](const FLinearColor& C) { return [C](float) { return C; }; };
	const FLinearColor Clear(0.f, 0.f, 0.f, 0.f), Black(0.f, 0.f, 0.f, 1.f);
	const float Rim = R + 2.5f * Px;          // the lens's edge
	const float Ring = R * 1.13f;             // the eyepiece's metal
	const float Cup = R * 1.24f;              // the eye cup, soft into black
	// inside the tube: the image darkens over the last eighth to the edge
	Band(R * 0.86f, R * 0.97f, Flat(Clear), Flat(FLinearColor(0.f, 0.f, 0.f, 0.35f)));
	Band(R * 0.97f, R, Flat(FLinearColor(0.f, 0.f, 0.f, 0.35f)), Flat(FLinearColor(0.f, 0.f, 0.f, 0.92f)));
	// the lens rim: a thin glint, bright where the sky falls on it
	auto Glint = [&](float A) { const float L = Lit(A); return FLinearColor(0.02f + 0.22f * L, 0.02f + 0.21f * L, 0.018f + 0.19f * L, 1.f); };
	Band(R, R + 1.f * Px, [](float) { return FLinearColor(0.001f, 0.001f, 0.001f, 1.f); }, Glint);
	Band(R + 1.f * Px, Rim, Glint, [](float) { return FLinearColor(0.003f, 0.003f, 0.003f, 1.f); });
	// the eyepiece housing: anodised black, a broad soft highlight across its top, darker toward the cup
	auto Metal0 = [&](float A) { const float L = Lit(A); return FLinearColor(0.004f + 0.018f * L, 0.004f + 0.0175f * L, 0.0045f + 0.017f * L, 1.f); };
	auto Metal1 = [&](float A) { const float L = Lit(A); return FLinearColor(0.007f + 0.035f * L * L, 0.007f + 0.034f * L * L, 0.0075f + 0.033f * L * L, 1.f); };
	auto Metal2 = [&](float A) { const float L = Lit(A); return FLinearColor(0.0025f + 0.008f * L, 0.0025f + 0.008f * L, 0.0028f + 0.0075f * L, 1.f); };
	Band(Rim, R * 1.05f, Metal0, Metal1);
	Band(R * 1.05f, Ring, Metal1, Metal2);
	// the eye cup: rubber, too close to focus, gone to black
	auto Rubber = [&](float A) { const float L = Lit(A); return FLinearColor(0.0015f + 0.004f * L, 0.0015f + 0.004f * L, 0.0015f + 0.004f * L, 1.f); };
	Band(Ring, Cup, Rubber, Flat(Black));
	Band(Cup, Far, Flat(Black), Flat(Black));
	if (!Canvas->DefaultTexture || !Canvas->DefaultTexture->GetResource()) { return; }   // the white square DrawRect paints with
	FCanvasTriangleItem Item(Tris, Canvas->DefaultTexture->GetResource());
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AOverwatchHUD::DrawReticle(float Cx, float Cy, float Ppm, float R, int32 Every, const FLinearColor& Color)
{
	const float Thick = FMath::Clamp(Ppm * 0.05f, 1.f, 2.5f);
	DrawLine(Cx - R, Cy, Cx + R, Cy, Color, Thick);
	DrawLine(Cx, Cy - R, Cx, Cy + R, Color, Thick);
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	// The tree runs to 20 mil like a real reticle, not to the edge of the tube; half-mil ticks between the whole ones.
	const int32 MaxMil = FMath::Min(int32(R / FMath::Max(Ppm, 0.001f)), 20);
	for (int32 H = 1; H <= MaxMil * 2; ++H)
	{
		if ((H & 1) == 0) { continue; }
		const float D = H * 0.5f * Ppm;
		if (D * 2.f < 6.f) { break; }   // too dense to read at this magnification
		DrawLine(Cx + D, Cy - 2.f, Cx + D, Cy + 2.f, Color, Thick);
		DrawLine(Cx - D, Cy - 2.f, Cx - D, Cy + 2.f, Color, Thick);
		DrawLine(Cx - 2.f, Cy + D, Cx + 2.f, Cy + D, Color, Thick);
		DrawLine(Cx - 2.f, Cy - D, Cx + 2.f, Cy - D, Color, Thick);
	}
	for (int32 M = 1; M <= MaxMil; M += Every)
	{
		const float D = M * Ppm;
		const bool bMajor = (M % 5) == 0;
		const float L = bMajor ? 10.f : 5.f;
		DrawLine(Cx + D, Cy - L, Cx + D, Cy + L, Color, Thick);
		DrawLine(Cx - D, Cy - L, Cx - D, Cy + L, Color, Thick);
		DrawLine(Cx - L, Cy + D, Cx + L, Cy + D, Color, Thick);
		DrawLine(Cx - L, Cy - D, Cx + L, Cy - D, Color, Thick);
		if (bMajor && Font)
		{
			const FString N = FString::FromInt(M);
			DrawText(N, Color, Cx + D - 4.f, Cy + 12.f, Font);
			DrawText(N, Color, Cx - D - 4.f, Cy + 12.f, Font);
			DrawText(N, Color, Cx + 14.f, Cy + D - 6.f, Font);
			DrawText(N, Color, Cx + 14.f, Cy - D - 6.f, Font);
		}
	}
}

void AOverwatchHUD::DrawFeedback(float Cx, float Cy, const OverwatchHud::FShow& Show)
{
	UWorld* World = GetWorld();
	AOverwatchSniperPawn* S = nullptr;
	for (TActorIterator<AOverwatchSniperPawn> It(World); It; ++It) { S = *It; break; }
	if (!S) { return; }
	const float Now = World->GetTimeSeconds();
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float W = Canvas->SizeX;

	// Battlefield: four short diagonals round the reticle for 0.4 s; red and wider for a kill, white for steel.
	if (Show.Marker && Now < S->MarkerUntil)
	{
		const EOverwatchHitKind K = EOverwatchHitKind(S->MarkerKind);
		const bool bKill = K == EOverwatchHitKind::Headshot || K == EOverwatchHitKind::Body || K == EOverwatchHitKind::Critter || K == EOverwatchHitKind::Boom;
		const float T = 1.f - (S->MarkerUntil - Now) / 0.4f;
		const float G = (bKill ? 26.f : 18.f) + T * 10.f;
		const float L = bKill ? 16.f : 11.f;
		const FLinearColor C = bKill ? FLinearColor(1.f, 0.15f, 0.1f, 1.f - T * 0.6f) : FLinearColor(1.f, 1.f, 1.f, 1.f - T * 0.6f);
		const float Th = bKill ? 3.f : 2.f;
		DrawLine(Cx - G, Cy - G, Cx - G + L, Cy - G + L, C, Th);
		DrawLine(Cx + G, Cy - G, Cx + G - L, Cy - G + L, C, Th);
		DrawLine(Cx - G, Cy + G, Cx - G + L, Cy + G - L, C, Th);
		DrawLine(Cx + G, Cy + G, Cx + G - L, Cy + G - L, C, Th);
	}

	// Call of Duty: the label and the points rise off the target and fade over 1.6 s; a headshot pops bigger and gold.
	for (int32 I = S->Pops.Num() - 1; I >= 0; --I)
	{
		const AOverwatchSniperPawn::FPop& P = S->Pops[I];
		const float Age = Now - P.Born;
		const EOverwatchHitKind K = EOverwatchHitKind(P.Kind);
		const bool bCall = K == EOverwatchHitKind::Dirt;   // the spotter's call on a miss: grey, slower, stays readable
		const float Life = bCall ? 3.2f : 1.6f;
		if (Age > Life) { S->Pops.RemoveAt(I); continue; }
		if (!Font || !Show.Pops) { continue; }
		const FVector Scr = Project(P.At + FVector(0.f, 0.f, 120.f));
		if (Scr.Z <= 0.f) { continue; }
		const bool bHead = K == EOverwatchHitKind::Headshot;
		const float Rise = 40.f * FMath::Sqrt(Age / Life);
		const float A = Age < 0.1f ? Age / 0.1f : 1.f - FMath::Max(Age - Life * 0.6f, 0.f) / (Life * 0.4f);
		const float Scale = bCall ? 1.f : (bHead ? 1.6f : 1.15f) * (Age < 0.12f ? 1.f + (0.12f - Age) * 6.f : 1.f);
		const FLinearColor C = bCall ? FLinearColor(0.85f, 0.85f, 0.8f, A) : bHead ? FLinearColor(1.f, 0.82f, 0.25f, A) : (K == EOverwatchHitKind::Boom ? FLinearColor(1.f, 0.5f, 0.2f, A) : FLinearColor(1.f, 1.f, 1.f, A));
		const FString Line = (P.Score > 0 && Show.PopPoints) ? FString::Printf(TEXT("+%d  %s"), P.Score, *P.Text) : P.Text;   // behind the glass: the word, not the points
		float TW = 0.f, TH = 0.f;
		GetTextSize(Line, TW, TH, Font, Scale);
		DrawText(Line, FLinearColor(0.f, 0.f, 0.f, A * 0.8f), Scr.X - TW * 0.5f + 2.f, Scr.Y - Rise - TH + 2.f, Font, Scale);
		DrawText(Line, C, Scr.X - TW * 0.5f, Scr.Y - Rise - TH, Font, Scale);
	}

	// The feed, top right, newest at the bottom, each line gone after 6 s. Score under it. Off the glass only.
	if (Small && Show.Feed)
	{
		float Y = 24.f;
		for (int32 I = 0; I < S->Feed.Num(); ++I)
		{
			const float Age = Now - S->FeedBorn[I];
			if (Age > 6.f) { continue; }
			const float A = Age > 5.f ? 6.f - Age : 1.f;
			float TW = 0.f, TH = 0.f;
			GetTextSize(S->Feed[I], TW, TH, Small, 1.f);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f * A), W - TW - 36.f, Y - 2.f, TW + 16.f, TH + 4.f);
			DrawText(S->Feed[I], FLinearColor(1.f, 1.f, 1.f, A), W - TW - 28.f, Y, Small);
			Y += TH + 6.f;
		}
		const AOverwatchGameState* GS = Show.Score ? World->GetGameState<AOverwatchGameState>() : nullptr;
		if (GS)
		{
			const FString Sc = FString::Printf(TEXT("SCORE  %d"), GS->Score);   // a bare number up here read as a debug counter
			float TW = 0.f, TH = 0.f;
			GetTextSize(Sc, TW, TH, Font ? Font : Small, 1.3f);
			DrawText(Sc, FLinearColor(1.f, 1.f, 1.f, 0.85f), W - TW - 28.f, Y + 6.f, Font ? Font : Small, 1.3f);
		}
	}
}

void AOverwatchHUD::DrawTurrets(float W, float H)
{
	// The two turret caps as the shooter sees them from behind the glass: each a knurled knob read from above, the strip of
	// 0.1 mil clicks scrolling past a red index line. Small all the time; large for a couple of seconds after a click.
	AOverwatchSniperPawn* S = Cast<AOverwatchSniperPawn>(PlayerOwner ? PlayerOwner->GetPawn() : nullptr);
	if (!S) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const float Big = FMath::Clamp((S->TurretShownUntil - Now) / 0.4f, 0.f, 1.f);
	const float Sc = FMath::Lerp(0.72f, 1.f, Big);
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Font || !Small) { return; }

	auto Knob = [&](float X, float Y, float Wd, float Ht, float Value, bool bElevation)
	{
		// Body: a dark anodised cylinder read from above - graded bands for the curvature, knurling along both edges.
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), X - 4.f, Y - 4.f, Wd + 8.f, Ht + 8.f);
		const int32 Bands = 10;
		for (int32 B = 0; B < Bands; ++B)
		{
			const float T = (B + 0.5f) / Bands;
			const float Shade = 0.10f + 0.16f * FMath::Sin(T * PI);
			DrawRect(FLinearColor(Shade, Shade, Shade * 1.05f, 1.f), X, Y + T * Ht - Ht / Bands * 0.5f, Wd, Ht / Bands + 1.f);
		}
		DrawRect(FLinearColor(0.45f, 0.45f, 0.47f, 1.f), X, Y, Wd, 1.5f);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.8f), X, Y + Ht - 1.5f, Wd, 1.5f);
		for (float K = X + 2.f; K < X + Wd - 2.f; K += 5.f)
		{
			DrawRect(FLinearColor(0.02f, 0.02f, 0.02f, 1.f), K, Y + 2.f, 2.f, 5.f);
			DrawRect(FLinearColor(0.02f, 0.02f, 0.02f, 1.f), K, Y + Ht - 7.f, 2.f, 5.f);
		}
		// The scale: 0.1 mil per 7 px, a taller tick and a number every whole mil, scrolling so Value sits at the index.
		const float PxPerMil = 70.f * Sc;
		const float Cx = X + Wd * 0.5f;
		const float Lo = Value - (Wd * 0.5f) / PxPerMil, Hi = Value + (Wd * 0.5f) / PxPerMil;
		for (int32 Tenth = FMath::FloorToInt(Lo * 10.f); Tenth <= FMath::CeilToInt(Hi * 10.f); ++Tenth)
		{
			const float V = Tenth * 0.1f;
			const float Px = Cx + (V - Value) * PxPerMil;
			if (Px < X + 6.f || Px > X + Wd - 6.f) { continue; }
			const bool bWhole = (Tenth % 10) == 0, bHalf = (Tenth % 5) == 0;
			const float Tk = bWhole ? 14.f : (bHalf ? 10.f : 6.f);
			const FLinearColor Ink(0.92f, 0.92f, 0.88f, 1.f);
			DrawRect(Ink, Px - 0.75f, Y + Ht * 0.5f - Tk * 0.5f, 1.5f, Tk);
			if (bWhole)
			{
				const int32 Whole = Tenth / 10;
				const FString N = bElevation ? FString::FromInt(FMath::Abs(Whole) % 10) : (Whole == 0 ? FString(TEXT("0")) : FString::Printf(TEXT("%s%d"), Whole > 0 ? TEXT("R") : TEXT("L"), FMath::Abs(Whole)));
				float TW = 0.f, TH = 0.f; GetTextSize(N, TW, TH, Small, Sc);
				DrawText(N, Ink, Px - TW * 0.5f, Y + Ht * 0.5f + 9.f, Small, Sc);
			}
		}
		// The index: a red line and the readout above it. A revolution counter on the elevation knob (10 mil per turn).
		DrawRect(FLinearColor(0.9f, 0.1f, 0.05f, 1.f), Cx - 1.f, Y - 6.f, 2.f, Ht + 12.f);
		const FString Read = bElevation ? FString::Printf(TEXT("E %+.1f"), Value) : FString::Printf(TEXT("W %s%.1f"), Value >= 0.f ? TEXT("R") : TEXT("L"), FMath::Abs(Value));
		float TW = 0.f, TH = 0.f; GetTextSize(Read, TW, TH, Font, Sc);
		DrawText(Read, FLinearColor(0.95f, 0.95f, 0.9f, 1.f), Cx - TW * 0.5f, Y - TH - 8.f, Font, Sc);
		if (bElevation && Value >= 10.f)
		{
			const FString Rev = FString::Printf(TEXT("REV %d"), int32(Value / 10.f));
			DrawText(Rev, FLinearColor(0.95f, 0.75f, 0.3f, 1.f), X + Wd + 8.f, Y + Ht * 0.5f - 7.f, Small, Sc);
		}
	};

	const float Wd = 300.f * Sc, Ht = 46.f * Sc;
	const float X = W - Wd - 60.f;
	Knob(X, H - 2.f * Ht - 110.f * Sc, Wd, Ht, S->ElevationMils(), true);
	Knob(X, H - Ht - 40.f * Sc, Wd, Ht, S->WindageMils(), false);
}

void AOverwatchHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !PlayerOwner) { return; }
	AOverwatchPawn* P = Cast<AOverwatchPawn>(PlayerOwner->GetPawn());
	if (!P) { return; }

	// The state controller (OverwatchHudState.h) decides what this frame may show; the code below only draws.
	AOverwatchSniperPawn* Rifle = nullptr;
	for (TActorIterator<AOverwatchSniperPawn> It(GetWorld()); It; ++It) { Rifle = *It; break; }
	AOverwatchSniperPawn* Mine = Cast<AOverwatchSniperPawn>(P);
	OverwatchHud::FInputs In;
	In.bLookDev = CvLookDev.GetValueOnGameThread() != 0;
	In.bMenu = SOverwatchLoadout::IsOpen();
	In.bCam = AOverwatchBulletCam::IsRunning(GetWorld()) || ARollKillCam::IsRunning(GetWorld());
	In.bGlassed = P->IsGlassed();
	In.bSniper = Mine != nullptr;
	In.bDopeFilled = Mine && Mine->DopeRows().Num() > 0;
	In.bFirstMinute = GetWorld()->GetRealTimeSeconds() < 60.f;
	In.CardAge = (Rifle && Rifle->LastCard.LandedAt >= 0.f) ? GetWorld()->GetTimeSeconds() - Rifle->LastCard.LandedAt : -1.f;
	const OverwatchHud::FShow Show = OverwatchHud::Show(In);

	const float W = Canvas->SizeX, H = Canvas->SizeY;
	const float Cx = W * 0.5f, Cy = H * 0.5f;
	if (Show.SkipHint) { DrawSkipHint(W, H); }
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (Show.Device) { OverwatchShotLog::DrawPage(this, W, H); }   // hold B: the after-action page (never over a cam or the loadout)
	const FLinearColor Ink(0.02f, 0.02f, 0.02f, 1.f);
	const FLinearColor Lcd(0.9f, 0.3f, 0.1f, 1.f);

	if (Show.Tube)
	{
		// Scope shadow: the eye off the axis (sway, recoil) slides the tube's shadow across the image - the crescent every shooter
		// knows. The reticle stays where the glass puts it.
		const float R = H * 0.46f;
		const FVector2D Off = P->EyeOffsetMils();
		const float K = H * 0.012f;
		FVector2D Px(-Off.X * K, Off.Y * K);
		const float Lim = R * 0.35f;
		if (Px.Size() > Lim) { Px = Px.GetSafeNormal() * Lim; }
		DrawTube(Cx + Px.X, Cy + Px.Y, R * (1.f - Px.Size() / R * 0.25f));
	}
	if (Show.Reticle) { DrawReticle(Cx, Cy, P->PixelsPerMil(W), H * 0.46f * 0.92f, 1, Ink); }

	// The spotter's call, on both seats' glass, for eight seconds.
	const AOverwatchGameState* GS = Show.SpotterCall ? GetWorld()->GetGameState<AOverwatchGameState>() : nullptr;
	if (GS)
	{
		const float Age = GS->GetServerWorldTimeSeconds() - GS->SpotterCallAt;
		if (Age >= 0.f && Age < 8.f && !GS->SpotterCall.IsEmpty() && Font)
		{
			const float A = Age > 6.5f ? (8.f - Age) / 1.5f : 1.f;
			const FString Line = FString::Printf(TEXT("SPOTTER:  %s"), *GS->SpotterCall);
			float TW = 0.f, TH = 0.f; GetTextSize(Line, TW, TH, Font, 1.2f);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f * A), Cx - TW * 0.5f - 12.f, 40.f, TW + 24.f, TH + 10.f);
			DrawText(Line, FLinearColor(0.75f, 0.95f, 0.75f, A), Cx - TW * 0.5f, 45.f, Font, 1.2f);
		}
	}

	if (Show.Marker || Show.Pops || Show.Feed || Show.Score) { DrawFeedback(Cx, Cy, Show); }
	if (Show.Turrets) { DrawTurrets(W, H); }
	if (Show.Dope) { DrawDopeCard(W, H); }
	if (Show.CardAlpha > 0.f) { DrawShotCard(W, H, Show.CardAlpha); }
	// The course of fire's cards: on the glass and in the wide view, never over a cam or the loadout.
	if (Show.Device) { if (const AOverwatchGameState* CourseGS = GetWorld()->GetGameState<AOverwatchGameState>()) { OverwatchCourseDraw(*this, *CourseGS, W, H, P->IsGlassed()); } }

	const FString Device = Show.Device ? P->DeviceText() : FString();
	if (!Device.IsEmpty() && Font)
	{
		float TW = 0.f, TH = 0.f; GetTextSize(Device, TW, TH, Font, 1.1f);
		DrawText(Device, Lcd, Cx - TW * 0.5f, H - 64.f, Font, 1.1f);
	}

	// The controls, per seat, along the bottom edge: the first minute, and whenever you are off the glass (onboarding audit,
	// 2026-12-18: nothing on screen named RMB, the arrows, Space or L). Never over a cam, the loadout or look-dev frames.
	if (Font && Show.Keys)
	{
		const bool bRifle = Cast<AOverwatchSniperPawn>(P) != nullptr;
		const FString Keys = bRifle
			? TEXT("RMB glass   WHEEL zoom   LMB fire   R bolt   ARROWS dial (SHIFT x10)   MMB range   SPACE hold breath   L loadout")
			: TEXT("RMB glass   WHEEL zoom   LMB lase and call   SPACE hold breath   L loadout");
		float TW = 0.f, TH = 0.f; GetTextSize(Keys, TW, TH, Font, 0.9f);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), Cx - TW * 0.5f - 10.f, H - 34.f, TW + 20.f, TH + 6.f);
		DrawText(Keys, FLinearColor(0.85f, 0.85f, 0.8f, 0.9f), Cx - TW * 0.5f, H - 31.f, Font, 0.9f);
	}
	if (CvDebug.GetValueOnGameThread() != 0 && Font && Show.Device)
	{
		const FString Call = P->LastCallText();
		if (!Call.IsEmpty()) { DrawText(Call, FLinearColor(1.f, 1.f, 1.f, 0.9f), 20.f, 20.f, Font); }
	}
}

void AOverwatchHUD::DrawDopeCard(float W, float H)
{
	// A range card the way they come off a shooter's stock: a laminated off-white card, a strip of tape across the top, ruled
	// columns, hand-ish figures in dark ink, a few scuffs. Lower left, outside the tube, small enough to glance at.
	const AOverwatchSniperPawn* S = Cast<AOverwatchSniperPawn>(PlayerOwner ? PlayerOwner->GetPawn() : nullptr);
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!S || !Small || S->DopeRows().Num() == 0) { return; }
	const float Sc = FMath::Clamp(H / 1080.f, 0.7f, 2.f);
	const TArray<AOverwatchSniperPawn::FDopeRow>& Rows = S->DopeRows();
	const float RowH = 17.f * Sc, ColR = 52.f * Sc, ColM = 58.f * Sc, ColT = 52.f * Sc;
	const float CardW = ColR + ColM + ColT + 28.f * Sc, CardH = RowH * (Rows.Num() + 2) + 30.f * Sc;
	const float X = 34.f * Sc, Y = H - CardH - 40.f * Sc;
	const FLinearColor Paper(0.78f, 0.75f, 0.66f, 0.96f), Ink(0.05f, 0.05f, 0.07f, 1.f), Rule(0.35f, 0.33f, 0.3f, 0.55f), Red(0.55f, 0.08f, 0.05f, 1.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), X + 4.f * Sc, Y + 5.f * Sc, CardW, CardH);                  // its shadow on the stock
	DrawRect(Paper, X, Y, CardW, CardH);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.07f), X, Y, CardW, CardH * 0.35f);                              // the laminate's sheen
	for (int32 I = 0; I < 5; ++I)                                                                          // scuffs, the same on every card
	{
		const float Fx = FMath::Frac(0.37f * (I + 1) * 7.13f), Fy = FMath::Frac(0.61f * (I + 3) * 3.71f);
		DrawRect(FLinearColor(0.45f, 0.4f, 0.32f, 0.12f), X + Fx * (CardW - 30.f * Sc), Y + Fy * (CardH - 10.f * Sc), (14.f + I * 6.f) * Sc, 3.f * Sc);
	}
	DrawRect(FLinearColor(0.72f, 0.66f, 0.5f, 0.6f), X + CardW * 0.3f, Y - 6.f * Sc, CardW * 0.4f, 14.f * Sc);   // the tape
	float Ty = Y + 10.f * Sc;
	DrawText(FString::Printf(TEXT(".338  ZERO %.0f  HIDE %.0f m"), S->ZeroRangeM(), S->HideHeightM()), Red, X + 10.f * Sc, Ty, Small, Sc);
	Ty += RowH + 4.f * Sc;
	const float C0 = X + 10.f * Sc, C1 = C0 + ColR, C2 = C1 + ColM;
	DrawText(TEXT("LOS m"), Ink, C0, Ty, Small, Sc * 0.9f);   // line-of-sight range, what the rangefinders read (DV-1)
	DrawText(TEXT("MIL UP"), Ink, C1, Ty, Small, Sc * 0.9f);
	DrawText(TEXT("TOF"), Ink, C2, Ty, Small, Sc * 0.9f);
	Ty += RowH;
	DrawRect(Ink, X + 8.f * Sc, Ty - 2.f * Sc, CardW - 16.f * Sc, 1.5f * Sc);
	for (const AOverwatchSniperPawn::FDopeRow& R : Rows)
	{
		DrawText(FString::FromInt(R.RangeM), Ink, C0, Ty, Small, Sc);
		DrawText(FString::Printf(TEXT("%5.1f"), R.Mils), Ink, C1, Ty, Small, Sc);
		DrawText(FString::Printf(TEXT("%.2f"), R.TofS), Ink, C2, Ty, Small, Sc);
		Ty += RowH;
		DrawRect(Rule, X + 8.f * Sc, Ty - 2.f * Sc, CardW - 16.f * Sc, 1.f);
	}
	DrawRect(Rule, C1 - 6.f * Sc, Y + 10.f * Sc + RowH + 4.f * Sc, 1.f, RowH * (Rows.Num() + 1));
	DrawRect(Rule, C2 - 6.f * Sc, Y + 10.f * Sc + RowH + 4.f * Sc, 1.f, RowH * (Rows.Num() + 1));
}

void AOverwatchHUD::DrawShotCard(float W, float H, float Alpha)
{
	// The shot's telemetry once it is over: a dark plate upper left with the numbers the glass no longer carries.
	AOverwatchSniperPawn* S = nullptr;
	for (TActorIterator<AOverwatchSniperPawn> It(GetWorld()); It; ++It) { S = *It; break; }
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!S || !Font || !Small) { return; }
	const AOverwatchSniperPawn::FShotCard& C = S->LastCard;
	const float Sc = FMath::Clamp(H / 1080.f, 0.7f, 2.f);
	const EOverwatchHitKind K = EOverwatchHitKind(C.Kind);
	const bool bMiss = K == EOverwatchHitKind::None || K == EOverwatchHitKind::Dirt;
	const FString Title = bMiss ? FString(TEXT("MISS")) : (C.Label.IsEmpty() ? FString(TEXT("HIT")) : C.Label);
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("RANGE LOS %5.0f m"), C.RangeM));
	Lines.Add(FString::Printf(TEXT("FLIGHT    %5.2f s"), C.TofS));
	Lines.Add(FString::Printf(TEXT("IMPACT    %5.0f m/s"), C.ImpactMs));
	if (bMiss && !C.Label.IsEmpty()) { Lines.Add(C.Label); }   // the spotter's call on the splash
	const float Pad = 12.f * Sc, LineH = 18.f * Sc;
	const float CardW = 250.f * Sc, CardH = Pad * 2.f + 30.f * Sc + LineH * Lines.Num() + (bMiss ? 0.f : 26.f * Sc);
	// A running course of fire owns the upper left down to about 180 px: the card sits below it.
	const AOverwatchGameState* CourseGS = GetWorld()->GetGameState<AOverwatchGameState>();
	const bool bCourse = CourseGS && (CourseGS->CoursePhase == uint8(OverwatchCourse::EPhase::Brief) || CourseGS->CoursePhase == uint8(OverwatchCourse::EPhase::Live));
	const float X = 34.f * Sc, Y = FMath::Max(110.f * Sc, bCourse ? 190.f : 0.f) - (1.f - Alpha) * 8.f * Sc;   // it settles down into place as it fades in
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.62f * Alpha), X, Y, CardW, CardH);
	const FLinearColor Accent = bMiss ? FLinearColor(0.75f, 0.75f, 0.7f, Alpha) : (K == EOverwatchHitKind::Headshot ? FLinearColor(1.f, 0.82f, 0.25f, Alpha) : FLinearColor(0.95f, 0.35f, 0.2f, Alpha));
	DrawRect(Accent, X, Y, 3.f * Sc, CardH);
	DrawText(Title, Accent, X + Pad, Y + Pad, Font, Sc * 1.05f);
	float Ty = Y + Pad + 30.f * Sc;
	for (const FString& L : Lines) { DrawText(L, FLinearColor(0.88f, 0.88f, 0.84f, Alpha), X + Pad, Ty, Small, Sc); Ty += LineH; }
	if (!bMiss)
	{
		DrawText(FString::Printf(TEXT("+%d"), C.Score), Accent, X + Pad, Ty + 4.f * Sc, Font, Sc);
	}
}

void AOverwatchHUD::DrawSkipHint(float W, float H)
{
	UFont* Small = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Small) { return; }
	const FString Hint = TEXT("[X]  SKIP");
	float TW = 0.f, TH = 0.f; GetTextSize(Hint, TW, TH, Small, 1.f);
	DrawText(Hint, FLinearColor(1.f, 1.f, 1.f, 0.55f), W - TW - 30.f, H - TH - 26.f, Small);
}
