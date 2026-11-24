#include "GoldenFruitDialogueStation.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GoldenFruitDialogueComponent.h"
#include "GoldenFruitLocalModelSubsystem.h"
#include "GoldenFruitSpeechSubsystem.h"
#include "GoldenFruitTabletScreen.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "MotionControllerComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitTablet, Log, All);
#define LOCTEXT_NAMESPACE "GoldenFruitDialoguePanel"

class SGoldenFruitDialoguePanel : public SCompoundWidget
{
    struct FChoice
    {
        FText Chinese;
        FText English;
    };
    using FChoicePtr = TSharedPtr<FChoice>;

public:
    SLATE_BEGIN_ARGS(SGoldenFruitDialoguePanel) {}
        SLATE_ARGUMENT(TWeakObjectPtr<AGoldenFruitDialogueStation>, Station)
    SLATE_END_ARGS()

    void Construct(const FArguments& Arguments)
    {
        Station = Arguments._Station;
        Stages = {
            MakeShared<FChoice>(FChoice{LOCTEXT("GateClosed", "闸门关闭"), LOCTEXT("GateClosedEnglish", "Gate closed")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("GateOpen", "闸门已开"), LOCTEXT("GateOpenEnglish", "Gate open")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("AtTree", "柚子树下"), LOCTEXT("AtTreeEnglish", "At the pomelo tree")})
        };
        Attitudes = {
            MakeShared<FChoice>(FChoice{LOCTEXT("Neutral", "中立"), LOCTEXT("NeutralEnglish", "Neutral")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("Friendly", "友好"), LOCTEXT("FriendlyEnglish", "Friendly")}),
            MakeShared<FChoice>(FChoice{LOCTEXT("Cold", "冷淡"), LOCTEXT("ColdEnglish", "Cold")})
        };
        SelectedStage = Stages[0];
        SelectedAttitude = Attitudes[0];

        const FLinearColor Ink(FColor::FromHex(TEXT("DEEBE2FF")));
        const FLinearColor Muted(FColor::FromHex(TEXT("92AAA0FF")));
        const FLinearColor Accent(FColor::FromHex(TEXT("F3D398FF")));

        ChildSlot
        [
            SNew(SBorder)
            .BorderImage(&BezelBrush).Padding(FMargin(16, 25, 16, 16))
            [
                SNew(SBorder)
                .BorderImage(&ScreenBrush).Padding(FMargin(23, 18))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([this]
                            {
                                return TextFor(LOCTEXT("TabletTitle", "精灵译文"), LOCTEXT("TabletTitleEnglish", "Spirit translation"));
                            })
                            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ColorAndOpacity(Accent)
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SButton)
                            .Visibility_Lambda([this] { return InputVisibility(); })
                            .Text_Lambda([this]
                            {
                                return TextFor(LOCTEXT("SwitchToEnglish", "English"), LOCTEXT("SwitchToChinese", "中文"));
                            })
                            .IsEnabled_Lambda([this] { return !bBusy; })
                            .OnClicked(this, &SGoldenFruitDialoguePanel::SwitchLanguage)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([this] { return InputVisibility(); })
                        + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
                        [
                            SNew(SComboBox<FChoicePtr>)
                            .OptionsSource(&Stages).InitiallySelectedItem(SelectedStage)
                            .IsEnabled_Lambda([this] { return !bBusy; })
                            .OnGenerateWidget(this, &SGoldenFruitDialoguePanel::MakeOption)
                            .OnSelectionChanged_Lambda([this](FChoicePtr Item, ESelectInfo::Type)
                            {
                                if (Item) { SelectedStage = Item; }
                            })
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    return TextFor(SelectedStage->Chinese, SelectedStage->English);
                                })
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(1)
                        [
                            SNew(SComboBox<FChoicePtr>)
                            .OptionsSource(&Attitudes).InitiallySelectedItem(SelectedAttitude)
                            .IsEnabled_Lambda([this] { return !bBusy; })
                            .OnGenerateWidget(this, &SGoldenFruitDialoguePanel::MakeOption)
                            .OnSelectionChanged_Lambda([this](FChoicePtr Item, ESelectInfo::Type)
                            {
                                if (Item) { SelectedAttitude = Item; }
                            })
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    return TextFor(SelectedAttitude->Chinese, SelectedAttitude->English);
                                })
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                    [
                        SNew(STextBlock).AutoWrapText(true)
                        .Text_Lambda([this]
                        {
                            return FText::Format(TextFor(LOCTEXT("Heard", "你说：{0}"), LOCTEXT("HeardEnglish", "You said: {0}")), LastTranscript);
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(Muted)
                        .Visibility_Lambda([this] { return LastTranscript.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                    ]
                    + SVerticalBox::Slot().FillHeight(1).VAlign(VAlign_Center).Padding(0, 0, 0, 12)
                    [
                        SNew(STextBlock)
                        .AutoWrapText(true)
                        .Text_Lambda([this]
                        {
                            return Answer.IsEmpty()
                                ? TextFor(LOCTEXT("Awaiting", "等待精灵的讯息"), LOCTEXT("AwaitingEnglish", "Waiting for the spirit"))
                                : Answer;
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 22))
                        .ColorAndOpacity_Lambda([this, Ink, Muted] { return FSlateColor(Answer.IsEmpty() ? Muted : Ink); })
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                    [
                        SNew(STextBlock)
                        .AutoWrapText(true)
                        .Text_Lambda([this] { return GetVisibleStatus(); })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                        .ColorAndOpacity_Lambda([this, Accent]
                        {
                            const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel();
                            const bool bShowError = Model && !Model->IsReady() ? Model->HasFailed() : bError;
                            return FSlateColor(bShowError ? FLinearColor(FColor::FromHex(TEXT("FFB1A4FF"))) : Accent);
                        })
                        .Visibility_Lambda([this]
                        {
                            return GetVisibleStatus().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
                        })
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([this] { return InputVisibility(); })
                        + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 8, 0)
                        [
                            SAssignNew(Question, SEditableTextBox)
                            .HintText_Lambda([this]
                            {
                                return TextFor(LOCTEXT("Question", "输入你想说的话……"),
                                    LOCTEXT("QuestionEnglish", "Type your question…"));
                            })
                            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 16))
                            .ClearKeyboardFocusOnCommit(false)
                            .OnTextChanged(this, &SGoldenFruitDialoguePanel::OnQuestionChanged)
                            .OnTextCommitted(this, &SGoldenFruitDialoguePanel::OnQuestionCommitted)
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SButton)
                            .Text_Lambda([this]
                            {
                                return TextFor(LOCTEXT("Submit", "发送"), LOCTEXT("SubmitEnglish", "Send"));
                            })
                            .IsEnabled_Lambda([this] { return bOpen && CanAsk(); })
                            .OnClicked(this, &SGoldenFruitDialoguePanel::Submit)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).AutoWrapText(true)
                        .Text_Lambda([this]
                        {
                            if (bOpen)
                            {
                                return TextFor(LOCTEXT("TypingControls", "Enter 发送   ·   V 返回   ·   按住左扳机说话"),
                                    LOCTEXT("TypingControlsEnglish", "Enter send   ·   V return   ·   Hold LT to speak"));
                            }
                            return TextFor(LOCTEXT("TabletControls", "V 打字   ·   按住 LT / 左扳机说话"),
                                LOCTEXT("TabletControlsEnglish", "V type   ·   Hold LT / left trigger to speak"));
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(Muted)
                    ]
                ]
            ]
        ];
    }

    void SetOpen(bool bInOpen) { bOpen = bInOpen; }
    bool UsesEnglish() const { return Language == EGoldenFruitLanguage::English; }
    void ClearInputStatus() { bError = false; Status = FText::GetEmpty(); }
    bool SubmitTranscript(const FString& Text, bool bEnglish)
    {
        LastTranscript = FText::FromString(Text);
        if (AGoldenFruitDialogueStation* Owner = Station.Get())
        {
            const EGoldenFruitStage Stage = static_cast<EGoldenFruitStage>(Stages.IndexOfByKey(SelectedStage));
            const EGoldenFruitAttitude Attitude = static_cast<EGoldenFruitAttitude>(Attitudes.IndexOfByKey(SelectedAttitude));
            return Owner->Dialogue->SubmitQuestion(Text, Stage, Attitude,
                bEnglish ? EGoldenFruitLanguage::English : EGoldenFruitLanguage::Chinese);
        }
        return false;
    }
    TSharedPtr<SWidget> GetQuestionWidget() const { return Question; }
    void FocusQuestion()
    {
        FSlateApplication::Get().SetKeyboardFocus(Question, EFocusCause::SetDirectly);
        Question->EnableTextInputMethodContext();
    }

    void SetBusy(bool bInBusy)
    {
        bBusy = bInBusy;
        bError = false;
        Status = FText::GetEmpty();
    }

    void SetAnswer(const FString& Reply)
    {
        Answer = FText::FromString(Reply);
        bError = false;
        Status = FText::GetEmpty();
    }

    void SetError(const FText& Error)
    {
        bError = true;
        Status = Error;
    }

private:
    TWeakObjectPtr<AGoldenFruitDialogueStation> Station;
    TArray<FChoicePtr> Stages;
    TArray<FChoicePtr> Attitudes;
    FChoicePtr SelectedStage;
    FChoicePtr SelectedAttitude;
    TSharedPtr<SEditableTextBox> Question;
    FSlateRoundedBoxBrush BezelBrush{FLinearColor(FColor::FromHex(TEXT("303936FF"))), 22.0f,
        FLinearColor(FColor::FromHex(TEXT("616C64FF"))), 2.0f};
    FSlateRoundedBoxBrush ScreenBrush{FLinearColor(FColor::FromHex(TEXT("142824FF"))), 10.0f};
    FText Answer;
    FText LastTranscript;
    FText Status;
    FString PreviousQuestion;
    EGoldenFruitLanguage Language = EGoldenFruitLanguage::Chinese;
    bool bOpen = false;
    bool bBusy = false;
    bool bError = false;

    EVisibility InputVisibility() const { return bOpen ? EVisibility::Visible : EVisibility::Collapsed; }

    const UGoldenFruitLocalModelSubsystem* GetLocalModel() const
    {
        const AGoldenFruitDialogueStation* Owner = Station.Get();
        return Owner ? Owner->Dialogue->GetLocalModel() : nullptr;
    }

    bool CanAsk() const
    {
        const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel();
        const AGoldenFruitDialogueStation* Owner = Station.Get();
        return !bBusy && (!Model || Model->IsReady()) && (!Owner || !Owner->Speech || !Owner->Speech->IsBusy());
    }

    FText GetVisibleStatus() const
    {
        if (const UGoldenFruitLocalModelSubsystem* Model = GetLocalModel(); Model && !Model->IsReady())
        {
            return Model->GetStatusText(Language == EGoldenFruitLanguage::English);
        }
        if (bBusy)
        {
            return TextFor(LOCTEXT("Translating", "翻译中……"), LOCTEXT("TranslatingEnglish", "Translating…"));
        }
        if (const AGoldenFruitDialogueStation* Owner = Station.Get(); Owner && Owner->Speech &&
            (Owner->Speech->IsBusy() || (!bOpen && Owner->Speech->GetState() != EGoldenFruitSpeechState::Ready)))
        {
            return Owner->Speech->GetStatusText(UsesEnglish());
        }
        return Status;
    }

    FText TextFor(const FText& Chinese, const FText& English) const
    {
        return Language == EGoldenFruitLanguage::English ? English : Chinese;
    }

    TSharedRef<SWidget> MakeOption(FChoicePtr Item)
    {
        return SNew(STextBlock).Text_Lambda([this, Item] { return TextFor(Item->Chinese, Item->English); });
    }

    FReply SwitchLanguage()
    {
        Language = Language == EGoldenFruitLanguage::English
            ? EGoldenFruitLanguage::Chinese : EGoldenFruitLanguage::English;
        return FReply::Handled();
    }

    void OnQuestionCommitted(const FText& Text, ETextCommit::Type Commit)
    {
        if (Commit == ETextCommit::OnEnter && bOpen && CanAsk()) { Submit(); }
    }

    void OnQuestionChanged(const FText& Text)
    {
        const FString Current = Text.ToString();
        // Windows IMEs can consume the V key before Slate receives KeyDown.
        const bool bInputMethodToggle = Current.Equals(TEXT("v"), ESearchCase::IgnoreCase) ||
            (Current.Len() == PreviousQuestion.Len() + 1 && Current.EndsWith(TEXT("v"), ESearchCase::IgnoreCase));
        if (bOpen && bInputMethodToggle && !FSlateApplication::Get().GetModifierKeys().IsControlDown())
        {
            if (AGoldenFruitDialogueStation* Owner = Station.Get())
            {
                const FString Draft = PreviousQuestion;
                Owner->GetWorld()->GetTimerManager().SetTimerForNextTick(
                    FTimerDelegate::CreateSPLambda(SharedThis(this), [this, Draft]
                    {
                        if (AGoldenFruitDialogueStation* StationOwner = Station.Get())
                        {
                            StationOwner->SetDialogueOpen(false);
                        }
                        // End the IME composition by moving focus before restoring the draft.
                        Question->SetText(FText::FromString(Draft));
                    }));
            }
            return;
        }
        PreviousQuestion = Current;
    }

    FReply Submit()
    {
        if (AGoldenFruitDialogueStation* Owner = Station.Get(); Owner && bOpen && CanAsk())
        {
            const EGoldenFruitStage Stage = static_cast<EGoldenFruitStage>(Stages.IndexOfByKey(SelectedStage));
            const EGoldenFruitAttitude Attitude = static_cast<EGoldenFruitAttitude>(Attitudes.IndexOfByKey(SelectedAttitude));
            if (Owner->Dialogue->SubmitQuestion(Question->GetText().ToString(), Stage, Attitude, Language))
            {
                LastTranscript = FText::GetEmpty();
                Question->SetText(FText::GetEmpty());
            }
        }
        return FReply::Handled();
    }
};

// The toggle must still work while the editable field owns keyboard focus.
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
            (Station->Panel->HasAnyUserFocus().IsSet() || Station->Panel->HasFocusedDescendants());
        const bool bGameFocused = GameView &&
            (GameView->HasAnyUserFocus().IsSet() || GameView->HasFocusedDescendants());
        const bool bOwnWindowActive = Station->bDialogueOpen && GameView &&
            SlateApp.GetActiveTopLevelWindow() == SlateApp.FindWidgetWindow(GameView.ToSharedRef());
        if (!bTabletFocused && !bGameFocused && !bOwnWindowActive) { return false; }

        if (Event.GetKey() == EKeys::V)
        {
            if (!Event.IsRepeat()) { Station->TogglePanel(); }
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
    // OpenXR builds its action sets before BeginPlay, so these must be persistent
    // assets also registered in Enhanced Input's DefaultMappingContexts.
    static ConstructorHelpers::FObjectFinder<UInputAction> VoiceAction(TEXT("/Game/GoldenFruit/Input/IA_SpiritVoice.IA_SpiritVoice"));
    static ConstructorHelpers::FObjectFinder<UInputMappingContext> VoiceContext(TEXT("/Game/GoldenFruit/Input/IMC_SpiritVoice.IMC_SpiritVoice"));
    TabletInputAction = VoiceAction.Object;
    TabletInputContext = VoiceContext.Object;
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
    Speech = GetGameInstance()->GetSubsystem<UGoldenFruitSpeechSubsystem>();
    if (Speech)
    {
        Speech->OnTranscript.AddDynamic(this, &AGoldenFruitDialogueStation::ReceiveTranscript);
        Speech->OnError.AddDynamic(this, &AGoldenFruitDialogueStation::ShowError);
    }
    GetWorld()->GetTimerManager().SetTimerForNextTick(this, &AGoldenFruitDialogueStation::AttachPanel);
}

void AGoldenFruitDialogueStation::AttachPanel()
{
    UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
    APlayerController* Controller = GetWorld()->GetFirstPlayerController();
    if (!Viewport || !Controller || !Controller->IsLocalController()) { return; }

    Player = Controller;
    bUsingVR = UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled();
    Panel = SNew(SGoldenFruitDialoguePanel).Station(this);
    Panel->SetBusy(Dialogue->IsBusy());

    // The same physical tablet and world-space screen are used on monitor and headset.
    TabletMount = NewObject<USceneComponent>(this, TEXT("SpiritTabletMount"));
    TabletMount->SetupAttachment(GetRootComponent());
    TabletMount->RegisterComponent();

    TabletBody = NewObject<UStaticMeshComponent>(this, TEXT("SpiritTabletBody"));
    TabletBody->SetupAttachment(TabletMount);
    TabletBody->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    TabletBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TabletBody->SetCastShadow(false);
    // Centimetres: 32.8 wide, 23.2 high, 0.9 thick; the screen sits above the front face.
    TabletBody->SetRelativeScale3D(FVector(0.009, 0.328, 0.232));
    TabletBody->RegisterComponent();
    if (UMaterialInstanceDynamic* BodyMaterial = TabletBody->CreateAndSetMaterialInstanceDynamic(0))
    {
        BodyMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.055f, 0.065f, 0.07f));
    }

    UGoldenFruitTabletScreen* Screen = NewObject<UGoldenFruitTabletScreen>(this, TEXT("SpiritTabletScreen"));
    TabletScreen = Screen;
    Screen->SetupAttachment(TabletMount);
    Screen->SetWidgetSpace(EWidgetSpace::World);
    Screen->SetDrawSize(FVector2D(960, 640));
    Screen->SetRelativeScale3D(FVector(0.032));
    Screen->SetRelativeLocation(FVector(0.51, 0, 0));
    Screen->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Screen->SetCollisionResponseToAllChannels(ECR_Ignore);
    Screen->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Screen->SetCastShadow(false);
    Screen->SetTwoSided(false);
    Screen->SetWindowFocusable(true);
    Screen->SetTickWhenOffscreen(true);
    Screen->SetOwnerPlayer(Controller->GetLocalPlayer());
    Screen->ConfigureHardwareInput(!bUsingVR);
    Screen->RegisterComponent();
    Screen->SetSlateWidget(SNew(SDPIScaler).DPIScale(2.0f)[Panel.ToSharedRef()]);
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

    InputComponent = NewObject<UEnhancedInputComponent>(this, TEXT("SpiritTabletInput"));
    InputComponent->RegisterComponent();
    EnableInput(Controller);
    if (!TabletInputAction || !TabletInputContext)
    {
        UE_LOG(LogGoldenFruitTablet, Error, TEXT("Spirit voice input assets are missing; V typing remains available"));
    }
    else
    {
        UEnhancedInputComponent* Enhanced = CastChecked<UEnhancedInputComponent>(InputComponent);
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Started, this, &AGoldenFruitDialogueStation::StartVoiceInput);
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Completed, this, &AGoldenFruitDialogueStation::StopVoiceInput);
        Enhanced->BindAction(TabletInputAction, ETriggerEvent::Canceled, this, &AGoldenFruitDialogueStation::CancelVoiceInput);
        if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
        {
            if (UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
            {
                Input->AddMappingContext(TabletInputContext, 100);
            }
        }
    }
    TabletInputProcessor = MakeShared<FGoldenFruitTabletInputProcessor>(this);
    FSlateApplication::Get().RegisterInputPreProcessor(TabletInputProcessor, 0);
    UE_LOG(LogGoldenFruitTablet, Display, TEXT("3D tablet ready; screen=World; mode=%s; V=typing; hold Xbox/VR LT=Whisper; release=send"),
        bUsingVR ? TEXT("VR") : TEXT("desktop"));
}

void AGoldenFruitDialogueStation::TogglePanel()
{
    SetDialogueOpen(!bDialogueOpen);
}

void AGoldenFruitDialogueStation::StartVoiceInput()
{
    if (!Speech || !Panel || Dialogue->IsBusy()) { return; }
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
    if (!Panel || !Controller || bDialogueOpen == bOpen) { return; }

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
}

void AGoldenFruitDialogueStation::UpdateTabletPose(float DeltaSeconds)
{
    APlayerController* Controller = Player.Get();
    if (!TabletMount || !Controller) { return; }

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
            TabletMount->SetRelativeLocationAndRotation(LeftHandTabletOffset, LeftHandTabletRotation);
            return;
        }
    }
    if (TabletMount->GetAttachParent() != GetRootComponent())
    {
        TabletMount->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
    }
    const FVector TargetLocation = ViewLocation + ViewRotation.RotateVector(
        bDialogueOpen ? DesktopTypingOffset : DesktopHoldOffset);
    const FQuat Facing = (ViewLocation - TargetLocation).Rotation().Quaternion();
    const FQuat Tilt = bDialogueOpen ? FQuat::Identity : FRotator(-14, 12, -8).Quaternion();
    const FQuat TargetRotation = Facing * Tilt;
    const float Alpha = DeltaSeconds > 0.0f ? 1.0f - FMath::Exp(-16.0f * DeltaSeconds) : 1.0f;
    TabletMount->SetWorldLocationAndRotation(
        FMath::Lerp(TabletMount->GetComponentLocation(), TargetLocation, Alpha),
        FQuat::Slerp(TabletMount->GetComponentQuat(), TargetRotation, Alpha));
}

void AGoldenFruitDialogueStation::ShowReply(const FString& Reply, const FString& Intent)
{
    if (Panel) { Panel->SetAnswer(Reply); }
}

void AGoldenFruitDialogueStation::ShowError(const FText& Message)
{
    if (Panel) { Panel->SetError(Message); }
}

void AGoldenFruitDialogueStation::UpdateBusy(bool bBusy)
{
    if (Panel) { Panel->SetBusy(bBusy); }
}

void AGoldenFruitDialogueStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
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
        DisableInput(Controller);
        if (ULocalPlayer* LocalPlayer = Controller->GetLocalPlayer())
        {
            if (UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
            {
                Input->RemoveMappingContext(TabletInputContext);
            }
        }
    }
    if (TabletScreen) { TabletScreen->SetSlateWidget(nullptr); }
    Panel.Reset();
    Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE
