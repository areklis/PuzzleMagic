#include "PuzzleHUDWidget.h"
#include "PuzzleStyle.h"
#include "PuzzleDemo.h"
#include "PuzzleRank.h"
#include "PuzzleLocale.h"
#include "PuzzleGameMode.h"
#include "PuzzleManager.h"
#include "PuzzleInputHandler.h"
#include "PuzzleSaveGame.h"
#include "GridManager.h"
#include "TrickOrTreat.h"
#include "HalloweenEvent.h"
#include "PuzzleRiddles.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/Slider.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"

namespace UIStyle
{
	// Width the long body text on the cards wraps to: the frame lines are 830 units apart and wrapped text draws about 15% wider than its box.
	constexpr float BodyWrapWidth = 640.f;
	// Linear colours (Slate converts to sRGB on output).
	const FLinearColor Ink(0.02f, 0.008f, 0.04f);
	const FLinearColor Gold(1.f, 0.55f, 0.08f);
	const FLinearColor PaleGold(1.f, 0.8f, 0.4f);
	const FLinearColor Lavender(0.6f, 0.5f, 1.f);
	const FLinearColor Cyan(0.3f, 0.85f, 1.f);
	const FLinearColor Danger(1.f, 0.12f, 0.1f);
	const FLinearColor Rim(1.f, 0.62f, 0.2f);

	const FLinearColor PanelFill(0.05f, 0.02f, 0.1f);
	const FLinearColor PanelFill2(0.012f, 0.005f, 0.03f);
	const FLinearColor Emerald(0.06f, 0.42f, 0.16f);
	const FLinearColor Emerald2(0.015f, 0.14f, 0.05f);
	const FLinearColor Ruby(0.5f, 0.05f, 0.12f);
	const FLinearColor Ruby2(0.16f, 0.01f, 0.04f);
	const FLinearColor Amethyst(0.22f, 0.08f, 0.45f);
	const FLinearColor Amethyst2(0.06f, 0.02f, 0.14f);
	const FLinearColor Locked(0.03f, 0.03f, 0.04f);
	const FLinearColor Locked2(0.01f, 0.01f, 0.012f);

	const FLinearColor LuckGreen(0.45f, 1.f, 0.55f);
	const FLinearColor Pumpkin(1.f, 0.38f, 0.04f);
	const FLinearColor Pumpkin2(0.3f, 0.08f, 0.005f);

	// Icon shapes in M_UIIcon.
	constexpr float IconMoon = 2.f;
	constexpr float IconSun = 6.f;
	constexpr float IconReroll = 7.f;
	constexpr float IconLine = 9.f;
	constexpr float IconStar = 10.f;

	float BackOut(float T)
	{
		const float C1 = 1.9f;
		const float C3 = C1 + 1.f;
		const float U = FMath::Clamp(T, 0.f, 1.f) - 1.f;
		return 1.f + C3 * U * U * U + C1 * U * U;
	}
}

void UPuzzleButtonProxy::HandleClicked()
{
	if (UPuzzleHUDWidget* Widget = Owner.Get())
	{
		Widget->HandleAction(Action, Param);
	}
}

APuzzleGameMode* UPuzzleHUDWidget::GetGameMode() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<APuzzleGameMode>() : nullptr;
}

// --- Builders ------------------------------------------------------------------

FSlateFontInfo UPuzzleHUDWidget::Font(bool bTitle, float Size, float Outline) const
{
	FFontOutlineSettings OutlineSettings;
	OutlineSettings.OutlineSize = FMath::RoundToInt(Outline);
	OutlineSettings.OutlineColor = UIStyle::Ink;
	OutlineSettings.bApplyOutlineToDropShadows = true;
	return FSlateFontInfo(bTitle ? TitleFont : BodyFont, Size, NAME_None, OutlineSettings);
}

UTextBlock* UPuzzleHUDWidget::MakeText(const FString& Text, bool bTitle, float Size, const FLinearColor& Color, float Outline, bool bFitWidth, float MaxWidth)
{
	// Titles shrink to fit between the card's frame lines. The wide decorative face is drawn a little wider than it is
	// measured (about 25% wider on a phone), so the limit leaves room (a card's frame lines are 830 units apart).
	if ((bTitle || bFitWidth) && FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		const float MaxTitleWidth = MaxWidth;   // 560 by default; the treat shop rows ask for less (they share the pill with the price)
		const float Width = static_cast<float>(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font(true, Size, Outline)).X);
		if (Width > MaxTitleWidth)
		{
			Size *= MaxTitleWidth / Width;
		}
	}
	UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>();
	Block->SetText(FText::FromString(Text));
	Block->SetFont(Font(bTitle, Size, Outline));
	Block->SetColorAndOpacity(FSlateColor(Color));
	Block->SetShadowOffset(FVector2D(0.f, Size * 0.08f));
	Block->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.6f));
	Block->SetJustification(ETextJustify::Center);
	return Block;
}

UMaterialInstanceDynamic* UPuzzleHUDWidget::MakePanelMID(const FLinearColor& Fill, const FLinearColor& Fill2, const FLinearColor& Rim, float Aspect, float Radius, float Glow, float Pressed)
{
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(PanelMaterial, this);
	MID->SetVectorParameterValue(TEXT("Fill"), Fill);
	MID->SetVectorParameterValue(TEXT("Fill2"), Fill2);
	MID->SetVectorParameterValue(TEXT("Rim"), Rim);
	MID->SetScalarParameterValue(TEXT("Aspect"), Aspect);
	MID->SetScalarParameterValue(TEXT("Radius"), Radius);
	MID->SetScalarParameterValue(TEXT("Glow"), Glow);
	MID->SetScalarParameterValue(TEXT("Pressed"), Pressed);
	MID->SetScalarParameterValue(TEXT("RimWidth"), 0.07f);
	MID->SetScalarParameterValue(TEXT("Opacity"), 0.94f);
	return MID;
}

UImage* UPuzzleHUDWidget::MakePanel(const FLinearColor& Fill, const FLinearColor& Fill2, const FLinearColor& Rim, float Aspect, float Radius, float Glow)
{
	UImage* Image = WidgetTree->ConstructWidget<UImage>();
	Image->SetBrushFromMaterial(MakePanelMID(Fill, Fill2, Rim, Aspect, Radius, Glow));
	return Image;
}

UImage* UPuzzleHUDWidget::MakeIcon(float Shape, const FLinearColor& Color, float Size, float Fill, float Glow)
{
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(IconMaterial, this);
	MID->SetScalarParameterValue(TEXT("Shape"), Shape);
	MID->SetScalarParameterValue(TEXT("Fill"), Fill);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Glow"), Glow);
	MID->SetVectorParameterValue(TEXT("GlowColor"), Color * 1.5f);

	// The brush's own ImageSize is what sizes the icon (SetBrushFromMaterial leaves it at 32x32).
	FSlateBrush Brush;
	Brush.SetResourceObject(MID);
	Brush.ImageSize = FVector2D(Size, Size);
	Brush.DrawAs = ESlateBrushDrawType::Image;

	UImage* Image = WidgetTree->ConstructWidget<UImage>();
	Image->SetBrush(Brush);
	return Image;
}

UImage* UPuzzleHUDWidget::MakeBonusIcon(int32 Emblem, const FLinearColor& Color, float Size)
{
	if (!BonusIconMaterial)
	{
		return MakeIcon(UIStyle::IconStar, Color, Size, 1.f, 0.5f); // the generic star, if the material has not been built
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BonusIconMaterial, this);
	MID->SetScalarParameterValue(TEXT("Emblem"), static_cast<float>(Emblem));
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Glow"), 0.5f);

	FSlateBrush Brush;
	Brush.SetResourceObject(MID);
	Brush.ImageSize = FVector2D(Size, Size);
	Brush.DrawAs = ESlateBrushDrawType::Image;

	UImage* Image = WidgetTree->ConstructWidget<UImage>();
	Image->SetBrush(Brush);
	return Image;
}

UWidget* UPuzzleHUDWidget::Sized(UWidget* Content, const FVector2D& Size)
{
	USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>();
	if (Size.X > 0.f) { Box->SetWidthOverride(Size.X); }
	if (Size.Y > 0.f) { Box->SetHeightOverride(Size.Y); }
	Box->AddChild(Content);
	return Box;
}

UButton* UPuzzleHUDWidget::MakeButton(UWidget* Content, const FVector2D& Size, const FLinearColor& Fill, const FLinearColor& Fill2, int32 Action, int32 Param)
{
	const float Aspect = Size.X / Size.Y;
	const float Radius = 0.42f;
	auto Brush = [&](UMaterialInstanceDynamic* MID)
	{
		FSlateBrush SlateBrush;
		SlateBrush.SetResourceObject(MID);
		SlateBrush.ImageSize = Size;
		SlateBrush.DrawAs = ESlateBrushDrawType::Image;
		return SlateBrush;
	};

	FButtonStyle Style;
	Style.SetNormal(Brush(MakePanelMID(Fill, Fill2, UIStyle::Rim, Aspect, Radius, 0.f)));
	Style.SetHovered(Brush(MakePanelMID(Fill * 1.35f, Fill2 * 1.3f, UIStyle::PaleGold, Aspect, Radius, 0.9f)));
	Style.SetPressed(Brush(MakePanelMID(Fill, Fill2, UIStyle::PaleGold, Aspect, Radius, 0.5f, 1.f)));
	Style.SetDisabled(Brush(MakePanelMID(UIStyle::Locked, UIStyle::Locked2, FLinearColor(0.25f, 0.22f, 0.3f), Aspect, Radius, 0.f)));
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f, 6.f, 0.f, 0.f));

	UButton* Button = WidgetTree->ConstructWidget<UPuzzleUIButton>();
	Button->SetStyle(Style);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(Button->AddChild(Content)))
	{
		ButtonSlot->SetHorizontalAlignment(HAlign_Center);
		ButtonSlot->SetVerticalAlignment(VAlign_Center);
		ButtonSlot->SetPadding(FMargin(0.f, 0.f, 0.f, Size.Y * 0.04f));
	}

	UPuzzleButtonProxy* Proxy = NewObject<UPuzzleButtonProxy>(this);
	Proxy->Owner = this;
	Proxy->Action = Action;
	Proxy->Param = Param;
	Proxies.Add(Proxy);
	Button->OnClicked.AddDynamic(Proxy, &UPuzzleButtonProxy::HandleClicked);
	return Button;
}

UButton* UPuzzleHUDWidget::MakeTextButton(const FString& Label, const FVector2D& Size, const FLinearColor& Fill, const FLinearColor& Fill2, int32 Action, int32 Param)
{
	return MakeButton(MakeText(Label, false, Size.Y * 0.36f, FLinearColor::White, 4.f), Size, Fill, Fill2, Action, Param);
}

// --- Construction ------------------------------------------------------------------

void UPuzzleHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	PanelMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_UIPanel.M_UIPanel"));
	IconMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_UIIcon.M_UIIcon"));
	BonusIconMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_UIBonusIcon.M_UIBonusIcon"));

	// Fonts ship as raw .ttf files (UI/Fonts is staged as UFS) and load lazily at runtime.
	const FString FontDir = FPaths::ProjectContentDir() / TEXT("UI/Fonts");
	TSharedRef<FStandaloneCompositeFont> Body = MakeShared<FStandaloneCompositeFont>(TEXT("LilitaOne"), FontDir / TEXT("LilitaOne-Regular.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	// Letters Lilita One lacks (Greek) fall back to a rounded face of about the same weight. It loads only when such a letter is drawn.
	Body->FallbackTypeface.Typeface.AppendFont(TEXT("MPlusRounded"), FontDir / TEXT("MPLUSRounded1c-ExtraBold.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	BodyFont = Body;
	TitleFont = MakeShared<FStandaloneCompositeFont>(TEXT("CinzelDecorative"), FontDir / TEXT("CinzelDecorative-Black.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);

	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	BuildHUD();
}

void UPuzzleHUDWidget::BuildHUD()
{
	using namespace UIStyle;

	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	// ---- Top bar: MOVES | SCORE | BEST ----
	UOverlay* TopBar = WidgetTree->ConstructWidget<UOverlay>();
	TopBar->SetVisibility(ESlateVisibility::HitTestInvisible);
	TopBarBg = MakePanel(PanelFill, PanelFill2, Rim, 5.f, 0.22f);
	if (UOverlaySlot* BgSlot = TopBar->AddChildToOverlay(TopBarBg))
	{
		BgSlot->SetHorizontalAlignment(HAlign_Fill);
		BgSlot->SetVerticalAlignment(VAlign_Fill);
	}

	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	auto AddColumn = [&](UWidget* Label, UWidget* Value, float Fill)
	{
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		Column->AddChildToVerticalBox(Label)->SetHorizontalAlignment(HAlign_Center);
		Column->AddChildToVerticalBox(Value)->SetHorizontalAlignment(HAlign_Center);
		UHorizontalBoxSlot* ColumnSlot = Columns->AddChildToHorizontalBox(Column);
		FSlateChildSize ColumnSize(ESlateSizeRule::Fill);
		ColumnSize.Value = Fill;
		ColumnSlot->SetSize(ColumnSize);
		ColumnSlot->SetHorizontalAlignment(HAlign_Center);
		ColumnSlot->SetVerticalAlignment(VAlign_Center);
	};

	MovesText = MakeText(TEXT("30"), false, 64.f, Cyan, 5.f);
	if (UPuzzleManager::bMoveBudgetEnabled)
	{
		AddColumn(MakeText(TEXT("MOVES"), true, 22.f, Lavender, 3.f), MovesText, 1.f);
	}

	ScoreText = MakeText(TEXT("0"), false, 74.f, Gold, 5.f);
	AddColumn(MakeText(TEXT("SCORE"), true, 24.f, PaleGold, 3.f), ScoreText, 1.35f);

	BestText = MakeText(TEXT("0"), false, 52.f, FLinearColor::White, 5.f);
	AddColumn(MakeText(TEXT("BEST"), true, 22.f, Lavender, 3.f), BestText, 1.f);

	if (UOverlaySlot* ColumnsSlot = TopBar->AddChildToOverlay(Columns))
	{
		ColumnsSlot->SetHorizontalAlignment(HAlign_Fill);
		ColumnsSlot->SetVerticalAlignment(VAlign_Center);
		ColumnsSlot->SetPadding(FMargin(30.f, 0.f, 30.f, 8.f));
	}

	TopBarSlot = RootCanvas->AddChildToCanvas(TopBar);
	// Landscape: a compact score panel in the top-right corner.
	TopBarSlot->SetAnchors(FAnchors(1.f, 0.f));
	TopBarSlot->SetAlignment(FVector2D(1.f, 0.f));
	TopBarSlot->SetPosition(FVector2D(-22.f, 36.f));
	TopBarSlot->SetSize(FVector2D(560.f, 174.f));

	// ---- Combo meter: "COMBO x5!" and three pips = placements left to keep it alive ----
	UOverlay* Combo = WidgetTree->ConstructWidget<UOverlay>();
	Combo->SetVisibility(ESlateVisibility::HitTestInvisible);
	ComboBg = MakePanel(FLinearColor(0.4f, 0.03f, 0.3f), FLinearColor(0.1f, 0.005f, 0.09f), Rim, 330.f / 92.f, 0.45f, 0.3f);
	if (UOverlaySlot* BgSlot = Combo->AddChildToOverlay(ComboBg))
	{
		BgSlot->SetHorizontalAlignment(HAlign_Fill);
		BgSlot->SetVerticalAlignment(VAlign_Fill);
	}
	UHorizontalBox* ComboRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	ComboText = MakeText(TEXT("COMBO x1!"), false, 34.f, FLinearColor(1.f, 0.75f, 0.95f), 3.f);
	ComboRow->AddChildToHorizontalBox(ComboText)->SetVerticalAlignment(VAlign_Center);
	for (int32 Pip = 0; Pip < UPuzzleManager::ComboWindowMoves; ++Pip)
	{
		UImage* PipImage = MakeIcon(IconStar, PaleGold, 30.f, 1.f, 0.4f);
		UHorizontalBoxSlot* PipSlot = ComboRow->AddChildToHorizontalBox(PipImage);
		PipSlot->SetVerticalAlignment(VAlign_Center);
		PipSlot->SetPadding(FMargin(Pip == 0 ? 10.f : 2.f, 0.f, 0.f, 0.f));
		ComboPips.Add(PipImage);
	}
	// The text and the stars shrink to stay inside the frame (a long combo number widens the text).
	UScaleBox* ComboFit = WidgetTree->ConstructWidget<UScaleBox>();
	ComboFit->SetStretch(EStretch::ScaleToFit);
	ComboFit->SetStretchDirection(EStretchDirection::DownOnly);
	ComboFit->AddChild(ComboRow);
	if (UOverlaySlot* RowSlot = Combo->AddChildToOverlay(ComboFit))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
		RowSlot->SetVerticalAlignment(VAlign_Fill);
		RowSlot->SetPadding(FMargin(24.f, 12.f, 24.f, 18.f));
	}
	ComboBadge = Combo;
	Combo->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	UCanvasPanelSlot* ComboSlot = RootCanvas->AddChildToCanvas(Combo);
	// Hangs at the top of the scene between the two candle clusters, clear of the board (placed every frame).
	ComboSlot->SetAnchors(FAnchors(0.f, 0.f));
	ComboSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	ComboSlot->SetPosition(FVector2D(960.f, 150.f));
	ComboSlot->SetSize(FVector2D(330.f, 92.f));

	// ---- Menu pill (top-left) ----
	UButton* Menu = MakeTextButton(TEXT("MENU"), FVector2D(170.f, 84.f), Amethyst, Amethyst2, ActPause);
	MenuButton = Menu;
	UCanvasPanelSlot* MenuSlot = RootCanvas->AddChildToCanvas(Menu);
	MenuSlot->SetAnchors(FAnchors(0.f, 0.f));
	MenuSlot->SetPosition(FVector2D(34.f, 36.f));
	MenuSlot->SetSize(FVector2D(170.f, 84.f));

	// ---- Mute pill (next to MENU): silences music and effects; the label shows what a press will do. ----
	MuteText = MakeText(TEXT("MUTE"), false, 84.f * 0.36f, FLinearColor::White, 4.f);
	UButton* Mute = MakeButton(MuteText, FVector2D(210.f, 84.f), Amethyst, Amethyst2, ActToggleMute);
	MuteButton = Mute;
	UCanvasPanelSlot* MuteSlot = RootCanvas->AddChildToCanvas(Mute);
	MuteSlot->SetAnchors(FAnchors(0.f, 0.f));
	MuteSlot->SetPosition(FVector2D(222.f, 36.f));
	MuteSlot->SetSize(FVector2D(210.f, 84.f));

	// ---- Luck (top-right, under the bar): the moon's favour. Combos raise it, relics spend it,
	// and it lights the candles. ----
	UOverlay* Luck = WidgetTree->ConstructWidget<UOverlay>();
	Luck->SetVisibility(ESlateVisibility::HitTestInvisible);
	LuckBg = MakePanel(Emerald, Emerald2, Rim, 250.f / 96.f, 0.45f, 0.2f);
	if (UOverlaySlot* BgSlot = Luck->AddChildToOverlay(LuckBg))
	{
		BgSlot->SetHorizontalAlignment(HAlign_Fill);
		BgSlot->SetVerticalAlignment(VAlign_Fill);
	}
	UHorizontalBox* LuckRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	LuckIcon = MakeIcon(IconMoon, LuckGreen, 60.f, 1.f, 0.4f);
	if (UHorizontalBoxSlot* IconSlot = LuckRow->AddChildToHorizontalBox(LuckIcon))
	{
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	}
	UVerticalBox* LuckColumn = WidgetTree->ConstructWidget<UVerticalBox>();
	LuckText = MakeText(TEXT("LUCK 20"), false, 32.f, FLinearColor(0.85f, 1.f, 0.85f), 4.f);
	LuckColumn->AddChildToVerticalBox(LuckText)->SetHorizontalAlignment(HAlign_Center);
	UOverlay* LuckBar = WidgetTree->ConstructWidget<UOverlay>();
	UImage* LuckTrack = MakePanel(Locked, Locked2, FLinearColor(0.25f, 0.22f, 0.3f), 140.f / 16.f, 0.5f);
	if (UOverlaySlot* TrackSlot = LuckBar->AddChildToOverlay(LuckTrack))
	{
		TrackSlot->SetHorizontalAlignment(HAlign_Fill);
		TrackSlot->SetVerticalAlignment(VAlign_Fill);
	}
	LuckFill = MakePanel(LuckGreen, Emerald2, PaleGold, 1.f, 0.5f, 0.5f);
	LuckFillBox = WidgetTree->ConstructWidget<USizeBox>();
	LuckFillBox->SetHeightOverride(16.f);
	LuckFillBox->SetWidthOverride(28.f);
	LuckFillBox->AddChild(LuckFill);
	if (UOverlaySlot* FillSlot = LuckBar->AddChildToOverlay(LuckFillBox))
	{
		FillSlot->SetHorizontalAlignment(HAlign_Left);
		FillSlot->SetVerticalAlignment(VAlign_Fill);
	}
	if (UVerticalBoxSlot* BarSlot = LuckColumn->AddChildToVerticalBox(Sized(LuckBar, FVector2D(140.f, 16.f))))
	{
		BarSlot->SetHorizontalAlignment(HAlign_Center);
		BarSlot->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
	}
	LuckRow->AddChildToHorizontalBox(LuckColumn)->SetVerticalAlignment(VAlign_Center);
	if (UOverlaySlot* RowSlot = Luck->AddChildToOverlay(LuckRow))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Center);
		RowSlot->SetVerticalAlignment(VAlign_Center);
		RowSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	}
	LuckBadge = Luck;
	Luck->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	UCanvasPanelSlot* LuckSlot = RootCanvas->AddChildToCanvas(Luck);
	LuckSlot->SetAnchors(FAnchors(1.f, 0.f));
	LuckSlot->SetAlignment(FVector2D(1.f, 0.f));
	LuckSlot->SetPosition(FVector2D(-34.f, 250.f));
	LuckSlot->SetSize(FVector2D(250.f, 96.f));

	// ---- Relic buttons (bottom corners) ----
	for (int32 RelicIndex = 0; RelicIndex < 2; ++RelicIndex)
	{
		const bool bHoly = RelicIndex == static_cast<int32>(ERelic::HolyLight);
		UOverlay* Face = WidgetTree->ConstructWidget<UOverlay>();
		UImage* Icon = MakeIcon(bHoly ? IconSun : IconReroll, bHoly ? Gold : Cyan, 118.f, 1.f, 0.5f);
		if (UOverlaySlot* IconSlot = Face->AddChildToOverlay(Icon))
		{
			IconSlot->SetHorizontalAlignment(HAlign_Center);
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}
		UButton* Button = MakeButton(Face, FVector2D(190.f, 190.f), bHoly ? FLinearColor(0.3f, 0.16f, 0.02f) : FLinearColor(0.02f, 0.14f, 0.3f),
			bHoly ? FLinearColor(0.08f, 0.03f, 0.005f) : FLinearColor(0.005f, 0.03f, 0.09f), bHoly ? ActHoly : ActReroll);

		// Count badge sits on the button's top corner.
		UOverlay* Holder = WidgetTree->ConstructWidget<UOverlay>();
		Holder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		Holder->AddChildToOverlay(Sized(Button, FVector2D(190.f, 190.f)));
		UOverlay* Badge = WidgetTree->ConstructWidget<UOverlay>();
		Badge->SetVisibility(ESlateVisibility::HitTestInvisible);
		UImage* BadgeBg = MakePanel(Ruby, Ruby2, PaleGold, 1.f, 0.5f);
		if (UOverlaySlot* BadgeBgSlot = Badge->AddChildToOverlay(BadgeBg))
		{
			BadgeBgSlot->SetHorizontalAlignment(HAlign_Fill);
			BadgeBgSlot->SetVerticalAlignment(VAlign_Fill);
		}
		UTextBlock* Count = MakeText(TEXT("1"), false, 34.f, FLinearColor::White, 3.f);
		if (UOverlaySlot* CountSlot = Badge->AddChildToOverlay(Count))
		{
			CountSlot->SetHorizontalAlignment(HAlign_Center);
			CountSlot->SetVerticalAlignment(VAlign_Center);
			CountSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
		}
		if (UOverlaySlot* BadgeSlot = Holder->AddChildToOverlay(Sized(Badge, FVector2D(76.f, 76.f))))
		{
			BadgeSlot->SetHorizontalAlignment(bHoly ? HAlign_Right : HAlign_Left);
			BadgeSlot->SetVerticalAlignment(VAlign_Top);
			BadgeSlot->SetPadding(bHoly ? FMargin(0.f, -8.f, -8.f, 0.f) : FMargin(-8.f, -8.f, 0.f, 0.f));
		}
		Holder->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));

		UCanvasPanelSlot* RelicSlot = RootCanvas->AddChildToCanvas(Holder);
		RelicSlot->SetAnchors(FAnchors(bHoly ? 0.f : 1.f, 1.f));
		RelicSlot->SetAlignment(FVector2D(bHoly ? 0.f : 1.f, 1.f));
		RelicSlot->SetPosition(FVector2D(bHoly ? 40.f : -40.f, -44.f));
		RelicSlot->SetAutoSize(true);

		RelicButtons.Add(Button);
		RelicIcons.Add(Icon);
		RelicCounts.Add(Count);
		RelicBadges.Add(Holder);
	}

	// ---- Trick-or-Treat packet (bottom-left, above Holy Light): appears when one is waiting ----
	{
		UOverlay* Face = WidgetTree->ConstructWidget<UOverlay>();
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		PacketIcon = MakeIcon(IconStar, Pumpkin, 74.f, 1.f, 0.8f);
		Column->AddChildToVerticalBox(PacketIcon)->SetHorizontalAlignment(HAlign_Center);
		Column->AddChildToVerticalBox(MakeText(TEXT("TRICK OR"), false, 28.f, FLinearColor(1.f, 0.85f, 0.6f), 3.f))->SetHorizontalAlignment(HAlign_Center);
		Column->AddChildToVerticalBox(MakeText(TEXT("TREAT?"), false, 34.f, FLinearColor(1.f, 0.85f, 0.6f), 3.f))->SetHorizontalAlignment(HAlign_Center);
		if (UOverlaySlot* ColumnSlot = Face->AddChildToOverlay(Column))
		{
			ColumnSlot->SetHorizontalAlignment(HAlign_Center);
			ColumnSlot->SetVerticalAlignment(VAlign_Center);
		}
		UButton* Button = MakeButton(Face, FVector2D(210.f, 210.f), Pumpkin * 0.55f, Pumpkin2, ActPacket);
		UWidget* Holder = Sized(Button, FVector2D(210.f, 210.f));
		Holder->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		Holder->SetVisibility(ESlateVisibility::Collapsed);
		PacketButton = Holder;
		UCanvasPanelSlot* PacketSlot = RootCanvas->AddChildToCanvas(Holder);
		PacketSlot->SetAnchors(FAnchors(0.f, 1.f));
		PacketSlot->SetAlignment(FVector2D(0.f, 1.f));
		PacketSlot->SetPosition(FVector2D(30.f, -270.f));
		PacketSlot->SetAutoSize(true);
	}

	// ---- Hint line (bottom centre, between the relics) ----
	HintText = MakeText(TEXT(""), false, 30.f, Lavender, 3.f);
	HintText->SetAutoWrapText(true);
	HintText->SetVisibility(ESlateVisibility::HitTestInvisible);
	HintSlot = RootCanvas->AddChildToCanvas(HintText);
	// Top-left, under the MENU pill, so it is never over the tray.
	HintText->SetJustification(ETextJustify::Left);
	HintSlot->SetAnchors(FAnchors(0.f, 0.f));
	HintSlot->SetAlignment(FVector2D(0.f, 0.f));
	HintSlot->SetPosition(FVector2D(34.f, 150.f));
	HintSlot->SetSize(FVector2D(480.f, 130.f));

	// ---- "HOLD" label, projected under the reserve slot each frame ----
	HoldLabel = MakeText(TEXT("HOLD"), true, 26.f, FLinearColor(0.75f, 0.55f, 1.f), 3.f);
	HoldLabel->SetVisibility(ESlateVisibility::HitTestInvisible);
	HoldLabel->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	UCanvasPanelSlot* HoldSlot = RootCanvas->AddChildToCanvas(HoldLabel);
	HoldSlot->SetAutoSize(true);
	HoldSlot->SetAlignment(FVector2D(0.5f, 0.f));

	// ---- Popups ----
	PopupLayer = WidgetTree->ConstructWidget<UCanvasPanel>();
	PopupLayer->SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanelSlot* PopupSlot = RootCanvas->AddChildToCanvas(PopupLayer);
	PopupSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	PopupSlot->SetOffsets(FMargin(0.f));

	// ---- Modal cards (menu, level intro, results) ----
	UOverlay* Cards = WidgetTree->ConstructWidget<UOverlay>();
	CardDim = WidgetTree->ConstructWidget<UImage>();
	CardDim->SetColorAndOpacity(FLinearColor(0.f, 0.f, 0.01f, 0.62f));
	if (UOverlaySlot* DimSlot = Cards->AddChildToOverlay(CardDim))
	{
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
	}

	UOverlay* Card = WidgetTree->ConstructWidget<UOverlay>();
	CardBg = MakePanel(PanelFill * 1.3f, PanelFill2, Rim, 0.7f, 0.07f, 0.35f);
	// Panel metrics are in units of the short side (the card's width), so the rim needs to be thinner than on bars.
	CardBg->GetDynamicMaterial()->SetScalarParameterValue(TEXT("RimWidth"), 0.028f);
	if (UOverlaySlot* BgSlot = Card->AddChildToOverlay(CardBg))
	{
		BgSlot->SetHorizontalAlignment(HAlign_Fill);
		BgSlot->SetVerticalAlignment(VAlign_Fill);
	}
	CardContent = WidgetTree->ConstructWidget<UVerticalBox>();
	if (UOverlaySlot* ContentSlot = Card->AddChildToOverlay(CardContent))
	{
		ContentSlot->SetHorizontalAlignment(HAlign_Fill);
		// The panel shader draws its frame and glow about 47 units inside the card, so the padding is that much deeper.
		ContentSlot->SetPadding(FMargin(100.f, 135.f, 100.f, 145.f));   // 740 units of the 940-wide card are usable
	}
	CardPanel = Sized(Card, FVector2D(940.f, 0.f));
	CardPanel->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	// The card shrinks (never grows) to fit whatever the screen leaves it, so a short landscape window still shows all of it.
	UScaleBox* CardFit = WidgetTree->ConstructWidget<UScaleBox>();
	CardFit->SetStretch(EStretch::ScaleToFit);
	CardFit->SetStretchDirection(EStretchDirection::DownOnly);
	CardFit->AddChild(CardPanel);
	if (UOverlaySlot* CardSlot = Cards->AddChildToOverlay(CardFit))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Fill);
		CardSlot->SetVerticalAlignment(VAlign_Fill);
		CardSlot->SetPadding(FMargin(24.f, 36.f));
	}

	CardLayer = Cards;
	CardLayer->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* CardsSlot = RootCanvas->AddChildToCanvas(Cards);
	CardsSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	CardsSlot->SetOffsets(FMargin(0.f));
}

// --- Cards ---------------------------------------------------------------------

void UPuzzleHUDWidget::ShowCard(EPuzzleCard Card)
{
	CurrentCard = Card;
	CardAge = 0.f;
	if (Card != EPuzzleCard::Trick)
	{
		WheelSegment = -1;
		WheelSpinner = nullptr;
	}
	if (Card == EPuzzleCard::None)
	{
		CardLayer->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	BuildCardContent(Card);
	CardLayer->SetVisibility(ESlateVisibility::Visible);
}

void UPuzzleHUDWidget::OnWindowModeChanged()
{
	if (CurrentCard == EPuzzleCard::Options)
	{
		RefreshCard();
	}
}

void UPuzzleHUDWidget::RefreshCard()
{
	if (CurrentCard != EPuzzleCard::None)
	{
		BuildCardContent(CurrentCard);
	}
}

void UPuzzleHUDWidget::BuildCardContent(EPuzzleCard Card)
{
	using namespace UIStyle;

	CardContent->ClearChildren();
	CardStars.Reset();
	// The event's end screen has no card: the whole screen goes black.
	const bool bEventEnd = Card == EPuzzleCard::EventEnd;
	CardBg->SetVisibility(bEventEnd ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	CardDim->SetColorAndOpacity(bEventEnd ? FLinearColor(0.f, 0.f, 0.f, 1.f) : FLinearColor(0.f, 0.f, 0.01f, 0.62f));

	const APuzzleGameMode* GameMode = GetGameMode();
	const UPuzzleManager* Rules = GameMode ? GameMode->PuzzleManager.Get() : nullptr;
	const UPuzzleSaveGame* Save = GameMode ? GameMode->SaveGame.Get() : nullptr;

	auto Add = [this](UWidget* Widget, float Top = 0.f, EHorizontalAlignment Align = HAlign_Center)
	{
		UVerticalBoxSlot* ContentSlot = CardContent->AddChildToVerticalBox(Widget);
		ContentSlot->SetHorizontalAlignment(Align);
		ContentSlot->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
		return ContentSlot;
	};
	auto Btn = [this](const FString& Label, const FVector2D& Size, const FLinearColor& Fill, const FLinearColor& Fill2, int32 Action, int32 Param = 0) -> UWidget*
	{
		return Sized(MakeTextButton(Label, Size, Fill, Fill2, Action, Param), Size);
	};
	auto ButtonRow = [this](UWidget* Left, UWidget* Right)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Row->AddChildToHorizontalBox(Left)->SetPadding(FMargin(14.f, 0.f));
		Row->AddChildToHorizontalBox(Right)->SetPadding(FMargin(14.f, 0.f));
		return Row;
	};
	switch (Card)
	{
	case EPuzzleCard::Tutorial:
		BuildTutorialPage();
		break;
	case EPuzzleCard::Menu:
	{
		Add(MakeText(TEXT("Wyrd"), true, 84.f, Gold, 6.f));
		Add(MakeText(TEXT("Hands"), true, 108.f, Gold, 7.f), -30.f);
		Add(MakeText(TEXT("Block Puzzle"), false, 38.f, Lavender, 3.f), -6.f);
		if (!PuzzleDemo::IsDemo())
		{
			const int32 RankPoints = Save ? PuzzleRank::Points(Save->RoutesCleared, Save->GamesPlayed) : 0;
			Add(MakeText(PuzzleRank::Name(PuzzleRank::RankOf(RankPoints)), false, 30.f, PaleGold, 3.f), 2.f);
		}

		if (PuzzleDemo::IsDemo())
		{
			// The demo: two buttons, Demo 1 (4x4, no bonus tiles, 4000) and Demo 2 (7x7, bonus tiles, 6000); the tutorial, options, exit.
			Add(Btn(TEXT("DEMO 1"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActPlayDemo, 1), 36.f);
			Add(Btn(TEXT("DEMO 2"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActPlayDemo, 2), 14.f);
			if (GameMode && GameMode->HasCampaign(1))
			{
				Add(Btn(TEXT("TUTORIAL"), FVector2D(520.f, 100.f), Emerald, Emerald2, ActArcade, 1), 22.f);
			}
			Add(Btn(TEXT("OPTIONS"), FVector2D(520.f, 100.f), Amethyst, Amethyst2, ActOptions), 14.f);
			Add(Btn(TEXT("EXIT"), FVector2D(520.f, 100.f), Ruby, Ruby2, ActExit), 14.f);
			break;
		}
		// The standalone riddle quiz button is hidden in every build (it was a test button; the riddles now come up in Expanded play).
		// The quiz itself (StartRiddleFromMenu, ActRiddleStart) stays in the code.
		// if (!PuzzleDemo::IsDemo())
		// {
		// 	Add(Btn(TEXT("RIDDLE"), FVector2D(560.f, 120.f), Amethyst, Amethyst2, ActRiddleStart), 24.f);
		// }
		Add(Btn(TEXT("PLAY"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActPlay), 24.f);
		const int32 Best = Save ? Save->BestScore : 0;
		Add(MakeText(Best > 0 ? FString::Printf(TEXT("best  %d"), Best) : TEXT("no best yet"), false, 30.f, PaleGold, 3.f), 2.f);
		float NextTop = 22.f;
		// The arcade campaign stays in the game, but its menu button is hidden for now (designer, 2026-10-27).
		constexpr bool bShowArcadeButton = false;
		if (bShowArcadeButton && GameMode && GameMode->HasCampaign(0))
		{
			Add(Btn(TEXT("ARCADE"), FVector2D(520.f, 100.f), Emerald, Emerald2, ActArcade, 0), NextTop);
			NextTop = 14.f;
		}
		if (GameMode && GameMode->HasCampaign(1))
		{
			Add(Btn(TEXT("TUTORIAL"), FVector2D(520.f, 100.f), Emerald, Emerald2, ActArcade, 1), NextTop);
			NextTop = 14.f;
		}
		if (GameMode && GameMode->IsPilotLadder() && GameMode->HasCampaign(2))
		{
			Add(Btn(TEXT("NIGHT WALK"), FVector2D(520.f, 100.f), Emerald, Emerald2, ActArcade, 2), NextTop);
			NextTop = 14.f;
		}
		// PLAY now offers the board sizes (the old SELECT COURSE list of 15 is not in the menu any more; its code stays).
		constexpr bool bShowCourseButton = false;
		if (bShowCourseButton)
		{
			Add(Btn(TEXT("SELECT COURSE"), FVector2D(520.f, 100.f), Amethyst, Amethyst2, ActCourses), NextTop);
		}
		Add(Btn(TEXT("OPTIONS"), FVector2D(520.f, 100.f), Amethyst, Amethyst2, ActOptions), 14.f);
		Add(Btn(TEXT("DEMO"), FVector2D(520.f, 100.f), Amethyst, Amethyst2, ActStartDemo), 14.f);
		// HOW TO PLAY is retired: the tutorial replaced the instruction pages. The pages (ShowTutorial / BuildTutorialPage) stay in the
		// code, unreachable, until they are deleted for good.
		// Add(Btn(TEXT("HOW TO PLAY"), FVector2D(520.f, 100.f), Amethyst, Amethyst2, ActHowTo), 14.f);
		Add(ButtonRow(Btn(TEXT("STATS"), FVector2D(232.f, 100.f), Amethyst, Amethyst2, ActStats),
			Btn(TEXT("ABOUT"), FVector2D(232.f, 100.f), Amethyst, Amethyst2, ActAbout)), 14.f);
		Add(Btn(TEXT("EXIT"), FVector2D(520.f, 100.f), Ruby, Ruby2, ActExit), 14.f);
		break;
	}
	case EPuzzleCard::Pause:
	{
		Add(MakeText(TEXT("Menu"), true, 84.f, Gold, 6.f));
		if (GameMode && GameMode->bAutoPlayEnabled)
		{
			Add(MakeText(TEXT("the computer is playing"), false, 32.f, Cyan, 3.f), 10.f);
			Add(Btn(TEXT("TAKE OVER"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActTakeOver), 40.f);
		}
		else
		{
			Add(Btn(TEXT("RESUME"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActResume), 40.f);
		}
		if (!PuzzleDemo::IsDemo())
		{
			// Start this board over, or read the rules and the records without losing the run.
			Add(Btn(TEXT("RESTART"), FVector2D(560.f, 100.f), Amethyst, Amethyst2, ActRetry), 18.f);
			// (HOW TO PLAY used to share this row with STATS: retired, see the main menu.)
			// Add(ButtonRow(Btn(TEXT("HOW TO PLAY"), FVector2D(262.f, 100.f), Amethyst, Amethyst2, ActHowTo),
			//	Btn(TEXT("STATS"), FVector2D(262.f, 100.f), Amethyst, Amethyst2, ActStats)), 14.f);
			Add(Btn(TEXT("STATS"), FVector2D(560.f, 100.f), Amethyst, Amethyst2, ActStats), 14.f);
		}
		Add(Btn(TEXT("MAIN MENU"), FVector2D(560.f, 100.f), Ruby, Ruby2, ActMenu), 14.f);
		break;
	}
	case EPuzzleCard::Stats:
	{
		Add(MakeText(TEXT("Stats"), true, 72.f, Gold, 6.f));
		Add(MakeText(TEXT("your best on each board"), false, 30.f, Lavender, 3.f), 6.f);
		{
			const int32 RankPoints = Save ? PuzzleRank::Points(Save->RoutesCleared, Save->GamesPlayed) : 0;
			const int32 ToNext = PuzzleRank::PointsToNext(RankPoints);
			Add(MakeText(FString::Printf(TEXT("rank  %s"), PuzzleRank::Name(PuzzleRank::RankOf(RankPoints))), false, 34.f, Cyan, 3.f), 10.f);
			Add(MakeText(ToNext > 0 ? FString::Printf(TEXT("next rank in %d points"), ToNext) : FString(TEXT("highest rank reached")), false, 28.f, Lavender, 3.f), 2.f);
		}
		static const TCHAR* const BoardNames[5] = { TEXT("TINY  4x4"), TEXT("SMALL  5x5"), TEXT("MEDIUM  6x6"), TEXT("BIG  7x7"), TEXT("LARGE  8x8") };
		const AGridManager* Board = GameMode ? GameMode->GridManager.Get() : nullptr;
		for (int32 Step = 0; Step < 5; ++Step)
		{
			const int32 Side = 4 + Step;
			const int32* Found = Save ? Save->BestByBoard.Find(Side * 10 + Side) : nullptr;
			const int32 Best = Found ? *Found : 0;
			const bool bHere = Board && Board->GridWidth == Side && Board->GridHeight == Side;
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
			Row->AddChildToHorizontalBox(Sized(MakeText(BoardNames[Step], false, 32.f, bHere ? Gold : PaleGold, 3.f), FVector2D(340.f, 44.f)));
			// Score and medal in one 250-wide column: "99999  Silver" is 13 characters, about 218 at size 28.
			const FString Medal = PuzzleRank::Medal(Best);
			UTextBlock* Value = MakeText(Best > 0 ? FString::Printf(TEXT("%d  %s"), Best, *Medal).TrimEnd() : TEXT("not played"), false, 28.f, Best > 0 ? Gold : Lavender, 3.f);
			Value->SetJustification(ETextJustify::Right);
			Row->AddChildToHorizontalBox(Sized(Value, FVector2D(250.f, 44.f)));
			Add(Row, Step == 0 ? 24.f : 6.f);
		}
		const int32 Games = Save ? Save->GamesPlayed : 0;
		const int32 Longest = Save ? Save->LongestRoute : 0;
		const int32 Routes = Save ? Save->RoutesCleared : 0;
		Add(MakeText(FString::Printf(TEXT("games finished  %d"), Games), false, 32.f, Lavender, 3.f), 26.f);
		Add(MakeText(Longest > 0 ? FString::Printf(TEXT("longest route  %d tiles"), Longest) : TEXT("longest route  none yet"), false, 32.f, Lavender, 3.f), 6.f);
		Add(MakeText(FString::Printf(TEXT("routes cleared  %d"), Routes), false, 32.f, Lavender, 3.f), 6.f);
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActOpenCard, static_cast<int32>(SubCardReturn)), 34.f);
		break;
	}
	case EPuzzleCard::About:
	{
		Add(MakeText(TEXT("About"), true, 72.f, Gold, 6.f));
		Add(MakeText(TEXT("Wyrd Hands: Block Puzzle"), false, 34.f, PaleGold, 3.f), 10.f);
		FString Version;
		GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Version, GGameIni);
		if (Version.IsEmpty())
		{
			Version = TEXT("1.0");
		}
		Add(MakeText(FString::Printf(TEXT("version  %s"), *Version), false, 28.f, Lavender, 3.f), 4.f);
		Add(MakeText(TEXT("by Oakwyrd Tales"), false, 30.f, Cyan, 3.f), 4.f);
		UTextBlock* Body = MakeText(
			TEXT("Made with Unreal Engine 5.8. The fonts are Cinzel Decorative and Lilita One (SIL Open Font License). ")
			TEXT("The game's own code and art are CC0; the third-party parts keep their licences, listed in README.md.\n\n")
			TEXT("Your scores and settings are saved on this device only."), false, 28.f, FLinearColor(0.9f, 0.86f, 1.f), 3.f);
		Body->SetAutoWrapText(true);
		Add(Sized(Body, FVector2D(BodyWrapWidth, 0.f)), 24.f);
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActOpenCard, static_cast<int32>(SubCardReturn)), 34.f);
		break;
	}
	case EPuzzleCard::Levels:
	{
		const int32 Total = GameMode ? FMath::Max(GameMode->GetCampaignStepCount(2), 1) : 12;
		const int32 Progress = (Save && GameMode) ? FMath::Clamp(Save->PilotProgress, 0, Total) : 0;
		Add(MakeText(TEXT("Night Walk"), true, 72.f, Gold, 6.f));
		Add(MakeText(TEXT("the pilot ladder"), false, 30.f, Lavender, 3.f), 6.f);
		// Rows of 4 buttons of 150 plus 2 x 5 padding = 640, well inside the 830 between the frame lines.
		// Levels 1-8 are The Threshold, 9-12 The Churchyard, and a 13th (or more) is the boss row, The Gravedigger.
		const int32 Rows = (Total + 3) / 4;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const bool bBossRow = Row == 3;
			if (Row == 0 || Row == 2 || bBossRow)
			{
				// 13 to 15 characters at size 28 are about 230 wide.
				Add(MakeText(Row == 0 ? TEXT("The Threshold") : (bBossRow ? TEXT("The Gravedigger") : TEXT("The Churchyard")), false, 28.f, bBossRow ? Danger : PaleGold, 3.f), Row == 0 ? 24.f : 22.f);
			}
			UHorizontalBox* RowBox = WidgetTree->ConstructWidget<UHorizontalBox>();
			for (int32 Col = 0; Col < 4; ++Col)
			{
				const int32 Level = Row * 4 + Col;
				if (Level >= Total)
				{
					break;
				}
				const bool bLocked = Level > Progress;
				const bool bBeaten = Level < Progress;
				const bool bBoss = bBossRow;
				// Beaten: green. The next one: orange. Locked: dim purple and no action. The boss row is ruby instead of orange.
				const FLinearColor Fill = bBeaten ? Emerald : (bLocked ? Amethyst * 0.3f : (bBoss ? Ruby : Pumpkin * 0.55f));
				const FLinearColor Fill2 = bBeaten ? Emerald2 : (bLocked ? Amethyst2 * 0.3f : (bBoss ? Ruby2 : Pumpkin2));
				UWidget* Button = Btn(FString::Printf(TEXT("%d"), Level + 1), FVector2D(150.f, 100.f), Fill, Fill2, ActLevel, bLocked ? -1 : Level);
				RowBox->AddChildToHorizontalBox(Button)->SetPadding(FMargin(5.f, 0.f));
			}
			Add(RowBox, 10.f);
		}
		Add(MakeText(FString::Printf(TEXT("%d of %d beaten"), Progress, Total), false, 28.f, Cyan, 3.f), 18.f);
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActMenu), 28.f);
		break;
	}
	case EPuzzleCard::PlaySizes:
	{
		Add(MakeText(TEXT("Play"), true, 84.f, Gold, 6.f));
		Add(MakeText(TEXT("choose the board"), false, 32.f, Lavender, 3.f), 6.f);
		static const TCHAR* const SizeNames[5] = { TEXT("TINY"), TEXT("SMALL"), TEXT("MEDIUM"), TEXT("BIG"), TEXT("LARGE") };
		for (int32 Step = 0; Step < 5; ++Step)
		{
			const int32 Size = 4 + Step;
			Add(Btn(FString::Printf(TEXT("%s  %dx%d"), SizeNames[Step], Size, Size), FVector2D(520.f, 100.f), Emerald, Emerald2, ActPlaySize, Size), Step == 0 ? 26.f : 12.f);
		}
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 100.f), Amethyst, Amethyst2, ActMenu), 30.f);
		break;
	}
	case EPuzzleCard::Courses:
	{
		Add(MakeText(TEXT("Select course"), true, 52.f, Gold, 5.f));
		Add(MakeText(TEXT("board width x height"), false, 30.f, Lavender, 3.f), 6.f);
		const AGridManager* Board = GameMode ? GameMode->GridManager.Get() : nullptr;
		static const int32 Courses[15][2] = {
			{4, 4}, {4, 5}, {4, 6}, {4, 7}, {4, 8},
			{5, 5}, {5, 6}, {5, 7}, {5, 8}, {6, 6},
			{6, 7}, {6, 8}, {7, 7}, {7, 8}, {8, 8} };
		for (int32 Row = 0; Row < 3; ++Row)
		{
			UHorizontalBox* RowBox = WidgetTree->ConstructWidget<UHorizontalBox>();
			for (int32 Col = 0; Col < 5; ++Col)
			{
				const int32 W = Courses[Row * 5 + Col][0];
				const int32 H = Courses[Row * 5 + Col][1];
				const bool bCurrent = Board && Board->GridWidth == W && Board->GridHeight == H;
				UWidget* Button = Btn(FString::Printf(TEXT("%dx%d"), W, H), FVector2D(128.f, 104.f), bCurrent ? Emerald : Amethyst, bCurrent ? Emerald2 : Amethyst2, ActCourse, W * 10 + H);
				RowBox->AddChildToHorizontalBox(Button)->SetPadding(FMargin(5.f, 0.f));
			}
			Add(RowBox, Row == 0 ? 30.f : 14.f);
		}
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActMenu), 40.f);
		break;
	}
	case EPuzzleCard::Options:
	{
		const bool bRelics = Rules && Rules->bRelicsEnabled;
		const bool bBonus = Rules && Rules->bBonusTilesEnabled;
		Add(MakeText(TEXT("Options"), true, 64.f, Gold, 5.f));
		if (!PuzzleDemo::IsDemo())
		{
			Add(Btn(FString::Printf(TEXT("EXPANDED  %s"), bRelics ? TEXT("ON") : TEXT("OFF")), FVector2D(620.f, 120.f), bRelics ? Emerald : Ruby, bRelics ? Emerald2 : Ruby2, ActToggleRelics), 40.f);
			Add(MakeText(TEXT("combos, relics, luck and riddles"), false, 28.f, Lavender, 3.f), 6.f);
			Add(Btn(FString::Printf(TEXT("BONUS TILES  %s"), bBonus ? TEXT("ON") : TEXT("OFF")), FVector2D(620.f, 120.f), bBonus ? Emerald : Ruby, bBonus ? Emerald2 : Ruby2, ActToggleBonus), 30.f);
			Add(MakeText(TEXT("special tiles worth extra points"), false, 28.f, Lavender, 3.f), 6.f);
		}
		// Graphics (a PC; a phone or tablet is always Low) and the window mode (PC only), side by side to keep the card short.
		{
			const bool bLow = GameMode && GameMode->IsLowGraphics();
			const bool bFull = GameMode && GameMode->IsFullscreen();
			UWidget* GraphicsButton = Btn(FString::Printf(TEXT("GRAPHICS %s"), bLow ? TEXT("LOW") : TEXT("HIGH")), FVector2D(316.f, 80.f), bLow ? Ruby : Emerald, bLow ? Ruby2 : Emerald2, ActToggleGraphics);
			UWidget* ScreenButton = Btn(bFull ? TEXT("FULLSCREEN") : TEXT("WINDOWED"), FVector2D(316.f, 80.f), bFull ? Emerald : Amethyst, bFull ? Emerald2 : Amethyst2, ActToggleScreen);
#if PLATFORM_IOS || PLATFORM_ANDROID
			const bool bPortraitNow = GameMode && GameMode->IsPortrait();
			Add(Btn(bPortraitNow ? TEXT("PORTRAIT") : TEXT("LANDSCAPE"), FVector2D(400.f, 84.f), Amethyst, Amethyst2, ActToggleOrientation), 28.f);
			Add(MakeText(TEXT("graphics are always low on this device"), false, 24.f, Lavender, 3.f), 4.f);
			(void)GraphicsButton; (void)ScreenButton;
#else
			Add(ButtonRow(GraphicsButton, ScreenButton), 28.f);
#endif
		}
		// The Theme option: AUTO (the event's theme during an event, Desk otherwise), DESK (Desk, except in the event run) and
		// HALLOWEEN (a choice once five successes of the event have unlocked it). Each press goes to the next; the map reloads when
		// the theme changes. Not in the demo.
		if (!PuzzleDemo::IsDemo())
		{
			const int32 Mode = Save ? Save->ThemeMode : 0;
			const TCHAR* ModeName = Mode == 1 ? TEXT("DESK") : (Mode == 2 ? TEXT("HALLOWEEN") : TEXT("AUTO"));
			Add(Btn(FString::Printf(TEXT("THEME  %s"), ModeName), FVector2D(440.f, 84.f), Mode == 2 ? Ruby : (Mode == 1 ? Amethyst : Emerald), Mode == 2 ? Ruby2 : (Mode == 1 ? Amethyst2 : Emerald2), ActToggleLook), 20.f);
		}
		auto VolumeSlider = [this](float Value, bool bMusic) -> UWidget*
		{
			USlider* Slider = WidgetTree->ConstructWidget<USlider>();
			Slider->SetValue(Value);
			Slider->SetStepSize(0.01f);
			// A fat bar and a big gold knob: easy to grab with a thumb.
			const FSlateRoundedBoxBrush Bar(FLinearColor(0.34f, 0.2f, 0.62f), 10.f, FVector2f(64.f, 20.f));
			const FSlateRoundedBoxBrush BarLit(FLinearColor(0.45f, 0.28f, 0.78f), 10.f, FVector2f(64.f, 20.f));
			const FSlateRoundedBoxBrush Knob(Gold, 23.f, FVector2f(46.f, 46.f));
			const FSlateRoundedBoxBrush KnobLit(PaleGold, 25.f, FVector2f(50.f, 50.f));
			Slider->SetSliderBarColor(FLinearColor::White);
			Slider->SetSliderHandleColor(FLinearColor::White);
			FSliderStyle Style = Slider->GetWidgetStyle();
			Style.SetBarThickness(20.f);
			Style.SetNormalBarImage(Bar);
			Style.SetHoveredBarImage(BarLit);
			Style.SetDisabledBarImage(Bar);
			Style.SetNormalThumbImage(Knob);
			Style.SetHoveredThumbImage(KnobLit);
			Style.SetDisabledThumbImage(Knob);
			Slider->SetWidgetStyle(Style);
			if (bMusic)
			{
				Slider->OnValueChanged.AddDynamic(this, &UPuzzleHUDWidget::OnMusicVolumeChanged);
			}
			else
			{
				Slider->OnValueChanged.AddDynamic(this, &UPuzzleHUDWidget::OnSfxVolumeChanged);
				Slider->OnMouseCaptureEnd.AddDynamic(this, &UPuzzleHUDWidget::OnSfxVolumeReleased);
			}
			return Sized(Slider, FVector2D(520.f, 64.f));
		};
		Add(MakeText(TEXT("MUSIC"), true, 40.f, PaleGold, 4.f), 34.f);
		Add(VolumeSlider(GameMode ? GameMode->MusicVolume : 0.7f, true), 6.f);
		Add(MakeText(TEXT("SOUND EFFECTS"), true, 40.f, PaleGold, 4.f), 18.f);
		Add(VolumeSlider(GameMode ? GameMode->SfxVolume : 0.8f, false), 6.f);
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActMenu), 40.f);
		break;
	}
	case EPuzzleCard::ArcadeMenu:
	{
		const int32 Progress = GameMode ? GameMode->GetArcadeProgress() : 0;
		const int32 Count = GameMode ? GameMode->GetArcadeCount() : 0;
		const FArcadeCampaign* Camp = GameMode ? GameMode->GetArcadeCampaign() : nullptr;
		const bool bTutorial = GameMode && GameMode->GetCampaignKind() == 1;
		Add(MakeText(bTutorial ? TEXT("Tutorial") : TEXT("Arcade"), true, 84.f, Gold, 6.f));
		if (Camp && !Camp->CampaignName.IsEmpty() && Camp->CampaignName != TEXT("Arcade") && Camp->CampaignName != TEXT("Tutorial"))
		{
			Add(MakeText(Camp->CampaignName, false, 32.f, Lavender, 3.f, true), 4.f);
		}
		Add(MakeText(FString::Printf(TEXT("%d of %d %s beaten"), Progress, Count, bTutorial ? TEXT("steps") : TEXT("challenges")), false, 30.f, Cyan, 3.f), 12.f);
		if (Progress < Count)
		{
			Add(Btn(FString::Printf(TEXT("CONTINUE  %d"), Progress + 1), FVector2D(560.f, 136.f), Emerald, Emerald2, ActArcadeStart, Progress), 36.f);
			Add(Btn(TEXT("START OVER"), FVector2D(560.f, 116.f), Amethyst, Amethyst2, ActArcadeStart, 0), 20.f);
		}
		else
		{
			Add(Btn(TEXT("PLAY AGAIN"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActArcadeStart, 0), 36.f);
		}
		Add(Btn(TEXT("BACK"), FVector2D(380.f, 110.f), Amethyst, Amethyst2, ActMenu), 24.f);
		break;
	}
	case EPuzzleCard::ArcadeIntro:
	case EPuzzleCard::ArcadeOutro:
	case EPuzzleCard::ArcadeFail:
	case EPuzzleCard::ArcadeDone:
	{
		const FArcadeChallenge* Challenge = GameMode ? GameMode->GetArcadeChallenge() : nullptr;
		const FArcadeCampaign* Camp = GameMode ? GameMode->GetArcadeCampaign() : nullptr;
		const bool bTutorial = GameMode && GameMode->GetCampaignKind() == 1;
		const int32 Index = GameMode ? GameMode->GetArcadeIndex() : 0;
		const int32 Count = GameMode ? GameMode->GetArcadeCount() : 0;
		auto Body = [&](const FString& Text, float Size, const FLinearColor& Color, float Top)
		{
			UTextBlock* Block = MakeText(Text, false, Size, Color, 3.f);
			Block->SetAutoWrapText(true);
			// Wrapped text is drawn a little wider than the box it wraps to, so the box is narrower than the space inside the frame.
			Add(Sized(Block, FVector2D(BodyWrapWidth, 0.f)), Top, HAlign_Center);
		};
		if (Card == EPuzzleCard::ArcadeDone)
		{
			Add(MakeText(GameMode && GameMode->GetCampaignKind() == 2 ? TEXT("Night Walk") : (bTutorial ? TEXT("Tutorial") : TEXT("Arcade")), true, 72.f, Gold, 6.f));
			Add(MakeText(TEXT("COMPLETE"), true, 72.f, Gold, 6.f), -6.f);
			if (Camp && !Camp->FinaleText.IsEmpty())
			{
				Body(Camp->FinaleText, 30.f, FLinearColor(0.9f, 0.86f, 1.f), 30.f);
			}
			Add(Btn(TEXT("MENU"), FVector2D(380.f, 124.f), Amethyst, Amethyst2, ActMenu), 40.f);
			break;
		}
		const FString Title = Challenge ? Challenge->Title : FString();
		if (Card == EPuzzleCard::ArcadeIntro)
		{
			Add(MakeText(FString::Printf(TEXT("%s  %d / %d"), bTutorial ? TEXT("STEP") : (GameMode && GameMode->GetCampaignKind() == 2 ? TEXT("LEVEL") : TEXT("CHALLENGE")), Index + 1, Count), false, 28.f, Lavender, 3.f));
			Add(MakeText(Title, true, Title.Len() > 14 ? 52.f : 68.f, Gold, 6.f), 6.f);
			if (Challenge)
			{
				// The rules in a few lines: goal, clock, board, relics and bonus tiles.
				TArray<FString> Relics, Bonus;
				if (Challenge->bHolyLight) { Relics.Add(FString::Printf(TEXT("Holy Light x%d"), Challenge->HolyLightCharges)); }
				if (Challenge->bReroll) { Relics.Add(FString::Printf(TEXT("Reroll x%d"), Challenge->RerollCharges)); }
				if (Challenge->bPumpkin) { Bonus.Add(PuzzleStyle::HandTiles() ? TEXT("pumpkin") : TEXT("plain tile")); }
				if (Challenge->bOutgoingBottle) { Bonus.Add(PuzzleStyle::HandTiles() ? TEXT("full potion") : TEXT("diamond")); }
				if (Challenge->bIncomingBottle) { Bonus.Add(PuzzleStyle::HandTiles() ? TEXT("empty potion") : TEXT("ring")); }
				const int32 Seconds = Challenge->TimeLimitSeconds;
				TArray<FString> RuleLines;
				if (Challenge->TargetScore > 0)
				{
					RuleLines.Add(FString::Printf(TEXT("Reach  %d  points"), Challenge->TargetScore));
				}
				if (Challenge->GoalRoutes > 0)
				{
					RuleLines.Add(FString::Printf(TEXT("Clear  %d  route%s"), Challenge->GoalRoutes, Challenge->GoalRoutes == 1 ? TEXT("") : TEXT("s")));
				}
				if (Challenge->bClearBuckets)
				{
					RuleLines.Add(TEXT("Use every piece you are dealt"));
				}
				RuleLines.Add(Seconds > 0 ? FString::Printf(TEXT("Time limit  %d:%02d"), Seconds / 60, Seconds % 60) : FString(TEXT("No time limit")));
				RuleLines.Add(FString::Printf(TEXT("Board  %dx%d"), Challenge->GridWidth, Challenge->GridHeight));
				if (!Challenge->bHoldSlot)
				{
					RuleLines.Add(TEXT("No hold slot"));
				}
				if (Relics.Num() > 0)
				{
					RuleLines.Add(FString::Printf(TEXT("Relics:  %s"), *FString::Join(Relics, TEXT(", "))));
				}
				if (Bonus.Num() > 0)
				{
					RuleLines.Add(FString::Printf(TEXT("Bonus tiles:  %s"), *FString::Join(Bonus, TEXT(", "))));
				}
				Body(FString::Join(RuleLines, TEXT("\n")), 30.f, Cyan, 22.f);
				if (!Challenge->IntroText.IsEmpty())
				{
					Body(Challenge->IntroText, 30.f, FLinearColor(0.9f, 0.86f, 1.f), 26.f);
				}
			}
			Add(Btn(TEXT("START"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActArcadeBegin), 36.f);
		}
		else if (Card == EPuzzleCard::ArcadeOutro)
		{
			const bool bLast = Index + 1 >= Count;
			Add(MakeText(TEXT("COMPLETE!"), true, 72.f, Gold, 6.f));
			Add(MakeText(Title, false, 38.f, PaleGold, 4.f, true), 4.f);
			Body(FString::Printf(TEXT("score  %d"), GameMode && GameMode->PuzzleManager ? GameMode->PuzzleManager->Score : 0), 30.f, Cyan, 10.f);
			if (Challenge && !Challenge->OutroText.IsEmpty())
			{
				Body(Challenge->OutroText, 30.f, FLinearColor(0.9f, 0.86f, 1.f), 26.f);
			}
			Add(Btn(bLast ? TEXT("FINISH") : TEXT("NEXT"), FVector2D(560.f, 136.f), Emerald, Emerald2, ActArcadeNext), 36.f);
		}
		else
		{
			Add(MakeText(TEXT("FAILED"), true, 72.f, FLinearColor(1.f, 0.25f, 0.3f), 6.f));
			Add(MakeText(Title, false, 38.f, PaleGold, 4.f, true), 4.f);
			Body(GameMode ? GameMode->ArcadeFailReason : FString(), 34.f, Lavender, 14.f);
			// How far the player got on each goal the step sets.
			if (!Challenge || Challenge->TargetScore > 0)
			{
				Body(FString::Printf(TEXT("score  %d / %d"), GameMode && GameMode->PuzzleManager ? GameMode->PuzzleManager->Score : 0, Challenge ? Challenge->TargetScore : 0), 30.f, Cyan, 10.f);
			}
			if (Challenge && Challenge->GoalRoutes > 0)
			{
				Body(FString::Printf(TEXT("routes  %d / %d"), FMath::Min(GameMode && GameMode->PuzzleManager ? GameMode->PuzzleManager->RoutesCleared : 0, Challenge->GoalRoutes), Challenge->GoalRoutes), 30.f, Cyan, 10.f);
			}
			Add(ButtonRow(Sized(MakeTextButton(TEXT("MENU"), FVector2D(280.f, 124.f), Amethyst, Amethyst2, ActMenu), FVector2D(280.f, 124.f)),
				Sized(MakeTextButton(TEXT("RETRY"), FVector2D(380.f, 124.f), Emerald, Emerald2, ActArcadeRetry), FVector2D(380.f, 124.f))), 40.f);
		}
		break;
	}
	case EPuzzleCard::Packet:
	{
		Add(MakeText(TEXT("Trick or"), true, 64.f, Pumpkin, 6.f));
		Add(MakeText(TEXT("Treat?"), true, 96.f, Gold, 7.f), -20.f);
		Add(MakeText(TEXT("someone is knocking at the door..."), false, 32.f, Lavender, 3.f), 4.f);
		{
			UHorizontalBox* Doors = WidgetTree->ConstructWidget<UHorizontalBox>();
			const FVector2D DoorSize(222.f, 134.f);   // three doors + padding stay between the card's frame lines
			Doors->AddChildToHorizontalBox(Btn(TEXT("TREAT"), DoorSize, Emerald, Emerald2, ActTreat))->SetPadding(FMargin(6.f, 0.f));
			Doors->AddChildToHorizontalBox(Btn(TEXT("TRICK"), DoorSize, Ruby, Ruby2, ActTrick))->SetPadding(FMargin(6.f, 0.f));
			Add(Doors, 40.f);
		}
		UTextBlock* Explain = MakeText(TEXT("treat: buy luck, a tile or a relic\ntrick: spin the wheel of fortunes\nriddle: answer a tale of the dark for luck"), false, 26.f, FLinearColor(0.9f, 0.86f, 1.f), 3.f);
		Explain->SetJustification(ETextJustify::Center);
		Add(Explain, 16.f);
		Add(Btn(TEXT("LATER"), FVector2D(300.f, 96.f), Amethyst, Amethyst2, ActPacketLater), 30.f);
		break;
	}
	case EPuzzleCard::Treat:
	{
		Add(MakeText(TEXT("Treat!"), true, 72.f, Gold, 6.f));
		const TArray<FTreatOffer>& Offers = UTrickOrTreat::Offers();
		for (int32 Index = 0; Index < Offers.Num(); ++Index)
		{
			const FTreatOffer& Offer = Offers[Index];
			if (Index == 0 || Offer.bBundle != Offers[Index - 1].bBundle)
			{
				Add(MakeText(Offer.bBundle ? TEXT("HALLOWEEN BUNDLES") : TEXT("SINGLE TREATS"), true, 30.f, Offer.bBundle ? Pumpkin : Lavender, 3.f), Index == 0 ? 18.f : 22.f);
			}
			UOverlay* Face = WidgetTree->ConstructWidget<UOverlay>();
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
			UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>();
			// The name and the description shrink to fit the pill beside the price (the long bundles used to run into the price and the rim).
			const bool bTwoLines = Offer.Detail.Len() > 38;   // a long list goes on two lines, so the name and the list are set smaller to fit the pill
			Words->AddChildToVerticalBox(MakeText(Offer.Title, false, bTwoLines ? 26.f : 31.f, FLinearColor::White, 4.f, true, 330.f));
			// A long list is broken once, at the comma nearest its middle, so it sits on two lines inside the pill.
			FString DetailLine = Offer.Detail;
			if (bTwoLines)
			{
				int32 Best = INDEX_NONE;
				for (int32 At = 0; At < DetailLine.Len() - 1; ++At)
				{
					if (DetailLine[At] == TEXT(',') && (Best == INDEX_NONE || FMath::Abs(At - DetailLine.Len() / 2) < FMath::Abs(Best - DetailLine.Len() / 2)))
					{
						Best = At;
					}
				}
				if (Best != INDEX_NONE)
				{
					DetailLine = DetailLine.Left(Best + 1) + TEXT("\n") + DetailLine.Mid(Best + 2);
				}
			}
			UTextBlock* DetailText = MakeText(DetailLine, false, bTwoLines ? 17.f : 20.f, FLinearColor(0.85f, 1.f, 0.85f), 3.f);
			Words->AddChildToVerticalBox(DetailText);
			UHorizontalBoxSlot* WordsSlot = Row->AddChildToHorizontalBox(Words);
			WordsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			WordsSlot->SetPadding(FMargin(0.f, 0.f, 22.f, 0.f));
			WordsSlot->SetVerticalAlignment(VAlign_Center);
			Row->AddChildToHorizontalBox(MakeText(Offer.Price, false, 38.f, PaleGold, 4.f))->SetVerticalAlignment(VAlign_Center);
			if (UOverlaySlot* RowSlot = Face->AddChildToOverlay(Row))
			{
				RowSlot->SetHorizontalAlignment(HAlign_Fill);
				RowSlot->SetVerticalAlignment(VAlign_Center);
				RowSlot->SetPadding(FMargin(40.f, 0.f, 40.f, 6.f));
			}
			const FVector2D Size(740.f, bTwoLines ? 122.f : 102.f);
			Add(Sized(MakeButton(Face, Size, Offer.bBundle ? Pumpkin * 0.5f : Emerald, Offer.bBundle ? Pumpkin2 : Emerald2, ActBuyTreat, Index), Size), 8.f);
		}
		if (GameMode && GameMode->TrickOrTreat && GameMode->TrickOrTreat->IsTestStore())
		{
			Add(MakeText(TEXT("test store: no money is taken"), false, 26.f, Lavender, 3.f), 14.f);
		}
		Add(Btn(TEXT("BACK"), FVector2D(300.f, 96.f), Amethyst, Amethyst2, ActPacket), 22.f);
		break;
	}
	case EPuzzleCard::EventEnd:
	{
		const bool bSuccess = bEventEndSuccess;
		Add(MakeText(bSuccess ? TEXT("Success!") : TEXT("Game over"), true, 96.f, bSuccess ? Gold : Danger, 7.f));
		Add(MakeText(bSuccess ? TEXT("five treats") : TEXT("five tricks"), false, 40.f, bSuccess ? LuckGreen : Lavender, 4.f), 18.f);
		Add(MakeText(TEXT("click or touch the screen to go back"), false, 32.f, PaleGold, 3.f), 60.f);
		break;
	}
	case EPuzzleCard::Riddle:
	{
		const UHalloweenEvent* Event = GameMode ? GameMode->HalloweenEvent.Get() : nullptr;
		const TArray<FPuzzleRiddle>& Riddles = PuzzleRiddles();
		if (!Event || !Riddles.IsValidIndex(Event->GetRiddle()))
		{
			break;
		}
		const FPuzzleRiddle& Riddle = Riddles[Event->GetRiddle()];
		const int32 Chosen = Event->GetChosenPosition();
		const int32 Right = Event->RightPosition();
		Add(MakeText(Riddle.Topic, false, 26.f, Pumpkin, 3.f));
		Add(MakeText(TEXT("Riddle"), true, 64.f, Gold, 6.f), -2.f);
		UTextBlock* Question = MakeText(Riddle.Question, false, 34.f, FLinearColor::White, 3.f);
		Question->SetAutoWrapText(true);
		Question->SetJustification(ETextJustify::Center);
		Add(Question, 10.f, HAlign_Fill)->SetPadding(FMargin(40.f, 10.f, 40.f, 0.f));
		const FVector2D AnswerSize(700.f, 84.f);
		for (int32 Position = 0; Position < 4; ++Position)
		{
			// Before the answer every door looks the same; after it the right one is lit green and a wrong pick red.
			FLinearColor Fill = Amethyst, Fill2 = Amethyst2;
			if (Chosen >= 0)
			{
				if (Position == Right) { Fill = Emerald; Fill2 = Emerald2; }
				else if (Position == Chosen) { Fill = Ruby; Fill2 = Ruby2; }
				else { Fill = Amethyst * 0.45f; Fill2 = Amethyst2 * 0.45f; }
			}
			Add(Btn(Riddle.Answers[Event->AnswerAt(Position)], AnswerSize, Fill, Fill2, ActAnswer, Position), Position == 0 ? 22.f : 10.f);
		}
		if (Chosen >= 0)
		{
			const bool bWasRight = Chosen == Right;
			if (GameMode && GameMode->bExpandedRiddle)
			{
				// Expanded play (not the event): a right answer gives luck, a wrong one nothing.
				Add(MakeText(bWasRight ? FString::Printf(TEXT("Correct!  +%d luck"), APuzzleGameMode::ExpandedRiddleLuck) : FString(TEXT("Not quite")), true, 64.f, bWasRight ? LuckGreen : Danger, 6.f), 14.f);
			}
			else
			{
				Add(MakeText(bWasRight ? TEXT("Treat!") : TEXT("Trick!"), true, 72.f, bWasRight ? LuckGreen : Danger, 6.f), 14.f);
			}
			UTextBlock* Lore = MakeText(Riddle.Lore, false, 28.f, PaleGold, 3.f);
			Lore->SetAutoWrapText(true);
			Lore->SetJustification(ETextJustify::Center);
			Add(Lore, 8.f, HAlign_Fill)->SetPadding(FMargin(40.f, 8.f, 40.f, 0.f));
			Add(Btn(TEXT("CONTINUE"), FVector2D(340.f, 96.f), Emerald, Emerald2, ActRiddleDone), 20.f);
		}
		break;
	}
	case EPuzzleCard::Trick:
	{
		Add(MakeText(TEXT("Trick!"), true, 84.f, FLinearColor(1.f, 0.3f, 0.25f), 6.f));

		// The wheel: a round panel, eight fortunes round its rim (good in green, bad in red) and spokes between
		// them. It turns as one; the pointer above it stays put.
		UOverlay* Wheel = WidgetTree->ConstructWidget<UOverlay>();
		UImage* Disc = MakePanel(PanelFill * 1.8f, PanelFill2, Rim, 1.f, 0.5f, 0.45f);
		if (UOverlaySlot* DiscSlot = Wheel->AddChildToOverlay(Disc))
		{
			DiscSlot->SetHorizontalAlignment(HAlign_Fill);
			DiscSlot->SetVerticalAlignment(VAlign_Fill);
		}
		UCanvasPanel* WheelFace = WidgetTree->ConstructWidget<UCanvasPanel>();
		if (UOverlaySlot* FaceSlot = Wheel->AddChildToOverlay(WheelFace))
		{
			FaceSlot->SetHorizontalAlignment(HAlign_Fill);
			FaceSlot->SetVerticalAlignment(VAlign_Fill);
		}
		for (int32 Segment = 0; Segment < UTrickOrTreat::SegmentCount; ++Segment)
		{
			const float Angle = 360.f / UTrickOrTreat::SegmentCount * Segment;
			UImage* Spoke = MakePanel(Rim, Rim * 0.4f, Rim, 0.05f, 0.5f, 0.3f);
			UCanvasPanelSlot* SpokeSlot = WheelFace->AddChildToCanvas(Spoke);
			SpokeSlot->SetAnchors(FAnchors(0.5f, 0.5f));
			SpokeSlot->SetAlignment(FVector2D(0.5f, 1.f));
			SpokeSlot->SetSize(FVector2D(6.f, 250.f));
			Spoke->SetRenderTransformPivot(FVector2D(0.5f, 1.f));
			Spoke->SetRenderTransformAngle(Angle + 180.f / UTrickOrTreat::SegmentCount);

			const bool bGood = UTrickOrTreat::IsGoodSegment(Segment);
			UTextBlock* Label = MakeText(UTrickOrTreat::SegmentLabel(Segment), false, 21.f, bGood ? LuckGreen : FLinearColor(1.f, 0.35f, 0.3f), 4.f);
			UCanvasPanelSlot* LabelSlot = WheelFace->AddChildToCanvas(Label);
			LabelSlot->SetAnchors(FAnchors(0.5f, 0.5f));
			LabelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			LabelSlot->SetAutoSize(true);
			const float Radians = FMath::DegreesToRadians(Angle);
			LabelSlot->SetPosition(FVector2D(FMath::Sin(Radians), -FMath::Cos(Radians)) * 185.f);
			Label->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
			Label->SetRenderTransformAngle(Angle);
		}
		UImage* Hub = MakeIcon(IconMoon, Pumpkin, 96.f, 1.f, 0.8f);
		if (UOverlaySlot* HubSlot = Wheel->AddChildToOverlay(Hub))
		{
			HubSlot->SetHorizontalAlignment(HAlign_Center);
			HubSlot->SetVerticalAlignment(VAlign_Center);
		}
		WheelSpinner = Sized(Wheel, FVector2D(540.f, 540.f));
		WheelSpinner->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		WheelSpinner->SetRenderTransformAngle(0.f);

		UOverlay* Stand = WidgetTree->ConstructWidget<UOverlay>();
		Stand->AddChildToOverlay(WheelSpinner);
		UImage* Pointer = MakeIcon(IconStar, Gold, 70.f, 1.f, 1.2f);
		if (UOverlaySlot* PointerSlot = Stand->AddChildToOverlay(Pointer))
		{
			PointerSlot->SetHorizontalAlignment(HAlign_Center);
			PointerSlot->SetVerticalAlignment(VAlign_Top);
			PointerSlot->SetPadding(FMargin(0.f, -34.f, 0.f, 0.f));
		}
		Add(Stand, 30.f);
		WheelResult = MakeText(TEXT(" "), false, 36.f, PaleGold, 4.f);
		Add(WheelResult, 22.f);
		break;
	}
	case EPuzzleCard::GameOver:
	{
		const bool bOutOfMoves = Rules && Rules->IsOutOfMoves();
		Add(MakeText(TEXT("Game Over"), true, 70.f, FLinearColor(1.f, 0.25f, 0.3f), 6.f));
		Add(MakeText(FString::Printf(TEXT("%d"), Rules ? Rules->Score : 0), false, 120.f, Gold, 7.f), 20.f);
		if (GameMode && GameMode->bLastNewBest)
		{
			UTextBlock* NewBest = MakeText(TEXT("NEW BEST!"), false, 54.f, Cyan, 5.f);
			NewBest->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
			CardStars.Add(NewBest);
			Add(NewBest, 4.f);
		}
		else
		{
			const AGridManager* Board = GameMode ? GameMode->GridManager.Get() : nullptr;
			const FString BoardName = (Board && !PuzzleDemo::IsDemo() && !GameMode->IsArcade()) ? FString::Printf(TEXT(" on %dx%d"), Board->GridWidth, Board->GridHeight) : FString();
			Add(MakeText(FString::Printf(TEXT("best%s  %d"), *BoardName, Save ? Save->BestScore : 0), false, 38.f, PaleGold, 3.f), 4.f);
		}
		if (GameMode && !PuzzleDemo::IsDemo() && !GameMode->IsArcade() && Save)
		{
			const int32 RankNow = PuzzleRank::RankOf(PuzzleRank::Points(Save->RoutesCleared, Save->GamesPlayed));
			if (GameMode->RankAfterGame > GameMode->RankBeforeGame)
			{
				Add(MakeText(FString::Printf(TEXT("RANK UP: %s"), PuzzleRank::Name(GameMode->RankAfterGame)), false, 40.f, Cyan, 4.f), 8.f);
			}
			else
			{
				Add(MakeText(PuzzleRank::Name(RankNow), false, 32.f, PaleGold, 3.f), 8.f);
			}
		}
		Add(MakeText(bOutOfMoves ? TEXT("out of moves") : TEXT("no room left"), false, 32.f, Lavender, 3.f), 12.f);
		Add(ButtonRow(Sized(MakeTextButton(TEXT("MENU"), FVector2D(280.f, 124.f), Amethyst, Amethyst2, ActMenu), FVector2D(280.f, 124.f)),
			Sized(MakeTextButton(TEXT("PLAY AGAIN"), FVector2D(380.f, 124.f), Emerald, Emerald2, ActRetry), FVector2D(380.f, 124.f))), 50.f);
		break;
	}
	case EPuzzleCard::DemoDone:
	{
		Add(MakeText(PuzzleDemo::Mode() == 1 ? TEXT("Demo 1 Complete") : TEXT("Demo 2 Complete"), true, 64.f, Gold, 6.f));
		Add(MakeText(FString::Printf(TEXT("%d"), Rules ? Rules->Score : 0), false, 120.f, Gold, 7.f), 20.f);
		if (GameMode && GameMode->bLastNewBest)
		{
			UTextBlock* NewBest = MakeText(TEXT("NEW BEST!"), false, 54.f, Cyan, 5.f);
			NewBest->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
			CardStars.Add(NewBest);
			Add(NewBest, 4.f);
		}
		else
		{
			Add(MakeText(FString::Printf(TEXT("best  %d"), Save ? Save->BestScore : 0), false, 38.f, PaleGold, 3.f), 4.f);
		}
		Add(MakeText(FString::Printf(TEXT("you reached %d points"), PuzzleDemo::ScoreCap()), false, 32.f, Lavender, 3.f), 12.f);
		Add(MakeText(TEXT("thanks for playing"), false, 32.f, Cyan, 3.f), 6.f);
		Add(ButtonRow(Sized(MakeTextButton(TEXT("MENU"), FVector2D(280.f, 124.f), Amethyst, Amethyst2, ActMenu), FVector2D(280.f, 124.f)),
			Sized(MakeTextButton(TEXT("PLAY AGAIN"), FVector2D(380.f, 124.f), Emerald, Emerald2, ActRetry), FVector2D(380.f, 124.f))), 50.f);
		break;
	}
	default:
		break;
	}
}

void UPuzzleHUDWidget::OnMusicVolumeChanged(float Value)
{
	if (APuzzleGameMode* GameMode = GetGameMode())
	{
		GameMode->SetMusicVolume(Value);
	}
}

void UPuzzleHUDWidget::OnSfxVolumeChanged(float Value)
{
	if (APuzzleGameMode* GameMode = GetGameMode())
	{
		GameMode->SetSfxVolume(Value);
	}
}

void UPuzzleHUDWidget::OnSfxVolumeReleased()
{
	// Let go of the slider and hear how loud the effects are now.
	if (APuzzleGameMode* GameMode = GetGameMode())
	{
		if (GameMode->ClearSound)
		{
			UGameplayStatics::PlaySound2D(GameMode, GameMode->ClearSound, GameMode->SfxVolume);
		}
	}
}

void UPuzzleHUDWidget::HandleAction(int32 Action, int32 Param)
{
	APuzzleGameMode* GameMode = GetGameMode();
	if (!GameMode)
	{
		return;
	}
	switch (Action)
	{
	case ActPlay:
		ShowCard(EPuzzleCard::PlaySizes); // PLAY offers the board sizes
		break;
	case ActPlaySize:
		GameMode->SetAutoPlay(false);
		GameMode->PlayBoard(Param);
		break;
	case ActPlayDemo:
		GameMode->SetAutoPlay(false);
		GameMode->StartDemoGame(Param);
		break;
	case ActRetry:   GameMode->Retry(); break;
	case ActMenu:    GameMode->ShowMenu(); break;
	case ActPause:   GameMode->OpenPauseMenu(); break;
	case ActToggleMute: GameMode->ToggleMute(); break;
	case ActResume:  GameMode->ClosePauseMenu(); break;
	case ActTakeOver: GameMode->TakeOver(); break;
	case ActStartDemo: GameMode->StartDemo(); break;
	case ActArcade:      GameMode->OpenCampaign(Param); break;
	case ActArcadeStart: GameMode->StartArcade(Param); break;
	case ActLevel:
		if (Param >= 0)
		{
			GameMode->StartArcade(Param); // the pilot is the active campaign while its card is open
		}
		break;
	case ActArcadeBegin: GameMode->BeginArcadeChallenge(); break;
	case ActArcadeNext:  GameMode->ArcadeAdvance(); break;
	case ActArcadeRetry: GameMode->ArcadeRetry(); break;
	case ActExit:
		UKismetSystemLibrary::QuitGame(GameMode, GetOwningPlayer(), EQuitPreference::Quit, false);
		break;
	case ActCourses: ShowCard(EPuzzleCard::Courses); break;
	case ActCourse:
		GameMode->SetCourse(Param / 10, Param % 10);
		GameMode->ShowMenu();
		break;
	case ActOptions: ShowCard(EPuzzleCard::Options); break;
	case ActToggleGraphics:
		GameMode->SetLowGraphics(!GameMode->IsLowGraphics()); // reloads the map
		break;
	case ActToggleOrientation:
		GameMode->SetPortrait(!GameMode->IsPortrait());
		RefreshCard();
		break;
	case ActToggleLook:
		GameMode->CycleThemeMode(); // reloads the map when the theme changes
		RefreshCard();
		break;
	case ActEventStart:
		GameMode->StartEventFromMenu();
		break;
	case ActRiddleStart:
		GameMode->StartRiddleFromMenu();
		break;
	case ActToggleScreen:
		GameMode->SetFullscreen(!GameMode->IsFullscreen());
		RefreshCard();
		break;
	case ActToggleRelics:
	case ActToggleBonus:
		if (const UPuzzleManager* Rules = GameMode->PuzzleManager.Get())
		{
			const bool bRelics = Rules->bRelicsEnabled != (Action == ActToggleRelics);
			const bool bBonus = Rules->bBonusTilesEnabled != (Action == ActToggleBonus);
			GameMode->SetOptions(bRelics, bBonus);
			RefreshCard();
		}
		break;
	case ActHoly:    GameMode->RequestRelic(ERelic::HolyLight); break;
	case ActReroll:  GameMode->RequestRelic(ERelic::Reroll); break;
	case ActHowTo:
		bTutorialFromPause = CurrentCard == EPuzzleCard::Pause;
		ShowTutorial();
		break;
	case ActOpenCard: ShowCard(static_cast<EPuzzleCard>(Param)); break;
	case ActStats:
		SubCardReturn = CurrentCard;
		ShowCard(EPuzzleCard::Stats);
		break;
	case ActAbout:
		SubCardReturn = CurrentCard;
		ShowCard(EPuzzleCard::About);
		break;
	case ActPacket:  GameMode->OpenPacket(); break;
	case ActTreat:   GameMode->ChooseTreat(); break;
	case ActTrick:   GameMode->ChooseTrick(); break;
	case ActPacketLater: GameMode->ClosePacket(); break;
	case ActBuyTreat: GameMode->BuyTreat(Param); break;
	case ActAnswer:  GameMode->AnswerRiddle(Param); break;
	case ActRiddleDone: GameMode->FinishRiddle(); break;
	case ActTutorial:
		if (Param < 0)
		{
			if (bTutorialFromPause)
			{
				bTutorialFromPause = false;
				ShowCard(EPuzzleCard::Pause); // the run is still there
			}
			else
			{
				GameMode->ShowMenu();
			}
		}
		else
		{
			TutorialPage = Param;
			ShowCard(EPuzzleCard::Tutorial);
		}
		break;
	default: break;
	}
}

