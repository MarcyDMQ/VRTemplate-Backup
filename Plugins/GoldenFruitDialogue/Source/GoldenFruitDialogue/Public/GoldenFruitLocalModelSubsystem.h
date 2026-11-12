#pragma once

#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IHttpRequest.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GoldenFruitLocalModelSubsystem.generated.h"

UCLASS()
class GOLDENFRUITDIALOGUE_API UGoldenFruitLocalModelSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    static constexpr const TCHAR* ChatEndpoint = TEXT("http://127.0.0.1:8080/v1/chat/completions");
    static constexpr const TCHAR* ModelAlias = TEXT("golden-fruit");

    bool IsReady() const { return State == EState::Ready; }
    bool HasFailed() const { return State == EState::Failed; }
    FText GetStatusText(bool bEnglish) const;

private:
    enum class EState : uint8 { Loading, Ready, Failed };
    EState State = EState::Loading;
    FText FailureChinese;
    FText FailureEnglish;

#if PLATFORM_WINDOWS
    FProcHandle Server;
    uint32 ServerPid = 0;
    void* ServerOutput = nullptr;
    FString RecentOutput;
    FTSTicker::FDelegateHandle TickerHandle;
    FHttpRequestPtr HealthRequest;
    double StartTime = 0.0;
    double NextHealthCheck = 0.0;

    void StartServer();
    bool TickServer(float DeltaTime);
    void CompleteHealthCheck(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSucceeded);
    void ReadServerOutput();
    void StopServer();
    void Fail(const FText& Chinese, const FText& English);
#endif
};
