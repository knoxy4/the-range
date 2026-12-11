#include "OverwatchWoundLab.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

using namespace OverwatchLoadout;

namespace OverwatchWoundLab
{
	namespace
	{
		// The ledger's tissue rate is ROLL's for the .338 (RollEvaluateWound: 15 J per cm). The other media are game tuning.
		constexpr float GelPerCm = 15.f;
		constexpr float BoneCost = 280.f;
		constexpr float TailCm = 18.f;     // drawn past the block when the round gets out

		enum class EKind : uint8 { Soft, Dense, Hard };

		/** How the bullet spends energy in each kind of medium, and how wide a channel it tears in soft ones. */
		struct FBehave { float Soft, Dense, Hard, Cavity; };
		FBehave Behave(EBullet B)
		{
			switch (B)
			{
			case EBullet::ArmorPiercing: return { 0.8f, 0.6f, 0.45f, 0.6f };
			case EBullet::HollowPoint:   return { 2.2f, 1.5f, 1.6f, 2.4f };
			case EBullet::Frangible:     return { 1.5f, 2.5f, 2.5f, 1.6f };
			case EBullet::Incendiary:    return { 1.05f, 0.95f, 0.9f, 1.1f };
			default:                     return { 1.f, 1.f, 1.f, 1.f };
			}
		}

		struct FMedium { const TCHAR* Name; float X0, X1, PerCm; EKind Kind; FLinearColor Color; };

		void Layout(ETarget T, TArray<FMedium>& M, TArray<FSeg>& Bones)
		{
			const FLinearColor Gel(0.25f, 0.62f, 0.72f, 0.16f);
			auto Bone = [&Bones](float X, float Y, const TCHAR* Name)
			{
				FSeg S; S.Name = Name; S.X0 = X; S.X1 = X + 2.6f; S.bBone = true; S.Y = Y; S.H = 7.f; S.Color = FLinearColor(0.93f, 0.9f, 0.82f, 0.85f);
				Bones.Add(S);
			};
			switch (T)
			{
			case ETarget::Plate:
				M.Add({ TEXT("CERAMIC PLATE"), 0.f, 2.5f, 900.f, EKind::Hard, FLinearColor(0.78f, 0.82f, 0.88f, 0.55f) });
				M.Add({ TEXT("GEL"), 6.f, 36.f, GelPerCm, EKind::Soft, Gel });
				Bone(17.f, -2.f, TEXT("BONE"));
				break;
			case ETarget::MudBrick:
				M.Add({ TEXT("MUD-BRICK WALL"), 0.f, 30.f, 75.f, EKind::Dense, FLinearColor(0.72f, 0.5f, 0.32f, 0.4f) });
				M.Add({ TEXT("GEL"), 36.f, 66.f, GelPerCm, EKind::Soft, Gel });
				break;
			case ETarget::Engine:
				M.Add({ TEXT("ENGINE BLOCK"), 0.f, 10.f, 500.f, EKind::Hard, FLinearColor(0.55f, 0.58f, 0.6f, 0.6f) });
				M.Add({ TEXT("GEL"), 16.f, 46.f, GelPerCm, EKind::Soft, Gel });
				break;
			default:
				M.Add({ TEXT("GEL"), 0.f, 40.f, GelPerCm, EKind::Soft, Gel });
				Bone(9.f, -2.5f, TEXT("FRONT BONE"));
				Bone(25.f, -1.f, TEXT("REAR BONE"));
				break;
			}
		}

		float Mult(const FBehave& B, EKind K) { return K == EKind::Soft ? B.Soft : K == EKind::Dense ? B.Dense : B.Hard; }
	}

	const TCHAR* TargetLabel(ETarget T)
	{
		switch (T)
		{
		case ETarget::Plate: return TEXT("CERAMIC PLATE");
		case ETarget::MudBrick: return TEXT("MUD-BRICK");
		case ETarget::Engine: return TEXT("ENGINE BLOCK");
		default: return TEXT("GEL + BONE");
		}
	}

	float SpeedAt(const OverwatchBallistics::FCartridge& C, float RangeM)
	{
		const TArray<AActor*> Ignore;
		const FVector Origin(0.f, 0.f, 1.0e7f);
		OverwatchBallistics::FResult R;
		auto At = [&](float T) { OverwatchBallistics::Fly(nullptr, C, Origin, FVector::ForwardVector, Ignore, T, -1.0e12f, 0, R); };
		float Lo = 0.f, Hi = 8.f;
		At(Hi);
		if (R.RangeM < RangeM) { return R.ImpactSpeed; }
		for (int32 i = 0; i < 18; ++i)
		{
			const float Mid = 0.5f * (Lo + Hi);
			At(Mid);
			if (R.RangeM < RangeM) { Lo = Mid; } else { Hi = Mid; }
		}
		At(Hi);
		return R.ImpactSpeed;
	}

	FResult Run(const OverwatchBallistics::FCartridge& C, EBullet B, ETarget T, float RangeM)
	{
		FResult Out;
		Out.Bullet = B;
		Out.Target = T;
		Out.RangeM = RangeM;
		Out.ImpactMs = SpeedAt(C, RangeM);
		const float Kg = C.MassGrains * 0.00006479891f;
		Out.ImpactJ = 0.5f * Kg * Out.ImpactMs * Out.ImpactMs;

		TArray<FMedium> M;
		TArray<FSeg> Bones;
		Layout(T, M, Bones);
		for (const FMedium& Md : M)
		{
			FSeg S; S.Name = Md.Name; S.X0 = Md.X0; S.X1 = Md.X1; S.bHard = Md.Kind != EKind::Soft; S.Y = -15.f; S.H = 30.f; S.Color = Md.Color;
			Out.Segs.Add(S);
		}
		const int32 NumMedia = Out.Segs.Num();
		Out.Segs.Append(Bones);
		Out.TotalCm = M.Last().X1;

		const FBehave Bh = Behave(B);
		float E = Out.ImpactJ;
		bool bStopped = false, bBroken = false, bFirstHard = true;
		TArray<bool> BoneDone; BoneDone.Init(false, Bones.Num());
		const float Step = 0.25f;
		int32 LastMedium = INDEX_NONE;
		for (float X = 0.f; X < Out.TotalCm && !bStopped; X += Step)
		{
			int32 Mi = INDEX_NONE;
			for (int32 i = 0; i < M.Num(); ++i) { if (X >= M[i].X0 && X < M[i].X1) { Mi = i; break; } }
			// leaving a hard layer with energy to spare throws spall into whatever is behind it
			if (LastMedium != INDEX_NONE && Mi != LastMedium && M[LastMedium].Kind == EKind::Hard && E > 0.f)
			{
				const float X1 = M[LastMedium].X1;
				for (int32 k = 0; k < 5; ++k)
				{
					const float A = FMath::DegreesToRadians(-40.f + 20.f * k);
					const float L = 4.f + 3.f * FMath::Abs(FMath::Sin(k * 1.7f));
					Out.Frags.Add({ FVector2f(X1, 0.f), FVector2f(X1 + FMath::Cos(A) * L, FMath::Sin(A) * L), true });
				}
				Out.Hits.Add({ X1, FString::Printf(TEXT("%s: spall off the back face"), M[LastMedium].Name) });
			}
			if (Mi != LastMedium && Mi != INDEX_NONE)
			{
				const FMedium& Md = M[Mi];
				if (Md.Kind != EKind::Soft && bFirstHard)
				{
					bFirstHard = false;
					if (B == EBullet::Incendiary) { Out.bFlash = true; Out.FlashCm = Md.X0; Out.Hits.Add({ Md.X0, FString::Printf(TEXT("%s: incendiary flash on the face"), Md.Name) }); }
					if (B == EBullet::Frangible)
					{
						// it comes apart on the face: a fan of light pieces, most of the energy spent at the strike
						bBroken = true; Out.bBrokeUp = true; Out.BreakCm = Md.X0;
						Out.Hits.Add({ Md.X0, FString::Printf(TEXT("%s: round breaks up on the face"), Md.Name) });
						const float Each = E * 0.04f;
						for (int32 k = 0; k < 7; ++k)
						{
							const float A = FMath::DegreesToRadians(150.f + 10.f * k);   // thrown back off the face
							const float L = FMath::Clamp(Each / 40.f, 1.5f, 6.f);
							Out.Frags.Add({ FVector2f(Md.X0, 0.f), FVector2f(Md.X0 + FMath::Cos(A) * L, FMath::Sin(A) * L), false });
						}
						E *= 0.15f;
					}
				}
			}
			LastMedium = Mi;
			if (Mi == INDEX_NONE) { continue; }   // the air gap
			const FMedium& Md = M[Mi];
			const float Spend = Md.PerCm * Mult(Bh, Md.Kind) * Step * (bBroken ? 3.f : 1.f);
			E -= Spend;
			Out.Segs[Mi].Spent += Spend;
			if (Md.Kind == EKind::Soft)
			{
				const float R = FMath::Clamp(0.32f * Bh.Cavity * FMath::Sqrt(Spend / Step) * (bBroken ? 0.5f : 1.f), 0.3f, 9.f);
				Out.Cavity.Add(FVector2f(X, E > 0.f ? R : R * 0.6f));
				Out.MaxCavityCm = FMath::Max(Out.MaxCavityCm, R * 2.f);
			}
			for (int32 b = 0; b < Bones.Num(); ++b)
			{
				if (BoneDone[b] || X < Bones[b].X0) { continue; }
				BoneDone[b] = true;
				const float Cost = BoneCost * Mult(Bh, EKind::Dense);
				const float Before = E;
				E -= Cost;
				Out.Segs[NumMedia + b].Spent += FMath::Min(Cost, FMath::Max(Before, 0.f));
				const TCHAR* Verb = Before > 1500.f ? TEXT("shattered") : Before > 500.f ? TEXT("fractured") : Before > 0.f ? TEXT("chipped") : TEXT("untouched");
				Out.Hits.Add({ Bones[b].X0, FString::Printf(TEXT("%s: %s"), *Bones[b].Name, Verb) });
				if (Before > 1500.f)
				{
					// bone fragments driven forward along the channel
					for (int32 k = 0; k < 4; ++k)
					{
						const float A = FMath::DegreesToRadians(-24.f + 16.f * k);
						Out.Frags.Add({ FVector2f(Bones[b].X1, 0.f), FVector2f(Bones[b].X1 + FMath::Cos(A) * 5.f, FMath::Sin(A) * 5.f), true });
					}
				}
			}
			if (E <= 0.f) { bStopped = true; Out.StopCm = X; }
		}
		Out.bExited = !bStopped;
		Out.ExitJ = FMath::Max(E, 0.f);
		if (Out.bExited) { Out.StopCm = Out.TotalCm; }

		int32 StopIn = INDEX_NONE;
		for (int32 i = 0; i < M.Num(); ++i) { if (Out.StopCm >= M[i].X0 && Out.StopCm <= M[i].X1) { StopIn = i; } }
		if (Out.bExited) { Out.Verdict = FString::Printf(TEXT("OVER-PENETRATION: OUT THE BACK WITH %.0f J"), Out.ExitJ); }
		else if (bBroken) { Out.Verdict = FString::Printf(TEXT("BROKE UP ON THE %s"), StopIn != INDEX_NONE ? M[StopIn].Name : TEXT("FACE")); }
		else if (StopIn != INDEX_NONE && M[StopIn].Kind != EKind::Soft) { Out.Verdict = FString::Printf(TEXT("STOPPED IN THE %s AT %.1f CM"), M[StopIn].Name, Out.StopCm - M[StopIn].X0); }
		else { Out.Verdict = FString::Printf(TEXT("STOPPED IN THE GEL AT %.0f CM: EVERYTHING SPENT IN THE TARGET"), Out.StopCm - (StopIn != INDEX_NONE ? M[StopIn].X0 : 0.f)); }
		Out.Hits.Sort([](const FHit& A, const FHit& B) { return A.X < B.X; });
		return Out;
	}
}

// ---- the painter ---------------------------------------------------------------------------------------------------------

void SOverwatchWoundLab::Construct(const FArguments& A)
{
	Result = A._Result;
	StartedAt = A._StartedAt;
	Solid = MakeShared<FSlateColorBrush>(FLinearColor::White);
	Round = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 6.f);
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Overwatch/UI/Fonts/IBMPlexMono-Regular.ttf"));
	if (FPaths::FileExists(Path))
	{
		static TSharedPtr<FStandaloneCompositeFont> CF = MakeShared<FStandaloneCompositeFont>(FName(TEXT("OwLabMono")), Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		Font = FSlateFontInfo(CF, 12);
		Small = FSlateFontInfo(CF, 10);
	}
	else { Font = FCoreStyle::GetDefaultFontStyle("Regular", 12); Small = FCoreStyle::GetDefaultFontStyle("Regular", 10); }
	SetVisibility(EVisibility::HitTestInvisible);
}

int32 SOverwatchWoundLab::OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	if (!Result) { return Layer; }
	const OverwatchWoundLab::FResult& R = Result();
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	const float Prog = StartedAt ? FMath::Clamp(float((FPlatformTime::Seconds() - StartedAt()) / 1.1), 0.f, 1.f) : 1.f;

	// cm to pixels: the block plus the exit tail across the panel, the block's 30 cm tall in the middle
	const float Span = R.TotalCm + OverwatchWoundLab::TailCm + 10.f;
	const float K = FMath::Min((Size.X - 60.f) / Span, (Size.Y - 120.f) / 34.f);
	const FVector2f O(40.f + 6.f * K, Size.Y * 0.5f + 10.f);
	auto P = [&](float X, float Y) { return O + FVector2f(X, Y) * K; };
	auto Box = [&](float X0, float Y0, float W, float H, const FLinearColor& C, int32 L, const FSlateBrush* Br = nullptr)
	{
		FSlateDrawElement::MakeBox(Out, Layer + L, Geo.ToPaintGeometry(FVector2f(W, H) * K, FSlateLayoutTransform(P(X0, Y0))), Br ? Br : Solid.Get(), ESlateDrawEffect::None, C);
	};
	auto Lines = [&](TArray<FVector2f> Pts, const FLinearColor& C, float Thick, int32 L)
	{
		for (FVector2f& V : Pts) { V = P(V.X, V.Y); }
		FSlateDrawElement::MakeLines(Out, Layer + L, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, Thick);
	};
	auto Text = [&](const FString& S, FVector2f At, const FSlateFontInfo& F, const FLinearColor& C, int32 L)
	{
		const FVector2f T = FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, F));
		FSlateDrawElement::MakeText(Out, Layer + L, Geo.ToPaintGeometry(T, FSlateLayoutTransform(At)), S, F, ESlateDrawEffect::None, C);
	};

	// the light box: deep blue-black, a faint cm grid
	FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(), Round.Get(), ESlateDrawEffect::None, FLinearColor(0.012f, 0.02f, 0.03f, 0.94f));
	const FLinearColor GridC(0.2f, 0.45f, 0.55f, 0.08f);
	for (float X = 0.f; X <= Span - 10.f; X += 5.f) { Lines({ FVector2f(X, -17.f), FVector2f(X, 17.f) }, GridC, 1.f, 1); }
	for (float Y = -15.f; Y <= 15.f; Y += 5.f) { Lines({ FVector2f(-4.f, Y), FVector2f(Span - 10.f, Y) }, GridC, 1.f, 1); }
	for (float X = 0.f; X <= R.TotalCm; X += 10.f) { Text(FString::Printf(TEXT("%.0f"), X), P(X, 17.5f) + FVector2f(-6.f, 2.f), Small, FLinearColor(0.45f, 0.65f, 0.72f, 0.7f), 2); }
	Text(TEXT("CM"), P(R.TotalCm + 4.f, 17.5f) + FVector2f(0.f, 2.f), Small, FLinearColor(0.45f, 0.65f, 0.72f, 0.7f), 2);

	// the block: media, then bones, each with its outline and name; the spent energy under the name
	for (const OverwatchWoundLab::FSeg& S : R.Segs)
	{
		const float W = S.X1 - S.X0;
		if (S.bBone) { Box(S.X0, S.Y - S.H * 0.5f + 2.f, W, S.H, S.Color, 3, Round.Get()); }
		else
		{
			Box(S.X0, S.Y, W, S.H, S.Color, 2);
			const FLinearColor Edge(S.Color.R, S.Color.G, S.Color.B, 0.9f);
			Lines({ FVector2f(S.X0, S.Y), FVector2f(S.X1, S.Y), FVector2f(S.X1, S.Y + S.H), FVector2f(S.X0, S.Y + S.H), FVector2f(S.X0, S.Y) }, Edge, 1.5f, 3);
			if (S.bHard)
			{
				// texture the hard layers: hatching for the plate and the casting, courses for the brick
				for (float Y = S.Y + 3.f; Y < S.Y + S.H; Y += 3.f) { Lines({ FVector2f(S.X0, Y), FVector2f(S.X1, Y) }, Edge.CopyWithNewOpacity(0.25f), 1.f, 3); }
			}
			Text(S.Name, P(S.X0, S.Y) + FVector2f(0.f, -36.f), Font, FLinearColor(0.75f, 0.9f, 0.95f, 0.95f), 4);
			Text(FString::Printf(TEXT("%.0f J spent"), S.Spent), P(S.X0, S.Y) + FVector2f(0.f, -19.f), Small, FLinearColor(0.55f, 0.75f, 0.82f, 0.85f), 4);
		}
	}

	// the channel up to where the round has got to in the animation
	const float End = R.bExited ? R.TotalCm + OverwatchWoundLab::TailCm : R.StopCm;
	const float Now = End * Prog;
	const FLinearColor Hot(1.f, 0.55f, 0.22f, 0.42f);
	for (const FVector2f& C : R.Cavity)
	{
		if (C.X > Now) { break; }
		Box(C.X, -C.Y, 0.27f, C.Y * 2.f, Hot, 5);
	}
	// the cavity's wall, as a line along its top and bottom
	TArray<FVector2f> Top, Bot;
	for (const FVector2f& C : R.Cavity) { if (C.X > Now) { break; } Top.Add(FVector2f(C.X, -C.Y)); Bot.Add(FVector2f(C.X, C.Y)); }
	if (Top.Num() > 1) { Lines(Top, FLinearColor(1.f, 0.62f, 0.3f, 0.85f), 1.5f, 6); Lines(Bot, FLinearColor(1.f, 0.62f, 0.3f, 0.85f), 1.5f, 6); }
	const bool bTail = R.bExited && Now > R.TotalCm;
	Lines({ FVector2f(-6.f, 0.f), FVector2f(FMath::Min(Now, R.TotalCm), 0.f) }, FLinearColor(1.f, 0.95f, 0.85f, 0.95f), 2.f, 6);
	if (bTail)
	{
		// out the back: a dashed line into the air
		for (float X = R.TotalCm; X < Now; X += 2.f) { Lines({ FVector2f(X, 0.f), FVector2f(FMath::Min(X + 1.f, Now), 0.f) }, FLinearColor(1.f, 0.4f, 0.3f, 0.95f), 2.f, 6); }
	}
	for (const OverwatchWoundLab::FFrag& F : R.Frags)
	{
		if (F.A.X > Now + 0.5f) { continue; }
		const float T = FMath::Clamp((Now - F.A.X) / 6.f, 0.f, 1.f);
		Lines({ F.A, FMath::Lerp(F.A, F.B, R.bBrokeUp && !F.bSpall ? 1.f : T) }, F.bSpall ? FLinearColor(0.95f, 0.85f, 0.6f, 0.9f) : FLinearColor(1.f, 0.7f, 0.25f, 0.95f), 1.6f, 6);
	}
	if (R.bFlash && Now >= R.FlashCm)
	{
		for (int32 k = 0; k < 12; ++k)
		{
			const float A = 2.f * PI * k / 12.f;
			Lines({ FVector2f(R.FlashCm, 0.f), FVector2f(R.FlashCm + FMath::Cos(A) * 4.f, FMath::Sin(A) * 4.f) }, FLinearColor(1.f, 0.85f, 0.35f, 0.9f), 2.f, 7);
		}
	}
	// the round itself, at the head of the channel
	if (!bTail || Prog < 1.f) { Box(FMath::Min(Now, End) - 1.2f, -0.45f, 1.6f, 0.9f, FLinearColor(1.f, 0.9f, 0.6f, 1.f), 8, Round.Get()); }

	// the events, numbered along the channel once the round has passed them
	int32 N = 0;
	for (const OverwatchWoundLab::FHit& H : R.Hits)
	{
		if (H.X > Now) { continue; }
		++N;
		const FVector2f At = P(H.X, 15.f) + FVector2f(0.f, 64.f + 16.f * ((N - 1) % 3));
		Text(FString::Printf(TEXT("%d  %s"), N, *H.Line), At, Small, FLinearColor(1.f, 0.82f, 0.6f, 0.95f), 8);
	}
	return Layer + 9;
}
