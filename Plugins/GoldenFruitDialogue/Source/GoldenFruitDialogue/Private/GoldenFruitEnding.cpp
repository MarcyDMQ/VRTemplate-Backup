#include "GoldenFruitEnding.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GoldenFruitVRCharacter.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "MotionControllerComponent.h"
#include "SceneView.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_EDITOR
#include "GoldenFruitHeldItemPreview.h"
#endif

#define LOCTEXT_NAMESPACE "GoldenFruitEnding"

DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitRun, Log, All);

namespace
{
const FString& GetRunMemorySlot(const UWorld& World)
{
    static const FString GameSlot(TEXT("GoldenFruitLastCompletedRun"));
    static const FString PreviewSlot(TEXT("GoldenFruitLastCompletedRun_PIE"));
    return World.WorldType == EWorldType::PIE ? PreviewSlot : GameSlot;
}

bool SphereOverlapsCapsule(const FVector& SphereCenter, double SphereRadius, const UCapsuleComponent* Capsule)
{
    if (!Capsule)
    {
        return false;
    }
    float Radius;
    float HalfHeight;
    Capsule->GetScaledCapsuleSize(Radius, HalfHeight);
    const FVector Center = Capsule->GetComponentLocation();
    const FVector Axis = Capsule->GetUpVector() * FMath::Max(0.0f, HalfHeight - Radius);
    return FMath::PointDistToSegmentSquared(SphereCenter, Center - Axis, Center + Axis) <=
        FMath::Square(Radius + SphereRadius);
}

bool IsPointVisible(const UWorld& World, const FSceneViewProjectionData& View, const FVector& Point,
    const FCollisionQueryParams& TraceParams)
{
    const FIntRect& Rect = View.GetConstrainedViewRect();
    FVector2D Pixel;
    return FSceneView::ProjectWorldToScreen(Point, Rect, View.ComputeViewProjectionMatrix(), Pixel) &&
        Pixel.X >= Rect.Min.X && Pixel.X < Rect.Max.X && Pixel.Y >= Rect.Min.Y && Pixel.Y < Rect.Max.Y &&
        !World.LineTraceTestByChannel(View.ViewOrigin, Point, ECC_Visibility, TraceParams);
}
}

bool UGoldenFruitCompletedRun::HasValidTiming() const
{
    return FMath::IsFinite(TotalSeconds) && TotalSeconds > 0.0 && FMath::IsFinite(SpiritVisibleSeconds) &&
        SpiritVisibleSeconds >= 0.0;
}

double UGoldenFruitCompletedRun::GetSpiritVisibleRatio() const
{
    return HasValidTiming() ? FMath::Clamp(SpiritVisibleSeconds / TotalSeconds, 0.0, 1.0) : 0.0;
}

EGoldenFruitAttitude UGoldenFruitCompletedRun::GetNextAttitude(double Threshold) const
{
    if (GetSpiritVisibleRatio() > FMath::Clamp(Threshold, 0.0, 1.0))
    {
        return bGaveFruit ? EGoldenFruitAttitude::Enthusiastic : EGoldenFruitAttitude::WarmButCautious;
    }
    return bGaveFruit ? EGoldenFruitAttitude::Tentative : EGoldenFruitAttitude::Guarded;
}

UGoldenFruitEndingStereoLayer::UGoldenFruitEndingStereoLayer()
{
    StereoLayerType = SLT_FaceLocked;
    bSupportsDepth = false;
    bNoAlphaChannel = false;
    bLiveTexture = true;
    SetPriority(100);
    SetQuadSize(FVector2D(150.0, 36.0));
    SetRelativeLocation(FVector(150.0, 0.0, 0.0));
}

AGoldenFruitEnding::AGoldenFruitEnding()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;

    HeldFruit = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeldFruit"));
    HeldFruit->SetupAttachment(GetRootComponent());
    HeldFruit->SetCollisionProfileName(TEXT("NoCollision"));
    HeldFruit->SetGenerateOverlapEvents(false);
    HeldFruit->SetCastShadow(false);
    HeldFruit->SetVisibility(false);

    PickupHint = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PickupHint"));
    ChoiceHint = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ChoiceHint"));
    for (UTextRenderComponent* Hint : {PickupHint.Get(), ChoiceHint.Get()})
    {
        Hint->SetupAttachment(GetRootComponent());
        Hint->SetHorizontalAlignment(EHTA_Center);
        Hint->SetVerticalAlignment(EVRTA_TextCenter);
        Hint->SetTextRenderColor(FColor(255, 245, 204));
        Hint->SetCastShadow(false);
        Hint->SetVisibility(false);
    }
    PickupHint->SetWorldSize(6.0f);
    PickupHint->SetText(LOCTEXT("Pickup", "Press F"));
    ChoiceHint->SetVerticalAlignment(EVRTA_TextBottom);
    ChoiceHint->SetTextRenderColor(FColor(48, 31, 14));

    PickupDialogue.Add({
        TEXT("你摘下了树上最后一颗黄金柚子。"),
        TEXT("You picked the last golden fruit on the tree."), 2, 2.0f});
    PickupDialogue.Add({
        TEXT("你可以把它留给自己，也可以交给我。"),
        TEXT("You can keep it, or you can give it to me."), 2, 0.0f});
    KeepDialogue.Add({
        TEXT("那就带上它吧。希望这束光能陪你走过下一段路。"),
        TEXT("Take it with you. May its light travel with you on the road ahead."), 3, 0.0f});
    GiveDialogue.Add({
        TEXT("谢谢你把它交给我。我会好好守护这束光。"),
        TEXT("Thank you for giving it to me. I will take care of its light."), 3, 0.0f});
}

void AGoldenFruitEnding::BeginPlay()
{
    Super::BeginPlay();

    if (!IsValid(WorldFruit) || !IsValid(DialogueStation))
    {
        UE_LOG(LogTemp, Warning, TEXT("%s needs a World Fruit and Dialogue Station."), *GetName());
        SetActorTickEnabled(false);
        return;
    }

    const UStaticMeshComponent* Source = GetWorldFruitMesh();
    HeldFruit->SetStaticMesh(Source->GetStaticMesh());
    if (!HeldFruit->GetStaticMesh())
    {
        UE_LOG(LogTemp, Warning, TEXT("%s needs a mesh on its World Fruit."), *GetName());
        SetActorTickEnabled(false);
        return;
    }
    for (int32 Index = 0; Index < Source->GetNumMaterials(); ++Index)
    {
        HeldFruit->SetMaterial(Index, Source->GetMaterial(Index));
    }
    DialogueStation->OnRightInteractPressed.AddUObject(this, &AGoldenFruitEnding::OnRightInteractPressed);
    DialogueStation->OnEndingRestartPressed.AddUObject(this, &AGoldenFruitEnding::RestartFromBeginning);
    ApplyPreviousRunAttitude();
}

const UStaticMeshComponent* AGoldenFruitEnding::GetWorldFruitMesh() const
{
    return IsValid(WorldFruit) ? WorldFruit->GetStaticMeshComponent() : nullptr;
}

FTransform AGoldenFruitEnding::GetVRHeldFruitTransform(float PhysicalScale) const
{
    FTransform LocalTransform = RightHandFruitTransform;
    LocalTransform.ScaleTranslation(PhysicalScale);
    LocalTransform.MultiplyScale3D(FVector(PhysicalScale));
    return LocalTransform;
}

void AGoldenFruitEnding::PreviewHeldFruit()
{
#if WITH_EDITOR
    GoldenFruitHeldItemPreview::Open(*this);
#endif
}

void AGoldenFruitEnding::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (!Player || !Player->IsLocalController() || !Player->GetPawn()) { return; }

    AGoldenFruitVRCharacter* VRPlayer = Cast<AGoldenFruitVRCharacter>(Player->GetPawn());
    if (State == EGoldenFruitEndingState::Restarting) { return; }
    if (State == EGoldenFruitEndingState::WhiteScreen)
    {
        UpdateEndingSubtitle(DeltaSeconds);
        if (!VRPlayer && Player->WasInputKeyJustPressed(EKeys::Enter))
        {
            RestartFromBeginning();
        }
        return;
    }

    RecordSpiritVisibility(*Player, DeltaSeconds);
    if (State == EGoldenFruitEndingState::Fading)
    {
        if (Player->PlayerCameraManager && Player->PlayerCameraManager->FadeAmount >= 1.0f)
        {
            FinishWhiteFade(*Player);
        }
        return;
    }

    if (VRPlayer)
    {
        const USphereComponent* RightHand = VRPlayer->GetRightHandTouch();
        const UCapsuleComponent* SpiritCapsule = IsValid(Spirit) ? Spirit->GetCapsuleComponent() : nullptr;
        VRPlayer->UpdateSpiritContactHaptic(RightHand->GetCollisionEnabled() != ECollisionEnabled::NoCollision &&
            SphereOverlapsCapsule(RightHand->GetComponentLocation(), RightHand->GetScaledSphereRadius(), SpiritCapsule));
    }
    if (State == EGoldenFruitEndingState::Available)
    {
        if (!IsValid(WorldFruit) || !IsValid(DialogueStation) || Player->IsMoveInputIgnored())
        {
            PickupHint->SetVisibility(false);
            return;
        }

        const FBoxSphereBounds FruitBounds = WorldFruit->GetStaticMeshComponent()->Bounds;
        if (VRPlayer)
        {
            const USphereComponent* HandTouch = VRPlayer->GetRightHandTouch();
            const float ContactDistance = FruitBounds.SphereRadius + HandTouch->GetScaledSphereRadius() + VRPickupPadding;
            if (VRPlayer->GetRightGrip()->IsTracked() &&
                FVector::DistSquared(HandTouch->GetComponentLocation(), FruitBounds.Origin) <= FMath::Square(ContactDistance))
            {
                PickUpFruit();
                VRPlayer->PlayContactHaptic();
            }
        }
        else
        {
            FVector ViewLocation;
            FRotator ViewRotation;
            Player->GetPlayerViewPoint(ViewLocation, ViewRotation);
            const bool bInRange = FVector::DistSquared(ViewLocation, FruitBounds.Origin) <= FMath::Square(DesktopPickupRange);
            PickupHint->SetVisibility(bInRange);
            if (bInRange)
            {
                const FVector HintLocation = FruitBounds.Origin + FVector(0, 0, FruitBounds.SphereRadius + 12.0);
                PickupHint->SetWorldLocationAndRotation(HintLocation, (ViewLocation - HintLocation).Rotation());
                if (Player->WasInputKeyJustPressed(EKeys::F))
                {
                    PickUpFruit();
                }
            }
        }
    }

    if (bHasFruit)
    {
        UpdateHeldFruit(*Player);
    }
    if (State == EGoldenFruitEndingState::Choosing && !VRPlayer && !Player->IsMoveInputIgnored())
    {
        if (Player->WasInputKeyJustPressed(EKeys::T))
        {
            ChooseEnding(false);
        }
        else if (Player->WasInputKeyJustPressed(EKeys::G))
        {
            ChooseEnding(true);
        }
    }
}

void AGoldenFruitEnding::PickUpFruit()
{
    State = EGoldenFruitEndingState::PickupDialogue;
    bHasFruit = true;
    PickupHint->SetVisibility(false);
    WorldFruit->SetActorEnableCollision(false);
    WorldFruit->SetActorHiddenInGame(true);
    DialogueStation->BeginEnding();
    DialogueStation->QueueScriptedDialogue(PickupDialogue,
        FSimpleDelegate::CreateUObject(this, &AGoldenFruitEnding::OnPickupDialogueFinished));
}

void AGoldenFruitEnding::UpdateHeldFruit(const APlayerController& Player)
{
    const auto* VRPlayer = Cast<AGoldenFruitVRCharacter>(Player.GetPawn());
    FVector ViewLocation;
    FRotator ViewRotation;
    Player.GetPlayerViewPoint(ViewLocation, ViewRotation);

    const float PhysicalScale = VRPlayer ? UHeadMountedDisplayFunctionLibrary::GetWorldToMetersScale(this) / 100.0f : 1.0f;
    if (VRPlayer)
    {
        UMotionControllerComponent* Grip = VRPlayer->GetRightGrip();
        if (HeldFruit->GetAttachParent() != Grip)
        {
            HeldFruit->AttachToComponent(Grip, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
        }
        HeldFruit->SetRelativeTransform(GetVRHeldFruitTransform(PhysicalScale));
        HeldFruit->SetVisibility(Grip->IsTracked());
    }
    else
    {
        const FTransform ViewTransform(ViewRotation, ViewLocation);
        HeldFruit->SetWorldTransform(DesktopFruitTransform * ViewTransform);
        HeldFruit->SetVisibility(true);
    }

    const bool bShowChoice = State == EGoldenFruitEndingState::Choosing && HeldFruit->IsVisible();
    ChoiceHint->SetVisibility(bShowChoice);
    if (bShowChoice)
    {
        const FBoxSphereBounds& FruitBounds = HeldFruit->Bounds;
        const FVector ViewUp = ViewRotation.RotateVector(FVector::UpVector);
        const double TopExtent = FVector::DotProduct(FruitBounds.BoxExtent, ViewUp.GetAbs());
        FVector HintOffset = ChoiceHintOffset;
        HintOffset.Z = FMath::Max(0.0, HintOffset.Z);
        const FVector HintLocation = FruitBounds.Origin + ViewUp * TopExtent +
            ViewRotation.RotateVector(HintOffset * PhysicalScale);
        const float TextSize = ChoiceHintSize * PhysicalScale;
        if (!FMath::IsNearlyEqual(ChoiceHint->WorldSize, TextSize))
        {
            ChoiceHint->SetWorldSize(TextSize);
        }
        ChoiceHint->SetWorldLocationAndRotation(HintLocation, (ViewLocation - HintLocation).Rotation());
        const FText HintText = VRPlayer
            ? (IsFruitTouchingSpirit() ? LOCTEXT("VRGive", "RT  Give it away") : LOCTEXT("VRKeep", "RT  Keep it"))
            : LOCTEXT("DesktopChoices", "T  Keep it<br>G  Give it away");
        if (!ChoiceHint->Text.EqualTo(HintText))
        {
            ChoiceHint->SetText(HintText);
        }
    }
}

bool AGoldenFruitEnding::IsFruitTouchingSpirit() const
{
    // Test the held mesh sphere against the companion's existing capsule.
    // This keeps the fruit out of the physics simulation while it follows the controller.
    const FBoxSphereBounds FruitBounds = HeldFruit->Bounds;
    return SphereOverlapsCapsule(FruitBounds.Origin, FruitBounds.SphereRadius,
        IsValid(Spirit) ? Spirit->GetCapsuleComponent() : nullptr);
}

void AGoldenFruitEnding::OnPickupDialogueFinished()
{
    if (ChoicePromptDelay <= 0.0f)
    {
        ShowChoices();
        return;
    }
    GetWorldTimerManager().SetTimer(StoryTimer, this, &AGoldenFruitEnding::ShowChoices, ChoicePromptDelay, false);
}

void AGoldenFruitEnding::ShowChoices()
{
    State = EGoldenFruitEndingState::Choosing;
}

void AGoldenFruitEnding::OnRightInteractPressed()
{
    if (State != EGoldenFruitEndingState::Choosing) { return; }

    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    const auto* VRPlayer = Player ? Cast<AGoldenFruitVRCharacter>(Player->GetPawn()) : nullptr;
    if (VRPlayer && VRPlayer->GetRightGrip()->IsTracked())
    {
        ChooseEnding(IsFruitTouchingSpirit());
    }
}

void AGoldenFruitEnding::ChooseEnding(bool bGive)
{
    if (!IsValid(DialogueStation)) { return; }

    bGaveFruit = bGive;
    State = bGive ? EGoldenFruitEndingState::GiveDialogue : EGoldenFruitEndingState::KeepDialogue;
    ChoiceHint->SetVisibility(false);
    if (bGive)
    {
        bHasFruit = false;
        HeldFruit->SetVisibility(false);
    }
    DialogueStation->QueueScriptedDialogue(bGive ? GiveDialogue : KeepDialogue,
        FSimpleDelegate::CreateUObject(this, &AGoldenFruitEnding::OnEndingDialogueFinished));
}

void AGoldenFruitEnding::OnEndingDialogueFinished()
{
    if (State == EGoldenFruitEndingState::KeepDialogue && IsValid(DialogueStation))
    {
        DialogueStation->HideTablet();
    }

    State = EGoldenFruitEndingState::WaitingToFade;
    if (EndingFadeDelay <= 0.0f)
    {
        StartWhiteFade();
        return;
    }
    GetWorldTimerManager().SetTimer(StoryTimer, this, &AGoldenFruitEnding::StartWhiteFade, EndingFadeDelay, false);
}

void AGoldenFruitEnding::StartWhiteFade()
{
    if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
    {
        if (APlayerCameraManager* Camera = Player->PlayerCameraManager)
        {
            State = EGoldenFruitEndingState::Fading;
            if (AGoldenFruitVRCharacter* VRPlayer = Cast<AGoldenFruitVRCharacter>(Player->GetPawn()))
            {
                VRPlayer->UpdateSpiritContactHaptic(false);
            }
            Player->SetIgnoreMoveInput(true);
            Player->SetIgnoreLookInput(true);
            Camera->StartCameraFade(0.0f, 1.0f, WhiteFadeDuration, FLinearColor::White, false, true);
        }
    }
}

void AGoldenFruitEnding::RecordSpiritVisibility(const APlayerController& Player, float DeltaSeconds)
{
    const ULocalPlayer* LocalPlayer = Player.GetLocalPlayer();
    const UGameViewportClient* ViewportClient = GetWorld()->GetGameViewport();
    FViewport* Viewport = ViewportClient ? ViewportClient->Viewport : nullptr;
    if (!LocalPlayer || !Viewport || (RunSeconds == 0.0 && Player.IsMoveInputIgnored()))
    {
        return;
    }

    const bool bStereo = GEngine->IsStereoscopic3D(Viewport);
    if (bStereo)
    {
        bool bUsesVRFocus;
        bool bHasVRFocus;
        UHeadMountedDisplayFunctionLibrary::GetVRFocusState(bUsesVRFocus, bHasVRFocus);
        if ((bUsesVRFocus && !bHasVRFocus) ||
            UHeadMountedDisplayFunctionLibrary::GetHMDWornState() == EHMDWornState::NotWorn)
        {
            return;
        }
    }

    RunSeconds += DeltaSeconds;
    const USkeletalMeshComponent* Mesh = IsValid(Spirit) && !Spirit->IsHidden() ? Spirit->GetMesh() : nullptr;
    if (!IsValid(Mesh) || !Mesh->IsVisible()) { return; }

    const FBoxSphereBounds& Bounds = Mesh->Bounds;
    const FVector Body = Bounds.Origin;
    const FVector Height(0.0, 0.0, Bounds.BoxExtent.Z * 0.65);
    const FVector Points[] = {Body, Body + Height, Body - Height};
    FCollisionQueryParams Params(SCENE_QUERY_STAT(GoldenFruitSpiritVisibility), true, Player.GetPawn());
    Params.AddIgnoredActor(Spirit);
    const int32 FirstView = bStereo ? 0 : INDEX_NONE;
    const int32 LastView = bStereo ? 1 : INDEX_NONE;
    for (int32 ViewIndex = FirstView; ViewIndex <= LastView; ++ViewIndex)
    {
        FSceneViewProjectionData View;
        if (LocalPlayer->GetProjectionData(Viewport, View, ViewIndex))
        {
            for (const FVector& Point : Points)
            {
                if (IsPointVisible(*GetWorld(), View, Point, Params))
                {
                    SpiritVisibleSeconds += DeltaSeconds;
                    return;
                }
            }
        }
    }
}

void AGoldenFruitEnding::ApplyPreviousRunAttitude()
{
    const FString& Slot = GetRunMemorySlot(*GetWorld());
    if (!UGameplayStatics::DoesSaveGameExist(Slot, 0)) { return; }
    const auto* Run = Cast<UGoldenFruitCompletedRun>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
    if (!Run || !Run->HasValidTiming())
    {
        UE_LOG(LogGoldenFruitRun, Warning, TEXT("Could not read completed run from %s."), *Slot);
        return;
    }

    DialogueStation->DialogueAttitude = Run->GetNextAttitude(SpiritVisibilityThreshold);
    UE_LOG(LogGoldenFruitRun, Display, TEXT("Loaded %s: visible %.2fs / %.2fs (%.2f%%), gave fruit=%s, attitude=%s"),
        *Slot, Run->SpiritVisibleSeconds, Run->TotalSeconds, Run->GetSpiritVisibleRatio() * 100.0,
        Run->bGaveFruit ? TEXT("true") : TEXT("false"), *UEnum::GetValueAsString(DialogueStation->DialogueAttitude));
}

void AGoldenFruitEnding::FinishWhiteFade(APlayerController& Player)
{
    State = EGoldenFruitEndingState::WhiteScreen;
    UGoldenFruitCompletedRun* Run = NewObject<UGoldenFruitCompletedRun>();
    Run->TotalSeconds = RunSeconds;
    Run->SpiritVisibleSeconds = SpiritVisibleSeconds;
    Run->bGaveFruit = bGaveFruit;
    const FString& Slot = GetRunMemorySlot(*GetWorld());
    if (Run->HasValidTiming() && UGameplayStatics::SaveGameToSlot(Run, Slot, 0))
    {
        UE_LOG(LogGoldenFruitRun, Display, TEXT("Saved %s: visible %.2fs / %.2fs (%.2f%%), gave fruit=%s, next attitude=%s"),
            *Slot, Run->SpiritVisibleSeconds, Run->TotalSeconds, Run->GetSpiritVisibleRatio() * 100.0,
            bGaveFruit ? TEXT("true") : TEXT("false"), *UEnum::GetValueAsString(Run->GetNextAttitude(SpiritVisibilityThreshold)));
    }
    else
    {
        UE_LOG(LogGoldenFruitRun, Warning, TEXT("Could not save completed run to %s."), *Slot);
    }

    if (IsValid(DialogueStation))
    {
        DialogueStation->HideTablet();
        DialogueStation->EnableEndingRestart();
    }
    ShowEndingSubtitle(Player);
}

void AGoldenFruitEnding::ShowEndingSubtitle(APlayerController& Player)
{
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    ULocalPlayer* LocalPlayer = Player.GetLocalPlayer();
    if (!Viewport || !LocalPlayer) { return; }

    const auto* Game = GetGameInstance<UGoldenFruitGameInstance>();
    const bool bEnglish = !Game || Game->UsesEnglishDialogue();
    const bool bStereo = GEngine->IsStereoscopic3D(Viewport->Viewport);
    const FText Message = bEnglish
        ? LOCTEXT("ThanksEnglish", "Thank you for playing. The spirit will remember your choice.")
        : LOCTEXT("ThanksChinese", "感谢游玩，精灵会记住你的选择。");
    FText RestartHint;
    if (bStereo)
    {
        RestartHint = bEnglish
            ? LOCTEXT("RestartVREnglish", "Press LT and RT together to start over")
            : LOCTEXT("RestartVRChinese", "同时按下 LT 和 RT 重新开始");
    }
    else
    {
        RestartHint = bEnglish
            ? LOCTEXT("RestartDesktopEnglish", "Press LT and RT together or press Enter to start over")
            : LOCTEXT("RestartDesktopChinese", "同时按下 LT 和 RT，或按 Enter 重新开始");
    }

    EndingSubtitle = SNew(SOverlay)
        .Visibility(EVisibility::HitTestInvisible)
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(24.0f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .Text(Message)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 44))
                .ColorAndOpacity(FSlateColor(FLinearColor(0.03f, 0.03f, 0.03f)))
                .Justification(ETextJustify::Center)
                .AutoWrapText(true)
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 20.0f, 0.0f, 0.0f)
            [
                SNew(STextBlock)
                .Text(RestartHint)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 27))
                .ColorAndOpacity(FSlateColor(FLinearColor(0.18f, 0.18f, 0.18f)))
                .Justification(ETextJustify::Center)
                .AutoWrapText(true)
            ]
        ];
    EndingSubtitle->SetRenderOpacity(0.0f);

    if (bStereo)
    {
        // Render the subtitle to a texture for OpenXR composition above the camera fade.
        SubtitleSurface = NewObject<UWidgetComponent>(this, TEXT("EndingSubtitleSurface"));
        SubtitleSurface->SetupAttachment(GetRootComponent());
        SubtitleSurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SubtitleSurface->SetCastShadow(false);
        SubtitleSurface->SetRenderInMainPass(false);
        SubtitleSurface->SetRenderInDepthPass(false);
        SubtitleSurface->SetDrawSize(FVector2D(1600.0, 384.0));
        SubtitleSurface->SetBlendMode(EWidgetBlendMode::Transparent);
        SubtitleSurface->SetBackgroundColor(FLinearColor::Transparent);
        SubtitleSurface->SetTickWhenOffscreen(true);
        SubtitleSurface->SetManuallyRedraw(true);
        SubtitleSurface->RegisterComponent();
        SubtitleSurface->SetSlateWidget(EndingSubtitle);
    }
    else
    {
        SubtitleViewportPlayer = LocalPlayer;
        Viewport->AddViewportWidgetForPlayer(LocalPlayer, EndingSubtitle.ToSharedRef(), 1000);
    }
}

void AGoldenFruitEnding::UpdateEndingSubtitle(float DeltaSeconds)
{
    if (!EndingSubtitle.IsValid()) { return; }
    const float Duration = FMath::Max(SubtitleFadeDuration, 0.01f);
    if (SubtitleFadeSeconds < Duration)
    {
        SubtitleFadeSeconds = FMath::Min(SubtitleFadeSeconds + DeltaSeconds, Duration);
        EndingSubtitle->SetRenderOpacity(FMath::SmoothStep(0.0f, Duration, SubtitleFadeSeconds));
        if (SubtitleSurface) { SubtitleSurface->RequestRedraw(); }
    }
    if (SubtitleSurface && !SubtitleLayer)
    {
        if (UTextureRenderTarget2D* Texture = SubtitleSurface->GetRenderTarget())
        {
            SubtitleLayer = NewObject<UGoldenFruitEndingStereoLayer>(this, TEXT("EndingSubtitleLayer"));
            SubtitleLayer->SetTexture(Texture);
            SubtitleLayer->RegisterComponent();
        }
    }
}

void AGoldenFruitEnding::RestartFromBeginning()
{
    if (State != EGoldenFruitEndingState::WhiteScreen) { return; }
    State = EGoldenFruitEndingState::Restarting;
    const UWorld* World = GetWorld();
    const FName Map(*UWorld::RemovePIEPrefix(World->GetPackage()->GetName()));
    const FString Options = World->GetAuthGameMode<AGoldenFruitVRGameMode>()
        ? TEXT("game=/Script/GoldenFruitDialogue.GoldenFruitVRGameMode") : FString();
    UGameplayStatics::OpenLevel(this, Map, true, Options);
}

void AGoldenFruitEnding::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(StoryTimer);
    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
        Viewport && SubtitleViewportPlayer.IsValid() && EndingSubtitle.IsValid())
    {
        Viewport->RemoveViewportWidgetForPlayer(SubtitleViewportPlayer.Get(), EndingSubtitle.ToSharedRef());
    }
    if (SubtitleLayer) { SubtitleLayer->DestroyComponent(); }
    if (SubtitleSurface) { SubtitleSurface->DestroyComponent(); }
    EndingSubtitle.Reset();
    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (AGoldenFruitVRCharacter* VRPlayer = Player ? Cast<AGoldenFruitVRCharacter>(Player->GetPawn()) : nullptr)
    {
        VRPlayer->UpdateSpiritContactHaptic(false);
    }
    if (IsValid(DialogueStation))
    {
        DialogueStation->OnRightInteractPressed.RemoveAll(this);
        DialogueStation->OnEndingRestartPressed.RemoveAll(this);
    }
    Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE
