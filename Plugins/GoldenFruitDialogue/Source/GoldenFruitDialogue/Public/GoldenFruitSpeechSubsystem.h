#pragma once

#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IHttpRequest.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GoldenFruitSpeechSubsystem.generated.h"

class UAudioCapture;
struct FGoldenFruitCaptureBuffer;

UENUM(BlueprintType)
enum class EGoldenFruitSpeechState : uint8 { Loading, Ready, Recording, Recognizing, Failed };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGoldenFruitTranscript, const FString&, Text, bool, bEnglish);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGoldenFruitSpeechError, const FText&, Message);

UCLASS()
class GOLDENFRUITDIALOGUE_API UGoldenFruitSpeechSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UPROPERTY(BlueprintAssignable, Category = "Speech")
    FGoldenFruitTranscript OnTranscript;

    UPROPERTY(BlueprintAssignable, Category = "Speech")
    FGoldenFruitSpeechError OnError;

    UFUNCTION(BlueprintCallable, Category = "Speech")
    bool StartRecording(bool bEnglish = false);

    UFUNCTION(BlueprintCallable, Category = "Speech")
    void StopRecording();

    UFUNCTION(BlueprintCallable, Category = "Speech")
    void CancelRecording();

    // Replay a saved recording through the same recognizer for calibration and diagnosis.
    UFUNCTION(BlueprintCallable, Category = "Speech|Diagnostics")
    bool TranscribeWavFile(const FString& File, bool bEnglish = false);

    UFUNCTION(BlueprintPure, Category = "Speech")
    EGoldenFruitSpeechState GetState() const { return State; }

    bool IsBusy() const { return State == EGoldenFruitSpeechState::Recording || State == EGoldenFruitSpeechState::Recognizing; }
    FText GetStatusText(bool bEnglish) const;

private:
    UPROPERTY(Transient)
    TObjectPtr<UAudioCapture> Capture;

    TSharedPtr<FGoldenFruitCaptureBuffer, ESPMode::ThreadSafe> Buffer;
    EGoldenFruitSpeechState State = EGoldenFruitSpeechState::Loading;
    FText FailureChinese;
    FText FailureEnglish;
    FProcHandle Server;
    uint32 ServerPid = 0;
    void* ServerOutput = nullptr;
    FString RecentOutput;
    double StartTime = 0;
    double NextHealthCheck = 0;
    bool bRecordingEnglish = false;
    bool bShuttingDown = false;
    uint32 Generation = 0;
    FTSTicker::FDelegateHandle TickerHandle;
    FHttpRequestPtr HealthRequest;
    FHttpRequestPtr RecognitionRequest;

    void StartServer();
    void StopServer();
    bool Tick(float DeltaSeconds);
    void Fail(const FText& Chinese, const FText& English);
    void ReportInputError(const FText& Chinese, const FText& English);
    bool SubmitWav(TArray<uint8> Wav, bool bEnglish);
};
