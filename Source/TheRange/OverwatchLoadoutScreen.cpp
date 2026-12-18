#include "OverwatchLoadoutScreen.h"

#include "OverwatchPawn.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Fonts/FontMeasure.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Rendering/SlateRenderer.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Tickable.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/GameplayStatics.h"
#include "Math/RandomStream.h"
#include "OverwatchGame.h"
#include "OverwatchLoadoutStudio.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Sound/SoundBase.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace OverwatchLoadout;

// ---- the kit: CAGED's FCagedBenchStyle, recoloured for the hide (olive panels, bone tiles, tan accent) -------------------

struct FOverwatchLoadoutStyle
{
	FLinearColor Bg, Panel, Tile, TileHover, Line, Text, Muted, Accent, Paper, Ink, Better, Worse, Steel, Tan, Dark, Edge, EdgeHover, Thin;
	FSlateFontInfo Title, Tab, Head, Label, Value, Body, Small, Mono, Hero;
	FButtonStyle Flat;
	TArray<TSharedPtr<FSlateBrush>> Brushes;
	TArray<TSharedPtr<FStandaloneCompositeFont>> Fonts;
	const FSlateBrush* Round = nullptr;
	const FSlateBrush* Solid = nullptr;
	// the panel surface (Knox's AAA list, item 3): grain, a top-down sheen, the side vignettes
	TSharedPtr<FSlateDynamicImageBrush> Grain, Sheen, VignetteL, VignetteR;
	FSlateRoundedBoxBrush Outline = FSlateRoundedBoxBrush(FLinearColor::Transparent, 4.f, FLinearColor::White, 1.f);

	static TSharedPtr<FSlateDynamicImageBrush> Image(const TCHAR* Name, int32 W, int32 H, TFunctionRef<FColor(int32, int32)> Px)
	{
		TArray<uint8> Bgra;
		Bgra.SetNumUninitialized(W * H * 4);
		for (int32 y = 0; y < H; ++y) { for (int32 x = 0; x < W; ++x) { const FColor C = Px(x, y); uint8* P = &Bgra[(y * W + x) * 4]; P[0] = C.B; P[1] = C.G; P[2] = C.R; P[3] = C.A; } }
		return FSlateDynamicImageBrush::CreateWithImageData(FName(Name), FVector2D(W, H), Bgra);
	}

	static FLinearColor Hex(const TCHAR* H, float A = 1.f)
	{
		FLinearColor C = FLinearColor::FromSRGBColor(FColor::FromHex(H));
		C.A = A;
		return C;
	}

	FSlateFontInfo Font(const FString& File, float Size, int32 Spacing = 0)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Overwatch/UI/Fonts") / File);
		FSlateFontInfo F;
		if (FPaths::FileExists(Path))
		{
			TSharedPtr<FStandaloneCompositeFont> CF = MakeShared<FStandaloneCompositeFont>(FName(*File), Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
			Fonts.Add(CF);
			F = FSlateFontInfo(CF, Size);
		}
		else { F = FCoreStyle::GetDefaultFontStyle("Bold", Size); }
		F.LetterSpacing = Spacing;
		return F;
	}

	FOverwatchLoadoutStyle()
	{
		Bg = Hex(TEXT("060706"), 0.30f);
		Panel = Hex(TEXT("101211"), 0.66f);
		Tile = Hex(TEXT("1A1D1B"), 0.74f);
		TileHover = Hex(TEXT("262A27"), 0.86f);
		Line = Hex(TEXT("5E604C"));
		Edge = Hex(TEXT("C9C3AE"), 0.12f);
		EdgeHover = Hex(TEXT("E2D6B4"), 0.45f);
		Thin = Hex(TEXT("A39E89"), 0.72f);
		Text = Hex(TEXT("E6E1CF"));
		Muted = Hex(TEXT("A39E89"));
		Accent = Hex(TEXT("C8B48A"));
		Paper = Hex(TEXT("D9D1BA"));
		Ink = Hex(TEXT("1B1C17"));
		Better = Hex(TEXT("8FBF6A"));
		Worse = Hex(TEXT("C9573F"));
		Steel = Hex(TEXT("2A2B27"));
		Tan = Hex(TEXT("9C8A63"));
		Dark = Hex(TEXT("15160F"));

		Title = Font(TEXT("BebasNeue-Regular.ttf"), 30, 60);
		Hero = Font(TEXT("BebasNeue-Regular.ttf"), 38, 40);
		Tab = Font(TEXT("BebasNeue-Regular.ttf"), 28, 70);
		Head = Font(TEXT("BebasNeue-Regular.ttf"), 22, 60);
		Label = Font(TEXT("IBMPlexSansCondensed-SemiBold.ttf"), 12, 120);
		Value = Font(TEXT("IBMPlexMono-SemiBold.ttf"), 12);
		Body = Font(TEXT("IBMPlexSansCondensed-Medium.ttf"), 13, 20);
		Small = Font(TEXT("IBMPlexMono-Regular.ttf"), 11, 20);
		Mono = Font(TEXT("IBMPlexMono-Regular.ttf"), 14);

		auto Keep = [this](FSlateBrush* B) { Brushes.Add(MakeShareable(B)); return B; };
		Round = Keep(new FSlateRoundedBoxBrush(FLinearColor::White, 3.f));
		Solid = Keep(new FSlateColorBrush(FLinearColor::White));
		const FSlateBrush* None = Keep(new FSlateNoResource());
		Flat = FButtonStyle().SetNormal(*None).SetHovered(*None).SetPressed(*None).SetDisabled(*None)
			.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));

		// 2-3% grain, tiled; a soft white sheen fading down the top of each panel; black vignettes for the sheet's sides
		FRandomStream Rng(4242);
		Grain = Image(TEXT("OwGrain"), 128, 128, [&Rng](int32, int32) { const uint8 V = uint8(Rng.RandRange(0, 255)); return FColor(V, V, V, 7); });
		Grain->Tiling = ESlateBrushTileType::Both;
		Sheen = Image(TEXT("OwSheen"), 4, 64, [](int32, int32 y) { return FColor(255, 255, 255, uint8(FMath::Lerp(16.f, 0.f, FMath::Pow(y / 63.f, 0.6f)))); });
		VignetteL = Image(TEXT("OwVigL"), 64, 4, [](int32 x, int32) { return FColor(0, 0, 0, uint8(225.f * FMath::Pow(1.f - x / 63.f, 1.6f))); });
		VignetteR = Image(TEXT("OwVigR"), 64, 4, [](int32 x, int32) { return FColor(0, 0, 0, uint8(225.f * FMath::Pow(x / 63.f, 1.6f))); });
	}
};

/** A panel's surface: backdrop blur, translucent charcoal, grain, a top-down sheen and a hairline edge. */
static TSharedRef<SWidget> Surface(const TSharedPtr<FOverwatchLoadoutStyle>& St, TSharedRef<SWidget> Inner, FMargin Pad = FMargin(16.f, 14.f), float Blur = 5.f)
{
	return SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SBackgroundBlur).BlurStrength(Blur).CornerRadius(FVector4(4.f, 4.f, 4.f, 4.f))[SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor(FSlateColor(St->Panel))]]
		+ SOverlay::Slot()[SNew(SImage).Image(St->Grain.Get())]
		+ SOverlay::Slot().VAlign(VAlign_Top)[SNew(SBox).HeightOverride(140.f)[SNew(SImage).Image(St->Sheen.Get())]]
		+ SOverlay::Slot()[SNew(SBorder).BorderImage(&St->Outline).BorderBackgroundColor(FSlateColor(St->Edge))]
		+ SOverlay::Slot().Padding(Pad)[Inner];
}

namespace
{
	// The screen is laid out on a 1920x1080 sheet and scaled to the viewport.
	constexpr float RigW = 1040.f, RigH = 470.f;
	constexpr float BoxW = 120.f, BoxH = 84.f, BoxLabel = 24.f;

	struct FCallout { ESlot Slot; FVector2f Pos; };   // box top-left in the rig panel (the label sits above it)
	const FCallout GCallouts[] = {
		{ ESlot::Optic, FVector2f(250.f, 24.f) },
		{ ESlot::Muzzle, FVector2f(880.f, 40.f) },
		{ ESlot::Support, FVector2f(880.f, 300.f) },
		{ ESlot::Barrel, FVector2f(600.f, 370.f) },
		{ ESlot::Magazine, FVector2f(230.f, 370.f) },
	};

	TSharedPtr<SOverwatchLoadout> GScreen;
	TWeakObjectPtr<APlayerController> GScreenPC;
	bool bPendingClose = false;
	TWeakObjectPtr<AOverwatchLoadoutStudio> GStudio;
	TWeakObjectPtr<ACameraActor> GViewCam;
	TWeakObjectPtr<AActor> GViewWas;

	/** A render target as a Slate brush, one per target, kept for the screen's life. */
	TMap<TWeakObjectPtr<UTextureRenderTarget2D>, TSharedPtr<FSlateBrush>> GRtBrushes;
	const FSlateBrush* RtBrush(UTextureRenderTarget2D* RT)
	{
		if (!RT) { return nullptr; }
		if (TSharedPtr<FSlateBrush>* B = GRtBrushes.Find(RT)) { return B->Get(); }
		TSharedPtr<FSlateBrush> B = MakeShared<FSlateBrush>();
		B->SetResourceObject(RT);
		B->ImageSize = FVector2D(RT->SizeX, RT->SizeY);
		B->DrawAs = ESlateBrushDrawType::Image;
		GRtBrushes.Add(RT, B);
		return B.Get();
	}

	/** UI foley (item 7): a click on hover, a heavy lock-in on equip, from the project's UI sound pack when it is there. */
	void Foley(const TCHAR* Path, float Volume = 1.f)
	{
		static double Last = 0.0;
		const double Now = FPlatformTime::Seconds();
		if (Now - Last < 0.035) { return; }
		Last = Now;
		UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr;
		UWorld* W = V ? V->GetWorld() : nullptr;
		if (USoundBase* S = W ? LoadObject<USoundBase>(nullptr, Path) : nullptr) { UGameplayStatics::PlaySound2D(W, S, Volume); }
	}
	const TCHAR* HoverCue = TEXT("/Game/EssentialUISFX/Cues/hover_02_Cue.hover_02_Cue");
	const TCHAR* EquipCue = TEXT("/Game/EssentialUISFX/Cues/equip_03_Cue.equip_03_Cue");
	const TCHAR* TabCue = TEXT("/Game/EssentialUISFX/Cues/click_01_Cue.click_01_Cue");

	float EaseTo(float From, float To, float Dt, float Tau = 0.045f) { return FMath::Lerp(From, To, 1.f - FMath::Exp(-Dt / Tau)); }

	void Circle(TArray<FVector2f>& Pts, FVector2f C, float R, int32 N = 24)
	{
		for (int32 k = 0; k <= N; ++k) { const float A = 2.f * PI * k / N; Pts.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R); }
	}

	/** Fills and lines in a design space Size, scaled into the widget's geometry. */
	struct FPainter
	{
		const FGeometry& Geo;
		FSlateWindowElementList& Out;
		int32 Layer;
		const FSlateBrush* Brush;
		FVector2f Org, Scale;

		FPainter(const FGeometry& G, FSlateWindowElementList& O, int32 L, const FSlateBrush* B, FVector2f Design, FVector2f Offset = FVector2f::ZeroVector, FVector2f Area = FVector2f::ZeroVector)
			: Geo(G), Out(O), Layer(L), Brush(B)
		{
			const FVector2f Size = Area.IsZero() ? FVector2f(G.GetLocalSize()) : Area;
			const float K = FMath::Min(Size.X / Design.X, Size.Y / Design.Y);
			Scale = FVector2f(K, K);
			Org = Offset + (Size - Design * K) * 0.5f;
		}
		FVector2f P(float X, float Y) const { return Org + FVector2f(X, Y) * Scale; }
		void Box(float X, float Y, float W, float H, const FLinearColor& C, int32 L = 0) const
		{
			FSlateDrawElement::MakeBox(Out, Layer + L, Geo.ToPaintGeometry(FVector2f(W, H) * Scale, FSlateLayoutTransform(P(X, Y))), Brush, ESlateDrawEffect::None, C);
		}
		void Line(TArray<FVector2f> Pts, const FLinearColor& C, float Thick, int32 L = 1) const
		{
			for (FVector2f& V : Pts) { V = Org + V * Scale; }
			FSlateDrawElement::MakeLines(Out, Layer + L, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, Thick * Scale.X);
		}
		void Ring(float X, float Y, float R, const FLinearColor& C, float Thick, int32 L = 1) const
		{
			TArray<FVector2f> Pts; Circle(Pts, FVector2f(X, Y), R); Line(Pts, C, Thick, L);
		}
	};

	/** The tile pictures: line art, no art assets. Design space 100x60. */
	void PaintIcon(const FPainter& Pn, EIcon Icon, const FLinearColor& Fg, const FLinearColor& Mid)
	{
		switch (Icon)
		{
		case EIcon::Scope:
			Pn.Box(14.f, 26.f, 70.f, 8.f, Fg); Pn.Box(70.f, 20.f, 18.f, 20.f, Fg); Pn.Box(8.f, 22.f, 14.f, 16.f, Fg);
			Pn.Box(42.f, 16.f, 8.f, 10.f, Mid); Pn.Box(30.f, 34.f, 4.f, 8.f, Mid); Pn.Box(60.f, 34.f, 4.f, 8.f, Mid);
			break;
		case EIcon::Can: Pn.Box(16.f, 22.f, 68.f, 16.f, Fg); Pn.Box(8.f, 26.f, 10.f, 8.f, Mid); break;
		case EIcon::Brake:
			Pn.Box(10.f, 28.f, 30.f, 4.f, Mid); Pn.Box(38.f, 22.f, 44.f, 16.f, Fg);
			for (int32 i = 0; i < 3; ++i) { Pn.Box(44.f + i * 12.f, 24.f, 5.f, 12.f, Mid, 1); }
			break;
		case EIcon::Hider:
			Pn.Box(10.f, 28.f, 34.f, 4.f, Mid); Pn.Box(42.f, 24.f, 14.f, 12.f, Fg);
			for (int32 i = 0; i < 3; ++i) { Pn.Box(56.f, 24.f + i * 5.f, 26.f, 2.5f, Fg); }
			break;
		case EIcon::Bare: Pn.Box(8.f, 28.f, 76.f, 4.f, Fg); Pn.Ring(86.f, 30.f, 4.f, Fg, 2.f); break;
		case EIcon::Barrel: Pn.Box(6.f, 27.f, 88.f, 6.f, Fg); Pn.Box(6.f, 24.f, 14.f, 12.f, Mid); break;
		case EIcon::Bipod:
			Pn.Box(40.f, 10.f, 20.f, 8.f, Fg);
			Pn.Line({ FVector2f(46.f, 16.f), FVector2f(30.f, 52.f) }, Fg, 4.f); Pn.Line({ FVector2f(54.f, 16.f), FVector2f(70.f, 52.f) }, Fg, 4.f);
			Pn.Box(24.f, 50.f, 12.f, 4.f, Mid); Pn.Box(64.f, 50.f, 12.f, 4.f, Mid);
			break;
		case EIcon::Bag: Pn.Box(22.f, 24.f, 56.f, 22.f, Fg); Pn.Box(30.f, 18.f, 40.f, 8.f, Mid); break;
		case EIcon::Mag: Pn.Box(38.f, 8.f, 24.f, 46.f, Fg); Pn.Box(42.f, 12.f, 4.f, 38.f, Mid, 1); Pn.Box(36.f, 50.f, 28.f, 5.f, Mid); break;
		case EIcon::Round:
			Pn.Box(12.f, 24.f, 50.f, 12.f, Fg); Pn.Box(8.f, 25.f, 6.f, 10.f, Mid);
			Pn.Line({ FVector2f(62.f, 24.f), FVector2f(88.f, 30.f), FVector2f(62.f, 36.f) }, Mid, 3.f);
			Pn.Box(62.f, 26.f, 14.f, 8.f, Mid);
			break;
		case EIcon::Spotting:
			Pn.Line({ FVector2f(20.f, 30.f), FVector2f(80.f, 16.f) }, Fg, 9.f); Pn.Ring(82.f, 15.f, 7.f, Fg, 3.f);
			Pn.Line({ FVector2f(50.f, 26.f), FVector2f(36.f, 56.f) }, Mid, 2.5f); Pn.Line({ FVector2f(50.f, 26.f), FVector2f(64.f, 56.f) }, Mid, 2.5f); Pn.Line({ FVector2f(50.f, 26.f), FVector2f(50.f, 56.f) }, Mid, 2.5f);
			break;
		case EIcon::Lrf: Pn.Box(22.f, 16.f, 56.f, 30.f, Fg); Pn.Ring(36.f, 31.f, 8.f, Mid, 3.f); Pn.Ring(64.f, 31.f, 8.f, Mid, 3.f); break;
		case EIcon::Kestrel: Pn.Box(38.f, 6.f, 24.f, 50.f, Fg); Pn.Box(42.f, 24.f, 16.f, 12.f, Mid, 1); Pn.Ring(50.f, 14.f, 5.f, Mid, 2.f); break;
		case EIcon::Book:
			Pn.Box(26.f, 8.f, 48.f, 46.f, Fg);
			for (int32 i = 0; i < 4; ++i) { Pn.Box(32.f, 18.f + i * 8.f, 36.f, 2.f, Mid, 1); }
			break;
		default:
			Pn.Line({ FVector2f(38.f, 18.f), FVector2f(62.f, 42.f) }, Mid, 3.f); Pn.Line({ FVector2f(62.f, 18.f), FVector2f(38.f, 42.f) }, Mid, 3.f);
			break;
		}
	}

	class SOwIcon : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwIcon) {}
			SLATE_ARGUMENT(EIcon, Icon)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { Icon = A._Icon; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.f, 60.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			FPainter Pn(Geo, Out, Layer, S->Solid, FVector2f(100.f, 60.f));
			PaintIcon(Pn, Icon, S->Paper, S->Muted);
			return Layer + 2;
		}
	private:
		EIcon Icon = EIcon::None;
		TSharedPtr<FOverwatchLoadoutStyle> S;
	};

	/** One stat bar: the current value, and the hovered part's preview as a green (better) or red (worse) segment. */
	class SOwBar : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwBar) {}
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
			SLATE_ARGUMENT(TFunction<float()>, Value)
			SLATE_ARGUMENT(TFunction<float()>, Preview)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { S = A._Style; Value = A._Value; Preview = A._Preview; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(120.f, 8.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2f Sz = FVector2f(Geo.GetLocalSize());
			// item 7: both ends ease out over ~140 ms instead of snapping
			const double Now = FPlatformTime::Seconds();
			const float Dt = LastPaint > 0.0 ? float(FMath::Min(Now - LastPaint, 0.1)) : 1.f;
			LastPaint = Now;
			ShownV = EaseTo(ShownV, Value ? FMath::Clamp(Value(), 0.f, 1.f) : 0.f, Dt);
			ShownP = EaseTo(ShownP, Preview ? FMath::Clamp(Preview(), 0.f, 1.f) : ShownV, Dt);
			const float V = ShownV, Pv = ShownP;
			auto Seg = [&](float A, float B, const FLinearColor& C, int32 L)
			{
				if (B <= A) { return; }
				FSlateDrawElement::MakeBox(Out, Layer + L, Geo.ToPaintGeometry(FVector2f((B - A) * Sz.X, Sz.Y), FSlateLayoutTransform(FVector2f(A * Sz.X, 0.f))), S->Solid, ESlateDrawEffect::None, C);
			};
			Seg(0.f, 1.f, S->Dark.CopyWithNewOpacity(0.8f), 0);
			Seg(0.f, FMath::Min(V, Pv), S->Paper, 1);
			if (Pv > V + 0.002f) { Seg(V, Pv, S->Better, 1); }
			else if (Pv < V - 0.002f) { Seg(Pv, V, S->Worse, 1); }
			return Layer + 2;
		}
	private:
		TSharedPtr<FOverwatchLoadoutStyle> S;
		TFunction<float()> Value, Preview;
		mutable float ShownV = 0.f, ShownP = 0.f;
		mutable double LastPaint = 0.0;
	};

	/** A part's picture: its studio thumbnail once engraved, the line art until then (and for "none" parts). */
	class SOwThumb : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwThumb) {}
			SLATE_ARGUMENT(TFunction<const FPart*()>, Part)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { Part = A._Part; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.f, 62.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FPart* P = Part ? Part() : nullptr;
			if (!P) { return Layer; }
			AOverwatchLoadoutStudio* Studio = GStudio.Get();
			if (const FSlateBrush* B = Studio ? RtBrush(Studio->Thumb(P->Id)) : nullptr)
			{
				// fit 16:10 into the box, centred
				const FVector2f Sz = FVector2f(Geo.GetLocalSize());
				const float K = FMath::Min(Sz.X / 320.f, Sz.Y / 200.f);
				const FVector2f D(320.f * K, 200.f * K);
				FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(D, FSlateLayoutTransform((Sz - D) * 0.5f)), B, ESlateDrawEffect::None, FLinearColor::White);
				return Layer + 1;
			}
			FPainter Pn(Geo, Out, Layer, S->Solid, FVector2f(100.f, 60.f));
			PaintIcon(Pn, P->Icon, S->Paper, S->Muted);
			return Layer + 2;
		}
	private:
		TFunction<const FPart*()> Part;
		TSharedPtr<FOverwatchLoadoutStyle> S;
	};

	/** The equipped / selected card's lock-on (item 3): corner brackets and a soft glow round the card. */
	class SOwBrackets : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwBrackets) {}
			SLATE_ARGUMENT(TFunction<bool()>, IsOn)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { IsOn = A._IsOn; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(10.f, 10.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const double Now = FPlatformTime::Seconds();
			const float Dt = LastPaint > 0.0 ? float(FMath::Min(Now - LastPaint, 0.1)) : 1.f;
			LastPaint = Now;
			T = EaseTo(T, IsOn && IsOn() ? 1.f : 0.f, Dt, 0.05f);
			if (T < 0.01f) { return Layer; }
			const FVector2f Sz = FVector2f(Geo.GetLocalSize());
			for (int32 i = 0; i < 3; ++i)
			{
				const float G = 2.f + i * 3.f;
				TArray<FVector2f> R = { FVector2f(-G, -G), FVector2f(Sz.X + G, -G), FVector2f(Sz.X + G, Sz.Y + G), FVector2f(-G, Sz.Y + G), FVector2f(-G, -G) };
				FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), R, ESlateDrawEffect::None, S->Accent.CopyWithNewOpacity((0.22f - i * 0.07f) * T), true, 3.f);
			}
			const float L = 14.f, In = -3.f;
			const FLinearColor C = S->Paper.CopyWithNewOpacity(T);
			const FVector2f Corners[4] = { FVector2f(In, In), FVector2f(Sz.X - In, In), FVector2f(Sz.X - In, Sz.Y - In), FVector2f(In, Sz.Y - In) };
			const FVector2f Dirs[4] = { FVector2f(1.f, 1.f), FVector2f(-1.f, 1.f), FVector2f(-1.f, -1.f), FVector2f(1.f, -1.f) };
			for (int32 k = 0; k < 4; ++k)
			{
				TArray<FVector2f> Pts = { Corners[k] + FVector2f(Dirs[k].X * L, 0.f), Corners[k], Corners[k] + FVector2f(0.f, Dirs[k].Y * L) };
				FSlateDrawElement::MakeLines(Out, Layer + 1, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None, C, true, 2.f);
			}
			return Layer + 2;
		}
	private:
		TFunction<bool()> IsOn;
		TSharedPtr<FOverwatchLoadoutStyle> S;
		mutable float T = 0.f;
		mutable double LastPaint = 0.0;
	};

	/** The inspector's close-up for an optic (item 5): its reticle, a mil tree on the big glass, a plain mil-hash on the rest, a duplex on the fixed. */
	class SOwReticle : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwReticle) {}
			SLATE_ARGUMENT(TFunction<const FPart*()>, Part)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { Part = A._Part; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(300.f, 170.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FPart* P = Part ? Part() : nullptr;
			const FString Id = P ? P->Id : TEXT("");
			const FVector2f Sz = FVector2f(Geo.GetLocalSize());
			const FVector2f C = Sz * 0.5f;
			const float R = FMath::Min(Sz.X, Sz.Y) * 0.47f;
			// the eyepiece: a dim field inside a black ring
			TArray<FVector2f> Ring; Circle(Ring, C, R, 48);
			FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(2.f * R, 2.f * R), FSlateLayoutTransform(C - FVector2f(R, R))), S->Round, ESlateDrawEffect::None, FLinearColor(0.16f, 0.17f, 0.15f, 0.9f));
			FSlateDrawElement::MakeLines(Out, Layer + 1, Geo.ToPaintGeometry(), Ring, ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.95f), true, 4.f);
			const FLinearColor Ink(0.02f, 0.02f, 0.02f, 0.95f);
			auto Ln = [&](FVector2f A, FVector2f B, float W) { TArray<FVector2f> Pts = { C + A, C + B }; FSlateDrawElement::MakeLines(Out, Layer + 2, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None, Ink, true, W); };
			if (Id == TEXT("fixed_10"))
			{
				// duplex: heavy posts to near the centre, fine wire through it
				Ln(FVector2f(-R, 0.f), FVector2f(-R * 0.25f, 0.f), 4.f); Ln(FVector2f(R * 0.25f, 0.f), FVector2f(R, 0.f), 4.f);
				Ln(FVector2f(0.f, R * 0.25f), FVector2f(0.f, R), 4.f); Ln(FVector2f(0.f, -R), FVector2f(0.f, -R * 0.25f), 3.f);
				Ln(FVector2f(-R * 0.25f, 0.f), FVector2f(R * 0.25f, 0.f), 1.f); Ln(FVector2f(0.f, -R * 0.25f), FVector2f(0.f, R * 0.25f), 1.f);
				return Layer + 3;
			}
			const float Mil = R / 10.f;
			Ln(FVector2f(-R, 0.f), FVector2f(R, 0.f), 1.f); Ln(FVector2f(0.f, -R), FVector2f(0.f, R), 1.f);
			Ln(FVector2f(-R, 0.f), FVector2f(-R * 0.82f, 0.f), 4.f); Ln(FVector2f(R * 0.82f, 0.f), FVector2f(R, 0.f), 4.f); Ln(FVector2f(0.f, R * 0.82f), FVector2f(0.f, R), 4.f);
			for (int32 m = -8; m <= 8; ++m)
			{
				if (m == 0) { continue; }
				const float H = (m % 5 == 0) ? 5.f : 3.f;
				Ln(FVector2f(m * Mil, -H), FVector2f(m * Mil, H), 1.f);
				Ln(FVector2f(-H, m * Mil), FVector2f(H, m * Mil), 1.f);
			}
			if (Id == TEXT("scope_7_35"))
			{
				// the tree: windage holds on each mil below the centre, widening with drop
				for (int32 d = 1; d <= 7; ++d) { for (int32 w = -d; w <= d; ++w) { if (w == 0) { continue; } const FVector2f Dot(w * Mil * 0.5f, d * Mil); FSlateDrawElement::MakeBox(Out, Layer + 2, Geo.ToPaintGeometry(FVector2f(2.f, 2.f), FSlateLayoutTransform(C + Dot - FVector2f(1.f, 1.f))), S->Solid, ESlateDrawEffect::None, Ink); } }
			}
			return Layer + 3;
		}
	private:
		TFunction<const FPart*()> Part;
		TSharedPtr<FOverwatchLoadoutStyle> S;
	};

	/** A pad prompt: the face button (A green, X blue, Y yellow, B red) or a bumper, and its key. */
	class SOwGlyph : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwGlyph) : _Color(FLinearColor::White), _bBumper(false) {}
			SLATE_ARGUMENT(FString, Letter)
			SLATE_ARGUMENT(FLinearColor, Color)
			SLATE_ARGUMENT(bool, bBumper)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { Letter = A._Letter; Color = A._Color; bBumper = A._bBumper; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return bBumper ? FVector2D(36.f, 22.f) : FVector2D(26.f, 26.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2f Sz = FVector2f(Geo.GetLocalSize());
			FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(), bBumper ? S->Round : S->Round, ESlateDrawEffect::None, bBumper ? S->Line : S->Dark);
			if (!bBumper)
			{
				TArray<FVector2f> Pts; Circle(Pts, Sz * 0.5f, Sz.X * 0.5f - 1.5f);
				FSlateDrawElement::MakeLines(Out, Layer + 1, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None, Color, true, 2.f);
			}
			const TSharedRef<FSlateFontMeasure> M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			const FVector2f T = FVector2f(M->Measure(Letter, S->Label));
			FSlateDrawElement::MakeText(Out, Layer + 2, Geo.ToPaintGeometry(T, FSlateLayoutTransform((Sz - T) * 0.5f)), Letter, S->Label, ESlateDrawEffect::None, bBumper ? S->Text : Color);
			return Layer + 3;
		}
	private:
		FString Letter; FLinearColor Color; bool bBumper = false;
		TSharedPtr<FOverwatchLoadoutStyle> S;
	};

	/** The rifle, side on, built from what's on it (the hovered part tried on), with the leader lines out to the slot boxes. */
	class SOwRifle : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwRifle) : _bCallouts(true) {}
			SLATE_ARGUMENT(TWeakPtr<SOverwatchLoadout>, Owner)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
			SLATE_ARGUMENT(bool, bCallouts)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { Owner = A._Owner; S = A._Style; bCallouts = A._bCallouts; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(RigW, RigH); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			TSharedPtr<SOverwatchLoadout> O = Owner.Pin();
			if (!O.IsValid()) { return Layer; }
			const FLoadout L = O->ShownLoadout();
			const FPart* Optic = L.Get(ESlot::Optic);
			const FPart* Muzzle = L.Get(ESlot::Muzzle);
			const FPart* Barrel = L.Get(ESlot::Barrel);
			const FPart* Support = L.Get(ESlot::Support);
			const FPart* Mag = L.Get(ESlot::Magazine);
			// One space with the callouts: the canvas places them in the same 1040x470 units.
			FPainter Pn(Geo, Out, Layer, S->Solid, FVector2f(RigW, RigH));

			// item 7: a leader line grows out over ~140 ms when its slot is picked
			const double NowT = FPlatformTime::Seconds();
			const float Dt = LastPaint > 0.0 ? float(FMath::Min(NowT - LastPaint, 0.1)) : 1.f;
			LastPaint = NowT;
			if (O->GetSlot() != LastSel) { LastSel = O->GetSlot(); Grow.Add(int32(LastSel), 0.f); }
			auto Leader = [&](ESlot Sl, FVector2f A, const FVector2f& BoxPos)
			{
				const bool bSel = O->GetSlot() == Sl;
				float& G = Grow.FindOrAdd(int32(Sl), 1.f);
				G = EaseTo(G, 1.f, Dt, 0.045f);
				const FLinearColor Col = bSel ? S->Accent : S->Paper.CopyWithNewOpacity(0.6f);
				const float Bx = BoxPos.X, By = BoxPos.Y, Mid = By + BoxH * 0.5f;
				TArray<FVector2f> Pts = { A };
				if (A.X >= Bx && A.X <= Bx + BoxW) { Pts.Add(FVector2f(A.X, A.Y < By ? By : By + BoxH)); }
				else { Pts.Add(FVector2f(A.X, Mid)); Pts.Add(FVector2f(A.X < Bx ? Bx : Bx + BoxW, Mid)); }
				float Len = 0.f; for (int32 i = 1; i < Pts.Num(); ++i) { Len += FVector2f::Distance(Pts[i - 1], Pts[i]); }
				float Left = Len * G;
				TArray<FVector2f> Cut = { Pts[0] };
				for (int32 i = 1; i < Pts.Num() && Left > 0.f; ++i)
				{
					const float Seg = FVector2f::Distance(Pts[i - 1], Pts[i]);
					Cut.Add(Seg <= Left ? Pts[i] : FMath::Lerp(Pts[i - 1], Pts[i], Left / FMath::Max(Seg, 0.001f)));
					Left -= Seg;
				}
				if (Cut.Num() > 1) { Pn.Line(Cut, Col, bSel ? 2.f : 1.3f, 2); }
				FSlateDrawElement::MakeBox(Out, Layer + 3, Geo.ToPaintGeometry(FVector2f(8.f, 8.f) * Pn.Scale, FSlateLayoutTransform(Pn.P(A.X - 4.f, A.Y - 4.f))), S->Round, ESlateDrawEffect::None, Col);
			};

			// item 1: the live studio render, when the studio is up; the callouts' anchors come from its camera
			AOverwatchLoadoutStudio* Studio = GStudio.Get();
			if (const FSlateBrush* Img = Studio ? RtBrush(Studio->Main()) : nullptr)
			{
				FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(RigW, RigH) * Pn.Scale, FSlateLayoutTransform(Pn.P(0.f, 0.f))), Img, ESlateDrawEffect::None, FLinearColor::White);
				if (bCallouts)
				{
					for (const FCallout& C : GCallouts)
					{
						FVector2D Uv;
						if (Studio->AnchorUV(C.Slot, Uv) && Uv.X > 0.02 && Uv.X < 0.98 && Uv.Y > 0.02 && Uv.Y < 0.98) { Leader(C.Slot, FVector2f(Uv.X * RigW, Uv.Y * RigH), C.Pos); }
					}
				}
				return Layer + 4;
			}
			const FLinearColor Tan = S->Tan, Steel = S->Steel, Glass = FOverwatchLoadoutStyle::Hex(TEXT("121310")), Edge = S->Dark;

			// barrel length and weight
			const FString B = Barrel ? Barrel->Id : TEXT("barrel_24");
			const float BarLen = B == TEXT("barrel_20") ? 120.f : B == TEXT("barrel_26f") ? 175.f : B == TEXT("barrel_27h") ? 185.f : 160.f;
			const float BarHalf = B == TEXT("barrel_27h") ? 9.f : 6.f;
			const float BarX = 720.f, AxisY = 220.f, End = BarX + BarLen;

			// stock: butt plate, comb, cheek riser, the skeleton's lower bar
			Pn.Box(40.f, 170.f, 18.f, 108.f, Steel);
			Pn.Box(56.f, 196.f, 190.f, 22.f, Tan);
			Pn.Box(56.f, 246.f, 150.f, 14.f, Tan);
			Pn.Line({ FVector2f(70.f, 218.f), FVector2f(110.f, 246.f) }, Tan, 10.f);
			Pn.Line({ FVector2f(130.f, 218.f), FVector2f(170.f, 246.f) }, Tan, 10.f);
			Pn.Box(120.f, 182.f, 110.f, 14.f, Steel);
			// receiver, grip, trigger guard
			Pn.Box(240.f, 192.f, 290.f, 56.f, Tan);
			Pn.Box(250.f, 186.f, 270.f, 8.f, Steel);
			Pn.Line({ FVector2f(300.f, 246.f), FVector2f(286.f, 318.f) }, Steel, 24.f);
			Pn.Line({ FVector2f(332.f, 248.f), FVector2f(352.f, 272.f), FVector2f(380.f, 272.f), FVector2f(384.f, 248.f) }, Steel, 4.f);
			Pn.Box(470.f, 200.f, 26.f, 8.f, Steel);   // bolt handle
			Pn.Ring(500.f, 204.f, 7.f, Steel, 5.f);
			// handguard with its slots
			Pn.Box(520.f, 198.f, 200.f, 44.f, Tan);
			for (int32 i = 0; i < 6; ++i) { Pn.Box(536.f + i * 30.f, 212.f, 18.f, 14.f, Edge, 1); }
			// barrel
			Pn.Box(BarX, AxisY - BarHalf, BarLen, BarHalf * 2.f, Steel);
			if (B == TEXT("barrel_26f")) { Pn.Box(BarX + 10.f, AxisY - 1.f, BarLen - 30.f, 2.f, Edge, 1); }

			// muzzle device
			const FString Mz = Muzzle ? Muzzle->Id : TEXT("muzzle_brake");
			float DevLen = 0.f;
			if (Mz == TEXT("muzzle_can")) { DevLen = 92.f; Pn.Box(End, AxisY - 16.f, DevLen, 32.f, Steel); Pn.Box(End + 4.f, AxisY - 16.f, 3.f, 32.f, Edge, 1); }
			else if (Mz == TEXT("muzzle_brake")) { DevLen = 40.f; Pn.Box(End, AxisY - 12.f, DevLen, 24.f, Steel); for (int32 i = 0; i < 3; ++i) { Pn.Box(End + 6.f + i * 11.f, AxisY - 8.f, 5.f, 16.f, Edge, 1); } }
			else if (Mz == TEXT("muzzle_hider")) { DevLen = 34.f; Pn.Box(End, AxisY - 9.f, 12.f, 18.f, Steel); for (int32 i = 0; i < 3; ++i) { Pn.Box(End + 12.f, AxisY - 9.f + i * 7.f, 22.f, 4.f, Steel); } }
			else { DevLen = 6.f; Pn.Box(End, AxisY - BarHalf - 1.f, DevLen, BarHalf * 2.f + 2.f, Edge); }

			// magazine
			const int32 Rounds = Mag ? Mag->Rounds : 10;
			const float MagH = Rounds <= 5 ? 50.f : Rounds <= 10 ? 84.f : 118.f;
			Pn.Box(400.f, 246.f, 50.f, MagH, Steel);
			Pn.Box(406.f, 252.f, 6.f, MagH - 12.f, Edge, 1);

			// optic: rings, tube, bell, eyepiece, turrets; the tube's length follows the power
			const FString Op = Optic ? Optic->Id : TEXT("scope_5_25");
			const float TubeLen = Op == TEXT("fixed_10") ? 220.f : Op == TEXT("scope_3_18") ? 250.f : Op == TEXT("scope_7_35") ? 320.f : 285.f;
			const float Bell = Op == TEXT("scope_7_35") ? 30.f : Op == TEXT("fixed_10") ? 20.f : 25.f;
			const float TubeX = 300.f, TubeY = 150.f;
			Pn.Box(360.f, TubeY + 10.f, 14.f, 28.f, Steel);
			Pn.Box(470.f, TubeY + 10.f, 14.f, 28.f, Steel);
			Pn.Box(TubeX, TubeY - 8.f, TubeLen, 18.f, Glass);
			Pn.Box(TubeX - 10.f, TubeY - 12.f, 40.f, 26.f, Glass);
			Pn.Box(TubeX + TubeLen - 50.f, TubeY - Bell * 0.5f - 1.f, 60.f, Bell + 2.f, Glass);
			Pn.Box(TubeX + TubeLen * 0.45f, TubeY - 26.f, 22.f, 18.f, Glass);
			Pn.Box(TubeX + TubeLen * 0.45f + 2.f, TubeY + 10.f, 18.f, 8.f, Glass);

			// support
			const FString Sp = Support ? Support->Id : TEXT("support_bipod");
			FVector2f SupportAt(680.f, 244.f);
			if (Sp == TEXT("support_bipod") || Sp == TEXT("support_both"))
			{
				Pn.Box(688.f, 240.f, 24.f, 12.f, Steel);
				Pn.Line({ FVector2f(694.f, 250.f), FVector2f(654.f, 340.f) }, Steel, 6.f);
				Pn.Line({ FVector2f(706.f, 250.f), FVector2f(746.f, 340.f) }, Steel, 6.f);
				Pn.Box(642.f, 338.f, 22.f, 6.f, Edge); Pn.Box(736.f, 338.f, 22.f, 6.f, Edge);
				SupportAt = FVector2f(700.f, 246.f);
			}
			if (Sp == TEXT("support_bag") || Sp == TEXT("support_both"))
			{
				FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(130.f, 40.f) * Pn.Scale, FSlateLayoutTransform(Pn.P(96.f, 262.f))), S->Round, ESlateDrawEffect::None, FLinearColor(0.32f, 0.3f, 0.22f));
				if (Sp == TEXT("support_bag")) { SupportAt = FVector2f(160.f, 282.f); }
			}

			// leader lines: anchor dot, then an elbow to the box (straight up or down when the anchor sits over the box)
			auto Anchor = [&](ESlot Sl) -> FVector2f
			{
				switch (Sl)
				{
				case ESlot::Optic: return FVector2f(TubeX + TubeLen * 0.45f + 11.f, TubeY - 26.f);
				case ESlot::Muzzle: return FVector2f(End + DevLen * 0.5f, AxisY - 10.f);
				case ESlot::Barrel: return FVector2f(BarX + BarLen * 0.5f, AxisY + BarHalf);
				case ESlot::Support: return SupportAt;
				case ESlot::Magazine: return FVector2f(425.f, 246.f + MagH);
				default: return FVector2f::ZeroVector;
				}
			};
			for (const FCallout& C : (bCallouts ? TArrayView<const FCallout>(GCallouts) : TArrayView<const FCallout>()))
			{
				Leader(C.Slot, Anchor(C.Slot), C.Pos);
			}
			return Layer + 4;
		}
	private:
		TWeakPtr<SOverwatchLoadout> Owner;
		TSharedPtr<FOverwatchLoadoutStyle> S;
		bool bCallouts = true;
		mutable TMap<int32, float> Grow;
		mutable ESlot LastSel = ESlot::Count;
		mutable double LastPaint = 0.0;
	};

	FString Grouped(int32 N)
	{
		FString D = FString::FromInt(FMath::Abs(N)), Out;
		for (int32 i = 0; i < D.Len(); ++i) { if (i > 0 && (D.Len() - i) % 3 == 0) { Out += TEXT(","); } Out.AppendChar(D[i]); }
		return N < 0 ? TEXT("-") + Out : Out;
	}

	float StatOf(const FStats& S, int32 Which)
	{
		switch (Which) { case 0: return S.Velocity; case 1: return S.Stability; case 2: return S.Suppression; default: return S.Range; }
	}

	FString StatWords(const FStats& S, int32 Which)
	{
		switch (Which)
		{
		case 0: return FString::Printf(TEXT("%.0f M/S"), S.Cartridge.MuzzleVelocity);
		case 1: return FString::Printf(TEXT("SWAY x%.2f  KICK x%.2f"), S.SwayMul, S.RecoilMul);
		case 2: return S.Loudness <= 0.2f ? FString(TEXT("NEAR SILENT")) : S.Loudness <= 0.45f ? FString(TEXT("QUIET")) : S.Loudness <= 0.92f ? FString(TEXT("LOUD")) : FString(TEXT("VERY LOUD"));
		default: return S.SupersonicM > 0.f ? FString::Printf(TEXT("SUPERSONIC TO %s M"), *Grouped(FMath::RoundToInt(S.SupersonicM / 10.f) * 10)) : FString(TEXT("SUBSONIC"));
		}
	}

	APlayerController* LocalPC()
	{
		UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr;
		UWorld* W = V ? V->GetWorld() : nullptr;
		return W ? W->GetFirstPlayerController() : nullptr;
	}

	bool bScreenHadPC = false;

	/** UI input and the cursor while the screen is up: the pawn polls its controller, so it stops firing and looking. */
	void TakeInput(APlayerController* PC)
	{
		if (!PC || !GScreen.IsValid()) { return; }
		GScreenPC = PC;
		bScreenHadPC = true;
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(GScreen);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
		PC->SetShowMouseCursor(true);
		// item 4: frame the valley clean behind the screen: a camera above and ahead of the hide, out over the parapet, on the compound
		APawn* Pawn = PC->GetPawn();
		UWorld* W = PC->GetWorld();
		if (Pawn && W && !GViewCam.IsValid())
		{
			const FVector From = Pawn->GetActorLocation() + FVector(700.f, 0.f, 420.f);
			const FVector To(OverwatchCompoundX, OverwatchCompoundY, From.Z - 9000.f);
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ACameraActor* Cam = W->SpawnActor<ACameraActor>(From, (To - From).Rotation(), P))
			{
				Cam->GetCameraComponent()->SetFieldOfView(55.f);
				Cam->GetCameraComponent()->bConstrainAspectRatio = false;
				GViewWas = PC->GetViewTarget();
				GViewCam = Cam;
				PC->SetViewTargetWithBlend(Cam, 0.35f, VTBlend_EaseOut);
			}
		}
	}
}

// ---- open / close, the L key, and ow.Loadout ----------------------------------------------------------------------------

void SOverwatchLoadout::Open()
{
	if (GScreen.IsValid() || !GEngine || !GEngine->GameViewport) { return; }
	bPendingClose = false;
	if (AOverwatchLoadoutStudio* Studio = AOverwatchLoadoutStudio::Get(GEngine->GameViewport->GetWorld()))
	{
		GStudio = Studio;
		Studio->ShowLoadout(Current());
		Studio->SetActive(true);
	}
	SAssignNew(GScreen, SOverwatchLoadout).OnClose(FSimpleDelegate::CreateLambda([]() { bPendingClose = true; }));
	GEngine->GameViewport->AddViewportWidgetContent(GScreen.ToSharedRef(), 50);
	bScreenHadPC = false;
	if (APlayerController* PC = LocalPC()) { TakeInput(PC); }
	FSlateApplication::Get().SetAllUserFocus(GScreen, EFocusCause::SetDirectly);
}

void SOverwatchLoadout::Close()
{
	bPendingClose = false;
	if (!GScreen.IsValid()) { return; }
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->RemoveViewportWidgetContent(GScreen.ToSharedRef()); }
	if (APlayerController* PC = GScreenPC.Get())
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
		if (GViewCam.IsValid() && PC->GetViewTarget() == GViewCam.Get()) { PC->SetViewTargetWithBlend(GViewWas.IsValid() ? GViewWas.Get() : PC->GetPawn(), 0.25f); }
	}
	if (ACameraActor* Cam = GViewCam.Get()) { Cam->SetLifeSpan(1.f); }
	GViewCam.Reset();
	if (AOverwatchLoadoutStudio* Studio = GStudio.Get()) { Studio->SetActive(false); }
	GScreen.Reset();
	GScreenPC.Reset();
}

bool SOverwatchLoadout::IsOpen() { return GScreen.IsValid(); }

namespace
{
	TAutoConsoleVariable<int32> CvLoadoutTab(TEXT("ow.LoadoutTab"), 0, TEXT("The tab the loadout screen opens on: 0 rifle rig, 1 wound lab, 2 spotter, 3 ballistics, 4 intel."));

	/** Loads a still-art PNG from Content/Overwatch/Art/ once and caches its texture + Slate brush. */
	const FSlateBrush* LoadArtBrush(const TCHAR* FileName)
	{
		static TMap<FString, TStrongObjectPtr<UTexture2D>> Textures;
		static TMap<FString, TSharedPtr<FSlateImageBrush>> Brushes;
		const FString Key(FileName);
		if (TSharedPtr<FSlateImageBrush>* Found = Brushes.Find(Key)) { return Found->Get(); }
		const FString FullPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Overwatch/Art"), FileName);
		UTexture2D* Tex = FPaths::FileExists(FullPath) ? FImageUtils::ImportFileAsTexture2D(FullPath) : nullptr;
		if (!Tex) { Brushes.Add(Key, nullptr); return nullptr; }
		Tex->SRGB = true;
		Tex->UpdateResource();
		Textures.Add(Key, TStrongObjectPtr<UTexture2D>(Tex));
		TSharedPtr<FSlateImageBrush> Brush = MakeShared<FSlateImageBrush>(Tex, FVector2D(float(Tex->GetSizeX()), float(Tex->GetSizeY())));
		Brushes.Add(Key, Brush);
		return Brush.Get();
	}

	TSharedRef<SWidget> ArtPlate(const TSharedPtr<FOverwatchLoadoutStyle>& St, const TCHAR* FileName)
	{
		const FSlateBrush* B = LoadArtBrush(FileName);
		if (!B) { return SNullWidget::NullWidget; }
		return SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor(FSlateColor(FLinearColor(0.05f, 0.06f, 0.07f, 0.85f))).Padding(4.f)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
			[SNew(SImage).Image(B)]
		];
	}
	TAutoConsoleVariable<int32> CvLoadoutKey(TEXT("ow.LoadoutKey"), 1, TEXT("1 = L (or the gamepad View button) opens the loadout screen in OVERWATCH."));
	FAutoConsoleCommand GLoadoutCmd(TEXT("ow.Loadout"), TEXT("Open or close the OVERWATCH loadout screen."),
		FConsoleCommandDelegate::CreateLambda([]() { if (SOverwatchLoadout::IsOpen()) { bPendingClose = true; } else { SOverwatchLoadout::Open(); } }));

	class FOwLoadoutTicker : public FTickableGameObject
	{
	public:
		virtual void Tick(float) override
		{
			if (bPendingClose) { SOverwatchLoadout::Close(); return; }
			if (SOverwatchLoadout::IsOpen())
			{
				// the world went away under it (map change, PIE stop)
				if (bScreenHadPC && !GScreenPC.IsValid()) { SOverwatchLoadout::Close(); return; }
				// opened before the player existed (-ExecCmds): take the input once there is one
				if (!bScreenHadPC) { if (APlayerController* PC = LocalPC()) { TakeInput(PC); } }
				return;
			}
			if (!CvLoadoutKey.GetValueOnGameThread()) { return; }
			APlayerController* PC = LocalPC();
			if (!PC || !Cast<AOverwatchPawn>(PC->GetPawn())) { return; }
			if (PC->WasInputKeyJustPressed(EKeys::L) || PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left)) { SOverwatchLoadout::Open(); }
		}
		virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FOwLoadoutTicker, STATGROUP_Tickables); }
		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
		virtual bool IsTickableWhenPaused() const override { return true; }
	};
	TUniquePtr<FOwLoadoutTicker> GTicker;
	FDelayedAutoRegisterHelper GTickerReg(EDelayedRegisterRunPhase::EndOfEngineInit, []()
	{
		if (IsRunningCommandlet()) { return; }
		GTicker = MakeUnique<FOwLoadoutTicker>();
		FCoreDelegates::OnPreExit.AddLambda([]() { GScreen.Reset(); GTicker.Reset(); });
	});
}

// ---- the screen ---------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> SOverwatchLoadout::Txt(const FString& T, const FSlateFontInfo& F, const FLinearColor& C) const
{
	return SNew(STextBlock).Text(FText::FromString(T)).Font(F).ColorAndOpacity(FSlateColor(C));
}

void SOverwatchLoadout::Construct(const FArguments& InArgs)
{
	S = MakeShared<FOverwatchLoadoutStyle>();
	OnCloseDelegate = InArgs._OnClose;
	Before = CurrentStats();
	TSharedPtr<FOverwatchLoadoutStyle> St = S;

	TSharedRef<SWidget> Sheet = SNew(SBox).WidthOverride(1920.f).HeightOverride(1080.f)
	[
		SNew(SCanvas)
		+ SCanvas::Slot().Position(FVector2D(0.f, 26.f)).Size(FVector2D(1920.f, 56.f))[TabBar()]
		// left: the rig / spotter / ballistics / intel views
		+ SCanvas::Slot().Position(FVector2D(40.f, 110.f)).Size(FVector2D(1060.f, 880.f))
		[
			SAssignNew(LeftSwitch, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[RigPanel()]
			+ SWidgetSwitcher::Slot()[SNullWidget::NullWidget]   // the Wound Lab has the whole sheet (below)
			+ SWidgetSwitcher::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("SPOTTER STATION"), S->Head, S->Muted)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)[StationRow(255.f, 220.f)]
				+ SVerticalBox::Slot().FillHeight(1.f).Padding(0.f, 16.f, 0.f, 0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.54f).Padding(0.f, 0.f, 12.f, 0.f)
					[TextPanel([this]()
					{
						const FStats& N = Shown();
						return FString::Printf(TEXT("Spotting scope   %.0f-%.0fx, mil reticle\nRangefinder      %s\nWind meter       %s\n\nNothing here reaches the sniper's screen. The spotter carries the picture; the sniper carries the rifle (and the dope book on its stock: Rifle Rig tab)."),
							N.GlassLo, N.GlassHi, N.LrfLevel >= 2 ? TEXT("line-of-sight range and angle") : TEXT("line-of-sight range only"),
							N.bWindMeter ? TEXT("speed and direction at the hide only: downrange is still a read") : TEXT("none: read the flags, grass and mirage"));
					}, true)]
					+ SHorizontalBox::Slot().FillWidth(0.46f)[ArtPlate(S, TEXT("overwatch_spotter_ref_card.png"))]
				]
			]
			+ SWidgetSwitcher::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("DROP TABLE  ·  THIS BUILD, FLAT, NO WIND"), S->Head, S->Muted)]
				+ SVerticalBox::Slot().FillHeight(1.f).Padding(0.f, 6.f, 0.f, 0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.52f).Padding(0.f, 0.f, 12.f, 0.f)[TextPanel([this]() { return Ballistics(); }, true)]
					+ SHorizontalBox::Slot().FillWidth(0.48f)[ArtPlate(S, TEXT("overwatch_dope_card_real.png"))]
				]
			]
			+ SWidgetSwitcher::Slot()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("INTEL"), S->Head, S->Muted)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 12.f)
				[
					SNew(SBox).HeightOverride(310.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(0.f, 0.f, 8.f, 0.f)[ArtPlate(S, TEXT("overwatch_key_art_hd.png"))]
						+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(8.f, 0.f, 0.f, 0.f)[ArtPlate(S, TEXT("overwatch_intel_map.png"))]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)[TextPanel([this]() { return IntelText(); }, false)]
			]
		]
		// middle: the part grid for the selected slot
		+ SCanvas::Slot().Position(FVector2D(1120.f, 110.f)).Size(FVector2D(392.f, 880.f))
		[
			SNew(SVerticalBox).Visibility_Lambda([this]() { return Tab == ETab::Lab ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(S->Head).ColorAndOpacity(FSlateColor(S->Muted))
				.Text_Lambda([this]() { return FText::FromString(FString(SlotLabel(Slot))); })
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)[SAssignNew(Grid, SUniformGridPanel).SlotPadding(FMargin(4.f))]
		]
		// right: the stats
		+ SCanvas::Slot().Position(FVector2D(1532.f, 110.f)).Size(FVector2D(350.f, 880.f))
		[SNew(SBox).Visibility_Lambda([this]() { return Tab == ETab::Lab ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })[StatPanel()]]
		// the Wound Lab: the old AMMO tab and its stat bars, replaced by the cutaway, the pickers and the telemetry
		+ SCanvas::Slot().Position(FVector2D(40.f, 104.f)).Size(FVector2D(1840.f, 890.f))
		[SNew(SBox).Visibility_Lambda([this]() { return Tab == ETab::Lab ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })[LabPanel()]]
		+ SCanvas::Slot().Position(FVector2D(0.f, 1010.f)).Size(FVector2D(1920.f, 60.f))[Prompts()]
	];

	ChildSlot
	[
		SNew(SOverlay)
		// item 4: the valley stays readable (a light blur and tint); heavy dark vignettes on both sides give the panels clean ground
		+ SOverlay::Slot()[SNew(SBackgroundBlur).BlurStrength(2.5f)[SNew(SBorder).BorderImage(S->Solid).BorderBackgroundColor(FSlateColor(S->Bg))]]
		+ SOverlay::Slot().HAlign(HAlign_Left)[SNew(SBox).WidthOverride_Lambda([this]() -> FOptionalSize { return GetCachedGeometry().GetLocalSize().X * 0.36f; })[SNew(SImage).Image(S->VignetteL.Get())]]
		+ SOverlay::Slot().HAlign(HAlign_Right)[SNew(SBox).WidthOverride_Lambda([this]() -> FOptionalSize { return GetCachedGeometry().GetLocalSize().X * 0.30f; })[SNew(SImage).Image(S->VignetteR.Get())]]
		+ SOverlay::Slot()[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[Sheet]]
	];
	RebuildGrid();
	SetTab(ETab(FMath::Clamp(CvLoadoutTab.GetValueOnGameThread(), 0, int32(ETab::Count) - 1)));
	UpdateLab();
}

TSharedRef<SWidget> SOverwatchLoadout::TabBar()
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 18.f, 0.f)[SNew(SOwGlyph).Letter(TEXT("LB")).bBumper(true).Color(S->Text).Style(S)];
	const TCHAR* Names[] = { TEXT("RIFLE RIG"), TEXT("WOUND LAB"), TEXT("SPOTTER"), TEXT("BALLISTICS"), TEXT("INTEL") };
	for (int32 i = 0; i < int32(ETab::Count); ++i)
	{
		const ETab T = ETab(i);
		Row->AddSlot().AutoWidth()
		[
			SNew(SButton).ButtonStyle(&St->Flat).ContentPadding(0.f).OnClicked_Lambda([this, T]() { SetTab(T); return FReply::Handled(); })
			[
				SNew(SBorder).BorderImage(St->Solid).Padding(FMargin(22.f, 6.f, 22.f, 4.f))
				.BorderBackgroundColor_Lambda([this, St, T]() { return FSlateColor(Tab == T ? St->Tile : St->Panel); })
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[SNew(STextBlock).Text(FText::FromString(Names[i])).Font(St->Tab).ColorAndOpacity_Lambda([this, St, T]() { return FSlateColor(Tab == T ? St->Text : St->Muted); })]
					+ SVerticalBox::Slot().AutoHeight()
					[SNew(SBox).HeightOverride(3.f)[SNew(SBorder).BorderImage(St->Solid).BorderBackgroundColor_Lambda([this, St, T]() { return FSlateColor(Tab == T ? St->Paper : FLinearColor::Transparent); })]]
				]
			]
		];
	}
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(18.f, 0.f, 0.f, 0.f)[SNew(SOwGlyph).Letter(TEXT("RB")).bBumper(true).Color(S->Text).Style(S)];
	return SNew(SBox).HAlign(HAlign_Center)[Row];
}

namespace
{
	/** A slot box: the label (above, or inside along the bottom), the equipped part's picture, the selection ring. The picture
	 *  is a painter that reads the current part each frame, so equipping never needs a rebuild. */
	class SOwSlotPicture : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SOwSlotPicture) {}
			SLATE_ARGUMENT(ESlot, SlotKind)
			SLATE_ARGUMENT(TWeakPtr<SOverwatchLoadout>, Owner)
			SLATE_ARGUMENT(TSharedPtr<FOverwatchLoadoutStyle>, Style)
		SLATE_END_ARGS()
		void Construct(const FArguments& A) { SlotId = A._SlotKind; Owner = A._Owner; S = A._Style; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.f, 60.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			TSharedPtr<SOverwatchLoadout> O = Owner.Pin();
			const FLoadout L = O.IsValid() ? O->ShownLoadout() : Current();
			const FPart* P = L.Get(SlotId);
			FPainter Pn(Geo, Out, Layer, S->Solid, FVector2f(100.f, 60.f));
			PaintIcon(Pn, P ? P->Icon : EIcon::None, S->Paper, S->Muted);
			return Layer + 2;
		}
	private:
		ESlot SlotId = ESlot::Optic;
		TWeakPtr<SOverwatchLoadout> Owner;
		TSharedPtr<FOverwatchLoadoutStyle> S;
	};

	TSharedRef<SWidget> MakeSlotBox(SOverwatchLoadout* Self, TSharedPtr<FOverwatchLoadoutStyle> St, ESlot In, float W, float H, bool bLabelAbove, TFunction<void()> OnClick)
	{
		TSharedRef<bool> Hover = MakeShared<bool>(false);
		TWeakPtr<SOverwatchLoadout> Weak = StaticCastSharedRef<SOverwatchLoadout>(Self->AsShared());
		TSharedRef<SWidget> Box = SNew(SBox).WidthOverride(W).HeightOverride(H)
		[
			SNew(SButton).ButtonStyle(&St->Flat).ContentPadding(0.f)
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			.OnHovered_Lambda([Hover, Weak, In]() { *Hover = true; Foley(HoverCue, 0.5f); if (TSharedPtr<SOverwatchLoadout> O = Weak.Pin()) { O->HoverSlotIn(In, true); } })
			.OnUnhovered_Lambda([Hover, Weak, In]() { *Hover = false; if (TSharedPtr<SOverwatchLoadout> O = Weak.Pin()) { O->HoverSlotIn(In, false); } })
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor_Lambda([St, Hover]() { return FSlateColor(*Hover ? St->TileHover : St->Tile); })]
				+ SOverlay::Slot()[SNew(SImage).Image(St->Grain.Get())]
				+ SOverlay::Slot()[SNew(SBorder).BorderImage(&St->Outline).BorderBackgroundColor_Lambda([Weak, St, In, Hover]() { TSharedPtr<SOverwatchLoadout> O = Weak.Pin(); return FSlateColor(O.IsValid() && O->GetSlot() == In ? St->Accent : (*Hover ? St->EdgeHover : St->Edge)); })]
				+ SOverlay::Slot()[SNew(SOwBrackets).Style(St).IsOn([Weak, In]() { TSharedPtr<SOverwatchLoadout> O = Weak.Pin(); return O.IsValid() && O->GetSlot() == In; })]
				+ SOverlay::Slot().Padding(8.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.f)[SNew(SOwThumb).Style(St).Part([Weak, In]() { TSharedPtr<SOverwatchLoadout> O = Weak.Pin(); return (O.IsValid() ? O->ShownLoadout() : Current()).Get(In); })]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Text)).Visibility(bLabelAbove ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
						.Text_Lambda([Weak, In]() { TSharedPtr<SOverwatchLoadout> O = Weak.Pin(); const FPart* P = (O.IsValid() ? O->ShownLoadout() : Current()).Get(In); return FText::FromString(P ? FString(P->Name) : FString()); })
					]
				]
			]
		];
		if (!bLabelAbove)
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)[SNew(STextBlock).Text(FText::FromString(SlotLabel(In))).Font(St->Label).ColorAndOpacity(FSlateColor(St->Muted))]
				+ SVerticalBox::Slot().AutoHeight()[Box];
		}
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)[SNew(STextBlock).Text(FText::FromString(SlotLabel(In))).Font(St->Head).ColorAndOpacity(FSlateColor(St->Text))]
			+ SVerticalBox::Slot().AutoHeight()[Box];
	}
}

TSharedRef<SWidget> SOverwatchLoadout::RigPanel()
{
	TSharedRef<SCanvas> Calls = SNew(SCanvas);
	for (const FCallout& C : GCallouts)
	{
		const ESlot In = C.Slot;
		Calls->AddSlot().Position(FVector2D(C.Pos.X, C.Pos.Y - BoxLabel - 4.f)).Size(FVector2D(BoxW, BoxH + BoxLabel + 4.f))
		[MakeSlotBox(this, S, In, BoxW, BoxH, true, [this, In]() { SetSlot(In, false); })];
	}
	TWeakPtr<SOverwatchLoadout> Weak = StaticCastSharedRef<SOverwatchLoadout>(AsShared());
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).WidthOverride(RigW).HeightOverride(RigH)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SOwRifle).Owner(Weak).Style(S)]
				+ SOverlay::Slot()[Calls]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 40.f, 0.f, 0.f)
		[
			// The dope book is the shooter's card, taped to the stock: it sits with the rifle, apart from the spotter's kit
			// (controls audit CTL-4: as a spotter-station part, the spotter's pick did nothing in two-seat play).
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("SPOTTER STATION"), S->Head, S->Text)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 6.f)[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(S->Solid).BorderBackgroundColor(FSlateColor(S->Line))]]
				+ SVerticalBox::Slot().AutoHeight()[StationRow(240.f, 170.f)]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(24.f, 0.f, 0.f, 0.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("ON THE STOCK"), S->Head, S->Text)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 6.f)[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(S->Solid).BorderBackgroundColor(FSlateColor(S->Line))]]
				+ SVerticalBox::Slot().AutoHeight()[MakeSlotBox(this, S, ESlot::Dope, 240.f, 170.f, false, [this]() { SetSlot(ESlot::Dope, false); })]
			]
		];
}

TSharedRef<SWidget> SOverwatchLoadout::StationRow(float TileW, float TileH)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	const ESlot Station[] = { ESlot::Glass, ESlot::Lrf, ESlot::WindMeter };
	for (const ESlot In : Station)
	{
		Row->AddSlot().AutoWidth().Padding(0.f, 0.f, 12.f, 0.f)[MakeSlotBox(this, S, In, TileW, TileH, false, [this, In]() { SetSlot(In, false); })];
	}
	return Row;
}

TSharedRef<SWidget> SOverwatchLoadout::PartTile(const FPart* P, int32 Index)
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	const FString Id = P->Id;
	const ESlot In = P->Slot;
	TSharedRef<bool> Hover = MakeShared<bool>(false);
	auto IsOn = [In, Id]() { const FPart* Q = Current().Get(In); return Q && Id == Q->Id; };
	return SNew(SBox).WidthOverride(124.f).HeightOverride(124.f)
	[
		SNew(SButton).ButtonStyle(&St->Flat).ContentPadding(0.f)
		.ToolTipText(FText::FromString(FString(P->Name) + TEXT("\n") + P->Blurb))
		.OnClicked_Lambda([this, Id, Index]() { Cursor = Index; bGridFocus = true; Equip(Id); return FReply::Handled(); })
		.OnHovered_Lambda([this, Hover, Id, Index, In]() { *Hover = true; HoverId = Id; Cursor = Index; HoverSlotIn(In, true); Foley(HoverCue, 0.5f); })
		.OnUnhovered_Lambda([this, Hover, Id, In]() { *Hover = false; if (HoverId == Id) { HoverId.Reset(); } HoverSlotIn(In, false); })
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor_Lambda([St, Hover]() { return FSlateColor(*Hover ? St->TileHover : St->Tile); })]
			+ SOverlay::Slot()[SNew(SImage).Image(St->Grain.Get())]
			+ SOverlay::Slot()[SNew(SBorder).BorderImage(&St->Outline).BorderBackgroundColor_Lambda([this, St, IsOn, Hover, Index]() { return FSlateColor(IsOn() ? St->Paper.CopyWithNewOpacity(0.8f) : ((*Hover || (bGridFocus && Cursor == Index)) ? St->EdgeHover : St->Edge)); })]
			+ SOverlay::Slot()[SNew(SOwBrackets).Style(St).IsOn(IsOn)]
			+ SOverlay::Slot().Padding(7.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f)[SNew(SOwThumb).Style(St).Part([P]() { return P; })]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(P->Name)).Font(St->Small).ColorAndOpacity(FSlateColor(St->Text)).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("EQUIPPED"))).Font(St->Small).ColorAndOpacity(FSlateColor(St->Accent))
					.Visibility_Lambda([IsOn]() { return IsOn() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				]
			]
		]
	];
}

TSharedRef<SWidget> SOverwatchLoadout::StatRow(const TCHAR* Label, int32 Which)
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 3.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(STextBlock).Text(FText::FromString(Label)).Font(St->Label).ColorAndOpacity(FSlateColor(St->Text))]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock).Font(St->Label)
				.Text_Lambda([this, Which]()
				{
					if (IsFlashing())
					{
						const float D = StatOf(Now(), Which) - StatOf(Before, Which);
						if (D > 0.004f) { return FText::FromString(TEXT("BETTER")); }
						if (D < -0.004f) { return FText::FromString(TEXT("WORSE")); }
					}
					return FText::GetEmpty();
				})
				.ColorAndOpacity_Lambda([this, St, Which]() { return FSlateColor(StatOf(Now(), Which) >= StatOf(Before, Which) ? St->Better : St->Worse); })
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(8.f)
			[SNew(SOwBar).Style(St).Value([this, Which]() { return StatOf(Now(), Which); }).Preview([this, Which]() { return StatOf(Shown(), Which); })]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f, 0.f, 0.f)
		[SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Thin)).Text_Lambda([this, Which]() { return FText::FromString(StatWords(Shown(), Which)); })];
}

TSharedRef<SWidget> SOverwatchLoadout::StatPanel()
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	// item 5: the inspector shows the selected (or hovered) part close up: an optic's reticle, anything else its studio render
	auto Inspected = [this]() -> const FPart* { return HoverId.IsEmpty() ? Current().Get(Slot) : Find(HoverId); };
	return Surface(St,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(170.f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor(FSlateColor(FLinearColor(0.f, 0.f, 0.f, 0.45f)))]
				+ SOverlay::Slot().Padding(6.f)
				[
					SNew(SBox).Visibility_Lambda([Inspected]() { const FPart* P = Inspected(); return P && P->Slot == ESlot::Optic ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					[
						SNew(SOverlay)
						+ SOverlay::Slot()[SNew(SOwReticle).Style(St).Part(Inspected)]
						+ SOverlay::Slot()
						[
							LoadArtBrush(TEXT("overwatch_scope_glass_rgba.png"))
								? StaticCastSharedRef<SWidget>(SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(LoadArtBrush(TEXT("overwatch_scope_glass_rgba.png")))])
								: SNullWidget::NullWidget
						]
					]
				]
				+ SOverlay::Slot().Padding(6.f)
				[
					SNew(SBox).Visibility_Lambda([Inspected]() { const FPart* P = Inspected(); return P && P->Slot != ESlot::Optic ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					[SNew(SOwThumb).Style(St).Part(Inspected)]
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(10.f, 6.f)
				[SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Thin)).Text_Lambda([Inspected]() { const FPart* P = Inspected(); return FText::FromString(P ? FString(SlotLabel(P->Slot)) : FString()); })]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)[Txt(TEXT("RIFLE STATS"), S->Tab, S->Text)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(St->Solid).BorderBackgroundColor(FSlateColor(St->Line))]]
		+ SVerticalBox::Slot().AutoHeight()[StatRow(TEXT("VELOCITY"), 0)]
		+ SVerticalBox::Slot().AutoHeight()[StatRow(TEXT("STABILITY"), 1)]
		+ SVerticalBox::Slot().AutoHeight()[StatRow(TEXT("SUPPRESSION"), 2)]
		+ SVerticalBox::Slot().AutoHeight()[StatRow(TEXT("RANGE"), 3)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 4.f)[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(St->Solid).BorderBackgroundColor(FSlateColor(St->Line))]]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Font(St->Hero).ColorAndOpacity(FSlateColor(St->Text)).AutoWrapText(true)
			.Text_Lambda([this]()
			{
				const FPart* P = HoverId.IsEmpty() ? Current().Get(Slot) : Find(HoverId);
				return FText::FromString(P ? FString(P->Name) : FString());
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(STextBlock).Font(St->Body).ColorAndOpacity(FSlateColor(St->Text)).AutoWrapText(true)
			.Text_Lambda([this]()
			{
				const FPart* P = HoverId.IsEmpty() ? Current().Get(Slot) : Find(HoverId);
				if (!P) { return FText::GetEmpty(); }
				FString T = P->Blurb;
				if (bInspect)
				{
					TArray<FString> Bits;
					if (P->MvAdd != 0.f) { Bits.Add(FString::Printf(TEXT("velocity %+.0f m/s"), P->MvAdd)); }
					if (P->SwayMul != 1.f) { Bits.Add(FString::Printf(TEXT("sway x%.2f"), P->SwayMul)); }
					if (P->RecoilMul != 1.f) { Bits.Add(FString::Printf(TEXT("kick x%.2f"), P->RecoilMul)); }
					if (P->LoudMul != 1.f) { Bits.Add(FString::Printf(TEXT("report x%.2f"), P->LoudMul)); }
					if (P->ReloadMul != 1.f) { Bits.Add(FString::Printf(TEXT("mag change x%.2f"), P->ReloadMul)); }
					if (P->ScopeHi > 0.f) { Bits.Add(FString::Printf(TEXT("%.0f-%.0fx"), P->ScopeLo, P->ScopeHi)); }
					if (P->Rounds > 0) { Bits.Add(FString::Printf(TEXT("%d rounds"), P->Rounds)); }
					if (P->Mv > 0.f) { Bits.Add(FString::Printf(TEXT("%.0f gr, %.0f m/s, G7 %.3f"), P->MassGrains, P->Mv, P->BcG7)); }
					if (P->GlassHi > 0.f) { Bits.Add(FString::Printf(TEXT("%.0f-%.0fx"), P->GlassLo, P->GlassHi)); }
					T += TEXT("\n\n") + (Bits.Num() ? FString::Join(Bits, TEXT("  ·  ")) : FString(TEXT("no change to the rifle's numbers")));
				}
				return FText::FromString(T);
			})
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Thin)).AutoWrapText(true)
			.Text_Lambda([this]()
			{
				const FStats& N = Shown();
				// one fact a line: run together it wrapped and left "CHANGE" alone on the next line
				return FText::FromString(FString::Printf(TEXT("%.0f-%.0fX  ·  %d RD\n%.1f S RELOAD\n%s"), N.ScopeLo, N.ScopeHi, N.Rounds, N.ReloadSeconds, N.Cartridge.Name));
			})
		]);
}

TSharedRef<SWidget> SOverwatchLoadout::Prompts()
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	struct FP { const TCHAR* L; FLinearColor C; const TCHAR* Word; const TCHAR* Key; };
	const FP List[] = {
		{ TEXT("A"), FOverwatchLoadoutStyle::Hex(TEXT("6DBA4A")), TEXT("SELECT"), TEXT("ENTER") },
		{ TEXT("X"), FOverwatchLoadoutStyle::Hex(TEXT("3C7FD1")), TEXT("EQUIP"), TEXT("F") },
		{ TEXT("Y"), FOverwatchLoadoutStyle::Hex(TEXT("E0B83A")), TEXT("INSPECT"), TEXT("I") },
		{ TEXT("B"), FOverwatchLoadoutStyle::Hex(TEXT("D24A3A")), TEXT("BACK"), TEXT("ESC") },
	};
	for (const FP& P : List)
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)[SNew(SOwGlyph).Letter(P.L).Color(P.C).Style(S)];
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)[Txt(P.Word, S->Head, S->Text)];
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 34.f, 0.f)[Txt(FString::Printf(TEXT("[%s]"), P.Key), S->Small, S->Muted)];
	}
	return Surface(S, Row, FMargin(44.f, 12.f), 3.f);
}

TSharedRef<SWidget> SOverwatchLoadout::TextPanel(TFunction<FString()> Get, bool bMono)
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	return Surface(St,
		SNew(STextBlock).Font(bMono ? St->Mono : St->Body).ColorAndOpacity(FSlateColor(St->Text)).AutoWrapText(true)
		.Text_Lambda([Get]() { return FText::FromString(Get()); }), FMargin(20.f, 16.f));
}

void SOverwatchLoadout::HoverSlotIn(ESlot In, bool bOn)
{
	if (bOn) { HoverSlot = In; }
	else if (HoverSlot == In) { HoverSlot = ESlot::Count; }
}

// ---- state ----------------------------------------------------------------------------------------------------------------

TArray<ESlot> SOverwatchLoadout::SlotsForTab() const
{
	switch (Tab)
	{
	case ETab::Rig: return { ESlot::Optic, ESlot::Muzzle, ESlot::Barrel, ESlot::Support, ESlot::Magazine, ESlot::Glass, ESlot::Lrf, ESlot::WindMeter, ESlot::Dope };
	case ETab::Spotter: return { ESlot::Glass, ESlot::Lrf, ESlot::WindMeter };
	default: return {};
	}
}

TArray<const FPart*> SOverwatchLoadout::GridParts() const { return PartsFor(Slot); }

void SOverwatchLoadout::SetTab(ETab T)
{
	if (Tab != T) { Foley(TabCue, 0.6f); }
	Tab = T;
	if (LeftSwitch.IsValid()) { LeftSwitch->SetActiveWidgetIndex(int32(T)); }
	const TArray<ESlot> Slots = SlotsForTab();
	if (Slots.Num() && !Slots.Contains(Slot)) { SetSlot(Slots[0], false); }
	HoverId.Reset();
	if (Tab == ETab::Lab) { LabKey.Reset(); }   // replay the round on the way in
}

void SOverwatchLoadout::SetSlot(ESlot In, bool bFocusGrid)
{
	const bool bChanged = Slot != In;
	Slot = In;
	bGridFocus = bFocusGrid;
	if (bChanged) { HoverId.Reset(); RebuildGrid(); }
	const TArray<const FPart*> Parts = GridParts();
	const FPart* On = Current().Get(Slot);
	Cursor = FMath::Max(0, Parts.IndexOfByKey(On));
	if (bGridFocus && Parts.IsValidIndex(Cursor)) { HoverId = Parts[Cursor]->Id; }
}

void SOverwatchLoadout::RebuildGrid()
{
	if (!Grid.IsValid()) { return; }
	Grid->ClearChildren();
	const TArray<const FPart*> Parts = GridParts();
	for (int32 i = 0; i < Parts.Num(); ++i) { Grid->AddSlot(i % 3, i / 3)[PartTile(Parts[i], i)]; }
}

void SOverwatchLoadout::Equip(const FString& Id)
{
	const FPart* P = Find(Id);
	if (!P) { return; }
	FLoadout L = Current();
	if (L.Parts[int32(P->Slot)] == Id) { return; }
	Before = CurrentStats();
	L.Set(P->Slot, Id);
	SetCurrent(L, true);
	Foley(EquipCue, 0.9f);
	FlashUntil = FPlatformTime::Seconds() + 1.6;
	PreviewKey.Reset();
}

bool SOverwatchLoadout::IsFlashing() const { return FPlatformTime::Seconds() < FlashUntil; }

FLoadout SOverwatchLoadout::ShownLoadout() const
{
	FLoadout L = Current();
	if (const FPart* P = HoverId.IsEmpty() ? nullptr : Find(HoverId)) { L.Set(P->Slot, P->Id); }
	return L;
}

const FStats& SOverwatchLoadout::Shown() const { return HoverId.IsEmpty() ? CurrentStats() : Preview; }

void SOverwatchLoadout::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (Tab == ETab::Lab) { UpdateLab(); }
	if (AOverwatchLoadoutStudio* Studio = GStudio.Get())
	{
		// the studio shows the hovered part tried on, and frames the slot under the pointer
		Studio->ShowLoadout(ShownLoadout());
		const bool bRifleSlot = HoverSlot == ESlot::Optic || HoverSlot == ESlot::Muzzle || HoverSlot == ESlot::Barrel || HoverSlot == ESlot::Support || HoverSlot == ESlot::Magazine;
		Studio->SetFocus(Tab == ETab::Rig && bRifleSlot ? HoverSlot : ESlot::Count);
	}
	const FString Key = HoverId.IsEmpty() ? FString() : HoverId + TEXT("@") + FString::FromInt(int32(Revision()));
	if (Key != PreviewKey)
	{
		PreviewKey = Key;
		if (!HoverId.IsEmpty()) { Preview = Rollup(ShownLoadout()); }
	}
}

void SOverwatchLoadout::MoveCursor(int32 Dx, int32 Dy)
{
	if (bGridFocus)
	{
		const TArray<const FPart*> Parts = GridParts();
		if (Parts.Num() == 0) { return; }
		int32 C = Cursor;
		if (Dx) { C = FMath::Clamp(C + Dx, 0, Parts.Num() - 1); }
		if (Dy) { const int32 N = C + Dy * 3; if (Parts.IsValidIndex(N)) { C = N; } }
		Cursor = C;
		HoverId = Parts[Cursor]->Id;
		return;
	}
	const TArray<ESlot> Slots = SlotsForTab();
	if (Slots.Num() == 0) { return; }
	const int32 I = FMath::Max(0, Slots.IndexOfByKey(Slot));
	SetSlot(Slots[(I + Dx + Dy + Slots.Num()) % Slots.Num()], false);
}

FReply SOverwatchLoadout::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey K = InKeyEvent.GetKey();
	auto Is = [&K](std::initializer_list<FKey> Keys) { for (const FKey& X : Keys) { if (K == X) { return true; } } return false; };
	if (Is({ EKeys::Gamepad_LeftShoulder, EKeys::Q })) { SetTab(ETab((int32(Tab) + int32(ETab::Count) - 1) % int32(ETab::Count))); return FReply::Handled(); }
	if (Is({ EKeys::Gamepad_RightShoulder, EKeys::E, EKeys::Tab })) { SetTab(ETab((int32(Tab) + 1) % int32(ETab::Count))); return FReply::Handled(); }
	if (Tab == ETab::Lab)
	{
		// the lab's pad: left/right walks the range, up/down changes the bullet, A changes the block
		if (Is({ EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::Gamepad_LeftStick_Left, EKeys::A })) { LabRange = FMath::Clamp(LabRange - 50.f, 100.f, 1800.f); return FReply::Handled(); }
		if (Is({ EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::Gamepad_LeftStick_Right, EKeys::D })) { LabRange = FMath::Clamp(LabRange + 50.f, 100.f, 1800.f); return FReply::Handled(); }
		if (Is({ EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::Gamepad_LeftStick_Up, EKeys::W })) { StepBullet(-1); return FReply::Handled(); }
		if (Is({ EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::Gamepad_LeftStick_Down, EKeys::S })) { StepBullet(1); return FReply::Handled(); }
		if (Is({ EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Left, EKeys::F }))
		{
			LabTarget = OverwatchWoundLab::ETarget((int32(LabTarget) + 1) % int32(OverwatchWoundLab::ETarget::Count));
			return FReply::Handled();
		}
	}
	if (Is({ EKeys::Gamepad_DPad_Left, EKeys::Left, EKeys::Gamepad_LeftStick_Left, EKeys::A })) { MoveCursor(-1, 0); return FReply::Handled(); }
	if (Is({ EKeys::Gamepad_DPad_Right, EKeys::Right, EKeys::Gamepad_LeftStick_Right, EKeys::D })) { MoveCursor(1, 0); return FReply::Handled(); }
	if (Is({ EKeys::Gamepad_DPad_Up, EKeys::Up, EKeys::Gamepad_LeftStick_Up, EKeys::W })) { MoveCursor(0, -1); return FReply::Handled(); }
	if (Is({ EKeys::Gamepad_DPad_Down, EKeys::Down, EKeys::Gamepad_LeftStick_Down, EKeys::S })) { MoveCursor(0, 1); return FReply::Handled(); }
	if (Is({ EKeys::Gamepad_FaceButton_Top, EKeys::I })) { bInspect = !bInspect; return FReply::Handled(); }
	const bool bSelect = Is({ EKeys::Gamepad_FaceButton_Bottom, EKeys::Enter, EKeys::SpaceBar });
	const bool bEquip = Is({ EKeys::Gamepad_FaceButton_Left, EKeys::F });
	if (bSelect || bEquip)
	{
		if (!bGridFocus && bSelect) { SetSlot(Slot, true); return FReply::Handled(); }
		const TArray<const FPart*> Parts = GridParts();
		if (Parts.IsValidIndex(Cursor)) { Equip(Parts[Cursor]->Id); }
		return FReply::Handled();
	}
	if (Is({ EKeys::Gamepad_FaceButton_Right, EKeys::Escape, EKeys::L, EKeys::Gamepad_Special_Left, EKeys::BackSpace }))
	{
		if (bGridFocus && SlotsForTab().Num() > 1 && K != EKeys::L && K != EKeys::Gamepad_Special_Left) { bGridFocus = false; HoverId.Reset(); return FReply::Handled(); }
		OnCloseDelegate.ExecuteIfBound();
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

const FString& SOverwatchLoadout::Ballistics()
{
	if (BallisticsRev == Revision() && !BallisticsText.IsEmpty()) { return BallisticsText; }
	BallisticsRev = Revision();
	const FStats& N = CurrentStats();
	const IConsoleVariable* Zv = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.Zero"));
	const float Zero = Zv ? Zv->GetFloat() : 100.f;
	FString T = FString::Printf(TEXT("%s   %.0f m/s   G7 %.3f   zero %.0f m\n\n RANGE    ELEV      TIME     SPIN\n   m      mil        s       mil\n"), N.Cartridge.Name, N.Cartridge.MuzzleVelocity, N.Cartridge.BcG7, Zero);
	for (int32 R = 300; R <= 1800; R += 100)
	{
		float E = 0.f, Tof = 0.f, D = 0.f;
		OverwatchBallistics::Solve(N.Cartridge, Zero, float(R), 0.f, E, Tof, D);
		const bool bBand = R >= 1000;
		T += FString::Printf(TEXT("%s%5d   %6.1f    %5.2f    %5.2f\n"), bBand ? TEXT("*") : TEXT(" "), R, E, Tof, D);
	}
	T += FString::Printf(TEXT("\n* the target band. Supersonic to %s.\nRANGE is horizontal distance. Dial the row for the target's horizontal range: from this hide that is within 0.04 mil of the true downhill solution. A lased range is line of sight: times the cosine of the angle first.\nWind is not in this table: it is the spotter's read."),
		N.SupersonicM > 0.f ? *FString::Printf(TEXT("%s m"), *Grouped(FMath::RoundToInt(N.SupersonicM / 10.f) * 10)) : TEXT("nowhere: subsonic load"));
	BallisticsText = T;
	return BallisticsText;
}

FString SOverwatchLoadout::IntelText() const
{
	return TEXT("RIDGE HIDE, MOUNTAIN VALLEY\n\n")
		TEXT("Two in the hide. The sniper has the rifle and the scope's narrow world. The spotter has the glass, the rangefinder and the whole picture. Talk it through.\n\n")
		TEXT("Steel from the near bay out to 1800 m, and bodies working the compound, the vehicle and the footpaths 1000 to 1800 m out. Every hit scores; the far ones score more.\n\n")
		TEXT("Wind is read off the ground: flags, grass and scrub, blown dust, mirage in the spotting scope. It is not the same near, mid and far: hold for the stretch that matters most.\n\n")
		TEXT("A miss gives you away. A body that hears a crack close by drops to the ground for a while, and a loud rifle carries further than a suppressed one. Make the first one count.\n\n")
		TEXT("Playing alone as spotter, the rifle is on a timer: lase a body and the shooter takes it on your call.\n\n\n")
		TEXT("CREDITS  Rifle model: \"Model 700 Carbine\" by Stein Games (skfb.ly/pQsDJ), CC BY 4.0. Fonts: Bebas Neue, IBM Plex Mono, IBM Plex Sans Condensed (OFL 1.1). Full list: CREDITS.md and NOTICE in the game's repository.");
}

// ---- the Wound Lab ----------------------------------------------------------------------------------------------------------

void SOverwatchLoadout::UpdateLab()
{
	const FStats& N = CurrentStats();
	const float Range = FMath::RoundToFloat(LabRange / 50.f) * 50.f;
	const FString Key = FString::Printf(TEXT("%s|%.1f|%.4f|%d|%d|%.0f"), N.Cartridge.Name, N.Cartridge.MuzzleVelocity, N.Cartridge.BcG7, int32(N.Bullet), int32(LabTarget), Range);
	if (Key == LabKey) { return; }
	LabKey = Key;
	LabResult = OverwatchWoundLab::Run(N.Cartridge, N.Bullet, LabTarget, Range);
	LabStarted = FPlatformTime::Seconds();
}

void SOverwatchLoadout::StepBullet(int32 Dir)
{
	const TArray<const FPart*> Parts = PartsFor(ESlot::Bullet);
	if (Parts.Num() == 0) { return; }
	const int32 I = FMath::Max(0, Parts.IndexOfByKey(Current().Get(ESlot::Bullet)));
	Equip(Parts[(I + Dir + Parts.Num()) % Parts.Num()]->Id);
}

TSharedRef<SWidget> SOverwatchLoadout::Chip(const FString& Label, TFunction<bool()> IsOn, TFunction<void()> OnClick)
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	TSharedRef<bool> Hover = MakeShared<bool>(false);
	return SNew(SButton).ButtonStyle(&St->Flat).ContentPadding(0.f)
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		.OnHovered_Lambda([Hover]() { *Hover = true; })
		.OnUnhovered_Lambda([Hover]() { *Hover = false; })
		[
			SNew(SBorder).BorderImage(St->Round).Padding(FMargin(14.f, 7.f))
			.BorderBackgroundColor_Lambda([St, IsOn, Hover]() { return FSlateColor(IsOn() ? St->Paper : (*Hover ? St->TileHover : St->Tile)); })
			[
				SNew(STextBlock).Text(FText::FromString(Label)).Font(St->Label)
				.ColorAndOpacity_Lambda([St, IsOn]() { return FSlateColor(IsOn() ? St->Ink : St->Text); })
			]
		];
}

TSharedRef<SWidget> SOverwatchLoadout::ChipRow(const TCHAR* Label, ESlot In)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 14.f, 0.f)[SNew(SBox).WidthOverride(90.f)[Txt(Label, S->Head, S->Muted)]];
	for (const FPart* P : PartsFor(In))
	{
		const FString Id = P->Id;
		Row->AddSlot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
		[Chip(P->Name, [In, Id]() { const FPart* Q = Current().Get(In); return Q && Id == Q->Id; }, [this, Id]() { Equip(Id); })];
	}
	return Row;
}

TSharedRef<SWidget> SOverwatchLoadout::LabPanel()
{
	TSharedPtr<FOverwatchLoadoutStyle> St = S;
	TSharedRef<SHorizontalBox> Targets = SNew(SHorizontalBox);
	Targets->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 14.f, 0.f)[SNew(SBox).WidthOverride(90.f)[Txt(TEXT("BLOCK"), S->Head, S->Muted)]];
	for (int32 i = 0; i < int32(OverwatchWoundLab::ETarget::Count); ++i)
	{
		const OverwatchWoundLab::ETarget T = OverwatchWoundLab::ETarget(i);
		Targets->AddSlot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)[Chip(OverwatchWoundLab::TargetLabel(T), [this, T]() { return LabTarget == T; }, [this, T]() { LabTarget = T; })];
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor(FSlateColor(St->Panel)).Padding(FMargin(18.f, 12.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ChipRow(TEXT("LOAD"), ESlot::Ammo)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ChipRow(TEXT("BULLET"), ESlot::Bullet)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[Targets]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 14.f, 0.f)[SNew(SBox).WidthOverride(90.f)[Txt(TEXT("RANGE"), S->Head, S->Muted)]]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(SSlider).MinValue(100.f).MaxValue(1800.f).StepSize(50.f)
						.Value_Lambda([this]() { return LabRange; })
						.OnValueChanged_Lambda([this](float V) { LabRange = V; })
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16.f, 0.f, 0.f, 0.f)
					[
						SNew(SBox).WidthOverride(110.f)
						[SNew(STextBlock).Font(St->Head).ColorAndOpacity(FSlateColor(St->Text)).Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%s M"), *Grouped(FMath::RoundToInt(LabRange / 50.f) * 50))); })]
					]
				]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.f).Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SOverwatchWoundLab)
				.Result([this]() -> const OverwatchWoundLab::FResult& { return LabResult; })
				.StartedAt([this]() { return LabStarted; })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox).WidthOverride(400.f)
				[
					SNew(SBorder).BorderImage(St->Round).BorderBackgroundColor(FSlateColor(St->Panel)).Padding(FMargin(18.f, 14.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Txt(TEXT("TERMINAL TELEMETRY"), S->Head, S->Muted)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 8.f)[SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(St->Solid).BorderBackgroundColor(FSlateColor(St->Line))]]
						+ SVerticalBox::Slot().AutoHeight()
						[SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Text)).AutoWrapText(true).Text_Lambda([this]() { return FText::FromString(LabTelemetry()); })]
						+ SVerticalBox::Slot().FillHeight(1.f)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock).Font(St->Head).ColorAndOpacity(FSlateColor(St->Accent)).AutoWrapText(true)
							.Text_Lambda([this]() { return FText::FromString(LabResult.Verdict); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
						[
							SNew(STextBlock).Font(St->Small).ColorAndOpacity(FSlateColor(St->Muted)).AutoWrapText(true)
							.Text(FText::FromString(TEXT("Game sim: arrival from the rifle's own flight, spent through the block on ROLL's wound ledger. D-pad: left/right range, up/down bullet, A block.")))
						]
					]
				]
			]
		];
}

FString SOverwatchLoadout::LabTelemetry() const
{
	const OverwatchWoundLab::FResult& R = LabResult;
	const FPart* B = Current().Get(ESlot::Bullet);
	FString T = FString::Printf(TEXT("%s\n%s\n\nRANGE          %s m\nARRIVAL        %.0f m/s\nENERGY         %s J\n"),
		CurrentStats().Cartridge.Name, B ? B->Name : TEXT(""), *Grouped(FMath::RoundToInt(R.RangeM)), R.ImpactMs, *Grouped(FMath::RoundToInt(R.ImpactJ)));
	T += TEXT("\nSPENT IN\n");
	for (const OverwatchWoundLab::FSeg& Sg : R.Segs)
	{
		T += FString::Printf(TEXT("  %-16s %6s J\n"), *Sg.Name.Left(16), *Grouped(FMath::RoundToInt(Sg.Spent)));
	}
	T += FString::Printf(TEXT("\nDEPTH          %.0f cm of %.0f\nWIDEST CAVITY  %.1f cm\n"), R.StopCm, R.TotalCm, R.MaxCavityCm);
	if (R.bExited) { T += FString::Printf(TEXT("EXIT ENERGY    %s J\n"), *Grouped(FMath::RoundToInt(R.ExitJ))); }
	if (R.bBrokeUp) { T += TEXT("ROUND          broke up\n"); }
	if (R.bFlash) { T += TEXT("STRIKE         flash on the face\n"); }
	return T;
}