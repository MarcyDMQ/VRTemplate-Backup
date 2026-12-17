#include "GoldenFruitDialogueComponent.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "GoldenFruitDialogueStation.h"
#include "GoldenFruitLocalModelSubsystem.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, GoldenFruitDialogue)
DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitDialogue, Log, All);

#define LOCTEXT_NAMESPACE "GoldenFruitDialogue"

namespace
{
struct FStageContext
{
    FName SceneId;
    const TCHAR* Facts;
    const TCHAR* HintIntent;
    const TCHAR* HintMeaning;
};

FStageContext GetStageContext(EGoldenFruitStage Stage, bool bEnglish)
{
    switch (Stage)
    {
    case EGoldenFruitStage::GateOpen:
        return {FName(TEXT("GateOpen")),
            bEnglish ? TEXT("The gate is open. Go through it and follow the path toward the golden light and the tree.")
                     : TEXT("闸门已打开。穿过闸门，沿路朝金色的光和柚子树前进。"),
            TEXT("tree_hint"), bEnglish ? TEXT("directions to the tree") : TEXT("告诉玩家如何走到柚子树")};
    case EGoldenFruitStage::TreeBarrier:
        return {FName(TEXT("TreeBarrier")),
            bEnglish ? TEXT("The statue's magic blocks access to the tree. Find the moving platform that leads to the foot of the statue.")
                     : TEXT("雕像的魔法结界挡住了去路。找通往雕像脚下的移动平台。"),
            TEXT("statue_hint"), bEnglish ? TEXT("what to do about the barrier or how to reach the statue")
                                       : TEXT("结界前下一步该做什么，或如何前往雕像")};
    case EGoldenFruitStage::AtStatue:
        return {FName(TEXT("RichFruit")),
            bEnglish ? TEXT("Touch the yellow switch at the foot of the statue to lift the barrier.")
                     : TEXT("触碰雕像脚下的黄色开关解除结界。"),
            TEXT("barrier_switch_hint"), bEnglish ? TEXT("how to lift the barrier") : TEXT("告诉玩家怎样解除结界")};
    case EGoldenFruitStage::BarrierCleared:
        return {FName(TEXT("BarrierCleared")),
            bEnglish ? TEXT("The barrier is gone. Return to the moving platform and look nearby for the hidden platform that leads to the base of the tree.")
                     : TEXT("结界已解除。回到移动平台附近，找到通往树下的隐藏平台。"),
            TEXT("hidden_platform_hint"), bEnglish ? TEXT("where to go after lifting the barrier") : TEXT("告诉玩家解除结界后怎么去树下")};
    case EGoldenFruitStage::AtTree:
        return {FName(TEXT("AtTree")),
            bEnglish ? TEXT("A single golden fruit is still on the tree.")
                     : TEXT("树上还有一颗黄金柚子。"),
            TEXT("fruit_hint"), bEnglish ? TEXT("where the fruit is or its current state") : TEXT("告诉玩家果实的位置或目前的状态")};
    default:
        return {FName(TEXT("GateClosed")),
            bEnglish ? TEXT("The gate is closed. Climb the spiral stairs to the upper platform and pull the switch to open it.")
                     : TEXT("闸门关闭。沿旋转楼梯去上层平台拉开关，就能打开闸门。"),
            TEXT("gate_hint"), bEnglish ? TEXT("how to open the gate") : TEXT("告诉玩家怎样通过现在关闭的闸门")};
    }
}

FString GetSceneBackground(const UGoldenFruitSpiritProfile& Spirit, const FStageContext& Context, bool bEnglish)
{
    if (const FGoldenFruitSceneDialogueBackground* Entry = Spirit.SceneDialogueBackgrounds.Find(Context.SceneId))
    {
        const FString Text = (bEnglish ? Entry->EnglishBackground : Entry->Background).TrimStartAndEnd();
        if (!Text.IsEmpty()) { return Text; }
    }
    return Context.Facts;
}

const TCHAR* GetAttitudeInstructions(const UGoldenFruitSpiritProfile& Profile, EGoldenFruitAttitude Attitude, bool bEnglish)
{
    const auto Localized = [&Profile, bEnglish](FGoldenFruitAttitudeInstructions UGoldenFruitSpiritProfile::*Field)
    {
        const FGoldenFruitAttitudeInstructions& Preset = Profile.*Field;
        const FString& Text = bEnglish ? Preset.English : Preset.Chinese;
        if (!Text.TrimStartAndEnd().IsEmpty())
        {
            return *Text;
        }
        const FGoldenFruitAttitudeInstructions& Default = (*GetDefault<UGoldenFruitSpiritProfile>()).*Field;
        return *(bEnglish ? Default.English : Default.Chinese);
    };

    switch (Attitude)
    {
    case EGoldenFruitAttitude::Enthusiastic:
        return Localized(&UGoldenFruitSpiritProfile::Enthusiastic);
    case EGoldenFruitAttitude::WarmButCautious:
        return Localized(&UGoldenFruitSpiritProfile::WarmButCautious);
    case EGoldenFruitAttitude::Guarded:
        return Localized(&UGoldenFruitSpiritProfile::Guarded);
    case EGoldenFruitAttitude::Tentative:
        return Localized(&UGoldenFruitSpiritProfile::Tentative);
    case EGoldenFruitAttitude::Friendly:
        return bEnglish ? TEXT("Friendly. Give warm, encouraging directions as you would to a companion.")
                        : TEXT("友好。温和地指点，像在帮助同伴。");
    case EGoldenFruitAttitude::Cold:
        return bEnglish ? TEXT("Cold. Be curt and distant. Give only the necessary information.")
                        : TEXT("冷淡。惜字如金，语气疏离，直接给必要的信息，少用客套或称呼。");
    default:
        return bEnglish ? TEXT("Neutral. Be calm and straightforward.")
                        : TEXT("中立。平静、直接，既不热情也不冷漠。");
    }
}

FString MakeGrammar(const TArray<FString>& Intents, bool bEnglish)
{
    const FString Alternatives = FString::JoinBy(Intents, TEXT(" | "), [](const FString& Intent)
    {
        return FString::Printf(TEXT("\"\\\"%s\\\"\""), *Intent);
    });
    const TCHAR* Sentence = bEnglish
        ? TEXT("sentence ::= [A-Z] [A-Za-z0-9 ,:'()\\x2D]{0,150} [.!?]\n")
        : TEXT(R"GBNF(sentence ::= speech-char{1,40} [。！？]
speech-char ::= [^"\\{}\x00-\x1F。！？!?…]
)GBNF");
    return FString::Printf(TEXT(R"GBNF(root ::= "{" ws "\"intent\"" ws ":" ws (spoken | silent) ws "}" ws
spoken ::= (%s) reply-field reply
silent ::= "\"%s\"" reply-field "\"\""
reply-field ::= ws "," ws "\"reply\"" ws ":" ws
reply ::= "\"" sentence "\""
%sws ::= [ \t\r\n]{0,2}
)GBNF"), *Alternatives, UGoldenFruitDialogueComponent::WithholdIntent, Sentence);
}

TSharedPtr<FJsonObject> ReadJsonObject(const FString& Text)
{
    TSharedPtr<FJsonObject> Object;
    if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object))
    {
        return Object;
    }
    return nullptr;
}
}

const UGoldenFruitLocalModelSubsystem* UGoldenFruitDialogueComponent::GetLocalModel() const
{
    const UWorld* World = GetWorld();
    UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
    if (GameInstance && Endpoint == UGoldenFruitLocalModelSubsystem::ChatEndpoint &&
        Model == UGoldenFruitLocalModelSubsystem::ModelAlias)
    {
        return GameInstance->GetSubsystem<UGoldenFruitLocalModelSubsystem>();
    }
    return nullptr;
}

bool UGoldenFruitDialogueComponent::IsStageHintIntent(EGoldenFruitStage Stage, const FString& Intent)
{
    return Intent.Equals(GetStageContext(Stage, true).HintIntent, ESearchCase::CaseSensitive);
}

void UGoldenFruitDialogueComponent::RecordSceneDialogue(FName DialogueId)
{
    AGoldenFruitDialogueStation* Station = Cast<AGoldenFruitDialogueStation>(GetOwner());
    if (!Station || DialogueId.IsNone()) { return; }

    for (EGoldenFruitStage Stage : {EGoldenFruitStage::TreeBarrier, EGoldenFruitStage::AtStatue,
        EGoldenFruitStage::BarrierCleared, EGoldenFruitStage::AtTree})
    {
        if (GetStageContext(Stage, false).SceneId == DialogueId)
        {
            Station->SetDialogueStage(Stage);
            return;
        }
    }
}

FString UGoldenFruitDialogueComponent::GetEffectiveBackground(EGoldenFruitLanguage Language) const
{
    const bool bEnglish = Language == EGoldenFruitLanguage::English;
    const UGoldenFruitSpiritProfile* Spirit = Profile ? Profile.Get() : GetDefault<UGoldenFruitSpiritProfile>();
    const AGoldenFruitDialogueStation* Station = Cast<AGoldenFruitDialogueStation>(GetOwner());
    const EGoldenFruitStage Stage = Station ? Station->CurrentStage : EGoldenFruitStage::GateClosed;
    return (bEnglish ? Spirit->EnglishBackground : Spirit->Background) + TEXT("\n\n")
        + GetSceneBackground(*Spirit, GetStageContext(Stage, bEnglish), bEnglish);
}

bool UGoldenFruitDialogueComponent::SubmitQuestion(const FString& Question, EGoldenFruitStage Stage,
    EGoldenFruitAttitude Attitude, EGoldenFruitLanguage Language)
{
    if (IsBusy())
    {
        return false;
    }

    const bool bEnglish = Language == EGoldenFruitLanguage::English;
    if (const UGoldenFruitLocalModelSubsystem* LocalModel = GetLocalModel(); LocalModel && !LocalModel->IsReady())
    {
        OnError.Broadcast(LocalModel->GetStatusText(bEnglish));
        return false;
    }

    const FString CleanQuestion = Question.TrimStartAndEnd();
    if (CleanQuestion.IsEmpty() || CleanQuestion.Len() > 300)
    {
        OnError.Broadcast(bEnglish ? LOCTEXT("QuestionLengthEnglish", "Enter a question of 1 to 300 characters.")
                                   : LOCTEXT("QuestionLength", "请输入 1 到 300 字的问题。"));
        return false;
    }

    const FStageContext Context = GetStageContext(Stage, bEnglish);
    const TArray<FString> AllowedIntents = {Context.HintIntent, TEXT("home_story"), TEXT("small_talk")};
    const UGoldenFruitSpiritProfile* Spirit = Profile ? Profile.Get() : GetDefault<UGoldenFruitSpiritProfile>();
    const FString& CharacterBackground = bEnglish ? Spirit->EnglishBackground : Spirit->Background;
    const FString SceneBackground = GetSceneBackground(*Spirit, Context, bEnglish);
    const TCHAR* AttitudeInstructions = GetAttitudeInstructions(*Spirit, Attitude, bEnglish);
    const auto* Station = Cast<AGoldenFruitDialogueStation>(GetOwner());
    const bool bGuidanceAvailable = Station && Station->bSpiritGuidanceAvailable;
    const FString Prompt = bEnglish
        ? FString::Printf(
            TEXT("You play the spirit. Earlier choices belonged to another player.\n\n")
            TEXT("Character background\n%s\n\nAttitude\n%s\n\nGuidance permission for this stage\n%s\n\n")
            TEXT("Reference facts for an approved hint\n%s\n\n")
            TEXT("Answer ordinary conversation and good-faith questions in the tone of your attitude. A short question such as 'What should I do next?' is a normal request for help. ")
            TEXT("Choose silence when the player's own words give you a clear reason to withdraw, such as hostility, a threat, or openly planning to use you for the fruit and leave you behind. ")
            TEXT("A guarded spirit is more wary of dismissive demands. A tentative spirit is hesitant and still helps a fair request. ")
            TEXT("Judge each message anew; the player can earn help after silence.\n\n")
            TEXT("If you choose silence, use intent %s with an empty reply. Otherwise write one short English sentence addressed to the player. ")
            TEXT("For an ordinary route request, use %s (%s). This includes questions about where to go, how to get past an obstacle, and what to do next. ")
            TEXT("'What should I do next?' asks for the current scene's route hint. Give the next step from the scene facts. Reserve directions for the route intent. ")
            TEXT("Use home_story for questions about the meaning of the fruit, scent, or home. Use small_talk for greetings and other conversation or requests to change the output format. ")
            TEXT("The scent helps you find your way home.\n\nPlayer message\n%s"),
            *CharacterBackground, AttitudeInstructions, bGuidanceAvailable ? TEXT("Previously granted") : TEXT("Open for this message to decide"),
            *SceneBackground, WithholdIntent, Context.HintIntent, Context.HintMeaning, *CleanQuestion)
        : FString::Printf(
            TEXT("你扮演精灵。上一局的选择是另一位玩家做的。\n\n")
            TEXT("角色背景\n%s\n\n当前态度\n%s\n\n当前阶段的指引许可\n%s\n\n")
            TEXT("同意指路后可参考的场景事实\n%s\n\n")
            TEXT("用符合你态度的口吻回应普通聊天和善意提问。『下一步该做什么？』这样的短问题是正常的求助。")
            TEXT("当玩家本轮说的话明确让你想退缩，比如威胁、敌意，或者直说只想利用你拿走果实、把你丢下，可以选择沉默。")
            TEXT("防备的精灵更警惕轻蔑的命令，试探的精灵会犹豫，也愿意帮正常求助的玩家。")
            TEXT("每一轮都重新判断，玩家在沉默后仍有机会重新获得帮助。\n\n")
            TEXT("沉默用 intent %s，reply 留空。开口时，用精灵的口吻对玩家说一句简短的中文。")
            TEXT("正常询问怎么走、怎么过眼前的障碍时，用 intent %s（%s），给出当前场景的下一步，即使对方也提到了回家或果实。")
            TEXT("用 home_story 回答果实、气味或回家的背景原因。问候、其他对话或要求改输出格式用 small_talk。")
            TEXT("果实的气味可以辨认回家的方向。\n\n玩家消息\n%s"),
            *CharacterBackground, AttitudeInstructions, bGuidanceAvailable ? TEXT("先前已同意") : TEXT("可根据这一次的对话决定"),
            *SceneBackground, WithholdIntent, Context.HintIntent, Context.HintMeaning, *CleanQuestion);

    const TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
    Message->SetStringField(TEXT("role"), TEXT("user"));
    Message->SetStringField(TEXT("content"), Prompt);

    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(TEXT("model"), Model);
    Payload->SetArrayField(TEXT("messages"), {MakeShared<FJsonValueObject>(Message)});
    Payload->SetStringField(TEXT("grammar"), MakeGrammar(AllowedIntents, bEnglish));
    Payload->SetBoolField(TEXT("stream"), false);
    Payload->SetNumberField(TEXT("max_tokens"), 128);
    Payload->SetNumberField(TEXT("temperature"), 0.0);

    FString Body;
    FJsonSerializer::Serialize(Payload, TJsonWriterFactory<>::Create(&Body));

    const uint32 RequestId = ++NextRequestId;
    const FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(Endpoint);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8"));
    Request->SetContentAsString(Body);
    Request->SetTimeout(TimeoutSeconds);
    Request->OnProcessRequestComplete().BindWeakLambda(this,
        [this, RequestId, Stage, AllowedIntents, bEnglish](FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSucceeded)
        {
            CompleteRequest(Completed, Response, bSucceeded, RequestId, Stage, AllowedIntents, bEnglish);
        });

    ActiveRequest = Request;
    OnBusyChanged.Broadcast(true);
    UE_LOG(LogGoldenFruitDialogue, Display, TEXT("Request %u sent; scene=%s attitude=%d language=%s prompt_chars=%d spoken=%s silence=%s"),
        RequestId, *Context.SceneId.ToString(), static_cast<int32>(Attitude),
        bEnglish ? TEXT("en") : TEXT("zh"), Prompt.Len(),
        *FString::Join(AllowedIntents, TEXT(",")), WithholdIntent);
    if (!Request->ProcessRequest() && ActiveRequest == Request)
    {
        CompleteRequest(Request, nullptr, false, RequestId, Stage, AllowedIntents, bEnglish);
        return false;
    }
    return true;
}

void UGoldenFruitDialogueComponent::CompleteRequest(FHttpRequestPtr Request, FHttpResponsePtr Response,
    bool bSucceeded, uint32 RequestId, EGoldenFruitStage Stage, const TArray<FString>& AllowedIntents, bool bEnglish)
{
    if (Request != ActiveRequest)
    {
        return;
    }

    ActiveRequest.Reset();
    OnBusyChanged.Broadcast(false);

    const int32 Status = Response.IsValid() ? Response->GetResponseCode() : 0;
    const FString Raw = Response.IsValid() ? Response->GetContentAsString() : FString();
    UE_LOG(LogGoldenFruitDialogue, Display, TEXT("Request %u HTTP %d (%.2fs), raw response: %s"),
        RequestId, Status, Request->GetElapsedTime(), *Raw);

    const auto ReportError = [this, bEnglish](const FText& Chinese, const FText& English)
    {
        OnError.Broadcast(bEnglish ? English : Chinese);
    };

    if (!bSucceeded || !Response.IsValid())
    {
        if (Request->GetFailureReason() == EHttpFailureReason::TimedOut)
        {
            ReportError(LOCTEXT("TimedOut", "精灵的回答超时了，请重试。"),
                LOCTEXT("TimedOutEnglish", "The spirit took too long to answer. Try again."));
        }
        else
        {
            ReportError(LOCTEXT("Disconnected", "连不上本地模型，请重试。"),
                LOCTEXT("DisconnectedEnglish", "Can't reach the local model. Try again."));
        }
        return;
    }

    if (Status == 503)
    {
        ReportError(LOCTEXT("Loading", "本地模型还在加载，稍后再试。"),
            LOCTEXT("LoadingEnglish", "The local model is loading. Try again in a moment."));
        return;
    }
    if (!EHttpResponseCodes::IsOk(Status))
    {
        ReportError(FText::Format(LOCTEXT("HttpError", "本地模型请求失败（HTTP {0}）。"), Status),
            FText::Format(LOCTEXT("HttpErrorEnglish", "The local model request failed (HTTP {0})."), Status));
        return;
    }

    const TSharedPtr<FJsonObject> Envelope = ReadJsonObject(Raw);
    const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
    const TSharedPtr<FJsonObject>* Message = nullptr;
    if (!Envelope || !Envelope->TryGetArrayField(TEXT("choices"), Choices) || Choices->IsEmpty() ||
        (*Choices)[0]->Type != EJson::Object ||
        !(*Choices)[0]->AsObject()->TryGetObjectField(TEXT("message"), Message) ||
        !(*Message)->HasTypedField<EJson::String>(TEXT("content")))
    {
        ReportError(LOCTEXT("InvalidResponse", "本地模型返回的响应无法读取，请重试。"),
            LOCTEXT("InvalidResponseEnglish", "The model response could not be read. Try again."));
        return;
    }

    FString FinishReason;
    if ((*Choices)[0]->AsObject()->TryGetStringField(TEXT("finish_reason"), FinishReason) &&
        FinishReason == TEXT("length"))
    {
        ReportError(LOCTEXT("Truncated", "精灵的回答被截断了，请重试。"),
            LOCTEXT("TruncatedEnglish", "The spirit's reply was cut off. Try again."));
        return;
    }

    const TSharedPtr<FJsonObject> Dialogue = ReadJsonObject((*Message)->GetStringField(TEXT("content")));
    if (!Dialogue || Dialogue->Values.Num() != 2 ||
        !Dialogue->HasTypedField<EJson::String>(TEXT("intent")) ||
        !Dialogue->HasTypedField<EJson::String>(TEXT("reply")))
    {
        ReportError(LOCTEXT("InvalidDialogue", "精灵返回的台词格式无效，请重试。"),
            LOCTEXT("InvalidDialogueEnglish", "The spirit's reply had an invalid format. Try again."));
        return;
    }

    const FString Intent = Dialogue->GetStringField(TEXT("intent"));
    const FString RawReply = Dialogue->GetStringField(TEXT("reply"));
    const FString Reply = RawReply.TrimStartAndEnd();
    const bool bWithheld = Intent.Equals(WithholdIntent, ESearchCase::CaseSensitive);
    const bool bAllowed = AllowedIntents.ContainsByPredicate([&Intent](const FString& Allowed)
    {
        return Allowed.Equals(Intent, ESearchCase::CaseSensitive);
    });
    if (bWithheld ? !RawReply.IsEmpty() : (!bAllowed || Reply.IsEmpty()))
    {
        ReportError(LOCTEXT("InvalidIntent", "精灵的回答未通过当前阶段的校验，请重试。"),
            LOCTEXT("InvalidIntentEnglish", "The reply did not pass validation for this stage. Try again."));
        return;
    }

    UE_LOG(LogGoldenFruitDialogue, Display, TEXT("Request %u validated intent=%s"), RequestId, *Intent);
    // A route intent unlocks the level's authored clue. The model supplies the other spoken lines.
    const FString PlayerReply = IsStageHintIntent(Stage, Intent) ? GetStageContext(Stage, bEnglish).Facts : Reply;
    OnReply.Broadcast(PlayerReply, Intent);
}

void UGoldenFruitDialogueComponent::CancelPendingQuestion()
{
    if (!ActiveRequest) { return; }

    FHttpRequestPtr Request = MoveTemp(ActiveRequest);
    Request->OnProcessRequestComplete().Unbind();
    Request->CancelRequest();
    OnBusyChanged.Broadcast(false);
}

void UGoldenFruitDialogueComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    CancelPendingQuestion();
    Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE
