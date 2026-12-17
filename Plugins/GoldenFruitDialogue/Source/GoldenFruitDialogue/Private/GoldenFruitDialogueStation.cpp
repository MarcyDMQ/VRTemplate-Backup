#include "GoldenFruitDialogueStation.h"
#include "Blueprint/UserWidget.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "GoldenFruitLocalModelSubsystem.h"
#include "GoldenFruitSpeechSubsystem.h"
#include "GoldenFruitTabletScreen.h"
#include "GoldenFruitTabletVisuals.h"
#include "GoldenFruitTabletWidget.h"
#include "GoldenFruitVRCharacter.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "MotionControllerComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

#if WITH_EDITOR
#include "GoldenFruitHeldItemPreview.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitTablet, Log, All);

namespace
{
constexpr float TabletHalfWidth = 10.2f;
constexpr float TriggerChordWindow = 0.18f;
constexpr float ResetFadeOut = 0.12f;
constexpr float ResetFadeIn = 0.18f;
constexpr double CheckpointClearance = 8.0;
const FVector TabletGripPoint(0.0, TabletHalfWidth, -4.0);

// A small rounded solid body behind the world-space UMG screen (centimetres).
void BuildRoundedTablet(UProceduralMeshComponent* Mesh)
{
    constexpr float HalfHeight = 17.0f, Radius = 4.0f, HalfThickness = 0.4f;
    TArray<FVector2D> Outline;
    const FVector2D Centers[] = {{TabletHalfWidth-Radius,HalfHeight-Radius},{-TabletHalfWidth+Radius,HalfHeight-Radius},
        {-TabletHalfWidth+Radius,-HalfHeight+Radius},{TabletHalfWidth-Radius,-HalfHeight+Radius}};
    for (int32 Corner=0; Corner<4; ++Corner)
    {
        for (int32 Step=0; Step<=8; ++Step)
        {
            const float A = FMath::DegreesToRadians(Corner*90.0f+Step*90.0f/8.0f);
            Outline.Add(Centers[Corner]+FVector2D(FMath::Cos(A),FMath::Sin(A))*Radius);
        }
    }
    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV;
    TArray<int32> Triangles;
    const int32 Count=Outline.Num();
    for(int32 Face=0; Face<2; ++Face)
    {
        const int32 Base=Vertices.Num();
        const float X=Face==0 ? HalfThickness : -HalfThickness;
        Vertices.Add(FVector(X,0,0)); Normals.Add(FVector(Face==0 ? 1 : -1,0,0)); UV.Add(FVector2D(0.5,0.5));
        for(const FVector2D& Point:Outline)
        {
            Vertices.Add(FVector(X,Point.X,Point.Y)); Normals.Add(FVector(Face==0 ? 1 : -1,0,0));
            UV.Add(FVector2D(Point.X/(TabletHalfWidth*2)+0.5f,Point.Y/(HalfHeight*2)+0.5f));
        }
        for(int32 I=0; I<Count; ++I)
        {
            Triangles.Append({Base, Base+1+(Face==0 ? I : (I+1)%Count), Base+1+(Face==0 ? (I+1)%Count : I)});
        }
    }
    for(int32 I=0; I<Count; ++I)
    {
        const FVector2D A=Outline[I], B=Outline[(I+1)%Count];
        const FVector N=FVector(0,B.Y-A.Y,A.X-B.X).GetSafeNormal();
        const int32 Base=Vertices.Num();
        Vertices.Append({FVector(HalfThickness,A.X,A.Y),FVector(-HalfThickness,A.X,A.Y),
            FVector(-HalfThickness,B.X,B.Y),FVector(HalfThickness,B.X,B.Y)});
        for(int32 J=0; J<4; ++J) { Normals.Add(N); UV.Add(FVector2D(0,0)); }
        Triangles.Append({Base,Base+1,Base+2,Base,Base+2,Base+3});
    }
    Mesh->CreateMeshSection_LinearColor(0,Vertices,Triangles,Normals,UV,TArray<FLinearColor>(),TArray<FProcMeshTangent>(),false);
}
}

void GoldenFruitTabletVisuals::ConfigureBody(UProceduralMeshComponent& Body)
{
    Body.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body.SetCastShadow(false);
    BuildRoundedTablet(&Body);
    if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
    {
        UMaterialInstanceDynamic* BodyMaterial = UMaterialInstanceDynamic::Create(Material, &Body);
        BodyMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(FColor::FromHex(TEXT("3B554FFF"))));
        Body.SetMaterial(0, BodyMaterial);
    }
}

void GoldenFruitTabletVisuals::ConfigureScreen(UWidgetComponent& Screen)
{
    Screen.SetWidgetSpace(EWidgetSpace::World);
    Screen.SetDrawSize(FVector2D(720, 1200));
    Screen.SetRelativeScale3D(FVector(0.027));
    Screen.SetRelativeLocation(FVector(0.46, 0, 0));
    Screen.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Screen.SetCastShadow(false);
    Screen.SetTwoSided(false);
    Screen.SetTickWhenOffscreen(true);
}

// V enters typing; Escape must still exit while the editable field owns keyboard focus.
class FGoldenFruitTabletInputProcessor : public IInputProcessor
{
public:
    explicit FGoldenFruitTabletInputProcessor(AGoldenFruitDialogueStation* InOwner) : Owner(InOwner) {}
    virtual void Tick(float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

    virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override
    {
        AGoldenFruitDialogueStation* Station = Owner.Get();
        if (!Station || Event.IsControlDown() || Event.IsAltDown() || Event.IsCommandDown()) { return false; }

        UGameViewportClient* Viewport = Station->GetWorld()->GetGameViewport();
        const TSharedPtr<SViewport> GameView = Viewport ? Viewport->GetGameViewportWidget() : nullptr;
        const bool bTabletFocused = Station->Panel &&
            Station->Panel->HasInputFocus();
        const bool bGameFocused = GameView &&
            (GameView->HasAnyUserFocus().IsSet() || GameView->HasFocusedDescendants());
        const bool bOwnWindowActive = Station->bDialogueOpen && GameView &&
            SlateApp.GetActiveTopLevelWindow() == SlateApp.FindWidgetWindow(GameView.ToSharedRef());
        if (!bTabletFocused && !bGameFocused && !bOwnWindowActive) { return false; }

        if (Event.GetKey() == EKeys::L && !Event.IsRepeat() && !Station->bDialogueOpen && !bTabletFocused &&
            Station->TryToggleSceneSubtitleLanguage())
        {
            return true;
        }
        if (Event.GetKey() == EKeys::R && !Station->bDialogueOpen && !bTabletFocused)
        {
            return Event.IsRepeat() || Station->RequestPlayerReset();
        }
        if (Event.GetKey() == EKeys::V && !Station->bDialogueOpen && !Station->bEndingInProgress)
        {
            if (!Event.IsRepeat()) { Station->SetDialogueOpen(true); }
            return true;
        }
        if (Event.GetKey() == EKeys::Escape && Station->bDialogueOpen)
        {
            Station->SetDialogueOpen(false);
            return true;
        }
        return false;
    }

private:
    TWeakObjectPtr<AGoldenFruitDialogueStation> Owner;
};

AGoldenFruitDialogueStation::AGoldenFruitDialogueStation()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Dialogue = CreateDefaultSubobject<UGoldenFruitDialogueComponent>(TEXT("Dialogue"));
    TabletWidgetClass = FSoftObjectPath(TEXT("/Game/GoldenFruit/UI/WBP_TranslationPad.WBP_TranslationPad_C"));
    // OpenXR builds its action sets before BeginPlay, so these must be persistent
    // assets also registered in Enhanced Input's DefaultMappingContexts.
    static ConstructorHelpers::FObjectFinder<UInputAction> VoiceAction(TEXT("/Game/GoldenFruit/Input/IA_SpiritVoice.IA_SpiritVoice"));
    static ConstructorHelpers::FObjectFinder<UInputMappingContext> VoiceContext(TEXT("/Game/GoldenFruit/Input/IMC_SpiritVoice.IMC_SpiritVoice"));
    static ConstructorHelpers::FObjectFinder<UInputAction> InteractAction(
        TEXT("/Game/GoldenFruit/Input/IA_GoldenFruitVRInteract.IA_GoldenFruitVRInteract"));
    TabletInputAction = VoiceAction.Object;
    TabletInputContext = VoiceContext.Object;
    RightTriggerAction = InteractAction.Object;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void AGoldenFruitDialogueStation::BeginPlay()
{
    Super::BeginPlay();
    Dialogue->OnReply.AddDynamic(this, &AGoldenFruitDialogueStation::ShowReply);
    Dialogue->OnError.AddDynamic(this, &AGoldenFruitDialogueStation::ShowError);
    Dialogue->OnBusyChanged.AddDynamic(this, &AGoldenFruitDialogueStation::UpdateBusy);
    InitializeSpiritThinkingAudio();
    Speech = GetGameInstance()->GetSubsystem<UGoldenFruitSpeechSubsystem>();
    if (Speech)
    {
        Speech->OnTranscript.AddDynamic(this, &AGoldenFruitDialogueStation::ReceiveTranscript);
        Speech->OnError.AddDynamic(this, &AGoldenFruitDialogueStation::ShowError);
    }
    PlayerInputTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AGoldenFruitDialogueStation::InitializePlayerInput);
    if (bStartWithTablet)
    {
        GrantTablet();
    }
}

void AGoldenFruitDialogueStation::GrantTablet()
{
    if (!HasActorBegunPlay() || Panel || TabletGrantTimer.IsValid()) { return; }

    TabletGrantTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AGoldenFruitDialogueStation::AttachPanel);
}

void AGoldenFruitDialogueStation::BeginEnding()
{
    bEndingInProgress = true;
    FTimerManager& Timers = GetWorldTimerManager();
    Timers.ClearTimer(LeftTriggerTimer);
    Timers.ClearTimer(RightTriggerTimer);
    Timers.ClearTimer(RightInteractReleaseTimer);
    SendRightInteract(false);
    SetDialogueOpen(false);
    CancelVoiceInput();
    Dialogue->CancelPendingQuestion();
    GrantTablet();
}

void AGoldenFruitDialogueStation::EnableEndingRestart()
{
    bEndingRestartEnabled = true;
    UpdateEndingRestartChord();
}

void AGoldenFruitDialogueStation::UpdateEndingRestartChord()
{
    if (!bEndingRestartEnabled) { return; }
    if (!bLeftTriggerHeld && !bRightTriggerHeld)
    {
        bEndingRestartArmed = true;
    }
    else if (bEndingRestartArmed && bLeftTriggerHeld && bRightTriggerHeld)
    {
        bEndingRestartArmed = false;
        OnEndingRestartPressed.Broadcast();
    }
}

void AGoldenFruitDialogueStation::HideTablet()
{
    SetDialogueOpen(false);
    if (TabletMount)
    {
        TabletMount->SetVisibility(false, true);
    }
    if (LanguageTouchBox)
    {
        LanguageTouchBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
}

void AGoldenFruitDialogueStation::AttachPanel()
{
    TabletGrantTimer.Invalidate();
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    if (!Viewport || !Controller || !Controller->IsLocalController()) { return; }

    Player = Controller;
    bUsingVR = Cast<AGoldenFruitVRCharacter>(Controller->GetPawn()) != nullptr ||
        UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    UClass* WidgetClass = TabletWidgetClass.LoadSynchronous();
    if (!WidgetClass)
    {
        UE_LOG(LogGoldenFruitTablet, Error, TEXT("Missing WBP_TranslationPad; cannot create the tablet UI"));
        return;
    }
    Panel = CreateWidget<UGoldenFruitTabletWidget>(Controller, WidgetClass);
    if (!Panel) { return; }
    Panel->InitializeForStation(this);
    Panel->SetBusy(Dialogue->IsBusy());

    USceneComponent* TabletParent = GetRootComponent();
    if (!bUsingVR)
    {
        USceneComponent* ViewAnchor = NewObject<USceneComponent>(this, TEXT("DesktopTabletViewAnchor"));
        ViewAnchor->SetupAttachment(TabletParent);
        ViewAnchor->RegisterComponent();
        TabletParent = ViewAnchor;
    }

    // The same physical tablet and world-space screen are used on monitor and headset.
    TabletMount = NewObject<USceneComponent>(this, TEXT("SpiritTabletMount"));
    TabletMount->SetupAttachment(TabletParent);
    TabletMount->RegisterComponent();

    TabletBody = NewObject<UProceduralMeshComponent>(this, TEXT("SpiritTabletBody"));
    TabletBody->SetupAttachment(TabletMount);
    GoldenFruitTabletVisuals::ConfigureBody(*TabletBody);
    TabletBody->RegisterComponent();

    UGoldenFruitTabletScreen* Screen = NewObject<UGoldenFruitTabletScreen>(this, TEXT("SpiritTabletScreen"));
    TabletScreen = Screen;
    Screen->SetupAttachment(TabletMount);
    GoldenFruitTabletVisuals::ConfigureScreen(*Screen);
    Screen->SetCollisionResponseToAllChannels(ECR_Ignore);
    Screen->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Screen->SetWindowFocusable(true);
    Screen->SetOwnerPlayer(Controller->GetLocalPlayer());
    Screen->ConfigureHardwareInput(!bUsingVR);
    Screen->RegisterComponent();
    Screen->SetWidget(Panel);
    if (bUsingVR)
    {
        LanguageTouchBox = NewObject<UBoxComponent>(this, TEXT("TabletLanguageTouch"));
        LanguageTouchBox->SetupAttachment(Screen);
        LanguageTouchBox->SetCollisionObjectType(ECC_WorldDynamic);
        LanguageTouchBox->SetCollisionResponseToAllChannels(ECR_Ignore);
        LanguageTouchBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Overlap);
        LanguageTouchBox->SetGenerateOverlapEvents(true);
        LanguageTouchBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        LanguageTouchBox->OnComponentBeginOverlap.AddDynamic(this, &AGoldenFruitDialogueStation::OnLanguageButtonTouch);
        LanguageTouchBox->RegisterComponent();
    }
    // Slate-only WidgetComponents do not assign their native parent automatically.
    // Share the game window so physical keyboard input and Chinese IME have a valid host.
    if (TSharedPtr<SWindow> VirtualWindow = Screen->GetVirtualWindow())
    {
        const TSharedPtr<SViewport> GameView = Viewport->GetGameViewportWidget();
        VirtualWindow->AssignParentWidget(GameView);
        const TSharedPtr<SWindow> GameWindow = FSlateApplication::Get().FindWidgetWindow(GameView.ToSharedRef());
        if (GameWindow && GameWindow->GetNativeWindow() && !VirtualWindow->GetNativeWindow())
        {
            VirtualWindow->SetNativeWindow(GameWindow->GetNativeWindow().ToSharedRef());
        }
    }
    SetActorTickEnabled(true);
    if (APawn* Pawn = Controller->GetPawn()) { AddTickPrerequisiteActor(Pawn); }
    UpdateTabletPose();

    UE_LOG(LogGoldenFruitTablet, Display, TEXT("3D tablet ready; screen=World; mode=%s; V=enter typing; Esc=return; hold Xbox/VR LT=Whisper; release=send"),
        bUsingVR ? TEXT("VR") : TEXT("desktop"));
}

void AGoldenFruitDialogueStation::InitializePlayerInput()
{
    PlayerInputTimer.Invalidate();
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    if (!Viewport || !Controller || !Controller->IsLocalController()) { return; }

    Player = Controller;
    InputComponent = NewObject<UEnhancedInputComponent>(this, TEXT("GoldenFruitPlayerInput"));
    InputComponent->RegisterComponent();
    EnableInput(Controller);
    auto* Enhanced = CastChecked<UEnhancedInputComponent>(InputComponent);
    if (TabletInputAction)
    {
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Started, this, &AGoldenFruitDialogueStation::PressLeftTrigger);
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Completed, this, &AGoldenFruitDialogueStation::ReleaseLeftTrigger);
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Canceled, this, &AGoldenFruitDialogueStation::CancelLeftTrigger);
    }
    if (RightTriggerAction)
    {
        Enhanced->BindAction(RightTriggerAction, ETriggerEvent::Triggered, this, &AGoldenFruitDialogueStation::UpdateRightTrigger);
        Enhanced->BindAction(RightTriggerAction, ETriggerEvent::Completed, this, &AGoldenFruitDialogueStation::ReleaseRightTrigger);
        Enhanced->BindAction(RightTriggerAction, ETriggerEvent::Canceled, this, &AGoldenFruitDialogueStation::ReleaseRightTrigger);
        GamepadTriggerContext = NewObject<UInputMappingContext>(this);
        GamepadTriggerContext->MapKey(RightTriggerAction, EKeys::Gamepad_RightTriggerAxis);
    }
    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Controller->GetLocalPlayer()))
    {
        if (TabletInputContext) { Input->AddMappingContext(TabletInputContext, 100); }
        if (GamepadTriggerContext) { Input->AddMappingContext(GamepadTriggerContext, 100); }
    }
    if (!Viewport->OnOverrideInputKey().IsBound())
    {
        Viewport->OnOverrideInputKey().BindUObject(this, &AGoldenFruitDialogueStation::FilterGameplayTriggerKey);
    }
    if (FSlateApplication::IsInitialized())
    {
        TabletInputProcessor = MakeShared<FGoldenFruitTabletInputProcessor>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(TabletInputProcessor, 0);
    }
}

bool AGoldenFruitDialogueStation::FilterGameplayTriggerKey(FInputKeyEventArgs& Event)
{
    // The analog actions decide whether a press is a chord before the legacy interaction key goes out.
    return Event.Key == EKeys::Gamepad_RightTrigger || Event.Key == EKeys::OculusTouch_Right_Trigger_Click ||
        Event.Key == EKeys::Gamepad_LeftTrigger || Event.Key == EKeys::OculusTouch_Left_Trigger_Click;
}

void AGoldenFruitDialogueStation::SetTriggerHeld(bool bLeft, bool bHeld)
{
    bool& bTriggerHeld = bLeft ? bLeftTriggerHeld : bRightTriggerHeld;
    if (bTriggerHeld == bHeld) { return; }
    bTriggerHeld = bHeld;

    if (bEndingInProgress)
    {
        if (bEndingRestartEnabled)
        {
            UpdateEndingRestartChord();
        }
        else if (!bLeft && bHeld)
        {
            OnRightInteractPressed.Broadcast();
        }
        return;
    }

    if (bResetChordConsumed)
    {
        bResetChordConsumed = bLeftTriggerHeld || bRightTriggerHeld;
        return;
    }

    FTimerManager& Timers = GetWorldTimerManager();
    FTimerHandle& ThisTimer = bLeft ? LeftTriggerTimer : RightTriggerTimer;
    const FTimerHandle& OtherTimer = bLeft ? RightTriggerTimer : LeftTriggerTimer;
    if (!bHeld)
    {
        const bool bPending = Timers.IsTimerActive(ThisTimer);
        Timers.ClearTimer(ThisTimer);
        if (bLeft)
        {
            if (bPending) { TryToggleSceneSubtitleLanguage(); }
            else { StopVoiceInput(); }
        }
        else
        {
            if (bPending)
            {
                // Blueprint switches poll the legacy key, so a tap must span an input frame.
                SendRightInteract(true);
                Timers.SetTimer(RightInteractReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]
                {
                    SendRightInteract(false);
                }), 0.05f, false);
            }
            else { SendRightInteract(false); }
        }
        return;
    }

    if (bLeftTriggerHeld && bRightTriggerHeld && Timers.IsTimerActive(OtherTimer))
    {
        Timers.ClearTimer(LeftTriggerTimer);
        Timers.ClearTimer(RightTriggerTimer);
        bResetChordConsumed = true;
        RequestPlayerReset();
        return;
    }

    Timers.SetTimer(ThisTimer, FTimerDelegate::CreateWeakLambda(this, [this, bLeft]
    {
        if (bLeft)
        {
            if (!TryToggleSceneSubtitleLanguage()) { StartVoiceInput(); }
        }
        else { SendRightInteract(true); }
    }), TriggerChordWindow, false);
}

void AGoldenFruitDialogueStation::PressLeftTrigger()
{
    SetTriggerHeld(true, true);
}

bool AGoldenFruitDialogueStation::TryToggleSceneSubtitleLanguage()
{
    if (auto* Game = GetGameInstance<UGoldenFruitGameInstance>(); Game && Game->HasActiveSceneSubtitle())
    {
        Game->ToggleDialogueLanguage();
        return true;
    }
    return false;
}

void AGoldenFruitDialogueStation::ReleaseLeftTrigger()
{
    SetTriggerHeld(true, false);
}

void AGoldenFruitDialogueStation::CancelLeftTrigger()
{
    GetWorldTimerManager().ClearTimer(LeftTriggerTimer);
    bLeftTriggerHeld = false;
    bResetChordConsumed = bResetChordConsumed && bRightTriggerHeld;
    UpdateEndingRestartChord();
    CancelVoiceInput();
}

void AGoldenFruitDialogueStation::UpdateRightTrigger(const FInputActionValue& Value)
{
    SetTriggerHeld(false, Value.Get<float>() >= (bRightTriggerHeld ? 0.45f : 0.55f));
}

void AGoldenFruitDialogueStation::ReleaseRightTrigger()
{
    SetTriggerHeld(false, false);
}

void AGoldenFruitDialogueStation::SendRightInteract(bool bPressed)
{
    APlayerController* Controller = Player.Get();
    if (!Controller || bRightInteractSent == bPressed) { return; }
    bRightInteractSent = bPressed;
    const FKey Key = Cast<AGoldenFruitVRCharacter>(Controller->GetPawn()) ?
        EKeys::OculusTouch_Right_Trigger_Click : EKeys::Gamepad_RightTrigger;
    Controller->InputKey(FInputKeyEventArgs(nullptr, IPlatformInputDeviceMapper::Get().GetDefaultInputDevice(),
        Key, bPressed ? IE_Pressed : IE_Released, bPressed ? 1.0f : 0.0f, false, FPlatformTime::Cycles64()));
}

void AGoldenFruitDialogueStation::SetPlatformCheckpoint(AActor* Destination)
{
    if (IsValid(Destination))
    {
        PlatformCheckpoint = Destination;
        UE_LOG(LogGoldenFruitTablet, Display, TEXT("Player checkpoint set: %s"), *Destination->GetName());
    }
}

bool AGoldenFruitDialogueStation::RequestPlayerReset()
{
    APlayerController* Controller = Player.Get();
    ACharacter* Character = Controller ? Controller->GetPawn<ACharacter>() : nullptr;
    if (!Character || bDialogueOpen || bEndingInProgress) { return false; }
    if (bResetInProgress) { return true; }

    bResetInProgress = true;
    if (Cast<AGoldenFruitVRCharacter>(Character) && Controller->PlayerCameraManager)
    {
        Controller->PlayerCameraManager->StartCameraFade(0.0f, 1.0f, ResetFadeOut, FLinearColor::Black, false, true);
        GetWorldTimerManager().SetTimer(ResetTimer, this, &AGoldenFruitDialogueStation::ResetPlayer, ResetFadeOut, false);
    }
    else
    {
        ResetPlayer();
    }
    return true;
}

bool AGoldenFruitDialogueStation::FindCheckpointLocation(const ACharacter& Character, FVector& Location) const
{
    const AActor* Destination = PlatformCheckpoint.Get();
    if (!Destination) { return false; }

    const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
    const double HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FVector Anchor = Destination->GetActorLocation();
    FHitResult Floor;
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(GoldenFruitCheckpoint), false, &Character);
    const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
    const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
    if (!GetWorld()->LineTraceSingleByChannel(Floor, Anchor + FVector(0, 0, HalfHeight + 50.0),
        Anchor - FVector(0, 0, 50.0), Channel, Params, Responses) || !Character.GetCharacterMovement()->IsWalkable(Floor))
    {
        return false;
    }

    Location = Floor.ImpactPoint + FVector(0, 0, HalfHeight + CheckpointClearance);
    return !GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity, Channel,
        FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), HalfHeight), Params, Responses);
}

void AGoldenFruitDialogueStation::ResetPlayer()
{
    bResetInProgress = false;
    APlayerController* Controller = Player.Get();
    if (!Controller) { return; }
    if (Controller->PlayerCameraManager && ResetTimer.IsValid())
    {
        Controller->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, ResetFadeIn, FLinearColor::Black, false);
    }
    ResetTimer.Invalidate();
    ACharacter* Character = Controller->GetPawn<ACharacter>();
    if (!Character || bDialogueOpen) { return; }

    AActor* Start = Controller->StartSpot.Get();
    if (!Start && GetWorld()->GetAuthGameMode())
    {
        Start = GetWorld()->GetAuthGameMode()->FindPlayerStart(Controller);
    }
    AGoldenFruitVRCharacter* VRCharacter = Cast<AGoldenFruitVRCharacter>(Character);
    FRotator Rotation(0.0, Character->GetActorRotation().Yaw, 0.0);
    FVector Location;
    const bool bUsedCheckpoint = FindCheckpointLocation(*Character, Location) && Character->TeleportTo(Location, Rotation);
    if (!bUsedCheckpoint)
    {
        if (!Start) { return; }
        if (!VRCharacter) { Rotation.Yaw = Start->GetActorRotation().Yaw; }
        if (!Character->TeleportTo(Start->GetActorLocation(), Rotation)) { return; }
    }

    Character->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->ClearAccumulatedForces();
    Character->StopJumping();
    Character->ConsumeMovementInputVector();
    if (VRCharacter) { VRCharacter->AlignHeadAfterTeleport(); }
    else { Controller->SetControlRotation(Rotation); }
    if (Controller->PlayerCameraManager) { Controller->PlayerCameraManager->SetGameCameraCutThisFrame(); }
    UE_LOG(LogGoldenFruitTablet, Display, TEXT("Player reset to %s at %s"),
        bUsedCheckpoint ? *GetNameSafe(PlatformCheckpoint.Get()) : *GetNameSafe(Start), *Character->GetActorLocation().ToCompactString());
}

void AGoldenFruitDialogueStation::SetDialogueStage(EGoldenFruitStage Stage)
{
    // AtTree keeps its serialized value for existing Blueprints and is the final stage.
    if (Stage > EGoldenFruitStage::BarrierCleared || CurrentStage == EGoldenFruitStage::AtTree ||
        (Stage != EGoldenFruitStage::AtTree && Stage <= CurrentStage))
    {
        return;
    }
    CurrentStage = Stage;
    bSpiritGuidanceAvailable = false;
    Dialogue->CancelPendingQuestion();
    UE_LOG(LogGoldenFruitTablet, Display, TEXT("Dialogue stage updated by gameplay: %s"),
        *StaticEnum<EGoldenFruitStage>()->GetNameStringByValue(static_cast<int64>(Stage)));
}

void AGoldenFruitDialogueStation::StartVoiceInput()
{
    if (bEndingInProgress || !Speech || !Panel || Dialogue->IsBusy() || IsPlatformDialoguePlaying()) { return; }
    if (const UGoldenFruitLocalModelSubsystem* Model = Dialogue->GetLocalModel(); Model && !Model->IsReady())
    {
        Panel->SetError(Model->GetStatusText(Panel->UsesEnglish()));
        return;
    }
    Panel->ClearInputStatus();
    Speech->StartRecording(Panel->UsesEnglish());
}

void AGoldenFruitDialogueStation::StopVoiceInput()
{
    if (Speech)
    {
        if (FSlateApplication::Get().IsActive()) { Speech->StopRecording(); }
        else { Speech->CancelRecording(); }
    }
}

void AGoldenFruitDialogueStation::CancelVoiceInput()
{
    if (Speech) { Speech->CancelRecording(); }
}

void AGoldenFruitDialogueStation::ReceiveTranscript(const FString& Text, bool bEnglish)
{
    if (Panel) { Panel->SubmitTranscript(Text, bEnglish); }
}

void AGoldenFruitDialogueStation::SetDialogueOpen(bool bOpen)
{
    APlayerController* Controller = Player.Get();
    if (!Panel || !Controller || bDialogueOpen == bOpen || (bOpen && bEndingInProgress)) { return; }

    bDialogueOpen = bOpen;
    Controller->SetIgnoreMoveInput(bOpen);
    Controller->SetIgnoreLookInput(bOpen);
    if (TabletScreen)
    {
        TabletScreen->SetCollisionEnabled(bOpen && !bUsingVR ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
    }
    if (bOpen)
    {
        bPreviousCursor = Controller->bShowMouseCursor;
        Controller->bShowMouseCursor = !bUsingVR;
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(false);
        Controller->SetInputMode(Mode);
        GetWorld()->GetTimerManager().SetTimerForNextTick(this, &AGoldenFruitDialogueStation::FocusQuestion);
    }
    else
    {
        Controller->bShowMouseCursor = bPreviousCursor;
        Controller->SetInputMode(FInputModeGameOnly());
        FSlateApplication::Get().SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
    }
    // Transfer focus before hiding the editable field, allowing IME to end composition.
    Panel->SetOpen(bOpen);
    UE_LOG(LogGoldenFruitTablet, Display, TEXT("Tablet typing=%s; world paused=%s"),
        bOpen ? TEXT("on") : TEXT("off"), GetWorld()->IsPaused() ? TEXT("yes") : TEXT("no"));
}

void AGoldenFruitDialogueStation::FocusQuestion()
{
    if (bDialogueOpen && Panel)
    {
        Panel->FocusQuestion();
    }
}

void AGoldenFruitDialogueStation::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateTabletPose(DeltaSeconds);
    UpdateLanguageTouchBox();
    if (ActivePlatformLine.IsSet() && (!SpiritThinkingAudio || !SpiritThinkingAudio->IsPlaying()))
    {
        // Keep the sequence advancing even when the audio device drops a clip.
        ContinueSpiritPhrase();
    }
    StartNextPlatformLine();
}

void AGoldenFruitDialogueStation::UpdateLanguageTouchBox()
{
    if (!LanguageTouchBox)
    {
        return;
    }

    FBox2D Bounds(ForceInit);
    if (!TabletScreen->IsVisible() || !Panel || !Panel->GetLanguageButtonBounds(Bounds))
    {
        LanguageTouchBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        return;
    }

    const FVector2D DrawSize = TabletScreen->GetDrawSize();
    Bounds.Min.X = FMath::Clamp(Bounds.Min.X, 0.0, DrawSize.X);
    Bounds.Max.X = FMath::Clamp(Bounds.Max.X, 0.0, DrawSize.X);
    Bounds.Min.Y = FMath::Clamp(Bounds.Min.Y, 0.0, DrawSize.Y);
    Bounds.Max.Y = FMath::Clamp(Bounds.Max.Y, 0.0, DrawSize.Y);
    const FVector2D HalfSize = Bounds.GetExtent();
    if (HalfSize.X <= 0.0 || HalfSize.Y <= 0.0)
    {
        LanguageTouchBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        return;
    }

    // WidgetComponent maps screen pixels to its -Y/-Z axes. The box projects out in front along +X.
    const FVector2D Offset = DrawSize * TabletScreen->GetPivot() - Bounds.GetCenter();
    constexpr double Depth = 60.0;
    const FVector Center(Depth, Offset.X, Offset.Y);
    const FVector Extent(Depth, HalfSize.X, HalfSize.Y);
    if (!LanguageTouchBox->GetUnscaledBoxExtent().Equals(Extent, 0.01) ||
        !LanguageTouchBox->GetRelativeLocation().Equals(Center, 0.01))
    {
        LanguageTouchBox->SetBoxExtent(Extent, false);
        LanguageTouchBox->SetRelativeLocation(Center);
        LanguageTouchBox->UpdateOverlaps();
    }
    if (LanguageTouchBox->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
    {
        LanguageTouchBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    }
}

void AGoldenFruitDialogueStation::OnLanguageButtonTouch(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
    UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    AGoldenFruitVRCharacter* VRPlayer = Cast<AGoldenFruitVRCharacter>(OtherActor);
    if (Panel && TabletScreen->IsVisible() && VRPlayer && VRPlayer->GetController() == Player.Get() &&
        OtherComponent == VRPlayer->GetRightHandTouch())
    {
        const bool bWasEnglish = Panel->UsesEnglish();
        Panel->SwitchLanguage();
        if (Panel->UsesEnglish() != bWasEnglish)
        {
            VRPlayer->PlayContactHaptic(0.5f);
        }
    }
}

void AGoldenFruitDialogueStation::UpdateTabletPose(float DeltaSeconds)
{
    APlayerController* Controller = Player.Get();
    if (!TabletMount || !Controller) { return; }

    const float GripScale = FMath::Max(VRTabletScale, 0.1f);
    const float PhysicalScale = bUsingVR ? UHeadMountedDisplayFunctionLibrary::GetWorldToMetersScale(this) / 100.0f : 1.0f;
    FVector ViewLocation;
    FRotator ViewRotation;
    Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
    if (bUsingVR)
    {
        if (!LeftHand.IsValid())
        {
            if (APawn* Pawn = Controller->GetPawn())
            {
                TInlineComponentArray<UMotionControllerComponent*> Hands;
                Pawn->GetComponents(Hands, true);
                for (UMotionControllerComponent* Hand : Hands)
                {
                    if (Hand->GetTrackingMotionSource() == FName(TEXT("Left")) ||
                        Hand->GetTrackingMotionSource() == FName(TEXT("LeftGrip")))
                    {
                        LeftHand = Hand;
                        break;
                    }
                }
            }
        }
        if (UMotionControllerComponent* Hand = LeftHand.Get(); Hand && Hand->IsTracked())
        {
            if (TabletMount->GetAttachParent() != Hand)
            {
                // Real attachment also participates in the motion controller's late update.
                TabletMount->AttachToComponent(Hand, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
            }
            TabletMount->SetRelativeTransform(GetVRTabletTransform(PhysicalScale));
            return;
        }
    }
    if (bUsingVR)
    {
        if (TabletMount->GetAttachParent() != GetRootComponent())
        {
            TabletMount->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
        }
        TabletMount->SetRelativeScale3D(FVector(GripScale * PhysicalScale));
    }
    else if (USceneComponent* ViewAnchor = TabletMount->GetAttachParent())
    {
        // Carry camera translation immediately. Only the offset around the view needs easing.
        ViewAnchor->SetWorldLocation(ViewLocation);
    }
    const FVector TargetLocation = ViewLocation + ViewRotation.RotateVector(
        (bDialogueOpen ? DesktopTypingOffset : DesktopHoldOffset) * PhysicalScale);
    const FQuat Facing = (ViewLocation - TargetLocation).Rotation().Quaternion();
    const FQuat Tilt = bDialogueOpen ? FQuat::Identity : FRotator(-14, 12, -8).Quaternion();
    const FQuat TargetRotation = Facing * Tilt;
    const float Alpha = DeltaSeconds > 0.0f ? 1.0f - FMath::Exp(-16.0f * DeltaSeconds) : 1.0f;
    const FVector OffsetError = TabletMount->GetComponentLocation() - TargetLocation;
    constexpr double MaxDesktopOffsetLag = 18.0;
    const FVector RemainingOffset = bUsingVR ? OffsetError : OffsetError.GetClampedToMaxSize(MaxDesktopOffsetLag);
    TabletMount->SetWorldLocationAndRotation(
        TargetLocation + RemainingOffset * (1.0f - Alpha),
        FQuat::Slerp(TabletMount->GetComponentQuat(), TargetRotation, Alpha));
}

FTransform AGoldenFruitDialogueStation::GetVRTabletTransform(float PhysicalScale) const
{
    const float GripScale = FMath::Max(VRTabletScale, 0.1f);
    // Keep the tablet's left edge at the same point in the hand as its size changes.
    const FVector GripOffset = LeftHandTabletRotation.RotateVector((1.0f - GripScale) * TabletGripPoint);
    return FTransform(LeftHandTabletRotation, (LeftHandTabletOffset + GripOffset) * PhysicalScale,
        FVector(GripScale * PhysicalScale));
}

void AGoldenFruitDialogueStation::PreviewHeldTablet()
{
#if WITH_EDITOR
    GoldenFruitHeldItemPreview::Open(*this);
#endif
}

void AGoldenFruitDialogueStation::ShowReply(const FString& Reply, const FString& Intent)
{
    const bool bStageHint = Dialogue->IsStageHintIntent(CurrentStage, Intent);
    const bool bWithheld = Intent.Equals(UGoldenFruitDialogueComponent::WithholdIntent, ESearchCase::CaseSensitive);
    if (bStageHint || bWithheld)
    {
        const bool bPreviouslyAvailable = bSpiritGuidanceAvailable;
        bSpiritGuidanceAvailable = bStageHint;
        UE_LOG(LogGoldenFruitTablet, Display, TEXT("Spirit guidance: stage=%s attitude=%s intent=%s available=%d->%d"),
            *UEnum::GetValueAsString(CurrentStage), *UEnum::GetValueAsString(DialogueAttitude),
            *Intent, bPreviouslyAvailable, bSpiritGuidanceAvailable);
    }

    if (Panel) { Panel->SetAnswer(Reply); }
    if (bWithheld || !SpiritThinkingAudio || SpiritVoiceClipCount <= 0) { return; }

    PendingSpiritVoicePhrases.Add({SpiritVoiceEarliestStart, SpiritVoiceClipCount});
    if (!ActivePlatformLine.IsSet() && !SpiritThinkingAudio->IsPlaying() &&
        !GetWorldTimerManager().IsTimerActive(SpiritVoiceStartTimer))
    {
        StartNextSpiritPhrase();
    }
}

void AGoldenFruitDialogueStation::ShowError(const FText& Message)
{
    if (Panel) { Panel->SetError(Message); }
}

void AGoldenFruitDialogueStation::UpdateBusy(bool bBusy)
{
    if (Panel) { Panel->SetBusy(bBusy); }
    if (!bBusy) { return; }

    SpiritVoiceEarliestStart = GetWorld()->GetTimeSeconds() + FMath::Max(0.0f, SpiritVoiceDelay);
    PendingSpiritVoicePhrases.Reset();
    GetWorldTimerManager().ClearTimer(SpiritVoiceStartTimer);
    if (!ActivePlatformLine.IsSet() && SpiritThinkingAudio && SpiritThinkingAudio->IsPlaying())
    {
        SpiritClipsRemaining = 0;
        SpiritThinkingAudio->Stop();
    }
}

void AGoldenFruitDialogueStation::QueuePlatformDialogue(const TArray<FGoldenFruitPlatformDialogueLine>& Lines)
{
    QueueScriptedDialogue(Lines, {});
}

void AGoldenFruitDialogueStation::QueueScriptedDialogue(const TArray<FGoldenFruitPlatformDialogueLine>& Lines,
    FSimpleDelegate OnFinished)
{
    const int32 FirstNewLine = PendingPlatformLines.Num();
    for (const FGoldenFruitPlatformDialogueLine& Line : Lines)
    {
        if (!Line.ChineseText.TrimStartAndEnd().IsEmpty() || !Line.EnglishText.TrimStartAndEnd().IsEmpty())
        {
            PendingPlatformLines.Add({Line, {}});
        }
    }
    if (PendingPlatformLines.Num() > FirstNewLine)
    {
        PendingPlatformLines.Last().OnFinished = MoveTemp(OnFinished);
    }
    else
    {
        OnFinished.ExecuteIfBound();
    }
}

void AGoldenFruitDialogueStation::StartNextPlatformLine()
{
    if (PendingPlatformLines.IsEmpty() || ActivePlatformLine.IsSet() || !Panel ||
        Dialogue->IsBusy() || (Speech && Speech->IsBusy()) ||
        !PendingSpiritVoicePhrases.IsEmpty() || (SpiritThinkingAudio && SpiritThinkingAudio->IsPlaying()))
    {
        return;
    }

    if (NextPlatformLineTime.IsSet() && GetWorld()->GetTimeSeconds() < NextPlatformLineTime.GetValue())
    {
        return;
    }

    NextPlatformLineTime.Reset();
    ActivePlatformLine.Emplace(MoveTemp(PendingPlatformLines[0]));
    PendingPlatformLines.RemoveAt(0, 1, EAllowShrinking::No);
    SpiritClipsRemaining = FMath::Max(0, ActivePlatformLine->Line.VoiceClipCount);
    if (SpiritThinkingAudio && SpiritClipsRemaining > 0)
    {
        // Platform narration must stay audible even as the rider leaves the spirit's normal range.
        SpiritThinkingAudio->AttenuationOverrides.bAttenuate = false;
        Panel->StartPlatformTranslation();
        PlayNextSpiritClip();
    }
    else
    {
        SpiritClipsRemaining = 0;
        FinishPlatformLine();
    }
}

void AGoldenFruitDialogueStation::FinishPlatformLine()
{
    FQueuedDialogueLine Finished = MoveTemp(ActivePlatformLine.GetValue());
    ActivePlatformLine.Reset();
    const FGoldenFruitPlatformDialogueLine& Line = Finished.Line;
    if (SpiritThinkingAudio) { SpiritThinkingAudio->AttenuationOverrides.bAttenuate = true; }
    if (!PendingPlatformLines.IsEmpty())
    {
        const float Gap = FMath::IsFinite(Line.DelayToNextLine) ? FMath::Max(0.0f, Line.DelayToNextLine) : 0.0f;
        NextPlatformLineTime = GetWorld()->GetTimeSeconds() + Gap;
    }

    if (Panel)
    {
        const bool bEnglish = Panel->UsesEnglish();
        const FString& PreferredText = bEnglish ? Line.EnglishText : Line.ChineseText;
        const FString& FallbackText = bEnglish ? Line.ChineseText : Line.EnglishText;
        Panel->SetAnswer(PreferredText.TrimStartAndEnd().IsEmpty() ? FallbackText : PreferredText, true);
    }
    Finished.OnFinished.ExecuteIfBound();
}

void AGoldenFruitDialogueStation::InitializeSpiritThinkingAudio()
{
    for (int32 Clip = 1; Clip <= 9; ++Clip)
    {
        const FString Path = FString::Printf(TEXT("/Game/GoldenFruit/Audios/%02d.%02d"), Clip, Clip);
        if (USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
        {
            LoadedSpiritThinkingClips.Add(Wave);
            UGameplayStatics::PrimeSound(Wave);
        }
    }
    if (LoadedSpiritThinkingClips.IsEmpty()) { return; }

    TArray<AActor*> Sources;
    UGameplayStatics::GetAllActorsWithTag(this, TEXT("SpiritVoiceSource"), Sources);
    USceneComponent* SourceRoot = Sources.IsEmpty() ? nullptr : Sources[0]->GetRootComponent();

    SpiritThinkingAudio = NewObject<UAudioComponent>(this, TEXT("SpiritThinkingAudio"));
    SpiritThinkingAudio->SetupAttachment(SourceRoot ? SourceRoot : GetRootComponent());
    SpiritThinkingAudio->SetAutoActivate(false);
    SpiritThinkingAudio->bAllowSpatialization = true;
    SpiritThinkingAudio->bOverrideAttenuation = true;
    SpiritThinkingAudio->AttenuationOverrides.bSpatialize = true;
    SpiritThinkingAudio->AttenuationOverrides.bAttenuate = true;
    SpiritThinkingAudio->AttenuationOverrides.AttenuationShapeExtents = FVector(350.0, 0.0, 0.0);
    SpiritThinkingAudio->AttenuationOverrides.FalloffDistance = 3500.0f;
    SpiritThinkingAudio->AttenuationOverrides.StereoSpread = 0.0f;
    SpiritThinkingAudio->SetVolumeMultiplier(0.8f);
    SpiritThinkingAudio->OnAudioFinished.AddDynamic(this, &AGoldenFruitDialogueStation::ContinueSpiritPhrase);
    SpiritThinkingAudio->RegisterComponent();
}

void AGoldenFruitDialogueStation::StartNextSpiritPhrase()
{
    if (PendingSpiritVoicePhrases.IsEmpty()) { return; }

    const FSpiritVoicePhrase Phrase = PendingSpiritVoicePhrases[0];
    const double Delay = Phrase.StartTime - GetWorld()->GetTimeSeconds();
    if (Delay > 0.0)
    {
        GetWorldTimerManager().SetTimer(SpiritVoiceStartTimer, this, &AGoldenFruitDialogueStation::StartNextSpiritPhrase,
            static_cast<float>(Delay), false);
        return;
    }

    PendingSpiritVoicePhrases.RemoveAt(0, 1, EAllowShrinking::No);
    SpiritClipsRemaining = Phrase.ClipCount;
    PlayNextSpiritClip();
}

void AGoldenFruitDialogueStation::PlayNextSpiritClip()
{
    const int32 ClipCount = LoadedSpiritThinkingClips.Num();
    const bool bExcludeLastClip = ClipCount > 1 && LastSpiritClipIndex != INDEX_NONE;
    int32 ClipIndex = FMath::RandHelper(ClipCount - (bExcludeLastClip ? 1 : 0));
    if (bExcludeLastClip && ClipIndex >= LastSpiritClipIndex)
    {
        ++ClipIndex;
    }

    LastSpiritClipIndex = ClipIndex;
    --SpiritClipsRemaining;
    USoundWave* Clip = LoadedSpiritThinkingClips[ClipIndex];
    if (ActivePlatformLine.IsSet())
    {
        PlatformClipEndTime = GetWorld()->GetTimeSeconds() + FMath::Max(0.0f, Clip->GetDuration());
    }
    SpiritThinkingAudio->SetSound(Clip);
    SpiritThinkingAudio->Play();
    UE_LOG(LogGoldenFruitTablet, Verbose, TEXT("Spirit voice clip %s"), *GetNameSafe(SpiritThinkingAudio->GetSound()));
}

void AGoldenFruitDialogueStation::ContinueSpiritPhrase()
{
    if (ActivePlatformLine.IsSet() && GetWorld()->GetTimeSeconds() < PlatformClipEndTime)
    {
        return;
    }
    if (SpiritClipsRemaining > 0 && SpiritThinkingAudio)
    {
        PlayNextSpiritClip();
    }
    else
    {
        if (ActivePlatformLine.IsSet()) { FinishPlatformLine(); }
        StartNextSpiritPhrase();
    }
}

void AGoldenFruitDialogueStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    Dialogue->OnBusyChanged.RemoveDynamic(this, &AGoldenFruitDialogueStation::UpdateBusy);
    GetWorldTimerManager().ClearTimer(TabletGrantTimer);
    GetWorldTimerManager().ClearTimer(PlayerInputTimer);
    GetWorldTimerManager().ClearTimer(LeftTriggerTimer);
    GetWorldTimerManager().ClearTimer(RightTriggerTimer);
    GetWorldTimerManager().ClearTimer(RightInteractReleaseTimer);
    GetWorldTimerManager().ClearTimer(ResetTimer);
    GetWorldTimerManager().ClearTimer(SpiritVoiceStartTimer);
    PendingSpiritVoicePhrases.Reset();
    PendingPlatformLines.Reset();
    ActivePlatformLine.Reset();
    NextPlatformLineTime.Reset();
    if (SpiritThinkingAudio)
    {
        SpiritThinkingAudio->OnAudioFinished.RemoveDynamic(this, &AGoldenFruitDialogueStation::ContinueSpiritPhrase);
        SpiritThinkingAudio->Stop();
    }
    SetDialogueOpen(false);
    if (Speech)
    {
        Speech->CancelRecording();
        Speech->OnTranscript.RemoveDynamic(this, &AGoldenFruitDialogueStation::ReceiveTranscript);
        Speech->OnError.RemoveDynamic(this, &AGoldenFruitDialogueStation::ShowError);
    }
    if (TabletInputProcessor && FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().UnregisterInputPreProcessor(TabletInputProcessor);
        TabletInputProcessor.Reset();
    }
    if (APlayerController* Controller = Player.Get())
    {
        SendRightInteract(false);
        DisableInput(Controller);
        if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
        {
            if (UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
            {
                if (TabletInputContext) { Input->RemoveMappingContext(TabletInputContext); }
                if (GamepadTriggerContext) { Input->RemoveMappingContext(GamepadTriggerContext); }
            }
        }
    }
    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
        Viewport && Viewport->OnOverrideInputKey().IsBoundToObject(this))
    {
        Viewport->OnOverrideInputKey().Unbind();
    }
    if (TabletScreen) { TabletScreen->SetWidget(nullptr); }
    Panel = nullptr;
    Super::EndPlay(EndPlayReason);
}
