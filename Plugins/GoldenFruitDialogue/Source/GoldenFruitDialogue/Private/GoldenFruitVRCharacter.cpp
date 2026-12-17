#include "GoldenFruitVRCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Haptics/HapticFeedbackEffect_Curve.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "IXRTrackingSystem.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "MotionControllerComponent.h"
#include "StereoRendering.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngine.h"
#endif

namespace
{
const FVector LeftHandGripOffset(-2.98, -3.5, 4.56);
const FVector RightHandGripOffset(-2.98, 3.5, 4.56);
const FName SwitchHapticTag(TEXT("GoldenFruitSwitchHaptic"));

void SetConstantHapticAmplitude(UHapticFeedbackEffect_Curve& Effect, float Duration)
{
    FRichCurve* Amplitude = Effect.HapticDetails.Amplitude.GetRichCurve();
    Amplitude->Reset();
    Amplitude->AddKey(0.0f, 1.0f);
    Amplitude->AddKey(Duration, 1.0f);
}

FTransform MakeHandMeshTransform(const USkeletalMeshComponent& Mesh, const FVector& GripOffset, float PhysicalScale)
{
    return FTransform(Mesh.GetRelativeRotation(), GripOffset * PhysicalScale, FVector(PhysicalScale));
}

void UpdateTrackedHand(UMotionControllerComponent& Controller, USkeletalMeshComponent& Mesh,
    USphereComponent& Touch, const FVector& GripOffset, float PhysicalScale)
{
    Mesh.SetRelativeTransform(MakeHandMeshTransform(Mesh, GripOffset, PhysicalScale));
    const bool bTracked = Controller.IsTracked();
    Mesh.SetVisibility(bTracked);
    const ECollisionEnabled::Type Collision = bTracked ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision;
    if (Touch.GetCollisionEnabled() != Collision)
    {
        Touch.SetCollisionEnabled(Collision);
    }
}
}

TSubclassOf<AGameModeBase> UGoldenFruitGameInstance::OverrideGameModeClass(TSubclassOf<AGameModeBase> GameModeClass,
    const FString& MapName, const FString& Options, const FString& Portal) const
{
    const FWorldContext* Context = GetWorldContext();
    if (Context && GameModeClass &&
        GameModeClass->GetPathName() == TEXT("/Game/GoldenFruit/Blueprints/BP_GoldenFruitDesktopMode.BP_GoldenFruitDesktopMode_C"))
    {
        if (Context->WorldType == EWorldType::Game && IStereoRendering::IsStartInVR() && GEngine &&
            UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayConnected())
        {
            return AGoldenFruitVRGameMode::StaticClass();
        }
#if WITH_EDITOR
        if (GEditor && GEditor->IsVRPreviewActive() && Context->WorldType == EWorldType::PIE && Context->bIsPrimaryPIEInstance)
        {
            return AGoldenFruitVRGameMode::StaticClass();
        }
#endif
    }
    return Super::OverrideGameModeClass(GameModeClass, MapName, Options, Portal);
}

void UGoldenFruitGameInstance::ToggleDialogueLanguage()
{
    bUseEnglishDialogue = !bUseEnglishDialogue;
    OnDialogueLanguageChanged.Broadcast(bUseEnglishDialogue);
    if (HasActiveSceneSubtitle())
    {
        RefreshSceneSubtitle.ExecuteIfBound();
    }
}

FText UGoldenFruitGameInstance::GetLocalizedSceneDialoguePage(const UObject* WorldContextObject, int32 PageIndex,
    const TArray<FText>& DialoguePages, const TArray<FText>& ChineseDialoguePages)
{
    const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
    const auto* Game = World ? World->GetGameInstance<UGoldenFruitGameInstance>() : nullptr;
    if (Game && !Game->UsesEnglishDialogue() && ChineseDialoguePages.IsValidIndex(PageIndex) &&
        !ChineseDialoguePages[PageIndex].IsEmptyOrWhitespace())
    {
        return ChineseDialoguePages[PageIndex];
    }
    return DialoguePages.IsValidIndex(PageIndex) ? DialoguePages[PageIndex] : FText::GetEmpty();
}

void UGoldenFruitGameInstance::RegisterSceneSubtitle(AActor* Trigger, FGoldenFruitRefreshSceneSubtitle Refresh)
{
    if (auto* Game = Trigger ? Trigger->GetGameInstance<UGoldenFruitGameInstance>() : nullptr)
    {
        Game->ActiveSceneSubtitle = Trigger;
        Game->RefreshSceneSubtitle = MoveTemp(Refresh);
    }
}

void UGoldenFruitGameInstance::UnregisterSceneSubtitle(AActor* Trigger)
{
    if (auto* Game = Trigger ? Trigger->GetGameInstance<UGoldenFruitGameInstance>() : nullptr;
        Game && Game->ActiveSceneSubtitle.Get() == Trigger)
    {
        Game->ActiveSceneSubtitle.Reset();
        Game->RefreshSceneSubtitle.Unbind();
    }
}

AGoldenFruitVRGameMode::AGoldenFruitVRGameMode()
{
    static const ConstructorHelpers::FClassFinder<AGoldenFruitVRCharacter> VRPawn(
        TEXT("/Game/GoldenFruit/Blueprints/BP_GoldenFruitVRCharacter"));
    UClass* PawnClass = VRPawn.Class.Get();
    DefaultPawnClass = PawnClass ? PawnClass : AGoldenFruitVRCharacter::StaticClass();
}

AGoldenFruitVRCharacter::AGoldenFruitVRCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    bUseControllerRotationYaw = false;
    GetCapsuleComponent()->InitCapsuleSize(34.0f, 96.0f);
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetCharacterMovement()->bOrientRotationToMovement = false;
    GetCharacterMovement()->MaxWalkSpeed = 375.0f;
    GetCharacterMovement()->AirControl = 0.6f;

    VROrigin = CreateDefaultSubobject<USceneComponent>(TEXT("VROrigin"));
    VROrigin->SetupAttachment(GetCapsuleComponent());
    VROrigin->SetRelativeLocation(FVector(0.0, 0.0, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));

    VRCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("VRCamera"));
    VRCamera->SetupAttachment(VROrigin);
    VRCamera->bLockToHmd = true;
    VRCamera->bUsePawnControlRotation = false;

    LeftController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftGrip"));
    LeftController->SetupAttachment(VROrigin);
    LeftController->SetTrackingMotionSource(TEXT("LeftGrip"));
    RightController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightGrip"));
    RightController->SetupAttachment(VROrigin);
    RightController->SetTrackingMotionSource(TEXT("RightGrip"));

    static const ConstructorHelpers::FObjectFinder<USkeletalMesh> LeftMesh(
        TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_left.SKM_MannyXR_left"));
    static const ConstructorHelpers::FObjectFinder<USkeletalMesh> RightMesh(
        TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_right.SKM_MannyXR_right"));

    LeftHandMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("LeftHandMesh"));
    LeftHandMesh->SetupAttachment(LeftController);
    LeftHandMesh->SetSkeletalMesh(LeftMesh.Object);
    LeftHandMesh->SetCollisionProfileName(TEXT("NoCollision"));
    LeftHandMesh->SetGenerateOverlapEvents(false);
    LeftHandMesh->SetVisibility(false);
    LeftHandMesh->SetRelativeLocationAndRotation(LeftHandGripOffset, FRotator(-25.0, -180.0, 90.0));
    RightHandMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("RightHandMesh"));
    RightHandMesh->SetupAttachment(RightController);
    RightHandMesh->SetSkeletalMesh(RightMesh.Object);
    RightHandMesh->SetCollisionProfileName(TEXT("NoCollision"));
    RightHandMesh->SetGenerateOverlapEvents(false);
    RightHandMesh->SetVisibility(false);
    RightHandMesh->SetRelativeLocationAndRotation(RightHandGripOffset, FRotator(25.0, 0.0, 90.0));

    const auto CreateHandTouch = [this](FName Name, USkeletalMeshComponent* HandMesh, FName FingerBone)
    {
        USphereComponent* Touch = CreateDefaultSubobject<USphereComponent>(Name);
        Touch->SetupAttachment(HandMesh, FingerBone);
        Touch->InitSphereRadius(4.5f);
        Touch->SetCollisionObjectType(ECC_GameTraceChannel2);
        Touch->SetCollisionResponseToAllChannels(ECR_Ignore);
        Touch->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
        Touch->ComponentTags.Add(TEXT("GoldenFruitHandTouch"));
        Touch->SetGenerateOverlapEvents(true);
        Touch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        return Touch;
    };
    LeftHandTouch = CreateHandTouch(TEXT("LeftHandTouch"), LeftHandMesh, TEXT("index_03_l"));
    RightHandTouch = CreateHandTouch(TEXT("RightHandTouch"), RightHandMesh, TEXT("index_03_r"));
    RightHandTouch->OnComponentBeginOverlap.AddDynamic(this, &AGoldenFruitVRCharacter::OnRightHandBeginOverlap);

    static const ConstructorHelpers::FObjectFinder<UInputMappingContext> Mapping(
        TEXT("/Game/GoldenFruit/Input/IMC_GoldenFruitVR.IMC_GoldenFruitVR"));
    static const ConstructorHelpers::FObjectFinder<UInputAction> MoveInput(
        TEXT("/Game/GoldenFruit/Input/IA_GoldenFruitVRMove.IA_GoldenFruitVRMove"));
    static const ConstructorHelpers::FObjectFinder<UInputAction> JumpInput(
        TEXT("/Game/GoldenFruit/Input/IA_GoldenFruitVRJump.IA_GoldenFruitVRJump"));
    static const ConstructorHelpers::FObjectFinder<UInputAction> TurnInput(
        TEXT("/Game/GoldenFruit/Input/IA_GoldenFruitVRTurn.IA_GoldenFruitVRTurn"));
    VRMapping = Mapping.Object;
    MoveAction = MoveInput.Object;
    JumpAction = JumpInput.Object;
    TurnAction = TurnInput.Object;
}

UMotionControllerComponent* AGoldenFruitVRCharacter::GetRightGrip() const
{
    return RightController;
}

USphereComponent* AGoldenFruitVRCharacter::GetRightHandTouch() const
{
    return RightHandTouch;
}

#if WITH_EDITOR
void AGoldenFruitVRCharacter::ConfigurePreviewHand(USkeletalMeshComponent& PreviewHand, bool bLeft, float PhysicalScale) const
{
    const USkeletalMeshComponent& Source = bLeft ? *LeftHandMesh : *RightHandMesh;
    PreviewHand.SetSkeletalMesh(Source.GetSkeletalMeshAsset());
    for (int32 Index = 0; Index < Source.GetNumMaterials(); ++Index)
    {
        PreviewHand.SetMaterial(Index, Source.GetMaterial(Index));
    }
    PreviewHand.SetRelativeTransform(MakeHandMeshTransform(Source, bLeft ? LeftHandGripOffset : RightHandGripOffset, PhysicalScale));
}
#endif

void AGoldenFruitVRCharacter::PlayDialogueHaptic()
{
    PlayHapticPulse(EControllerHand::Left, 0.35f, HapticPulseDuration);
}

void AGoldenFruitVRCharacter::PlayContactHaptic(float DurationScale)
{
    const float Duration = HapticPulseDuration * DurationScale;
    if (PlayHapticPulse(EControllerHand::Right, 0.60f, Duration))
    {
        bSpiritContactHapticPlaying = false;
        RightPulseEndTime = GetWorld()->GetTimeSeconds() + Duration;
    }
}

bool AGoldenFruitVRCharacter::PlayHapticPulse(EControllerHand Hand, float Strength, float Duration)
{
    APlayerController* Player = Cast<APlayerController>(GetController());
    if (!Player || !Player->IsLocalController() || !FMath::IsFinite(Duration) || Duration <= 0.0f)
    {
        return false;
    }

    auto& Pulse = Hand == EControllerHand::Left ? LeftHapticPulse : RightHapticPulse;
    if (!Pulse)
    {
        Pulse = NewObject<UHapticFeedbackEffect_Curve>(this);
    }
    const FRichCurve* Amplitude = Pulse->HapticDetails.Amplitude.GetRichCurveConst();
    if (Amplitude->GetNumKeys() == 0 || Amplitude->GetLastKey().Time != Duration)
    {
        SetConstantHapticAmplitude(*Pulse, Duration);
    }
    Player->PlayHapticEffect(Pulse, Hand, Strength);
    return true;
}

void AGoldenFruitVRCharacter::UpdateSpiritContactHaptic(bool bTouchingSpirit)
{
    const bool bShouldPlay = bTouchingSpirit && GetWorld()->GetTimeSeconds() >= RightPulseEndTime;
    if (bShouldPlay == bSpiritContactHapticPlaying)
    {
        return;
    }

    APlayerController* Player = Cast<APlayerController>(GetController());
    if (!Player || !Player->IsLocalController())
    {
        bSpiritContactHapticPlaying = false;
        return;
    }
    bSpiritContactHapticPlaying = bShouldPlay;
    if (!bShouldPlay)
    {
        Player->StopHapticEffect(EControllerHand::Right);
        return;
    }

    if (!SpiritContactHaptic)
    {
        SpiritContactHaptic = NewObject<UHapticFeedbackEffect_Curve>(this);
        SetConstantHapticAmplitude(*SpiritContactHaptic, 60.0f);
    }
    Player->PlayHapticEffect(SpiritContactHaptic, EControllerHand::Right, 0.30f, true);
}

void AGoldenFruitVRCharacter::OnRightHandBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
    UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    if (OtherComponent && OtherComponent->ComponentHasTag(SwitchHapticTag))
    {
        PlayContactHaptic();
    }
}

void AGoldenFruitVRCharacter::PawnClientRestart()
{
    Super::PawnClientRestart();
    RemoveVRInput();
    if (const APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
        {
            UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
            if (VRMapping)
            {
                Subsystem->AddMappingContext(VRMapping, 10);
                InputSubsystem = Subsystem;
            }
        }
    }
}

void AGoldenFruitVRCharacter::UnPossessed()
{
    RemoveVRInput();
    LeftHandTouch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RightHandTouch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Super::UnPossessed();
}

void AGoldenFruitVRCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    RemoveVRInput();
    Super::EndPlay(EndPlayReason);
}

void AGoldenFruitVRCharacter::RemoveVRInput()
{
    UpdateSpiritContactHaptic(false);
    RightPulseEndTime = 0.0;
    ResetTurn();
    StopJumping();
    if (auto* Subsystem = InputSubsystem.Get())
    {
        Subsystem->RemoveMappingContext(VRMapping);
        InputSubsystem.Reset();
    }
}

void AGoldenFruitVRCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
    auto* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
    if (!ensure(Input && MoveAction && JumpAction && TurnAction))
    {
        return;
    }

    Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AGoldenFruitVRCharacter::Move);
    Input->BindAction(JumpAction, ETriggerEvent::Started, this, &AGoldenFruitVRCharacter::StartJump);
    Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &AGoldenFruitVRCharacter::StopJumping);
    Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &AGoldenFruitVRCharacter::StopJumping);
    Input->BindAction(TurnAction, ETriggerEvent::Triggered, this, &AGoldenFruitVRCharacter::Turn);
    Input->BindAction(TurnAction, ETriggerEvent::Completed, this, &AGoldenFruitVRCharacter::ResetTurn);
    Input->BindAction(TurnAction, ETriggerEvent::Canceled, this, &AGoldenFruitVRCharacter::ResetTurn);
}

void AGoldenFruitVRCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (IsLocallyControlled())
    {
        FollowTrackedHead();
        // Keep the rendered hands and their touch volumes at the same physical size.
        const float PhysicalScale = UHeadMountedDisplayFunctionLibrary::GetWorldToMetersScale(this) / 100.0f;
        UpdateTrackedHand(*LeftController, *LeftHandMesh, *LeftHandTouch, LeftHandGripOffset, PhysicalScale);
        UpdateTrackedHand(*RightController, *RightHandMesh, *RightHandTouch, RightHandGripOffset, PhysicalScale);
    }
}

void AGoldenFruitVRCharacter::FollowTrackedHead()
{
    FQuat Orientation;
    FVector TrackingPosition;
    if (!GEngine || !UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled() || !GEngine->XRSystem ||
        !GEngine->XRSystem->GetCurrentPose(IXRTrackingSystem::HMDDeviceId, Orientation, TrackingPosition))
    {
        return;
    }

    const FVector CapsuleLocation = GetActorLocation();
    FVector Delta = VROrigin->GetComponentTransform().TransformPosition(TrackingPosition) - CapsuleLocation;
    Delta.Z = 0.0;
    if (!Delta.IsNearlyZero(0.1))
    {
        // The capsule follows physical steps. Counter the swept displacement so the view stays in tracking space.
        GetCharacterMovement()->MoveUpdatedComponent(Delta, GetActorQuat(), true);
        VROrigin->AddWorldOffset(CapsuleLocation - GetActorLocation());
    }
}

void AGoldenFruitVRCharacter::AlignHeadAfterTeleport()
{
    FQuat Orientation;
    FVector TrackingPosition;
    if (GEngine && GEngine->XRSystem &&
        GEngine->XRSystem->GetCurrentPose(IXRTrackingSystem::HMDDeviceId, Orientation, TrackingPosition))
    {
        FVector Offset = GetActorLocation() - VROrigin->GetComponentTransform().TransformPosition(TrackingPosition);
        Offset.Z = 0.0;
        VROrigin->AddWorldOffset(Offset);
    }
}

void AGoldenFruitVRCharacter::Move(const FInputActionValue& Value)
{
    const FVector2D Stick = Value.Get<FVector2D>();
    constexpr double DeadZone = 0.18;
    const double Strength = Stick.Size();
    if (Strength <= DeadZone)
    {
        return;
    }

    const double Magnitude = (FMath::Min(Strength, 1.0) - DeadZone) / (1.0 - DeadZone);
    const FVector2D MoveInput = (Stick / Strength) * Magnitude;
    const FRotator Facing(0.0, VRCamera->GetComponentRotation().Yaw, 0.0);
    AddMovementInput(Facing.Vector(), MoveInput.Y);
    AddMovementInput(FRotationMatrix(Facing).GetUnitAxis(EAxis::Y), MoveInput.X);
}

void AGoldenFruitVRCharacter::StartJump()
{
    if (!IsMoveInputIgnored())
    {
        Jump();
    }
}

void AGoldenFruitVRCharacter::Turn(const FInputActionValue& Value)
{
    const float Stick = Value.Get<float>();
    if (FMath::Abs(Stick) < 0.25f)
    {
        ResetTurn();
    }
    else if (!bTurnLatched && FMath::Abs(Stick) >= 0.65f && !IsMoveInputIgnored())
    {
        bTurnLatched = true;
        const FVector HeadLocation = VRCamera->GetComponentLocation();
        AddActorWorldRotation(FRotator(0.0, FMath::Sign(Stick) * 30.0, 0.0));
        VROrigin->AddWorldOffset(HeadLocation - VRCamera->GetComponentLocation());
    }
}

void AGoldenFruitVRCharacter::ResetTurn()
{
    bTurnLatched = false;
}
