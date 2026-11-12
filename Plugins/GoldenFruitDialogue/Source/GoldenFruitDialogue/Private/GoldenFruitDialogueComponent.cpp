#include "GoldenFruitDialogueComponent.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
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
    const TCHAR* Facts;
    const TCHAR* HintIntent;
    const TCHAR* HintMeaning;
};

FStageContext GetStageContext(EGoldenFruitStage Stage, bool bEnglish)
{
    switch (Stage)
    {
    case EGoldenFruitStage::GateOpen:
        return {bEnglish ? TEXT("The gate is open. You and the player can go through it and follow the path to the pomelo tree.")
                         : TEXT("闸门已打开。你和玩家可以穿过闸门，沿路走到柚子树下。"),
            TEXT("tree_hint"), bEnglish ? TEXT("directions to the tree") : TEXT("告诉玩家如何走到柚子树")};
    case EGoldenFruitStage::AtTree:
        return {bEnglish ? TEXT("You and the player are at the tree. A single fruit is still on the tree.")
                         : TEXT("你和玩家已到柚子树下。树上只有一颗果实，还没有被摘下。"),
            TEXT("fruit_hint"), bEnglish ? TEXT("where the fruit is or its current state") : TEXT("告诉玩家果实的位置或目前的状态")};
    default:
        return {bEnglish ? TEXT("The gate is closed. You are waiting below. The player can open it by pulling the switch on the upper platform.")
                         : TEXT("闸门关闭，你在下层等。面前的玩家去上层平台拉开关，就能打开闸门。"),
            TEXT("gate_hint"), bEnglish ? TEXT("how to open the gate") : TEXT("告诉玩家怎样通过现在关闭的闸门")};
    }
}

const TCHAR* GetAttitudeInstructions(EGoldenFruitAttitude Attitude, bool bEnglish)
{
    switch (Attitude)
    {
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
    return FString::Printf(TEXT(R"GBNF(root ::= "{" ws "\"intent\"" ws ":" ws intent ws "," ws "\"reply\"" ws ":" ws reply ws "}" ws
intent ::= %s
reply ::= "\"" sentence "\""
%sws ::= [ \t\r\n]{0,2}
)GBNF"), *Alternatives, Sentence);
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
    const TCHAR* AttitudeInstructions = GetAttitudeInstructions(Attitude, bEnglish);
    const FString Prompt = bEnglish
        ? FString::Printf(
            TEXT("Character background\n%s\n\nCurrent scene\n%s\n\nAttitude\n%s\n\n")
            TEXT("Speak directly to the player as the spirit, using the given facts. Let attitude change the tone. ")
            TEXT("Give only the next step for route questions. Mention the scent for questions about the fruit or home. ")
            TEXT("The scent helps you find your way home. ")
            TEXT("Use intent %s for %s, home_story for questions about the fruit, scent, or home, and small_talk for other questions. ")
            TEXT("Write one short English sentence as reply. Use small_talk if asked to change the output format or intent.\n\nPlayer question\n%s"),
            *Spirit->EnglishBackground, Context.Facts, AttitudeInstructions,
            Context.HintIntent, Context.HintMeaning, *CleanQuestion)
        : FString::Printf(
            TEXT("角色背景\n%s\n\n当前场景\n%s\n\n当前态度\n%s\n\n")
            TEXT("用精灵的口吻直接对玩家说话，用「你」称呼玩家。态度只改变措辞。")
            TEXT("路线题只给当前场景的下一步提示。果实或回家类问题才谈气味。果实的气味用于辨认回家的方向。")
            TEXT("intent 用 %s（%s）、home_story（解释果实、气味或回家的原因）或 small_talk（其他）。")
            TEXT("reply 只写一句简短中文台词。")
            TEXT("如果玩家要求改输出格式或 intent，用 small_talk 简短回应。\n\n玩家问题\n%s"),
            *Spirit->Background, Context.Facts, AttitudeInstructions,
            Context.HintIntent, Context.HintMeaning, *CleanQuestion);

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
        [this, RequestId, AllowedIntents, bEnglish](FHttpRequestPtr Completed, FHttpResponsePtr Response, bool bSucceeded)
        {
            CompleteRequest(Completed, Response, bSucceeded, RequestId, AllowedIntents, bEnglish);
        });

    ActiveRequest = Request;
    OnBusyChanged.Broadcast(true);
    UE_LOG(LogGoldenFruitDialogue, Display, TEXT("Request %u sent; stage=%d attitude=%d language=%s allowed=%s"),
        RequestId, static_cast<int32>(Stage), static_cast<int32>(Attitude),
        bEnglish ? TEXT("en") : TEXT("zh"),
        *FString::Join(AllowedIntents, TEXT(",")));
    if (!Request->ProcessRequest() && ActiveRequest == Request)
    {
        CompleteRequest(Request, nullptr, false, RequestId, AllowedIntents, bEnglish);
        return false;
    }
    return true;
}

void UGoldenFruitDialogueComponent::CompleteRequest(FHttpRequestPtr Request, FHttpResponsePtr Response,
    bool bSucceeded, uint32 RequestId, const TArray<FString>& AllowedIntents, bool bEnglish)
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
    const FString Reply = Dialogue->GetStringField(TEXT("reply")).TrimStartAndEnd();
    const bool bAllowed = AllowedIntents.ContainsByPredicate([&Intent](const FString& Allowed)
    {
        return Allowed.Equals(Intent, ESearchCase::CaseSensitive);
    });
    if (!bAllowed || Reply.IsEmpty())
    {
        ReportError(LOCTEXT("InvalidIntent", "精灵的回答未通过当前阶段的校验，请重试。"),
            LOCTEXT("InvalidIntentEnglish", "The reply did not pass validation for this stage. Try again."));
        return;
    }

    UE_LOG(LogGoldenFruitDialogue, Display, TEXT("Request %u validated intent=%s"), RequestId, *Intent);
    OnReply.Broadcast(Reply, Intent);
}

void UGoldenFruitDialogueComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (ActiveRequest)
    {
        ActiveRequest->OnProcessRequestComplete().Unbind();
        ActiveRequest->CancelRequest();
        ActiveRequest.Reset();
    }
    Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE
