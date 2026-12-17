#include "GoldenFruitSpeechSubsystem.h"

#include "Async/Async.h"
#include "AudioCapture.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <iphlpapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitSpeech, Log, All);
#define LOCTEXT_NAMESPACE "GoldenFruitSpeech"

struct FGoldenFruitCaptureBuffer
{
    FCriticalSection Mutex;
    TArray<float> Samples;
    int32 SampleRate = 48000;
    int32 Channels = 1;
    bool bRecording = false;
    bool bLimitReached = false;
};

namespace
{
constexpr int32 SpeechPort = 8081;
constexpr int32 OutputRate = 16000;
constexpr int32 MaxRecordingSeconds = 20;

TOptional<uint32> GetSpeechListener()
{
#if PLATFORM_WINDOWS
    TArray<uint8> Bytes;
    DWORD Size = 0;
    for (int32 Attempt = 0; Attempt < 3; ++Attempt)
    {
        const DWORD Result = GetExtendedTcpTable(Bytes.GetData(), &Size, false, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
        if (Result == NO_ERROR)
        {
            const MIB_TCPTABLE_OWNER_PID* Table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(Bytes.GetData());
            for (DWORD Index = 0; Index < Table->dwNumEntries; ++Index)
            {
                const MIB_TCPROW_OWNER_PID& Row = Table->table[Index];
                if (ntohs(static_cast<uint16>(Row.dwLocalPort)) == SpeechPort &&
                    (Row.dwLocalAddr == INADDR_ANY || ntohl(Row.dwLocalAddr) == INADDR_LOOPBACK)) { return Row.dwOwningPid; }
            }
            return 0;
        }
        if (Result != ERROR_INSUFFICIENT_BUFFER) { return {}; }
        Bytes.SetNumUninitialized(Size);
    }
#endif
    return {};
}

void AppendUtf8(TArray<uint8>& Bytes, const FString& Text)
{
    const FTCHARToUTF8 Utf8(*Text);
    Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

TArray<uint8> EncodeWave(const TArray<float>& Mono, int32 Rate)
{
    const int32 Count = FMath::FloorToInt(static_cast<double>(Mono.Num()) * OutputRate / Rate);
    TArray<uint8> Result;
    Result.Reserve(44 + Count * 2);
    const auto U16 = [&Result](uint16 Value) { Result.Add(Value & 255); Result.Add((Value >> 8) & 255); };
    const auto U32 = [&Result](uint32 Value)
    {
        for (int32 Shift = 0; Shift < 32; Shift += 8) { Result.Add((Value >> Shift) & 255); }
    };
    AppendUtf8(Result, TEXT("RIFF")); U32(36 + Count * 2); AppendUtf8(Result, TEXT("WAVEfmt "));
    U32(16); U16(1); U16(1); U32(OutputRate); U32(OutputRate * 2); U16(2); U16(16);
    AppendUtf8(Result, TEXT("data")); U32(Count * 2);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const double Position = static_cast<double>(Index) * Rate / OutputRate;
        const int32 First = FMath::Min(FMath::FloorToInt(Position), Mono.Num() - 1);
        const float Value = FMath::Lerp(Mono[First], Mono[FMath::Min(First + 1, Mono.Num() - 1)], static_cast<float>(Position - First));
        U16(static_cast<uint16>(static_cast<int16>(FMath::RoundToInt(FMath::Clamp(Value, -1.0f, 1.0f) * 32767.0f))));
    }
    return Result;
}
}

bool UGoldenFruitSpeechSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    return PLATFORM_WINDOWS && !IsRunningCommandlet() && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UGoldenFruitSpeechSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    StartServer();
}

FText UGoldenFruitSpeechSubsystem::GetStatusText(bool bEnglish) const
{
    switch (State)
    {
    case EGoldenFruitSpeechState::Loading:
        return bEnglish ? LOCTEXT("LoadingEn", "Loading voice input… V still works for typing") : LOCTEXT("Loading", "语音加载中……V 仍可打字");
    case EGoldenFruitSpeechState::Recording:
        return bEnglish ? LOCTEXT("RecordingEn", "Listening… release LT to send") : LOCTEXT("Recording", "正在聆听……松开左扳机发送");
    case EGoldenFruitSpeechState::Recognizing:
        return bEnglish ? LOCTEXT("RecognizingEn", "Recognizing speech…") : LOCTEXT("Recognizing", "正在识别语音……");
    case EGoldenFruitSpeechState::Failed:
        return bEnglish ? FailureEnglish : FailureChinese;
    default: return FText::GetEmpty();
    }
}

void UGoldenFruitSpeechSubsystem::StartServer()
{
    const FString Payload = FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir() / TEXT("GoldenFruitDialogue/ThirdParty/Whisper"));
    const FString Directory = Payload / TEXT("server");
    const FString Executable = Directory / TEXT("whisper-server.exe");
    const FString Model = Payload / TEXT("models/ggml-small-q5_1.bin");
    if (!FPaths::FileExists(Executable) || !FPaths::FileExists(Model))
    {
        Fail(LOCTEXT("Missing", "语音不可用：Whisper 程序或模型文件缺失，仍可按 V 打字。"),
            LOCTEXT("MissingEn", "Voice input unavailable: Whisper files are missing. V still works for typing."));
        return;
    }
    const TOptional<uint32> Listener = GetSpeechListener();
    if (!Listener.IsSet() || Listener.GetValue() != 0)
    {
        Fail(LOCTEXT("Port", "语音启动失败：无法使用本地端口 8081，仍可按 V 打字。"),
            LOCTEXT("PortEn", "Voice input startup failed: local port 8081 is unavailable. V still works for typing."));
        return;
    }
    void* ChildOutput = nullptr;
    if (!FPlatformProcess::CreatePipe(ServerOutput, ChildOutput))
    {
        Fail(LOCTEXT("Pipe", "无法创建语音服务诊断管道。"), LOCTEXT("PipeEn", "Could not create the speech service pipe."));
        return;
    }
    const FString Args = TEXT("-m ../models/ggml-small-q5_1.bin --host 127.0.0.1 --port 8081 -t 4 -ng -l en -nt");
    Server = FPlatformProcess::CreateProc(*Executable, *Args, true, true, true, &ServerPid, 0, *Directory, ChildOutput);
    FPlatformProcess::ClosePipe(nullptr, ChildOutput);
    if (!Server.IsValid())
    {
        Fail(LOCTEXT("Launch", "Windows 无法启动 Whisper，仍可按 V 打字。"), LOCTEXT("LaunchEn", "Windows could not start Whisper. V still works for typing."));
        return;
    }
    StartTime = FPlatformTime::Seconds();
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UGoldenFruitSpeechSubsystem::Tick), 0.1f);
    UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Started owned whisper-server PID %u; CPU small-q5_1; localhost:8081"), ServerPid);
}

bool UGoldenFruitSpeechSubsystem::Tick(float DeltaSeconds)
{
    if (bShuttingDown || State == EGoldenFruitSpeechState::Failed) { return false; }
    RecentOutput = (RecentOutput + FPlatformProcess::ReadPipe(ServerOutput)).Right(8192);
    if (!Server.IsValid() || !FPlatformProcess::IsProcRunning(Server))
    {
        UE_LOG(LogGoldenFruitSpeech, Error, TEXT("Whisper stopped: %s"), *RecentOutput.Right(1800));
        Fail(LOCTEXT("Exited", "语音服务已退出，请重新开始游戏；V 仍可打字。"),
            LOCTEXT("ExitedEn", "Speech service exited. Restart Play to retry; V still works for typing."));
        return false;
    }
    if (State == EGoldenFruitSpeechState::Recording && Buffer)
    {
        bool bLimit;
        { FScopeLock Lock(&Buffer->Mutex); bLimit = Buffer->bLimitReached; }
        if (bLimit) { StopRecording(); }
    }
    if (State != EGoldenFruitSpeechState::Loading) { return true; }
    const double Now = FPlatformTime::Seconds();
    if (Now - StartTime > 120.0)
    {
        Fail(LOCTEXT("Timeout", "Whisper 加载超时，仍可按 V 打字。"), LOCTEXT("TimeoutEn", "Whisper startup timed out. V still works for typing."));
        return false;
    }
    if (HealthRequest || Now < NextHealthCheck) { return true; }
    NextHealthCheck = Now + 0.5;
    const TOptional<uint32> Listener = GetSpeechListener();
    if (!Listener.IsSet() || Listener.GetValue() == 0) { return true; }
    if (Listener.GetValue() != ServerPid)
    {
        Fail(LOCTEXT("WrongPid", "语音端口被其他程序占用，仍可按 V 打字。"), LOCTEXT("WrongPidEn", "Another process took the speech port. V still works for typing."));
        return false;
    }
    HealthRequest = FHttpModule::Get().CreateRequest();
    HealthRequest->SetURL(TEXT("http://127.0.0.1:8081/health"));
    HealthRequest->SetVerb(TEXT("GET"));
    HealthRequest->SetTimeout(2.0f);
    HealthRequest->OnProcessRequestComplete().BindWeakLambda(this, [this](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk)
    {
        if (Request != HealthRequest) { return; }
        HealthRequest.Reset();
        if (bOk && Response && Response->GetResponseCode() == 200 && State == EGoldenFruitSpeechState::Loading)
        {
            TSharedPtr<FJsonObject> Body;
            FString Status;
            if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Body) && Body &&
                Body->TryGetStringField(TEXT("status"), Status) && Status == TEXT("ok"))
            {
                State = EGoldenFruitSpeechState::Ready;
                UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Owned Whisper PID %u ready after %.2fs (/health HTTP 200)"), ServerPid, FPlatformTime::Seconds() - StartTime);
            }
        }
    });
    if (!HealthRequest->ProcessRequest()) { HealthRequest.Reset(); }
    return true;
}

bool UGoldenFruitSpeechSubsystem::StartRecording(bool bEnglish)
{
    if (State != EGoldenFruitSpeechState::Ready)
    {
        OnError.Broadcast(GetStatusText(bEnglish));
        return false;
    }
    bRecordingEnglish = bEnglish;
    if (!Capture)
    {
        FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("AudioCapture"));
        Capture = NewObject<UAudioCapture>(this);
        if (!Capture->OpenDefaultAudioStream())
        {
            Capture = nullptr;
            ReportInputError(LOCTEXT("NoMic", "无法打开麦克风，请检查 Windows 默认录音设备和麦克风权限。"),
                LOCTEXT("NoMicEn", "Cannot open the microphone. Check Windows default input and microphone access."));
            return false;
        }
        FAudioCaptureDeviceInfo Info;
        if (!Capture->GetAudioCaptureDeviceInfo(Info) || Info.SampleRate <= 0 || Info.NumInputChannels <= 0)
        {
            Capture = nullptr;
            ReportInputError(LOCTEXT("MicFormat", "无法读取麦克风格式，请选择其他默认录音设备。"), LOCTEXT("MicFormatEn", "Could not read the microphone format. Select another default input."));
            return false;
        }
        Buffer = MakeShared<FGoldenFruitCaptureBuffer, ESPMode::ThreadSafe>();
        Buffer->SampleRate = Info.SampleRate;
        Buffer->Channels = Info.NumInputChannels;
        const TSharedRef<FGoldenFruitCaptureBuffer, ESPMode::ThreadSafe> SharedBuffer = Buffer.ToSharedRef();
        Capture->AddGeneratorDelegate([SharedBuffer](const float* Data, int32 NumSamples)
        {
            FScopeLock Lock(&SharedBuffer->Mutex);
            if (!SharedBuffer->bRecording) { return; }
            const int32 Frames = FMath::Min(NumSamples / SharedBuffer->Channels,
                MaxRecordingSeconds * SharedBuffer->SampleRate - SharedBuffer->Samples.Num());
            for (int32 Frame = 0; Frame < Frames; ++Frame)
            {
                float Sum = 0;
                for (int32 Channel = 0; Channel < SharedBuffer->Channels; ++Channel) { Sum += Data[Frame * SharedBuffer->Channels + Channel]; }
                SharedBuffer->Samples.Add(Sum / SharedBuffer->Channels);
            }
            SharedBuffer->bLimitReached = SharedBuffer->Samples.Num() >= MaxRecordingSeconds * SharedBuffer->SampleRate;
        });
        UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Microphone=%s; rate=%d; channels=%d"), *Info.DeviceName.ToString(), Info.SampleRate, Info.NumInputChannels);
    }
    {
        FScopeLock Lock(&Buffer->Mutex);
        Buffer->Samples.Reset();
        Buffer->Samples.Reserve(MaxRecordingSeconds * Buffer->SampleRate);
        Buffer->bLimitReached = false;
        Buffer->bRecording = true;
    }
    Capture->StartCapturingAudio();
    if (!Capture->IsCapturingAudio())
    {
        CancelRecording();
        ReportInputError(LOCTEXT("MicStart", "麦克风录音启动失败。"), LOCTEXT("MicStartEn", "Microphone recording could not start."));
        return false;
    }
    State = EGoldenFruitSpeechState::Recording;
    UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Recording started by left trigger; language=%s"), bEnglish ? TEXT("en") : TEXT("zh"));
    return true;
}

void UGoldenFruitSpeechSubsystem::CancelRecording()
{
    if (Buffer)
    {
        FScopeLock Lock(&Buffer->Mutex);
        Buffer->bRecording = false;
        Buffer->Samples.Reset();
    }
    // UE 5.9 WASAPI asserts if a stopped stream is stopped again during EndPlay.
    if (Capture && Capture->IsCapturingAudio()) { Capture->StopCapturingAudio(); }
    if (State == EGoldenFruitSpeechState::Recording) { State = EGoldenFruitSpeechState::Ready; }
}

void UGoldenFruitSpeechSubsystem::StopRecording()
{
    if (State != EGoldenFruitSpeechState::Recording || !Buffer) { return; }
    TArray<float> Samples;
    int32 Rate;
    {
        FScopeLock Lock(&Buffer->Mutex);
        Buffer->bRecording = false;
        Samples = MoveTemp(Buffer->Samples);
        Rate = Buffer->SampleRate;
    }
    if (Capture->IsCapturingAudio()) { Capture->StopCapturingAudio(); }
    State = EGoldenFruitSpeechState::Ready;
    double Energy = 0;
    for (float Value : Samples) { Energy += static_cast<double>(Value) * Value; }
    const double Seconds = static_cast<double>(Samples.Num()) / Rate;
    const double Rms = Samples.IsEmpty() ? 0.0 : FMath::Sqrt(Energy / Samples.Num());
    UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Recording stopped; duration=%.2fs RMS=%.5f"), Seconds, Rms);
    if (Seconds < 0.3 || Rms < 0.003)
    {
        ReportInputError(LOCTEXT("Silence", "没有听清，请按住左扳机说话，松开后发送。"), LOCTEXT("SilenceEn", "No clear speech. Hold LT while speaking, then release."));
        return;
    }
    State = EGoldenFruitSpeechState::Recognizing;
    const uint32 Job = ++Generation;
    const bool bEnglish = bRecordingEnglish;
    const TWeakObjectPtr<UGoldenFruitSpeechSubsystem> WeakThis(this);
    Async(EAsyncExecution::ThreadPool, [WeakThis, Samples = MoveTemp(Samples), Rate, Job, bEnglish]() mutable
    {
        TArray<uint8> Wav = EncodeWave(Samples, Rate);
        AsyncTask(ENamedThreads::GameThread, [WeakThis, Wav = MoveTemp(Wav), Job, bEnglish]() mutable
        {
            if (UGoldenFruitSpeechSubsystem* Self = WeakThis.Get(); Self && !Self->bShuttingDown && Self->Generation == Job &&
                Self->State == EGoldenFruitSpeechState::Recognizing) { Self->SubmitWav(MoveTemp(Wav), bEnglish); }
        });
    });
}

bool UGoldenFruitSpeechSubsystem::TranscribeWavFile(const FString& File, bool bEnglish)
{
    if (State != EGoldenFruitSpeechState::Ready) { return false; }
    TArray<uint8> Wav;
    if (!FFileHelper::LoadFileToArray(Wav, *File) || Wav.Num() < 44 || Wav.Num() > OutputRate * 2 * 60 + 44)
    {
        return false;
    }
    UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Replaying saved WAV for recognition: %s"), *File);
    return SubmitWav(MoveTemp(Wav), bEnglish);
}

bool UGoldenFruitSpeechSubsystem::SubmitWav(TArray<uint8> Wav, bool bEnglish)
{
    State = EGoldenFruitSpeechState::Recognizing;
    bRecordingEnglish = bEnglish;
    const FString Boundary = TEXT("----GoldenFruitWhisper") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    TArray<uint8> Body;
    const auto Field = [&Body, &Boundary](const TCHAR* Name, const FString& Value)
    {
        AppendUtf8(Body, FString::Printf(TEXT("--%s\r\nContent-Disposition: form-data; name=\"%s\"\r\n\r\n%s\r\n"), *Boundary, Name, *Value));
    };
    Field(TEXT("response_format"), TEXT("json"));
    Field(TEXT("language"), bEnglish ? TEXT("en") : TEXT("zh"));
    Field(TEXT("translate"), TEXT("false"));
    Field(TEXT("temperature"), TEXT("0.0"));
    Field(TEXT("temperature_inc"), TEXT("0.0"));
    Field(TEXT("prompt"), bEnglish ? TEXT("A player asks a spirit about a gate, an upper platform switch, a pomelo tree and a golden fruit.")
        : TEXT("玩家向精灵提问。词汇：闸门、上层平台、开关、柚子树、黄金柚子、果实、气味、回家。"));
    AppendUtf8(Body, FString::Printf(TEXT("--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"question.wav\"\r\nContent-Type: audio/wav\r\n\r\n"), *Boundary));
    Body.Append(Wav);
    AppendUtf8(Body, FString::Printf(TEXT("\r\n--%s--\r\n"), *Boundary));
    RecognitionRequest = FHttpModule::Get().CreateRequest();
    RecognitionRequest->SetURL(TEXT("http://127.0.0.1:8081/inference"));
    RecognitionRequest->SetVerb(TEXT("POST"));
    RecognitionRequest->SetHeader(TEXT("Content-Type"), TEXT("multipart/form-data; boundary=") + Boundary);
    RecognitionRequest->SetContent(MoveTemp(Body));
    RecognitionRequest->SetTimeout(60.0f);
    RecognitionRequest->OnProcessRequestComplete().BindWeakLambda(this, [this, bEnglish](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bOk)
    {
        if (Request != RecognitionRequest || bShuttingDown) { return; }
        RecognitionRequest.Reset();
        State = EGoldenFruitSpeechState::Ready;
        TSharedPtr<FJsonObject> Json;
        FString Text;
        if (!bOk || !Response || Response->GetResponseCode() != 200 ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Json) || !Json || !Json->TryGetStringField(TEXT("text"), Text))
        {
            UE_LOG(LogGoldenFruitSpeech, Warning, TEXT("Recognition failed: HTTP %d %s"), Response ? Response->GetResponseCode() : 0,
                Response ? *Response->GetContentAsString().Left(600) : TEXT("no response"));
            ReportInputError(LOCTEXT("RecognitionFailed", "语音识别失败或超时，请重试；仍可按 V 打字。"), LOCTEXT("RecognitionFailedEn", "Speech recognition failed or timed out. Retry or press V to type."));
            return;
        }
        Text = Text.TrimStartAndEnd();
        if (Text.IsEmpty() || Text.Len() > 300 || Text.Contains(TEXT("[BLANK_AUDIO]")))
        {
            ReportInputError(LOCTEXT("Empty", "没有识别到有效问题，请再说一次。"), LOCTEXT("EmptyEn", "No valid question was recognized. Please try again."));
            return;
        }
        UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Whisper transcript (%.2fs): %s"), Request->GetElapsedTime(), *Text);
        OnTranscript.Broadcast(Text, bEnglish);
    });
    UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Submitting %d WAV bytes to owned Whisper"), Wav.Num());
    if (!RecognitionRequest->ProcessRequest())
    {
        RecognitionRequest.Reset(); State = EGoldenFruitSpeechState::Ready;
        ReportInputError(LOCTEXT("SendFailed", "无法发送语音识别请求。"), LOCTEXT("SendFailedEn", "Could not send the speech recognition request."));
        return false;
    }
    return true;
}

void UGoldenFruitSpeechSubsystem::ReportInputError(const FText& Chinese, const FText& English)
{
    UE_LOG(LogGoldenFruitSpeech, Warning, TEXT("%s"), *Chinese.ToString());
    OnError.Broadcast(bRecordingEnglish ? English : Chinese);
}

void UGoldenFruitSpeechSubsystem::Fail(const FText& Chinese, const FText& English)
{
    CancelRecording();
    ++Generation;
    if (RecognitionRequest) { RecognitionRequest->OnProcessRequestComplete().Unbind(); RecognitionRequest->CancelRequest(); RecognitionRequest.Reset(); }
    FailureChinese = Chinese; FailureEnglish = English;
    State = EGoldenFruitSpeechState::Failed;
    UE_LOG(LogGoldenFruitSpeech, Error, TEXT("%s %s"), *English.ToString(), *RecentOutput.Right(1000));
    OnError.Broadcast(Chinese);
    StopServer();
}

void UGoldenFruitSpeechSubsystem::StopServer()
{
    if (HealthRequest) { HealthRequest->OnProcessRequestComplete().Unbind(); HealthRequest->CancelRequest(); HealthRequest.Reset(); }
    if (Server.IsValid())
    {
        if (FPlatformProcess::IsProcRunning(Server)) { FPlatformProcess::TerminateProc(Server, false); }
        FPlatformProcess::CloseProc(Server);
        UE_LOG(LogGoldenFruitSpeech, Display, TEXT("Stopped owned whisper-server PID %u"), ServerPid);
        Server.Reset();
    }
    FPlatformProcess::ClosePipe(ServerOutput, nullptr); ServerOutput = nullptr;
}

void UGoldenFruitSpeechSubsystem::Deinitialize()
{
    bShuttingDown = true;
    ++Generation;
    if (TickerHandle.IsValid()) { FTSTicker::RemoveTicker(TickerHandle); TickerHandle.Reset(); }
    CancelRecording();
    if (RecognitionRequest) { RecognitionRequest->OnProcessRequestComplete().Unbind(); RecognitionRequest->CancelRequest(); RecognitionRequest.Reset(); }
    StopServer();
    Capture = nullptr;
    Buffer.Reset();
    Super::Deinitialize();
}

#undef LOCTEXT_NAMESPACE
