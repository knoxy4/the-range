#include "OverwatchMaterials.h"

#include "OverwatchGame.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Modules/ModuleManager.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionUtils.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInterface.h"
#include "TheRange.h"
#include "UObject/StrongObjectPtr.h"

namespace OverwatchMaterials
{
	TArray<UObject*> FindFab(UClass* Class, const TArray<FString>& AnyOf, const FString& Also)
	{
		TArray<UObject*> Out;
		if (!Class) { return Out; }
		IAssetRegistry& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		static bool bScanned = false;   // an uncooked -game run may still be discovering: scan the two roots once, synchronously
		if (!bScanned) { bScanned = true; Reg.ScanPathsSynchronous({ TEXT("/Game/Fab"), TEXT("/Game/Megascans") }, false); }
		TArray<FAssetData> Found;
		FARFilter F;
		F.PackagePaths = { FName(TEXT("/Game/Fab")), FName(TEXT("/Game/Megascans")) };
		F.bRecursivePaths = true;
		F.ClassPaths.Add(Class->GetClassPathName());
		F.bRecursiveClasses = true;
		Reg.GetAssets(F, Found);
		Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });
		for (const FAssetData& A : Found)
		{
			const FString N = A.PackageName.ToString();   // Megascans assets are named by scan id (SM_vdknafgha_VarA); the folder carries the name
			bool bHit = false;
			for (const FString& K : AnyOf) { if (N.Contains(K, ESearchCase::IgnoreCase)) { bHit = true; break; } }
			if (!bHit || (!Also.IsEmpty() && !N.Contains(Also, ESearchCase::IgnoreCase))) { continue; }
			if (UObject* O = A.GetAsset()) { Out.Add(O); }
		}
		return Out;
	}

#if WITH_EDITOR
	namespace
	{
		/** Thin helpers so the graphs below read as expressions, not as object soup. */
		struct FGraph
		{
			UMaterial* M;
			template <typename T> T* New() { T* E = NewObject<T>(M); M->GetExpressionCollection().AddExpression(E); return E; }
			UMaterialExpression* Mul(UMaterialExpression* A, UMaterialExpression* B) { auto* E = New<UMaterialExpressionMultiply>(); E->A.Connect(0, A); E->B.Connect(0, B); return E; }
			UMaterialExpression* Mul(UMaterialExpression* A, float K) { auto* E = New<UMaterialExpressionMultiply>(); E->A.Connect(0, A); E->ConstB = K; return E; }
			UMaterialExpression* Add(UMaterialExpression* A, UMaterialExpression* B) { auto* E = New<UMaterialExpressionAdd>(); E->A.Connect(0, A); E->B.Connect(0, B); return E; }
			UMaterialExpression* Add(UMaterialExpression* A, float K) { auto* E = New<UMaterialExpressionAdd>(); E->A.Connect(0, A); E->ConstB = K; return E; }
			UMaterialExpression* Sub(UMaterialExpression* A, float K) { auto* E = New<UMaterialExpressionSubtract>(); E->A.Connect(0, A); E->ConstB = K; return E; }
			UMaterialExpression* Lerp(UMaterialExpression* A, UMaterialExpression* B, UMaterialExpression* T) { auto* E = New<UMaterialExpressionLinearInterpolate>(); E->A.Connect(0, A); E->B.Connect(0, B); E->Alpha.Connect(0, T); return E; }
			UMaterialExpression* LerpFromOne(UMaterialExpression* B, float T) { auto* E = New<UMaterialExpressionLinearInterpolate>(); E->ConstA = 1.f; E->B.Connect(0, B); E->ConstAlpha = T; return E; }
			UMaterialExpression* Sat(UMaterialExpression* A) { auto* E = New<UMaterialExpressionSaturate>(); E->Input.Connect(0, A); return E; }
			UMaterialExpression* Mask(UMaterialExpression* A, bool R, bool G, bool B, bool Al = false) { auto* E = New<UMaterialExpressionComponentMask>(); E->Input.Connect(0, A); E->R = R; E->G = G; E->B = B; E->A = Al; return E; }
			UMaterialExpression* Const2(float X, float Y) { auto* E = New<UMaterialExpressionConstant2Vector>(); E->R = X; E->G = Y; return E; }
			UMaterialExpression* Const(float V) { auto* E = New<UMaterialExpressionConstant>(); E->R = V; return E; }
			UMaterialExpression* Const3(float R, float G, float B) { auto* E = New<UMaterialExpressionConstant3Vector>(); E->Constant = FLinearColor(R, G, B, 1.f); return E; }
			UMaterialExpression* Param(const TCHAR* Name, float V) { auto* E = New<UMaterialExpressionScalarParameter>(); E->ParameterName = Name; E->DefaultValue = V; return E; }
			UMaterialExpression* Append(UMaterialExpression* A, UMaterialExpression* B) { auto* E = New<UMaterialExpressionAppendVector>(); E->A.Connect(0, A); E->B.Connect(0, B); return E; }
			/** Samples a texture with the sampler type its own settings demand (a mismatch fails the whole material to the
			 *  engine default: the 10/23 ride). The ROLL block set is linear (sRGB off, normals BC7 not BC5), so a linear
			 *  normal is decoded by hand, rgb * 2 - 1, the way M_RollBlock reads it. Returns RGB only. */
			UMaterialExpression* Tex(const TCHAR* Name, UMaterialExpression* UV, bool bNormal, const TCHAR* Dir = TEXT("/Game/Roll/Block/Tex"))
			{
				UTexture* T = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), Dir, Name, Name));
				if (!T) { TheRangeMissingOnce(FString::Printf(TEXT("texture %s/%s"), Dir, Name), TEXT("a flat colour")); return bNormal ? Const3(0.f, 0.f, 1.f) : Const3(0.5f, 0.5f, 0.5f); }
				return TexAsset(T, UV, bNormal);
			}
			UMaterialExpression* TexAsset(UTexture* T, UMaterialExpression* UV, bool bNormal)
			{
				auto* E = New<UMaterialExpressionTextureSample>();
				E->Texture = T;
				E->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(T);
				E->SamplerSource = SSM_Wrap_WorldGroupSettings;   // shared samplers: the anti-tiling samples each map three times
				E->Coordinates.Connect(0, UV);
				UMaterialExpression* Rgb = Mask(E, true, true, true);
				const bool bNativeNormal = E->SamplerType == SAMPLERTYPE_Normal || E->SamplerType == SAMPLERTYPE_VirtualNormal;
				if (bNormal && !bNativeNormal) { return Sub(Mul(Rgb, 2.f), 1.f); }
				return bNormal ? static_cast<UMaterialExpression*>(E) : Rgb;
			}
			/** A world-projected map with its repeat broken: two samples at unrelated scales and offsets mixed by a slow noise
			 *  mask (so no two tiles meet the same way twice), and a third, 4.3x larger, taking over with distance (the far floor
			 *  shows the texture's big forms, not a carpet of the same small one). XY in cm. */
			UMaterialExpression* AntiTile(UTexture* T, UMaterialExpression* XY, float TileCm, bool bNormal)
			{
				UMaterialExpression* A = TexAsset(T, Mul(XY, 1.f / TileCm), bNormal);
				UMaterialExpression* B = TexAsset(T, Add(Mul(XY, 1.f / (TileCm * 1.37f)), Const2(0.31f, 0.67f)), bNormal);
				UMaterialExpression* F = TexAsset(T, Add(Mul(XY, 1.f / (TileCm * 4.3f)), Const2(0.53f, 0.19f)), bNormal);
				UTexture* NoiseT = LoadObject<UTexture>(nullptr, TEXT("/Game/Roll/Block/Tex/T_concrete.T_concrete"));
				UMaterialExpression* Mix = NoiseT ? Sat(Add(Mul(Sub(Mask(TexAsset(NoiseT, Mul(XY, 1.f / 7300.f), false), true, false, false), 0.5f), 6.f), 0.5f)) : Const(0.5f);
				UMaterialExpression* Ab = Lerp(A, B, Mix);
				UMaterialExpression* Far = Mul(Sat(Mul(Sub(New<UMaterialExpressionPixelDepth>(), 2500.f), 1.f / 30000.f)), 0.65f);
				return Lerp(Ab, F, Far);
			}
			/** A ROLL block texture as M_RollBlock uses it: a mid-grey detail multiplier, lerp(1, rgb * 2, Strength). */
			UMaterialExpression* Detail(const TCHAR* Name, UMaterialExpression* UV, float Strength)
			{
				auto* E = New<UMaterialExpressionLinearInterpolate>();
				E->ConstA = 1.f;
				E->B.Connect(0, Mul(Tex(Name, UV, false), 2.f));
				E->ConstAlpha = Strength;
				return E;
			}
			UMaterialExpression* Srgb(const FColor& C) { const FLinearColor L = FLinearColor::FromSRGBColor(C); return Const3(L.R, L.G, L.B); }
		};
	}

	UMaterialInterface* Terrain()
	{
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		IConsoleVariable* FabVar = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.Fab"));
		const bool bFab = !FabVar || FabVar->GetInt() != 0;
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwTerrain"), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->bUsedWithInstancedStaticMeshes = true;
		FGraph G{ M };

		// World-projected UVs: metres of ground per tile. Dirt 3 m, rock 4.5 m, grass 2.5 m, macro 90 m.
		UMaterialExpression* XY = G.Mask(G.New<UMaterialExpressionWorldPosition>(), true, true, false);
		UMaterialExpression* UvD = G.Mul(XY, 1.f / 300.f);
		UMaterialExpression* UvR = G.Mul(XY, 1.f / 450.f);
		UMaterialExpression* UvG = G.Mul(XY, 1.f / 250.f);
		UMaterialExpression* UvM = G.Mul(XY, 1.f / 9000.f);

		UMaterialExpression* Vc = G.New<UMaterialExpressionVertexColor>();
		UMaterialExpression* Rock = G.Mask(Vc, true, false, false);
		UMaterialExpression* Grass = G.Mask(Vc, false, true, false);
		UMaterialExpression* Track = G.Mask(Vc, false, false, true);

		// Albedo: each layer tinted toward the valley's palette, blended dirt -> rock -> grass, then the macro and the track.
		// The block textures are linear mid-grey detail, not albedo: palette colour (sRGB chips, same as the range's) times detail.
		UMaterialExpression* Dirt = G.Mul(G.Srgb(FColor(150, 124, 92)), G.Detail(TEXT("T_dirt"), UvD, 1.f));
		UMaterialExpression* Stone = G.Mul(G.Srgb(FColor(122, 113, 102)), G.Detail(TEXT("T_concrete"), UvR, 0.9f));
		UMaterialExpression* Dry = G.Mul(G.Srgb(FColor(150, 136, 88)), G.Detail(TEXT("T_grass"), UvG, 0.9f));
		UMaterialExpression* Macro = G.Detail(TEXT("T_dirt"), UvM, 0.45f);
		// Scanned Megascans surfaces replace a layer when they are in the project (ow.Fab): real albedo, not palette x detail,
		// sampled at about the scan's own scale. Found by name, so the import folder does not matter.
		UMaterialExpression* Nd = G.Tex(TEXT("TN_dirt"), UvD, true);
		UMaterialExpression* Nr = G.Tex(TEXT("TN_concrete"), UvR, true);
		UMaterialExpression* Ng = G.Tex(TEXT("TN_grass"), UvG, true);
		auto FabLayer = [&](std::initializer_list<const TCHAR*> Keys, float TileCm, const FColor& Tint, float Desat, float Gain, UMaterialExpression*& Alb, UMaterialExpression*& Nrm)
		{
			if (!bFab) { return; }
			TArray<FString> K; for (const TCHAR* S : Keys) { K.Add(S); }
			UTexture* A = nullptr; UTexture* N = nullptr;
			for (UObject* O : FindFab(UTexture::StaticClass(), K))
			{
				const FString Nm = O->GetName().ToLower();
				if (!A && (Nm.Contains(TEXT("basecolor")) || Nm.Contains(TEXT("albedo")) || Nm.EndsWith(TEXT("_d")) || Nm.EndsWith(TEXT("_b")))) { A = Cast<UTexture>(O); }
				else if (!N && (Nm.Contains(TEXT("normal")) || Nm.EndsWith(TEXT("_n")))) { N = Cast<UTexture>(O); }
			}
			if (!A) { return; }
			UMaterialExpression* Uv = G.Mul(XY, 1.f / TileCm);
			UMaterialExpression* Raw = G.AntiTile(A, XY, TileCm, false);
			auto* Lum = G.New<UMaterialExpressionDotProduct>(); Lum->A.Connect(0, Raw); Lum->B.Connect(0, G.Const3(0.2126f, 0.7152f, 0.0722f));
			Alb = G.Mul(G.Mul(G.Lerp(Raw, Lum, G.Const(Desat)), G.Srgb(Tint)), Gain);
			if (N) { Nrm = G.AntiTile(N, XY, TileCm, true); }
			UE_LOG(LogTheRange, Display, TEXT("OW materials: terrain layer from Fab %s / %s."), *A->GetName(), N ? *N->GetName() : TEXT("-"));
		};
		// The arid gravel scan is iron-red (avg sRGB 109/74/61): it reads maroon across a whole floor, so it goes on the slopes as
		// scree and the neutral cracked mud (106/93/77) carries the open floor, lifted a touch toward sun-bleached.
		FabLayer({ TEXT("Cracked") }, 650.f, FColor(255, 252, 245), 0.f, 1.55f, Dirt, Nd);   // 6.5 m tile: at 3 m the crack cells read as a repeat at 8 deg
		FabLayer({ TEXT("Gravel"), TEXT("Arid_Ground") }, 250.f, FColor(240, 236, 228), 0.5f, 1.2f, Stone, Nr);   // half the iron-red out: the walls went salmon
		FabLayer({ TEXT("Arid_Grass"), TEXT("Dry_Grass") }, 220.f, FColor(250, 245, 230), 0.f, 1.3f, Dry, Ng);
		UMaterialExpression* Gravel = Stone;   // the floor's alluvial fans borrow it before the walls take the cliff scan
		// Walls: the cliff scan, projected three ways (world XY smears into streaks on a 40-deg face: the smooth pink walls
		// in Knox's frame) and blended in by steepness; the gravel stays on gentle stone. Normal goes flat-to-geometry there.
		UMaterialExpression* Steep = G.Sat(G.Mul(G.Add(G.Mul(G.Mask(G.New<UMaterialExpressionVertexNormalWS>(), false, false, true), -1.f), 0.92f), 4.f));   // (1 - Nz - 0.08) * 4: ~0.2 at 30 deg, ~0.9 at 45
		if (bFab)
		{
			TArray<FString> K = { TEXT("Cliff") };
			UTexture* CA = nullptr;
			const TArray<UObject*> Found = FindFab(UTexture::StaticClass(), K);
			for (UObject* O : Found) { const FString Nm = O->GetName().ToLower(); if (Nm.EndsWith(TEXT("_b")) || Nm.Contains(TEXT("basecolor"))) { CA = Cast<UTexture>(O); break; } }
			if (!CA) { UE_LOG(LogTheRange, Display, TEXT("OW materials: no cliff albedo among %d cliff textures%s%s."), Found.Num(), Found.Num() ? TEXT(", first ") : TEXT(""), Found.Num() ? *Found[0]->GetPathName() : TEXT("")); }
			if (CA)
			{
				auto* Wp = G.New<UMaterialExpressionWorldPosition>();
				auto* Vn = G.New<UMaterialExpressionVertexNormalWS>();
				const float Tile = 1.f / 1800.f;
				UMaterialExpression* Sx = G.TexAsset(CA, G.Mul(G.Mask(Wp, false, true, true), Tile), false);   // YZ: faces looking along X
				UMaterialExpression* Sy = G.TexAsset(CA, G.Mul(G.Mask(Wp, true, false, true), Tile), false);   // XZ: faces looking along Y
				UMaterialExpression* Sz = G.TexAsset(CA, G.Mul(G.Mask(Wp, true, true, false), Tile), false);
				auto* Ab = G.New<UMaterialExpressionAbs>(); Ab->Input.Connect(0, Vn);
				UMaterialExpression* W4 = G.Mul(G.Mul(Ab, Ab), G.Mul(Ab, Ab));
				UMaterialExpression* Wx = G.Mask(W4, true, false, false), * Wy = G.Mask(W4, false, true, false), * Wz = G.Mask(W4, false, false, true);
				auto* Den = G.New<UMaterialExpressionDivide>(); Den->ConstA = 1.f; Den->B.Connect(0, G.Add(G.Add(Wx, Wy), G.Add(Wz, 0.0001f)));
				UMaterialExpression* Cliff = G.Mul(G.Add(G.Add(G.Mul(Sx, Wx), G.Mul(Sy, Wy)), G.Mul(Sz, Wz)), Den);
				// At range the 18 m cliff tile reads as wallpaper: blend in the same projection at 3.1x and an offset.
				const float TileB = Tile / 3.1f;
				UMaterialExpression* Bx = G.TexAsset(CA, G.Add(G.Mul(G.Mask(Wp, false, true, true), TileB), G.Const2(0.41f, 0.13f)), false);
				UMaterialExpression* By = G.TexAsset(CA, G.Add(G.Mul(G.Mask(Wp, true, false, true), TileB), G.Const2(0.77f, 0.29f)), false);
				Cliff = G.Lerp(Cliff, G.Mul(G.Add(G.Mul(Bx, Wx), G.Mul(By, Wy)), Den), G.Mul(G.Sat(G.Mul(G.Sub(G.New<UMaterialExpressionPixelDepth>(), 6000.f), 1.f / 40000.f)), 0.6f));
				auto* CL = G.New<UMaterialExpressionDotProduct>(); CL->A.Connect(0, Cliff); CL->B.Connect(0, G.Const3(0.2126f, 0.7152f, 0.0722f));
				Cliff = G.Mul(G.Lerp(Cliff, CL, G.Const(0.2f)), G.Srgb(FColor(248, 228, 204)));   // warmer, closer to the floor's hue: the walls read mauve in the haze
				Stone = G.Lerp(Stone, G.Mul(Cliff, 1.15f), Steep);
				Nr = G.Lerp(Nr, G.Const3(0.f, 0.f, 1.f), Steep);
				UE_LOG(LogTheRange, Display, TEXT("OW materials: walls take the cliff scan %s triplanar."), *CA->GetName());
			}
		}
		// The floor: alluvial gravel fans (~240 m patches) and darker varnished ground break the one-tone tan; no new texture,
		// two big-scale reads of the block detail maps as masks.
		UMaterialExpression* FanN = G.Mask(G.Tex(TEXT("T_concrete"), G.Mul(XY, 1.f / 24000.f), false), true, false, false);
		UMaterialExpression* Fan = G.Sat(G.Mul(G.Sub(FanN, 0.52f), 5.f));
		Dirt = G.Lerp(Dirt, Gravel, G.Mul(Fan, 0.7f));
		UMaterialExpression* VarN = G.Mask(G.Tex(TEXT("T_dirt"), G.Add(G.Mul(XY, 1.f / 15000.f), 0.37f), false), true, false, false);
		Dirt = G.Mul(Dirt, G.Lerp(G.Const(1.f), G.Const(0.7f), G.Sat(G.Mul(G.Sub(VarN, 0.5f), 4.f))));
		// Pale clay flats (old ponding, ~120 m patches): the brightest ground in the valley, smooth and cracked.
		UMaterialExpression* PlayaN = G.Mask(G.Tex(TEXT("T_grass"), G.Add(G.Mul(XY, 1.f / 12000.f), 0.71f), false), true, false, false);
		Dirt = G.Mul(Dirt, G.Lerp(G.Const(1.f), G.Const(1.25f), G.Sat(G.Mul(G.Sub(PlayaN, 0.58f), 6.f))));
		// Water: the wadi's damp bed and the green that lives along it, computed per pixel from the same centreline the ground is
		// carved with (OverwatchWadi, formatted in). x = wet (the bed), y = lush (banks and irrigated strips go dusty green, not neon).
		auto* WadiC = G.New<UMaterialExpressionCustom>();
		WadiC->Description = TEXT("OW wadi");
		WadiC->OutputType = CMOT_Float2;
		WadiC->Code = FString::Printf(TEXT(
			"float x = WP.x;\n"
			"float yc = %f + %f * sin(x / %f) + %f * sin(x / %f + %f);\n"
			"float dd = %f / %f * cos(x / %f) + %f / %f * cos(x / %f + %f);\n"
			"float dist = abs(WP.y - yc) / sqrt(1.0 + dd * dd);\n"
			"float t = saturate((x - %f) / %f);\n"
			"float on = t * t * (3.0 - 2.0 * t);\n"
			"return float2((1.0 - smoothstep(500.0, 1500.0, dist)) * on, (1.0 - smoothstep(2000.0, 8000.0, dist)) * on);"),
			OverwatchWadi::Mid, OverwatchWadi::A1, OverwatchWadi::L1, OverwatchWadi::A2, OverwatchWadi::L2, OverwatchWadi::P2,
			OverwatchWadi::A1, OverwatchWadi::L1, OverwatchWadi::L1, OverwatchWadi::A2, OverwatchWadi::L2, OverwatchWadi::L2, OverwatchWadi::P2,
			OverwatchWadi::FadeX0, OverwatchWadi::FadeX1 - OverwatchWadi::FadeX0);
		{ FCustomInput I; I.InputName = TEXT("WP"); I.Input.Connect(0, G.New<UMaterialExpressionWorldPosition>()); WadiC->Inputs.Empty(); WadiC->Inputs.Add(I); }
		M->GetExpressionCollection().AddExpression(WadiC);
		UMaterialExpression* Wet = G.Mask(WadiC, true, false, false);
		UMaterialExpression* Lush = G.Mask(WadiC, false, true, false);
		UMaterialExpression* Green = G.Mul(G.Srgb(FColor(98, 106, 64)), G.Detail(TEXT("T_grass"), UvG, 0.9f));
		UMaterialExpression* Veg = G.Lerp(Dry, Green, Lush);
		UMaterialExpression* Base = G.Lerp(G.Lerp(Dirt, Stone, Rock), Veg, Grass);
		// Two macro scales (90 m and 330 m) so km of floor and the hill faces never show the tile; the bed darkens where damp.
		UMaterialExpression* Macro2 = G.Detail(TEXT("T_concrete"), G.Mul(XY, 1.f / 33000.f), 0.35f);
		Base = G.Mul(G.Mul(Base, Macro), Macro2);
		UMaterialExpression* Damp = G.Mul(Wet, G.Lerp(G.Const(1.f), G.Const(0.f), Rock));
		Base = G.Mul(Base, G.Lerp(G.Const(1.f), G.Const(0.62f), Damp));
		UMaterialExpression* TrackMix = G.Lerp(G.Const(1.f), G.Const(0.74f), Track);
		Base = G.Mul(Base, TrackMix);
		Base = G.Mul(Base, G.Param(TEXT("Bright"), 1.f));

		// Normals, the same blend. Roughness flat and high; a touch less on the stone.
		UMaterialExpression* Normal = G.Lerp(G.Lerp(Nd, Nr, Rock), Ng, Grass);
		// Matte: dry soil 0.92-0.97 with a macro wander, stone a touch less, the damp bed down to 0.6. Nothing plastic.
		UMaterialExpression* RoughVar = G.Mul(G.Sub(G.Mask(G.Tex(TEXT("T_dirt"), G.Mul(XY, 1.f / 5200.f), false), true, false, false), 0.5f), 0.12f);
		UMaterialExpression* Rough = G.Add(G.Lerp(G.Const(0.95f), G.Const(0.86f), Rock), RoughVar);
		Rough = G.Lerp(Rough, G.Const(0.6f), Damp);

		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->BaseColor.Connect(0, Base);
		Ed->Normal.Connect(0, Normal);
		Ed->Roughness.Connect(0, Rough);
		Ed->Specular.Connect(0, G.Const(0.3f));
		M->PostEditChange();
		Cached.Reset(M);
		UE_LOG(LogTheRange, Display, TEXT("OW materials: terrain built."));
		return M;
	}

	UMaterialInterface* Mirage()
	{
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwMirage"), RF_Transient);
		M->MaterialDomain = MD_PostProcess;
		M->BlendableOutputAlpha = false;
		FGraph G{ M };

		UMaterialExpression* Uv = G.New<UMaterialExpressionScreenPosition>();   // output 0: viewport UV
		UMaterialExpression* U = G.Mask(Uv, true, false, false);
		UMaterialExpression* V = G.Mask(Uv, false, true, false);
		UMaterialExpression* T = G.New<UMaterialExpressionTime>();
		UMaterialExpression* Run = G.Param(TEXT("Run"), 0.f);        // sideways drift, noise units per second: the cross wind
		UMaterialExpression* Amp = G.Param(TEXT("Amp"), 0.f);        // full-depth displacement, screen UV
		UMaterialExpression* Scale = G.Param(TEXT("Cells"), 70.f);   // boil cells across the screen

		// Noise position: screen UV scaled to cells, streamed sideways by the wind, rising slowly (hot air goes up), evolving in z.
		UMaterialExpression* Px = G.Add(G.Mul(U, Scale), G.Mul(T, Run));
		UMaterialExpression* Py = G.Add(G.Mul(V, Scale), G.Mul(T, -1.1f));
		UMaterialExpression* Pz = G.Mul(T, 0.35f);
		UMaterialExpression* Pos = G.Append(G.Append(Px, Py), Pz);
		auto MakeNoise = [&](UMaterialExpression* P)
		{
			auto* N = G.New<UMaterialExpressionNoise>();
			N->Position.Connect(0, P);
			N->Scale = 1.f;
			N->Quality = 1;
			N->NoiseFunction = NOISEFUNCTION_SimplexTex;
			N->bTurbulence = false;
			N->Levels = 2;
			N->LevelScale = 2.3f;
			N->OutputMin = -1.f;
			N->OutputMax = 1.f;
			N->bTiling = false;
			return static_cast<UMaterialExpression*>(N);
		};
		UMaterialExpression* N1 = MakeNoise(Pos);
		UMaterialExpression* N2 = MakeNoise(G.Add(Pos, G.Const3(17.3f, 5.1f, 9.7f)));

		// Depth gate: scene depth in cm, nothing under 300 m, full past 1 km. The boil lives on the far ground, not the rifle.
		auto* DepthTex = G.New<UMaterialExpressionSceneTexture>();
		DepthTex->SceneTextureId = PPI_SceneDepth;
		DepthTex->Coordinates.Connect(0, Uv);
		UMaterialExpression* Depth = G.Mask(DepthTex, true, false, false);
		UMaterialExpression* Gate = G.Sat(G.Mul(G.Sub(Depth, 30000.f), 1.f / 70000.f));
		UMaterialExpression* K = G.Mul(Amp, Gate);
		// Vertical boil is the real one; a little sideways.
		UMaterialExpression* Offset = G.Append(G.Mul(G.Mul(N2, K), 0.45f), G.Mul(N1, K));
		UMaterialExpression* Uv2 = G.Add(Uv, Offset);

		auto* Scene = G.New<UMaterialExpressionSceneTexture>();
		Scene->SceneTextureId = PPI_PostProcessInput0;
		Scene->Coordinates.Connect(0, Uv2);
		Scene->bFiltered = true;

		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->EmissiveColor.Connect(0, Scene);
		M->PostEditChange();
		Cached.Reset(M);
		UE_LOG(LogTheRange, Display, TEXT("OW materials: mirage built."));
		return M;
	}
	UMaterialInterface* Aerial()
	{
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwAerial"), RF_Transient);
		M->MaterialDomain = MD_PostProcess;
		M->BlendableLocation = BL_SceneColorBeforeDOF;
		M->BlendableOutputAlpha = false;
		FGraph G{ M };

		auto* SceneTex = G.New<UMaterialExpressionSceneTexture>();
		SceneTex->SceneTextureId = PPI_PostProcessInput0;
		UMaterialExpression* Scene = G.Mask(SceneTex, true, true, true);
		auto* DepthTex = G.New<UMaterialExpressionSceneTexture>();
		DepthTex->SceneTextureId = PPI_SceneDepth;
		UMaterialExpression* Depth = G.Mask(DepthTex, true, false, false);

		// 0 at 150 m, 1 at 2 km, and back to 0 past 60 km (the sky: the atmosphere already coloured it).
		UMaterialExpression* Near = G.Sat(G.Mul(G.Sub(Depth, 15000.f), 1.f / 185000.f));
		UMaterialExpression* NotSky = G.Sat(G.Mul(G.Sub(Depth, 6000000.f), -1.f / 1000000.f));
		UMaterialExpression* K = G.Mul(G.Mul(Near, NotSky), G.Param(TEXT("Desat"), 0.35f));

		// Luminance, pushed a little cold: dust air scatters blue-grey, not neutral grey.
		UMaterialExpression* Luma = G.New<UMaterialExpressionDotProduct>();
		Cast<UMaterialExpressionDotProduct>(Luma)->A.Connect(0, Scene);
		Cast<UMaterialExpressionDotProduct>(Luma)->B.Connect(0, G.Const3(0.2126f, 0.7152f, 0.0722f));
		UMaterialExpression* Veil = G.Mul(Luma, G.Const3(0.94f, 0.98f, 1.08f));
		UMaterialExpression* Out = G.Lerp(Scene, Veil, K);

		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->EmissiveColor.Connect(0, Out);
		M->PostEditChange();
		Cached.Reset(M);
		UE_LOG(LogTheRange, Display, TEXT("OW materials: aerial built."));
		return M;
	}
	UMaterialInterface* Sway(UTexture* AlbedoTex, UTexture* NormalTex, bool bRigid)
	{
		static TMap<TTuple<UTexture*, UTexture*, bool>, TStrongObjectPtr<UMaterial>> Cache;
		if (TStrongObjectPtr<UMaterial>* Hit = Cache.Find(MakeTuple(AlbedoTex, NormalTex, bRigid))) { return Hit->Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("OwSway")), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Masked;
		M->TwoSided = true;
		if (bRigid) { M->BlendMode = BLEND_Opaque; M->TwoSided = false; }   // scanned rock: the same texture path, no cut-out, no sway
		M->bUsedWithInstancedStaticMeshes = true;
		M->bUsedWithNanite = true;   // the Megascans rocks and plants are Nanite
		FGraph G{ M };

		// The plant's own textures, each with the sampler its settings want; a linear base colour is assumed sRGB-authored.
		auto Sample = [&](UTexture* Tx) -> UMaterialExpressionTextureSample*
		{
			auto* E = G.New<UMaterialExpressionTextureSample>();
			E->Texture = Tx;
			E->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Tx);
			E->Coordinates.Connect(0, G.New<UMaterialExpressionTextureCoordinate>());
			return E;
		};
		UMaterialExpression* Base = G.Const3(0.24f, 0.21f, 0.14f);
		UMaterialExpressionTextureSample* Alb = AlbedoTex ? Sample(AlbedoTex) : nullptr;
		if (Alb)
		{
			Base = G.Mask(Alb, true, true, true);
			if (!AlbedoTex->SRGB) { auto* Pw = G.New<UMaterialExpressionPower>(); Pw->Base.Connect(0, Base); Pw->ConstExponent = 2.2f; Base = Pw; }
		}
		UMaterialExpression* Nrm = nullptr;
		if (NormalTex)
		{
			UMaterialExpressionTextureSample* N = Sample(NormalTex);
			Nrm = (N->SamplerType == SAMPLERTYPE_Normal || N->SamplerType == SAMPLERTYPE_VirtualNormal) ? static_cast<UMaterialExpression*>(N) : G.Sub(G.Mul(G.Mask(N, true, true, true), 2.f), 1.f);
		}
		auto* VTint = G.New<UMaterialExpressionVectorParameter>();
		VTint->ParameterName = TEXT("Tint");
		VTint->DefaultValue = FLinearColor::White;

		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		// Per-instance custom data 0 = how lush (the wadi banks): the dead-shrub scan greens up toward a dusty olive there.
		// The expression class is not exported from Engine: made through reflection (DataIndex 0 and default 0 are its own defaults).
		UMaterialExpression* Cd = nullptr;
		if (UClass* CdClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionPerInstanceCustomData")))
		{
			Cd = NewObject<UMaterialExpression>(M, CdClass);
			M->GetExpressionCollection().AddExpression(Cd);
		}
		UMaterialExpression* TintMix = Cd ? G.Lerp(G.Mask(VTint, true, true, true), G.Const3(0.62f, 0.80f, 0.46f), Cd) : G.Mask(VTint, true, true, true);
		UMaterialExpression* Final = G.Mul(Base, TintMix);
		if (bRigid)
		{
			// Rock that belongs to the slope: the same colour treatment as the terrain's cliff layer (a third of the saturation out,
			// the same warm tint), then the valley's own soil on every face that looks up (dust and grit settle on ledges) and on
			// the toe where it meets the ground, so a scanned boulder and the hill it sits in read as one surface, not a sticker.
			auto* Lum = G.New<UMaterialExpressionDotProduct>(); Lum->A.Connect(0, Base); Lum->B.Connect(0, G.Const3(0.2126f, 0.7152f, 0.0722f));
			UMaterialExpression* Rock = G.Mul(G.Mul(G.Lerp(Base, Lum, G.Const(0.2f)), G.Srgb(FColor(248, 228, 204))), 1.15f);
			UMaterialExpression* Soil = G.Srgb(FColor(150, 128, 98));
			for (UObject* O : FindFab(UTexture::StaticClass(), { TEXT("Cracked") }))
			{
				if (O->GetName().ToLower().EndsWith(TEXT("_b")))
				{
					UMaterialExpression* Uv = G.Mul(G.Mask(G.New<UMaterialExpressionWorldPosition>(), true, true, false), 1.f / 650.f);
					Soil = G.Mul(G.Mul(G.TexAsset(Cast<UTexture>(O), Uv, false), G.Srgb(FColor(255, 252, 245))), 1.55f);   // the terrain's floor layer, exactly
					break;
				}
			}
			UMaterialExpression* Up = G.Mask(G.New<UMaterialExpressionVertexNormalWS>(), false, false, true);
			UMaterialExpression* Top = G.Sat(G.Mul(G.Sub(Up, 0.45f), 3.f));
			UMaterialExpression* Toe = G.Sat(G.Add(G.Mul(G.Mul(G.Mask(G.New<UMaterialExpressionLocalPosition>(), false, false, true), G.Param(TEXT("InvHeight"), 0.01f)), -6.f), 1.2f));
			UMaterialExpression* SoilW = G.Mul(G.Add(G.Mul(Top, 0.8f), G.Mul(Toe, 0.9f)), G.Param(TEXT("Dust"), 1.f));
			Final = G.Lerp(Rock, Soil, G.Sat(SoilW));
		}
		Ed->BaseColor.Connect(0, Final);
		if (!bRigid) { if (Alb) { Ed->OpacityMask.Connect(4, Alb); } else { Ed->OpacityMask.Connect(0, G.Const(1.f)); } }
		if (Nrm) { Ed->Normal.Connect(0, Nrm); }
		Ed->Roughness.Connect(0, G.Param(TEXT("Rough"), 0.85f));
		Ed->Specular.Connect(0, G.Const(0.3f));
		M->OpacityMaskClipValue = 0.33f;

		// World-position offset: the top of the plant leans downwind with the square of the speed and flutters with the gust.
		// Height weight from the mesh's own local Z, so the root never slides and it works per instance.
		auto* Lp = G.New<UMaterialExpressionLocalPosition>();
		auto* Wp = G.New<UMaterialExpressionWorldPosition>();
		auto* T = G.New<UMaterialExpressionTime>();
		auto* Wind = G.New<UMaterialExpressionVectorParameter>();
		Wind->ParameterName = TEXT("Wind");   // x, y = air velocity m/s; z = gust factor
		Wind->DefaultValue = FLinearColor(0.f, 0.f, 1.f, 1.f);
		UMaterialExpression* WindA = G.Append(Wind, G.Param(TEXT("Sway"), 1.f));   // the vector param is RGB only: scale rides in its own scalar
		auto* C = G.New<UMaterialExpressionCustom>();
		C->Description = TEXT("OW sway");
		C->OutputType = CMOT_Float3;
		C->Code = TEXT(
			"float h = saturate(LP.z / max(Height, 1.0));\n"
			"h *= h;\n"
			"float2 v = W.xy;\n"
			"float s = length(v);\n"
			"float2 d = s > 0.01 ? v / s : float2(1.0, 0.0);\n"
			"float ph = dot(WP.xy, float2(0.0131, 0.0097));\n"
			"float flut = sin(T * (2.1 + 0.25 * s) + ph) * 0.6 + sin(T * 5.3 + ph * 2.7) * 0.25;\n"
			"float lean = (s * s * 0.55) * (0.8 + 0.4 * sin(T * 0.7 + ph * 0.3)) * W.z;\n"
			"float wob = flut * (1.0 + s * 1.4) * W.z;\n"
			"float2 o = d * (lean + wob) + float2(-d.y, d.x) * wob * 0.35;\n"
			"return float3(o * h * W.w, -abs(lean) * h * h * 0.15 * W.w);");
		C->Inputs.Empty();
		auto In = [&](const TCHAR* Name, UMaterialExpression* E) { FCustomInput I; I.InputName = Name; I.Input.Connect(0, E); C->Inputs.Add(I); };
		In(TEXT("LP"), Lp);
		In(TEXT("WP"), Wp);
		In(TEXT("T"), T);
		In(TEXT("W"), WindA);
		In(TEXT("Height"), G.Param(TEXT("Height"), 120.f));
		M->GetExpressionCollection().AddExpression(C);
		if (!bRigid) { Ed->WorldPositionOffset.Connect(0, C); }
		M->PostEditChange();
		Cache.Add(MakeTuple(AlbedoTex, NormalTex, bRigid), TStrongObjectPtr<UMaterial>(M));
		UE_LOG(LogTheRange, Display, TEXT("OW materials: sway built for %s."), AlbedoTex ? *AlbedoTex->GetName() : TEXT("(flat)"));
		return M;
	}
#else
	// A game build: the assets -run=OverwatchBakeMaterials saved. Sway is per Fab texture pair (optional content): none baked.
	UMaterialInterface* Sway(UTexture*, UTexture*, bool) { return nullptr; }
	UMaterialInterface* Terrain() { return TheRangeBakedMaterial(TEXT("OwTerrain")); }
	UMaterialInterface* Mirage() { return TheRangeBakedMaterial(TEXT("OwMirage")); }
	UMaterialInterface* Aerial() { return TheRangeBakedMaterial(TEXT("OwAerial")); }
#endif
}