void UPuzzleHUDWidget::ShowTutorial(int32 Page)
{
	TutorialPage = Page;
	ShowCard(EPuzzleCard::Tutorial);
}

void UPuzzleHUDWidget::BuildTutorialPage()
{
	using namespace UIStyle;

	struct FSign { float Shape; FLinearColor Color; FString Label; };
	struct FPage { const TCHAR* Title; TArray<FSign> Signs; FString Body; };
	TArray<FPage> Pages;
	Pages.Add({ TEXT("The Rite"),
	  { { IconLine, Cyan, TEXT("ROUTE") } },
	  PuzzleLocale::Text(TEXT("howto.rite"), TEXT("Drag a piece onto the board. Pieces cannot be turned: their hands come set. Build a ROUTE: a chain of tiles, each hand pointing at the next. It must START on a tile at the edge pointing straight away from that side, and END on a tile at an edge pointing straight out of it, on the far side or a neighbouring one.\n\n")
	  TEXT("The whole chain breaks apart. A chain that leaves through the side it started from is a closed CIRCUIT: it scores nothing and costs one step of your combo.\n\n")
	  TEXT("The rite ends when no piece fits. The fourth slot is HOLD: park a piece there for later.\n\nThe MUTE button on the play screen silences the sound; UNMUTE brings it back.")) });
	if (UPuzzleManager::bMoveBudgetEnabled)
	{
		Pages.Last().Body = PuzzleLocale::Text(TEXT("howto.rite.moves"), TEXT("Drag a piece from the tray onto the board. Fill a whole ROW or COLUMN and it breaks apart.\n\n")
			TEXT("Every piece costs a move; clears win moves back. The rite ends when the moves run out, or when no piece can fit. The fourth tray slot is HOLD: park a piece there for later.\n\nThe MUTE button on the play screen silences the sound; UNMUTE brings it back."));
	}
	// The numbers come from the rules, so the pages cannot drift from them again (they once said 1000 and 10000).
	const FString PointsBody = FString::Printf(
		TEXT("Every ROUTE you clear scores %d, plus %d for each tile in it. Routes cleared together that share tiles each earn %d more for every route in that clear.\n\n")
		TEXT("Placing a piece scores nothing, and a CIRCUIT scores nothing. Your best score is kept."),
		UPuzzleManager::RoutePoints, UPuzzleManager::RouteTilePoints, UPuzzleManager::SharedRoutePoints);
	const FString BonusBody = FString::Printf(
		TEXT("Tiles without a skeleton hand appear as your score grows: a carved PUMPKIN (BASIC) every %d points, and a full potion (OUT) with an empty potion (IN) every %d. There are never more than %d pumpkins, or %d full or %d empty potion, on the board.\n\n")
		TEXT("A PUMPKIN bursts when a chain of hands joins it to a side: %d points. The full potion pours a chain out through any neighbour, the empty one takes a chain arriving from any side: %d each, plus %d per tile of the chain. A chain from the full potion to the empty one is worth %d."),
		UPuzzleManager::BasicBonusEvery, UPuzzleManager::PairBonusEvery, UPuzzleManager::MaxBasicBonusTiles,
		UPuzzleManager::MaxDirectionalBonusTiles, UPuzzleManager::MaxDirectionalBonusTiles, UPuzzleManager::BasicBonusPoints,
		UPuzzleManager::DirectionalBonusPoints, UPuzzleManager::BonusChainTilePoints, UPuzzleManager::LinkedBonusPoints);
	if (!UPuzzleManager::bMoveBudgetEnabled)
	{
		Pages.Add({ TEXT("Points"), { { IconStar, PaleGold, TEXT("SCORE") } }, *PointsBody });
	}
	const APuzzleGameMode* TutorialMode = GetGameMode();
	const UPuzzleManager* TutorialRules = TutorialMode ? TutorialMode->PuzzleManager.Get() : nullptr;
	if (TutorialRules && TutorialRules->bBonusTilesEnabled)
	{
		const bool bPlainTiles = !PuzzleStyle::HandTiles();
		if (bPlainTiles)
		{
			// The symbols and the words match the tiles on the board: a plain glowing tile, a diamond and a ring.
			Pages.Add({ TEXT("Bonus Tiles"),
			  { { 100.f, PuzzleTypes::BonusToColor(EPuzzleBonus::Basic), PuzzleLocale::Text(TEXT("label.plain"), TEXT("PLAIN")) }, { 101.f, PuzzleTypes::BonusToColor(EPuzzleBonus::Outgoing), PuzzleLocale::Text(TEXT("label.diamond"), TEXT("DIAMOND")) }, { 102.f, PuzzleTypes::BonusToColor(EPuzzleBonus::Incoming), PuzzleLocale::Text(TEXT("label.ring"), TEXT("RING")) } },
			  PuzzleLocale::Text(TEXT("howto.bonus.plain"), TEXT("Tiles without an arrow appear as your score grows: a glowing PLAIN tile every 200 points, and a DIAMOND with a RING every 600. There are never more than 2 plain tiles, or 1 diamond or 1 ring, on the board.\n\n")
			  TEXT("A PLAIN tile bursts when a chain of arrows joins it to a side. The diamond sends a chain out through any neighbour and the chain leaves through the board edge. The ring takes a chain arriving from any side, starting at a side. A plain tile is worth 25 points, the diamond and the ring 50, plus 2 for every tile of the chain. A chain from the diamond to the ring is worth 100.")) });
		}
		else
		Pages.Add({ TEXT("Bonus Tiles"),
		  { { IconStar, PuzzleTypes::BonusToColor(EPuzzleBonus::Basic), TEXT("BASIC") }, { IconStar, PuzzleTypes::BonusToColor(EPuzzleBonus::Outgoing), TEXT("OUT") }, { IconStar, PuzzleTypes::BonusToColor(EPuzzleBonus::Incoming), TEXT("IN") } },
		  *BonusBody });
	}
	if (TutorialRules && TutorialRules->bComboEnabled)
	{
		Pages.Add({ TEXT("Combos"),
		  { { IconStar, PaleGold, TEXT("COMBO") } },
		  PuzzleLocale::Text(TEXT("howto.combos"), TEXT("Clear routes on following moves to build a COMBO: your route points are multiplied by it. Several routes at once climb it faster.\n\n")
		  TEXT("The three stars are its lifeline: each move without a clear burns one. Every 3 combo steps grants a RELIC.")) });
	}
	if (TutorialRules && TutorialRules->bRelicsEnabled)
	{
		Pages.Add({ TEXT("Relics"),
		  { { IconSun, Gold, TEXT("HOLY LIGHT") }, { IconReroll, Cyan, TEXT("REROLL") } },
		  PuzzleLocale::Text(TEXT("howto.relics"), TEXT("HOLY LIGHT: tap the board to purge a 3x3 area. It scores nothing.\nREROLL: replace the whole tray with fresh pieces. It scores nothing.")) });
	}
	if (TutorialRules && TutorialRules->bLuckEnabled)
	{
		Pages.Add({ TEXT("Luck"),
		  { { IconMoon, LuckGreen, TEXT("LUCK") } },
		  PuzzleLocale::Text(TEXT("howto.luck"), TEXT("Every combo step gathers +6 LUCK. Relics spend it: Holy Light -20, Reroll -12.\n\n")
		  TEXT("The candles burn with your luck. Let it die, and the things in the dark wake.")) });
	}
	if (UTrickOrTreat::IsEnabled() && TutorialRules && TutorialRules->bRelicsEnabled)
	{
		Pages.Add({ TEXT("Trick or Treat"),
		  { { IconStar, Pumpkin, TEXT("TREAT") }, { IconReroll, Danger, TEXT("TRICK") } },
		  TEXT("Every 300 points someone knocks: a TRICK OR TREAT packet appears by your relics. Tap it, and pick TREAT, TRICK or RIDDLE.\n\n")
		  TEXT("TREAT: buy a single treat (Lucky Candle, Sugar Skull, Holy Light) or a Halloween bundle (Witch's Brew, Pumpkin Patch, Haunted Hoard).\n")
		  TEXT("TRICK: spin the wheel for free. Half its fortunes help (luck, a reroll, a double clear, a pumpkin), half hurt (lost luck, a stray tile, a half clear, a broken combo).") });
	}
	// RIDDLE on the main menu: always there, a standalone quiz with no luck or rewards.
	Pages.Add({ TEXT("Riddles"),
	  { { IconMoon, PaleGold, TEXT("RIDDLE") } },
	  PuzzleLocale::Text(TEXT("howto.riddles"), TEXT("The RIDDLE button on the main menu asks one question on dark folklore, Halloween or Mardi Gras, with four answers.\n\nTap an answer: you see if it was right or wrong, then you learn the tale behind it. There is no timer and nothing is won or lost. Tap CONTINUE for the menu. Every riddle comes only once, until you have heard them all.")) });
	TutorialPage = FMath::Clamp(TutorialPage, 0, Pages.Num() - 1);
	const FPage& Page = Pages[TutorialPage];
	const bool bLast = TutorialPage == Pages.Num() - 1;

	auto Add = [this](UWidget* Widget, float Top = 0.f, EHorizontalAlignment Align = HAlign_Center)
	{
		UVerticalBoxSlot* ContentSlot = CardContent->AddChildToVerticalBox(Widget);
		ContentSlot->SetHorizontalAlignment(Align);
		ContentSlot->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
	};

	Add(MakeText(FString::Printf(TEXT("HOW TO PLAY  %d / %d"), TutorialPage + 1, Pages.Num()), false, 28.f, Lavender, 3.f));
	// Cinzel is wide: long titles step down so they stay inside the card.
	Add(MakeText(Page.Title, true, FCString::Strlen(Page.Title) > 10 ? 56.f : 72.f, Gold, 6.f), 6.f);

	// The signs of this page, each an embossed coin with its name under it.
	UHorizontalBox* Signs = WidgetTree->ConstructWidget<UHorizontalBox>();
	const float SignSize = Page.Signs.Num() > 3 ? 104.f : 150.f;
	for (int32 Index = 0; Index < Page.Signs.Num(); ++Index)
	{
		const FSign& Sign = Page.Signs[Index];
		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		UImage* Icon = Sign.Shape >= 100.f ? MakeBonusIcon(static_cast<int32>(Sign.Shape - 100.f), Sign.Color, SignSize) : MakeIcon(Sign.Shape, Sign.Color, SignSize, 1.f, 0.5f);
		Icon->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		CardStars.Add(Icon); // springs in one after another, like result stars
		Column->AddChildToVerticalBox(Icon)->SetHorizontalAlignment(HAlign_Center);
		Column->AddChildToVerticalBox(MakeText(Sign.Label, false, 26.f, Sign.Color * 0.6f + FLinearColor(0.4f, 0.4f, 0.4f), 3.f))->SetHorizontalAlignment(HAlign_Center);
		Signs->AddChildToHorizontalBox(Column)->SetPadding(FMargin(Page.Signs.Num() > 3 ? 8.f : 26.f, 0.f));
	}
	Add(Signs, 24.f);

	UTextBlock* Body = MakeText(Page.Body, false, 30.f, FLinearColor(0.9f, 0.86f, 1.f), 3.f);
	Body->SetAutoWrapText(true);
	Add(Sized(Body, FVector2D(BodyWrapWidth, 0.f)), 30.f, HAlign_Center);

	// Page dots.
	UHorizontalBox* Dots = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 Index = 0; Index < Pages.Num(); ++Index)
	{
		const bool bHere = Index == TutorialPage;
		Dots->AddChildToHorizontalBox(MakeIcon(IconStar, bHere ? Gold : FLinearColor(0.3f, 0.22f, 0.35f), 34.f, bHere ? 1.f : 0.f, bHere ? 0.5f : 0.f))->SetPadding(FMargin(4.f, 0.f));
	}
	Add(Dots, 34.f);

	const FVector2D ButtonSize(330.f, 120.f);
	UWidget* Back = Sized(MakeTextButton(TutorialPage == 0 ? TEXT("SKIP") : TEXT("BACK"), ButtonSize, Amethyst, Amethyst2, ActTutorial, TutorialPage - 1), ButtonSize);
	UWidget* Next = Sized(MakeTextButton(bLast ? TEXT("PLAY") : TEXT("NEXT"), ButtonSize, Emerald, Emerald2, ActTutorial, bLast ? -1 : TutorialPage + 1), ButtonSize);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	Row->AddChildToHorizontalBox(Back)->SetPadding(FMargin(14.f, 0.f));
	Row->AddChildToHorizontalBox(Next)->SetPadding(FMargin(14.f, 0.f));
	Add(Row, 30.f);
}

// --- Events -> popups ------------------------------------------------------------

void UPuzzleHUDWidget::ResetRound()
{
	DisplayedScore = 0.f;
	LastCombo = 0;
	LastLuck = -1;
	for (const FPopup& Popup : Popups)
	{
		if (UWidget* Widget = Popup.Widget.Get())
		{
			Widget->RemoveFromParent();
		}
	}
	Popups.Reset();
}

void UPuzzleHUDWidget::AddPopup(UWidget* Content, const FVector2D& ScreenFraction, float Life, float Scale, float Delay, float Rise)
{
	FPopup& Popup = Popups.AddDefaulted_GetRef();
	Popup.Widget = Content;
	Popup.Screen = ScreenFraction;
	Popup.Life = Life;
	Popup.Scale = Scale;
	Popup.Age = -Delay;
	Popup.Rise = Rise;

	Content->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Content->SetRenderOpacity(0.f);
	UCanvasPanelSlot* PopupSlot = PopupLayer->AddChildToCanvas(Content);
	PopupSlot->SetAutoSize(true);
	PopupSlot->SetAlignment(FVector2D(0.5f, 0.5f));
}

void UPuzzleHUDWidget::AddWorldPopup(UWidget* Content, const FVector& World, float Life, float Scale, float Delay, float Rise)
{
	AddPopup(Content, FVector2D::ZeroVector, Life, Scale, Delay, Rise);
	Popups.Last().bWorld = true;
	Popups.Last().World = World;
}

void UPuzzleHUDWidget::ShowClear(const FPuzzleClearEvent& Event)
{
	using namespace UIStyle;
	const FClearResult& Result = Event.Result;

	if (Event.bHolyLight)
	{
		AddPopup(MakeText(TEXT("Holy Light!"), true, 78.f, PaleGold, 6.f), FVector2D(0.5f, 0.2f), 1.5f, 1.f);
	}
	else if (Result.Lines == 0)
	{
		if (Result.CircuitCells > 0)
		{
			AddPopup(MakeText(TEXT("Circuit!"), false, 96.f, FLinearColor(0.85f, 0.5f, 1.f), 7.f), FVector2D(0.5f, 0.2f), 1.4f, 1.f);
		}
	}
	else
	{
		static const TCHAR* Words[] = { TEXT("Nice!"), TEXT("Great!"), TEXT("Amazing!"), TEXT("Magical!!"), TEXT("LEGENDARY!!") };
		static const FLinearColor Colors[] = { FLinearColor(0.3f, 0.9f, 1.f), FLinearColor(0.35f, 1.f, 0.25f), FLinearColor(1.f, 0.4f, 1.f), Gold, FLinearColor(1.f, 0.3f, 0.2f) };
		const int32 Tier = FMath::Clamp(Result.Lines - 1, 0, 4);
		AddPopup(MakeText(Words[Tier], false, 96.f + 12.f * Tier, Colors[Tier], 7.f), FVector2D(0.5f, 0.2f), 1.4f, 1.f);
		if (Result.Circuits > 0)
		{
			AddPopup(MakeText(TEXT("Circuit!"), false, 60.f, FLinearColor(0.85f, 0.5f, 1.f), 5.f), FVector2D(0.5f, 0.38f), 1.4f, 1.f, 0.3f);
		}
	}


	float BonusRow = 0.f;
	for (const FBonusEvent& Bonus : Result.Bonuses)
	{
		const FString Label = Bonus.bLinked ? FString::Printf(TEXT("LINKED!  +%d"), Bonus.Points) : FString::Printf(TEXT("BONUS  +%d"), Bonus.Points);
		const FLinearColor Color = Bonus.bLinked ? Gold : PuzzleTypes::BonusToColor(Bonus.Kind);
		AddPopup(MakeText(Label, true, 56.f, Color, 5.f), FVector2D(0.5f, 0.3f + BonusRow), 1.6f, 1.f, 0.25f + BonusRow * 4.f);
		BonusRow += 0.06f;
	}

	if (!Event.bHolyLight)
	{
		AddWorldPopup(MakeText(FString::Printf(TEXT("+%d"), Event.Points), false, 70.f, FLinearColor::White, 5.f), Event.Centroid, 1.2f);
	}

	if (Event.BonusMoves > 0)
	{
		const float BarBottom = 246.f / FMath::Max(CanvasSize.Y, 1.f);
		AddPopup(MakeText(FString::Printf(TEXT("+%d MOVES"), Event.BonusMoves), false, 40.f, FLinearColor(0.35f, 1.f, 0.45f), 4.f), FVector2D(0.19f, BarBottom), 1.4f, 1.f, 0.1f, 40.f);
		MovesPop = 1.f;
	}
}

void UPuzzleHUDWidget::ShowComboBroken(int32 LostCombo)
{
	if (LostCombo >= 2)
	{
		AddPopup(MakeText(FString::Printf(TEXT("combo x%d lost"), LostCombo), false, 40.f, FLinearColor(0.55f, 0.5f, 0.65f), 3.f),
			ComboAnchorFraction + FVector2D(0.f, 70.f / FMath::Max(CanvasSize.Y, 1.f)), 1.2f, 1.f, 0.f, -50.f);
	}
}

void UPuzzleHUDWidget::ShowBonusSpawned(const FVector& WorldLocation)
{
	AddWorldPopup(MakeText(TEXT("BONUS TILE"), true, 40.f, UIStyle::PaleGold, 4.f), WorldLocation + FVector(0.f, 0.f, 60.f), 1.4f);
}

void UPuzzleHUDWidget::ShowPacketArrived()
{
	AddPopup(MakeText(TEXT("Trick or Treat?"), true, 64.f, UIStyle::Pumpkin, 6.f), FVector2D(0.5f, 0.24f), 2.2f, 1.f);
	PacketPop = 1.f;
}

void UPuzzleHUDWidget::ShowTreatBought(int32 Offer)
{
	const TArray<FTreatOffer>& Offers = UTrickOrTreat::Offers();
	if (!Offers.IsValidIndex(Offer))
	{
		return;
	}
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Column->AddChildToVerticalBox(MakeText(TEXT("Treat!"), true, 72.f, UIStyle::Gold, 6.f))->SetHorizontalAlignment(HAlign_Center);
	Column->AddChildToVerticalBox(MakeText(Offers[Offer].Title + TEXT(":  ") + Offers[Offer].Detail, false, 44.f, UIStyle::LuckGreen, 4.f))->SetHorizontalAlignment(HAlign_Center);
	AddPopup(Column, FVector2D(0.5f, 0.26f), 2.2f, 1.f);
}

void UPuzzleHUDWidget::ShowWheel(int32 Segment)
{
	ShowCard(EPuzzleCard::Trick);
	WheelSegment = Segment;
	WheelAge = 0.f;
	bWheelDone = false;
}

void UPuzzleHUDWidget::ShowEventEnd(bool bSuccess)
{
	bEventEndSuccess = bSuccess;
	ShowCard(EPuzzleCard::EventEnd);
}

void UPuzzleHUDWidget::ShowRiddleResult(bool bRight)
{
	if (CurrentCard == EPuzzleCard::Riddle)
	{
		ShowCard(EPuzzleCard::Riddle); // built again, now with the answer marked
	}
}

void UPuzzleHUDWidget::ShowTrickResult(int32 Segment, const FString& Line)
{
	const bool bGood = UTrickOrTreat::IsGoodSegment(Segment);
	if (WheelResult)
	{
		WheelResult->SetText(FText::FromString(Line));
		WheelResult->SetColorAndOpacity(FSlateColor(bGood ? UIStyle::LuckGreen : FLinearColor(1.f, 0.4f, 0.32f)));
	}
	AddPopup(MakeText(bGood ? TEXT("Lucky!") : TEXT("Tricked!"), false, 110.f, bGood ? UIStyle::LuckGreen : UIStyle::Danger, 7.f), FVector2D(0.5f, 0.16f), 1.6f, 1.f);
}

void UPuzzleHUDWidget::ShowLessonCaption(int32 Number, int32 Count, const FString& Title, const FString& Body)
{
	using namespace UIStyle;
	if (!LessonPanel)
	{
		// Left of the board, under the cauldron and above the Holy Light badge: the one place nothing else uses.
		// A fixed width, and the height follows the text (a fixed height let long captions spill out of the frame).
		constexpr float Width = 540.f;
		UOverlay* Panel = WidgetTree->ConstructWidget<UOverlay>();
		if (UOverlaySlot* BackSlot = Panel->AddChildToOverlay(MakePanel(PanelFill, PanelFill2, Rim, Width / 360.f, 0.1f, 0.f)))
		{
			BackSlot->SetHorizontalAlignment(HAlign_Fill);
			BackSlot->SetVerticalAlignment(VAlign_Fill);
		}
		UVerticalBox* Words = WidgetTree->ConstructWidget<UVerticalBox>();
		LessonStepText = MakeText(TEXT(""), false, 24.f, Lavender, 3.f);
		LessonTitleText = MakeText(TEXT(""), true, 33.f, Gold, 4.f);
		LessonBodyText = MakeText(TEXT(""), false, 26.f, FLinearColor(0.95f, 0.92f, 1.f), 3.f);
		LessonBodyText->SetAutoWrapText(true);
		Words->AddChildToVerticalBox(LessonStepText);
		Words->AddChildToVerticalBox(LessonTitleText)->SetPadding(FMargin(0.f, 2.f, 0.f, 0.f));
		Words->AddChildToVerticalBox(LessonBodyText)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		if (UOverlaySlot* WordsSlot = Panel->AddChildToOverlay(Words))
		{
			WordsSlot->SetHorizontalAlignment(HAlign_Fill);
			WordsSlot->SetVerticalAlignment(VAlign_Top);
			// Well inside the gold rim on every side.
			WordsSlot->SetPadding(FMargin(44.f, 36.f, 44.f, 54.f));
		}
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>();
		Box->SetWidthOverride(Width);
		Box->AddChild(Panel);
		Box->SetVisibility(ESlateVisibility::HitTestInvisible);
		// Its bottom edge sits just above the Holy Light badge, so a longer caption grows upwards.
		UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(Box);
		PanelSlot->SetAnchors(FAnchors(0.f, 0.f));
		PanelSlot->SetAlignment(FVector2D(0.f, 1.f));
		PanelSlot->SetPosition(FVector2D(18.f, 772.f));
		PanelSlot->SetAutoSize(true);
		LessonPanel = Box;
	}
	LessonStepText->SetText(FText::FromString(FString::Printf(TEXT("HOW TO PLAY  %d / %d"), Number, Count)));
	LessonTitleText->SetText(FText::FromString(Title));
	LessonBodyText->SetText(FText::FromString(Body));
	LessonPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPuzzleHUDWidget::HideLessonCaption()
{
	if (LessonPanel)
	{
		LessonPanel->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPuzzleHUDWidget::ShowLessonMarker(const FVector& World, const FString& Label, const FLinearColor& Color, float Life)
{
	AddWorldPopup(MakeText(Label, true, 36.f, Color, 5.f), World, Life, 1.f, 0.f, 0.f);
}

void UPuzzleHUDWidget::ShowRelicGained(ERelic Relic)
{
	const bool bHoly = Relic == ERelic::HolyLight;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	Row->AddChildToHorizontalBox(MakeIcon(bHoly ? UIStyle::IconSun : UIStyle::IconReroll, bHoly ? UIStyle::Gold : UIStyle::Cyan, 90.f, 1.f, 1.f))->SetVerticalAlignment(VAlign_Center);
	UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(MakeText(bHoly ? TEXT("+1 Holy Light") : TEXT("+1 Reroll"), false, 50.f, bHoly ? UIStyle::PaleGold : UIStyle::Cyan, 4.f));
	TextSlot->SetVerticalAlignment(VAlign_Center);
	TextSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	AddPopup(Row, FVector2D(0.5f, 0.3f), 1.8f, 1.f);
	RelicPop[static_cast<int32>(Relic)] = 1.f;
}

// --- Per-frame -------------------------------------------------------------------

void UPuzzleHUDWidget::TickPopups(float DeltaTime)
{
	APlayerController* PC = GetOwningPlayer();
	for (int32 Index = Popups.Num() - 1; Index >= 0; --Index)
	{
		FPopup& Popup = Popups[Index];
		UWidget* Widget = Popup.Widget.Get();
		Popup.Age += DeltaTime;
		if (!Widget || Popup.Age >= Popup.Life)
		{
			if (Widget)
			{
				Widget->RemoveFromParent();
			}
			Popups.RemoveAt(Index);
			continue;
		}
		if (Popup.Age < 0.f)
		{
			continue;
		}

		const float T = Popup.Age / Popup.Life;
		FVector2D Position = Popup.Screen * CanvasSize;
		if (Popup.bWorld)
		{
			if (!PC || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Popup.World, Position, true))
			{
				continue;
			}
		}
		Position.Y -= Popup.Rise * T;
		if (UCanvasPanelSlot* PopupSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
		{
			PopupSlot->SetPosition(Position);
		}

		const float PopIn = UIStyle::BackOut(Popup.Age / 0.28f);
		Widget->SetRenderScale(FVector2D(Popup.Scale * PopIn));
		Widget->SetRenderOpacity(T < 0.72f ? 1.f : 1.f - (T - 0.72f) / 0.28f);
	}
}

void UPuzzleHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	using namespace UIStyle;

	Time += InDeltaTime;
	CanvasSize = MyGeometry.GetLocalSize();

	const APuzzleGameMode* GameMode = GetGameMode();
	const UPuzzleManager* Rules = GameMode ? GameMode->PuzzleManager.Get() : nullptr;
	if (!Rules)
	{
		return;
	}
	const bool bPlayingView = GameMode->Flow == EPuzzleFlow::Playing || GameMode->Flow == EPuzzleFlow::Finished;

	// Keep the panel shader's rounded corners round whatever the bar's width.
	auto SyncAspect = [](UImage* Image)
	{
		const FVector2D Size = Image ? Image->GetCachedGeometry().GetLocalSize() : FVector2D::ZeroVector;
		if (Size.Y > 1.f)
		{
			if (UMaterialInstanceDynamic* MID = Image->GetDynamicMaterial())
			{
				MID->SetScalarParameterValue(TEXT("Aspect"), Size.X / Size.Y);
			}
		}
	};
	SyncAspect(TopBarBg);
	SyncAspect(CardBg);


	// Score counts up toward the real value.
	const float TargetScore = static_cast<float>(Rules->Score);
	DisplayedScore = FMath::FInterpTo(DisplayedScore, TargetScore, InDeltaTime, 6.f);
	if (FMath::Abs(TargetScore - DisplayedScore) < 0.5f)
	{
		DisplayedScore = TargetScore;
	}
	const FText ScoreNumber = FText::AsNumber(FMath::RoundToInt(DisplayedScore));
	ScoreText->SetText(ScoreNumber);
	const int32 ScoreChars = ScoreNumber.ToString().Len();
	const float ScoreSize = ScoreChars <= 6 ? 74.f : (ScoreChars == 7 ? 58.f : 46.f);
	if (!FMath::IsNearlyEqual(ScoreSize, ScoreFontSize))
	{
		ScoreFontSize = ScoreSize;
		ScoreText->SetFont(Font(false, ScoreSize, 5.f));
	}

	// Moves: red and throbbing when low, a bounce when moves are refunded.
	if (UPuzzleManager::bMoveBudgetEnabled)
	{
		const int32 Moves = Rules->MovesLeft;
		const bool bLow = Moves <= 5;
		MovesText->SetText(FText::AsNumber(Moves));
		MovesText->SetColorAndOpacity(FSlateColor(bLow ? Danger : Cyan));
		MovesPop = FMath::Max(MovesPop - InDeltaTime * 2.5f, 0.f);
		const float MovesScale = (bLow ? 1.f + 0.08f * FMath::Sin(Time * 10.f) : 1.f) + 0.35f * MovesPop * MovesPop;
		MovesText->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		MovesText->SetRenderScale(FVector2D(MovesScale));
	}

	// Best score, live once this round passes it.
	const int32 Best = GameMode->SaveGame ? FMath::Max(GameMode->SaveGame->BestScore, Rules->Score) : Rules->Score;
	const FText BestNumber = FText::AsNumber(Best);
	BestText->SetText(BestNumber);
	const int32 BestChars = BestNumber.ToString().Len();
	const float BestSize = BestChars <= 6 ? 52.f : (BestChars == 7 ? 42.f : 34.f);
	if (!FMath::IsNearlyEqual(BestSize, BestFontSize))
	{
		BestFontSize = BestSize;
		BestText->SetFont(Font(false, BestSize, 5.f));
	}

	// Combo meter: pops when it grows, trembles on its last pip, hidden at zero.
	const int32 Combo = Rules->ComboStreak;
	if (Combo > LastCombo)
	{
		ComboPop = 1.f;
	}
	LastCombo = Combo;
	ComboPop = FMath::Max(ComboPop - InDeltaTime * 2.2f, 0.f);
	// The combo badge hangs in the gap between the two candle clusters: project that spot into the view each frame.
	{
		APlayerController* ComboPC = GetOwningPlayer();
		FVector2D ComboSpot;
		if (ComboPC && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(ComboPC, FVector(10.f, -620.f, 10.f), ComboSpot, true))
		{
			// The spot behind the board can leave the screen on some boards and window shapes: the badge (it pops to about 1.4 times its
			// size) always stays whole inside the frame.
			const FVector2D Desired = ComboBadge->GetDesiredSize();
			const float HalfWidth = FMath::Max(Desired.X, 330.f) * 0.5f * 1.4f + 6.f;
			const float HalfHeight = FMath::Max(Desired.Y, 92.f) * 0.5f * 1.4f + 6.f;
			if (CanvasSize.X > 2.f * HalfWidth && CanvasSize.Y > 2.f * HalfHeight)
			{
				ComboSpot.X = FMath::Clamp(ComboSpot.X, HalfWidth, CanvasSize.X - HalfWidth);
				ComboSpot.Y = FMath::Clamp(ComboSpot.Y, HalfHeight, CanvasSize.Y - HalfHeight);
			}
			ComboAnchorFraction = ComboSpot / FVector2D(FMath::Max(CanvasSize.X, 1.f), FMath::Max(CanvasSize.Y, 1.f));
			if (UCanvasPanelSlot* ComboSlotNow = Cast<UCanvasPanelSlot>(ComboBadge->Slot))
			{
				ComboSlotNow->SetPosition(ComboSpot);
			}
		}
	}
	const bool bShowCombo = Rules->bComboEnabled && Combo > 0 && bPlayingView;
	ComboBadge->SetVisibility(bShowCombo ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (bShowCombo)
	{
		ComboText->SetText(FText::FromString(FString::Printf(TEXT("COMBO x%d!"), Combo)));
		const bool bDanger = Rules->ComboWindow <= 1;
		const float Wobble = bDanger ? FMath::Sin(Time * 30.f) * 3.f : 0.f;
		FWidgetTransform Transform;
		Transform.Scale = FVector2D(1.f + 0.3f * ComboPop * ComboPop + 0.03f * FMath::Sin(Time * 6.f));
		Transform.Angle = Wobble;
		ComboBadge->SetRenderTransform(Transform);
		if (UMaterialInstanceDynamic* MID = ComboBg->GetDynamicMaterial())
		{
			MID->SetScalarParameterValue(TEXT("Glow"), 0.3f + 0.7f * ComboPop + (Combo >= 6 ? 0.3f + 0.2f * FMath::Sin(Time * 8.f) : 0.f));
		}
		for (int32 Pip = 0; Pip < ComboPips.Num(); ++Pip)
		{
			const bool bLit = Pip < Rules->ComboWindow;
			if (UMaterialInstanceDynamic* MID = ComboPips[Pip]->GetDynamicMaterial())
			{
				MID->SetScalarParameterValue(TEXT("Fill"), bLit ? 1.f : 0.f);
				MID->SetScalarParameterValue(TEXT("Glow"), bLit ? 0.6f : 0.f);
				MID->SetVectorParameterValue(TEXT("Color"), bLit ? (bDanger ? Danger : PaleGold) : FLinearColor(0.35f, 0.2f, 0.4f));
			}
		}
	}

	// Relic buttons: counts, dimmed when empty, the armed Holy Light glows.
	const bool bInput = GameMode->IsBoardInputEnabled();
	const bool bTargeting = GameMode->InputHandler && GameMode->InputHandler->IsHolyTargeting();
	for (int32 RelicIndex = 0; RelicIndex < RelicButtons.Num(); ++RelicIndex)
	{
		const int32 Charges = Rules->GetRelicCharges(static_cast<ERelic>(RelicIndex));
		RelicCounts[RelicIndex]->SetText(FText::AsNumber(Charges));
		// Never disabled (Slate's disabled look greys the icon out); clicks are ignored by the game mode instead.
		RelicBadges[RelicIndex]->SetVisibility(bPlayingView && Rules->IsRelicEnabled(static_cast<ERelic>(RelicIndex)) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		RelicBadges[RelicIndex]->SetRenderOpacity(Charges > 0 && (bInput || GameMode->bAutoPlayEnabled) ? 1.f : 0.5f);

		RelicPop[RelicIndex] = FMath::Max(RelicPop[RelicIndex] - InDeltaTime * 2.f, 0.f);
		const bool bArmed = bTargeting && RelicIndex == static_cast<int32>(ERelic::HolyLight);
		RelicBadges[RelicIndex]->SetRenderScale(FVector2D(HudBoost * (1.f + 0.25f * RelicPop[RelicIndex] + (bArmed ? 0.06f * FMath::Sin(Time * 9.f) : 0.f))));
		if (UMaterialInstanceDynamic* MID = RelicIcons[RelicIndex]->GetDynamicMaterial())
		{
			MID->SetScalarParameterValue(TEXT("Glow"), bArmed ? 1.5f + 0.5f * FMath::Sin(Time * 9.f) : (Charges > 0 ? 0.5f : 0.f));
		}
	}
	MenuButton->SetVisibility(bPlayingView ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	MuteButton->SetVisibility(bPlayingView ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	MuteText->SetText(FText::FromString(GameMode->IsMuted() ? TEXT("UNMUTE") : TEXT("MUTE")));

	// Trick-or-Treat: the packet button bobs and glows while one waits; the wheel spins down to its fortune.
	const bool bPacketWaiting = GameMode->TrickOrTreat && GameMode->TrickOrTreat->IsAvailable() && !GameMode->bPacketOpen && GameMode->Flow == EPuzzleFlow::Playing;
	PacketButton->SetVisibility(bPacketWaiting ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	PacketPop = FMath::Max(PacketPop - InDeltaTime * 1.5f, 0.f);
	if (bPacketWaiting)
	{
		FWidgetTransform Transform;
		Transform.Scale = FVector2D(1.f + 0.06f * FMath::Sin(Time * 5.f) + 0.4f * PacketPop * PacketPop);
		Transform.Angle = 4.f * FMath::Sin(Time * 2.6f);
		PacketButton->SetRenderTransform(Transform);
		if (UMaterialInstanceDynamic* MID = PacketIcon->GetDynamicMaterial())
		{
			MID->SetScalarParameterValue(TEXT("Glow"), 0.8f + 0.6f * FMath::Sin(Time * 5.f) + 1.5f * PacketPop);
		}
	}
	if (CurrentCard == EPuzzleCard::Trick && WheelSegment >= 0 && WheelSpinner)
	{
		WheelAge += InDeltaTime;
		const float T = FMath::Min(WheelAge / WheelSpinSeconds, 1.f);
		const float Eased = 1.f - FMath::Pow(1.f - T, 3.f);
		// Five whole turns, then the chosen segment comes to rest under the pointer.
		const float Final = 360.f * 5.f - 360.f / UTrickOrTreat::SegmentCount * WheelSegment;
		WheelSpinner->SetRenderTransformAngle(Final * Eased);
		if (T >= 1.f && !bWheelDone)
		{
			bWheelDone = true;
			if (APuzzleGameMode* SpinMode = GetGameMode())
			{
				SpinMode->FinishTrick(WheelSegment);
			}
		}
	}

	// Luck: eased number and bar, pops with a floating +/- whenever it changes.
	const int32 LuckNow = Rules->GetLuck();
	LuckBadge->SetVisibility(bPlayingView && Rules->bLuckEnabled ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (LastLuck < 0)
	{
		DisplayedLuck = static_cast<float>(LuckNow);
	}
	else if (LuckNow != LastLuck && bPlayingView)
	{
		const int32 Delta = LuckNow - LastLuck;
		const FVector2D Under(1.f - (34.f + 125.f) / FMath::Max(CanvasSize.X, 1.f), (250.f + 96.f + 26.f) / FMath::Max(CanvasSize.Y, 1.f));
		AddPopup(MakeText(FString::Printf(TEXT("%+d luck"), Delta), false, 34.f, Delta > 0 ? LuckGreen : FLinearColor(1.f, 0.4f, 0.3f), 3.f), Under, 1.3f, 1.f, 0.f, Delta > 0 ? 40.f : -40.f);
		LuckPop = 1.f;
	}
	LastLuck = LuckNow;
	DisplayedLuck = FMath::FInterpTo(DisplayedLuck, static_cast<float>(LuckNow), InDeltaTime, 5.f);
	LuckPop = FMath::Max(LuckPop - InDeltaTime * 2.f, 0.f);
	const float Luck01 = DisplayedLuck / UPuzzleManager::MaxLuck;
	LuckText->SetText(FText::FromString(FString::Printf(TEXT("LUCK %d"), FMath::RoundToInt(DisplayedLuck))));
	LuckFillBox->SetWidthOverride(FMath::Max(140.f * Luck01, 16.f));
	LuckFill->SetRenderOpacity(LuckNow > 0 ? 1.f : 0.f);
	SyncAspect(LuckFill);
	// Ember red when it's gone, gold in the middle, moonlit green when fortune favours you.
	const FLinearColor LuckColor = Luck01 < 0.5f
		? FMath::Lerp(FLinearColor(1.f, 0.25f, 0.12f), Gold, Luck01 * 2.f)
		: FMath::Lerp(Gold, LuckGreen, (Luck01 - 0.5f) * 2.f);
	if (UMaterialInstanceDynamic* MID = LuckFill->GetDynamicMaterial())
	{
		MID->SetVectorParameterValue(TEXT("Fill"), LuckColor);
		MID->SetVectorParameterValue(TEXT("Fill2"), LuckColor * 0.3f);
	}
	if (UMaterialInstanceDynamic* MID = LuckIcon->GetDynamicMaterial())
	{
		MID->SetVectorParameterValue(TEXT("Color"), LuckColor);
		MID->SetScalarParameterValue(TEXT("Glow"), 0.3f + 0.9f * Luck01 + 0.8f * LuckPop);
	}
	if (UMaterialInstanceDynamic* MID = LuckBg->GetDynamicMaterial())
	{
		MID->SetScalarParameterValue(TEXT("Glow"), 0.2f + 0.8f * LuckPop + (Luck01 >= 0.6f ? 0.25f + 0.15f * FMath::Sin(Time * 5.f) : 0.f));
	}
	LuckBadge->SetRenderScale(FVector2D(1.f + 0.22f * LuckPop * LuckPop));

	// Hint line.
	FString Hint;
	FLinearColor HintColor = Lavender;
	if (GameMode->bLessonsRunning)
	{
		// The lesson caption does the talking.
	}
	else if (GameMode->bAutoPlayEnabled && !FParse::Param(FCommandLine::Get(), TEXT("cleanframe"))) // -cleanframe: no DEMO hint in recordings
	{
#if PLATFORM_IOS || PLATFORM_ANDROID
		Hint = TEXT("DEMO - the computer is playing");
#else
		Hint = TEXT("DEMO - the computer is playing\n[Esc] menu");
#endif
		HintColor = Cyan;
	}
	else if (bTargeting)
	{
		Hint = TEXT("Tap the board to call down Holy Light");
		HintColor = PaleGold;
	}
	else if (bPacketWaiting)
	{
		Hint = TEXT("Someone is knocking: open the packet");
		HintColor = FLinearColor(1.f, 0.6f, 0.2f);
	}
	else if (GameMode->Flow == EPuzzleFlow::Playing && Rules->IsStuck())
	{
		Hint = Rules->bRelicsEnabled ? TEXT("No room! Use a relic") : TEXT("No room left");
		HintColor = FLinearColor(1.f, 0.3f, 0.25f, 0.75f + 0.25f * FMath::Sin(Time * 8.f));
	}
	else if (GameMode->IsArcade() && GameMode->GetArcadeState() == EArcadeState::Playing && GameMode->GetArcadeChallenge())
	{
		const FArcadeChallenge* Challenge = GameMode->GetArcadeChallenge();
		Hint = FString::Printf(TEXT("%d/%d  %s"), GameMode->GetArcadeIndex() + 1, GameMode->GetArcadeCount(), *Challenge->Title);
		if (Challenge->TargetScore > 0)
		{
			Hint += FString::Printf(TEXT("\nGOAL  %d / %d"), Rules->Score, Challenge->TargetScore);
		}
		if (Challenge->GoalRoutes > 0)
		{
			Hint += FString::Printf(TEXT("\nROUTES  %d / %d"), FMath::Min(Rules->RoutesCleared, Challenge->GoalRoutes), Challenge->GoalRoutes);
		}
		HintColor = PaleGold;
		if (Challenge->TimeLimitSeconds > 0)
		{
			const int32 Left = FMath::CeilToInt(GameMode->GetArcadeTimeLeft());
			Hint += FString::Printf(TEXT("\nTIME  %d:%02d"), Left / 60, Left % 60);
			if (Left <= 10)
			{
				HintColor = FLinearColor(1.f, 0.3f, 0.25f, 0.75f + 0.25f * FMath::Sin(Time * 8.f));
			}
		}
	}
	else if (GameMode->Flow == EPuzzleFlow::Playing)
	{
#if PLATFORM_ANDROID || PLATFORM_IOS
		Hint = (GameMode->InputHandler && GameMode->InputHandler->IsHoveringReserve()) ? TEXT("Drop to hold it for later") : TEXT("Drag a piece onto the board");
#else
		// PC mouse: a click picks a piece up, the next click puts it down.
		const bool bHolding = GameMode->InputHandler && GameMode->InputHandler->IsMouseHolding();
		if (GameMode->InputHandler && GameMode->InputHandler->IsHoveringReserve())
		{
			Hint = TEXT("Click to hold it for later");
		}
		else if (bHolding)
		{
			Hint = TEXT("Click to put it down\nEsc puts it back");
		}
		else
		{
			Hint = TEXT("Click a piece, then click where it goes");
		}
#endif
	}
	HintText->SetText(FText::FromString(Hint));
	HintText->SetColorAndOpacity(FSlateColor(HintColor));

	// HOLD label under the reserve slot.
	APlayerController* PC = GetOwningPlayer();
	FVector2D HoldPosition;
	if (GameMode->GridManager && GameMode->GridManager->bHoldEnabled && PC && bPlayingView
		&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, GameMode->GridManager->GetTrayAnchorWorldLocation(AGridManager::ReserveSlot) + FVector(0.f, 100.f, 0.f), HoldPosition, true))
	{
		HoldLabel->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UCanvasPanelSlot* HoldSlot = Cast<UCanvasPanelSlot>(HoldLabel->Slot))
		{
			HoldSlot->SetPosition(HoldPosition);
		}
		const bool bHover = GameMode->InputHandler && GameMode->InputHandler->IsHoveringReserve();
		HoldLabel->SetRenderScale(FVector2D(bHover ? 1.25f + 0.05f * FMath::Sin(Time * 10.f) : 1.f));
		HoldLabel->SetColorAndOpacity(FSlateColor(bHover ? PaleGold : FLinearColor(0.75f, 0.55f, 1.f)));
	}
	else
	{
		HoldLabel->SetVisibility(ESlateVisibility::Collapsed);
	}

	TickPopups(InDeltaTime);

	// On a tall, narrow screen (a phone held upright) the whole interface shrinks with the width: the buttons are made bigger, each
	// growing from its own corner so it stays on the screen.
	{
		const bool bTall = CanvasSize.Y > CanvasSize.X * 1.2f;
		const float Boost = bTall ? FMath::Clamp(1.f + (CanvasSize.Y / FMath::Max(CanvasSize.X, 1.f) - 1.2f) * 0.55f, 1.f, 1.8f) : 1.f;
		HudBoost = Boost;
		if (MenuButton)
		{
			MenuButton->SetRenderTransformPivot(FVector2D(0.f, 0.f));
			MenuButton->SetRenderScale(FVector2D(Boost));
		}
		for (int32 Index = 0; Index < RelicBadges.Num(); ++Index)
		{
			if (RelicBadges[Index])
			{
				RelicBadges[Index]->SetRenderTransformPivot(FVector2D(Index == 0 ? 0.f : 1.f, 1.f)); // the Holy Light button hangs at the bottom left, Reroll at the bottom right
			}
		}
	}

	// Card entrance: dim fades in, the card springs up; result stars land one by one.
	if (CurrentCard != EPuzzleCard::None)
	{
		CardAge += InDeltaTime;
		if (CurrentCard == EPuzzleCard::EventEnd)
		{
			// The event's end: the screen fades to black, then the words and the prompt come up.
			CardDim->SetRenderOpacity(FMath::Min(CardAge / 1.6f, 1.f));
			CardPanel->SetRenderScale(FVector2D(1.f));
			CardPanel->SetRenderOpacity(FMath::Clamp((CardAge - 1.6f) / 0.8f, 0.f, 1.f));
		}
		else
		{
			CardDim->SetRenderOpacity(FMath::Min(CardAge / 0.25f, 1.f));
			const float Spring = BackOut(CardAge / 0.4f);
			CardPanel->SetRenderScale(FVector2D(0.7f + 0.3f * Spring));
			CardPanel->SetRenderOpacity(FMath::Min(CardAge / 0.15f, 1.f));
		}
		for (int32 Index = 0; Index < CardStars.Num(); ++Index)
		{
			const float Local = (CardAge - 0.45f - 0.28f * Index) / 0.35f;
			CardStars[Index]->SetRenderScale(FVector2D(Local <= 0.f ? 0.f : BackOut(Local) * (1.f + 0.04f * FMath::Sin(Time * 5.f + Index))));
		}
	}
}
