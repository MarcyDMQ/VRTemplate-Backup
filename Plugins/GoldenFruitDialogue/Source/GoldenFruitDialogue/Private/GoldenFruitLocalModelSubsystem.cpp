#include "GoldenFruitLocalModelSubsystem.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <iphlpapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogGoldenFruitLocalModel, Log, All);
#define LOCTEXT_NAMESPACE "GoldenFruitLocalModel"

#if PLATFORM_WINDOWS
namespace
{
constexpr int32 LocalModelPort = 8080;
constexpr double ModelStartupTimeout = 180.0;
constexpr int32 ServerOutputLimit = 4096;

TOptional<uint32> FindLocalModelListener()
{
    // Check both the loopback address and a wildcard listener that would cover it.
    TArray<uint8> Buffer;
    DWORD Size = 0;
    for (int32 Attempt = 0; Attempt < 3; ++Attempt)
    {
        const DWORD Result = GetExtendedTcpTable(Buffer.GetData(), &Size, false, AF_INET,
            TCP_TABLE_OWNER_PID_LISTENER, 0);
        if (Result == NO_ERROR)
        {
            const MIB_TCPTABLE_OWNER_PID* Table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(Buffer.GetData());
            for (DWORD Index = 0; Index < Table->dwNumEntries; ++Index)
            {
                const MIB_TCPROW_OWNER_PID& Row = Table->table[Index];
                if (ntohs(static_cast<uint16>(Row.dwLocalPort)) == LocalModelPort &&
                    (Row.dwLocalAddr == INADDR_ANY || ntohl(Row.dwLocalAddr) == INADDR_LOOPBACK))
                {
                    return Row.dwOwningPid;
                }
            }
            return 0;
        }
        if (Result != ERROR_INSUFFICIENT_BUFFER)
        {
            UE_LOG(LogGoldenFruitLocalModel, Warning, TEXT("GetExtendedTcpTable failed with Windows error %u"), Result);
            break;
        }
        Buffer.SetNumUninitialized(Size);
    }
    return {};
}
}
#endif

bool UGoldenFruitLocalModelSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    return PLATFORM_WINDOWS && !IsRunningCommandlet() && !IsRunningDedicatedServer() &&
        Super::ShouldCreateSubsystem(Outer);
}

void UGoldenFruitLocalModelSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
#if PLATFORM_WINDOWS
    StartServer();
#endif
}

void UGoldenFruitLocalModelSubsystem::Deinitialize()
{
#if PLATFORM_WINDOWS
    if (TickerHandle.IsValid())
    {
        FTSTicker::RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }
    StopServer();
#endif
    Super::Deinitialize();
}

FText UGoldenFruitLocalModelSubsystem::GetStatusText(bool bEnglish) const
{
    if (HasFailed())
    {
        return bEnglish ? FailureEnglish : FailureChinese;
    }
    if (IsReady())
    {
        return FText::GetEmpty();
    }
    return bEnglish ? LOCTEXT("LoadingEnglish", "Loading model…") : LOCTEXT("Loading", "模型加载中");
}

#if PLATFORM_WINDOWS
void UGoldenFruitLocalModelSubsystem::StartServer()
{
    const FString Payload = FPaths::ConvertRelativePathToFull(
        FPaths::ProjectPluginsDir() / TEXT("GoldenFruitDialogue/ThirdParty/LocalLLM"));
    const FString ServerDir = Payload / TEXT("server");
    const FString Executable = ServerDir / TEXT("llama-server.exe");
    const FString RelativeModel = TEXT("../models/gemma-3-4b-it-Q4_K_M.gguf");
    const FString Model = FPaths::ConvertRelativePathToFull(ServerDir, RelativeModel);
    for (const FString& File : {Executable, Model})
    {
        if (IFileManager::Get().FileSize(*File) <= 0)
        {
            UE_LOG(LogGoldenFruitLocalModel, Error, TEXT("Missing or empty local model file: %s"), *File);
            const FText FileName = FText::FromString(FPaths::GetCleanFilename(File));
            Fail(FText::Format(LOCTEXT("MissingFile", "模型启动失败：缺少或无法读取 {0}。"), FileName),
                FText::Format(LOCTEXT("MissingFileEnglish", "Model startup failed: {0} is missing or unreadable."), FileName));
            return;
        }
    }

    const TOptional<uint32> Listener = FindLocalModelListener();
    if (!Listener.IsSet())
    {
        Fail(LOCTEXT("PortCheckFailed", "模型启动失败：Windows 无法检查本地端口。"),
            LOCTEXT("PortCheckFailedEnglish", "Model startup failed: Windows could not check the local port."));
        return;
    }
    if (Listener.GetValue() != 0)
    {
        UE_LOG(LogGoldenFruitLocalModel, Warning, TEXT("Local model port %d is in use by PID %u"),
            LocalModelPort, Listener.GetValue());
        Fail(LOCTEXT("PortInUse", "模型启动失败：本地端口 8080 已被其他程序占用。"),
            LOCTEXT("PortInUseEnglish", "Model startup failed: another program is using local port 8080."));
        return;
    }

    void* ChildOutput = nullptr;
    if (!FPlatformProcess::CreatePipe(ServerOutput, ChildOutput))
    {
        FPlatformProcess::ClosePipe(nullptr, ChildOutput);
        Fail(LOCTEXT("PipeFailed", "模型启动失败：无法读取服务进程的诊断信息。"),
            LOCTEXT("PipeFailedEnglish", "Model startup failed: could not open the server diagnostic pipe."));
        return;
    }

    const FString Args = FString::Printf(
        TEXT("-m \"%s\" --alias %s --host 127.0.0.1 --port %d -c 4096 -t 8 -np 1 -ngl 0"),
        *RelativeModel, ModelAlias, LocalModelPort);
    Server = FPlatformProcess::CreateProc(*Executable, *Args, true, true, true, &ServerPid, 0,
        *ServerDir, ChildOutput);
    FPlatformProcess::ClosePipe(nullptr, ChildOutput);
    if (!Server.IsValid())
    {
        Fail(LOCTEXT("LaunchFailed", "模型启动失败：Windows 无法启动 llama-server.exe。"),
            LOCTEXT("LaunchFailedEnglish", "Model startup failed: Windows could not start llama-server.exe."));
        return;
    }

    UE_LOG(LogGoldenFruitLocalModel, Display, TEXT("Started llama-server PID %u from %s"), ServerPid, *Executable);
    StartTime = FPlatformTime::Seconds();
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UGoldenFruitLocalModelSubsystem::TickServer), 0.25f);
}

bool UGoldenFruitLocalModelSubsystem::TickServer(float DeltaTime)
{
    if (HasFailed())
    {
        return false;
    }

    ReadServerOutput();
    if (!FPlatformProcess::IsProcRunning(Server))
    {
        int32 ExitCode = 0;
        FPlatformProcess::GetProcReturnCode(Server, &ExitCode);
        const FText Code = FText::FromString(FString::Printf(TEXT("0x%08X"), static_cast<uint32>(ExitCode)));
        if (static_cast<uint32>(ExitCode) == 0xC0000135)
        {
            Fail(LOCTEXT("DllMissing", "模型服务已退出：缺少运行所需的 DLL。"),
                LOCTEXT("DllMissingEnglish", "The model server exited because a required DLL is missing."));
            return false;
        }

        TArray<FString> Lines;
        RecentOutput.ParseIntoArrayLines(Lines);
        FString Detail;
        for (int32 Index = Lines.Num() - 1; Index >= 0; --Index)
        {
            if (Lines[Index].Contains(TEXT("error")) || Lines[Index].Contains(TEXT("failed")))
            {
                Detail = TEXT("\n") + Lines[Index].TrimStartAndEnd().Left(240);
                break;
            }
        }
        Fail(FText::Format(LOCTEXT("Exited", "模型服务已退出（退出码 {0}）。{1}"), Code, FText::FromString(Detail)),
            FText::Format(LOCTEXT("ExitedEnglish", "The model server exited (code {0}).{1}"), Code, FText::FromString(Detail)));
        return false;
    }

    if (IsReady())
    {
        return true;
    }

    const double Now = FPlatformTime::Seconds();
    if (Now - StartTime >= ModelStartupTimeout)
    {
        Fail(LOCTEXT("StartupTimedOut", "模型启动超时：180 秒内服务未就绪。"),
            LOCTEXT("StartupTimedOutEnglish", "Model startup timed out: the server was not ready within 180 seconds."));
        return false;
    }
    if (HealthRequest || Now < NextHealthCheck)
    {
        return true;
    }

    NextHealthCheck = Now + 1.0;
    const uint32 Listener = FindLocalModelListener().Get(0);
    if (Listener != ServerPid)
    {
        if (Listener != 0)
        {
            Fail(LOCTEXT("PortTaken", "模型启动失败：本地端口 8080 被其他程序占用。"),
                LOCTEXT("PortTakenEnglish", "Model startup failed: another program took local port 8080."));
            return false;
        }
        return true;
    }

    const FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(FString::Printf(TEXT("http://127.0.0.1:%d/health"), LocalModelPort));
    Request->SetVerb(TEXT("GET"));
    Request->SetTimeout(2.0f);
    Request->OnProcessRequestComplete().BindUObject(this, &UGoldenFruitLocalModelSubsystem::CompleteHealthCheck);
    HealthRequest = Request;
    if (!Request->ProcessRequest())
    {
        HealthRequest.Reset();
    }
    return true;
}

void UGoldenFruitLocalModelSubsystem::CompleteHealthCheck(FHttpRequestPtr Request, FHttpResponsePtr Response,
    bool bSucceeded)
{
    if (Request != HealthRequest)
    {
        return;
    }
    HealthRequest.Reset();
    if (!bSucceeded || !Response || Response->GetResponseCode() != 200)
    {
        return;
    }

    TSharedPtr<FJsonObject> Body;
    FString Status;
    if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Body) &&
        Body && Body->TryGetStringField(TEXT("status"), Status) && Status == TEXT("ok") &&
        FPlatformProcess::IsProcRunning(Server) && FindLocalModelListener().Get(0) == ServerPid)
    {
        State = EState::Ready;
        UE_LOG(LogGoldenFruitLocalModel, Display, TEXT("llama-server PID %u ready after %.2fs (/health HTTP 200)"),
            ServerPid, FPlatformTime::Seconds() - StartTime);
    }
}

void UGoldenFruitLocalModelSubsystem::ReadServerOutput()
{
    if (ServerOutput)
    {
        RecentOutput += FPlatformProcess::ReadPipe(ServerOutput);
        if (RecentOutput.Len() > ServerOutputLimit)
        {
            RecentOutput.RightInline(ServerOutputLimit, EAllowShrinking::No);
        }
    }
}

void UGoldenFruitLocalModelSubsystem::StopServer()
{
    if (HealthRequest)
    {
        HealthRequest->OnProcessRequestComplete().Unbind();
        HealthRequest->CancelRequest();
        HealthRequest.Reset();
    }
    if (Server.IsValid())
    {
        if (FPlatformProcess::IsProcRunning(Server))
        {
            FPlatformProcess::TerminateProc(Server);
            if (::WaitForSingleObject(Server.Get(), 2000) == WAIT_OBJECT_0)
            {
                UE_LOG(LogGoldenFruitLocalModel, Display, TEXT("Stopped owned llama-server PID %u"), ServerPid);
            }
            else
            {
                UE_LOG(LogGoldenFruitLocalModel, Warning, TEXT("llama-server PID %u did not exit within 2s"), ServerPid);
            }
        }
        FPlatformProcess::CloseProc(Server);
        Server.Reset();
        ServerPid = 0;
    }
    FPlatformProcess::ClosePipe(ServerOutput, nullptr);
    ServerOutput = nullptr;
}

void UGoldenFruitLocalModelSubsystem::Fail(const FText& Chinese, const FText& English)
{
    FailureChinese = Chinese;
    FailureEnglish = English;
    State = EState::Failed;
    ReadServerOutput();
    UE_LOG(LogGoldenFruitLocalModel, Error, TEXT("%s\nRecent server output:\n%s"),
        *English.ToString(), *RecentOutput);
    StopServer();
}
#endif

#undef LOCTEXT_NAMESPACE
