#include "SerialCom.h"
#include "SerialAsync.h"
#include "Async/Async.h"
#include "Containers/Queue.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ScopeLock.h"
#include "Misc/ScopeExit.h"
#include <atomic>
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/MinWindows.h"
#include "Windows/HideWindowsPlatformTypes.h"

// No UObject or Blueprint is accessed from the worker thread.
struct FSerialAsyncState
{
    std::atomic<bool> Connected{false}, Stop{false}, Done{false};
    std::atomic<int32> Pending{0};
    TQueue<TArray<uint8>, EQueueMode::Spsc> Outgoing;
    FCriticalSection ReceiveLock;
    TArray<uint8> Received;
    int32 Port = 0;
};

namespace
{
struct FSerialJob
{
    TSharedPtr<FSerialAsyncState, ESPMode::ThreadSafe> State;
    TFuture<void> Future;
};
TArray<FSerialJob> Jobs; // Only accessed on the game thread.

// Buffers and OVERLAPPED storage remain alive until cancellation completes.
// Any slow/failed driver call happens exclusively on the dedicated I/O thread.
bool Transfer(HANDLE Port, HANDLE Event, uint8* Data, DWORD Length, bool Reading, DWORD& Count)
{
    OVERLAPPED Operation{};
    Operation.hEvent = Event;
    ResetEvent(Event);
    Count = 0;
    BOOL Ok = Reading ? ReadFile(Port, Data, Length, &Count, &Operation)
                      : WriteFile(Port, Data, Length, &Count, &Operation);
    if (Ok) return Reading || Count == Length;
    if (GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(Event, 100) != WAIT_OBJECT_0)
    {
        CancelIoEx(Port, &Operation);
        // Await cancellation on this worker only, never the game thread.
        GetOverlappedResult(Port, &Operation, &Count, true);
        return false;
    }
    return GetOverlappedResult(Port, &Operation, &Count, false) && (Reading || Count == Length);
}

bool SendText(HANDLE Port, HANDLE Event, const ANSICHAR* Text)
{
    DWORD Count = 0;
    return Transfer(Port, Event, reinterpret_cast<uint8*>(const_cast<ANSICHAR*>(Text)),
                    static_cast<DWORD>(FCStringAnsi::Strlen(Text)), false, Count);
}

void RunSerial(TSharedPtr<FSerialAsyncState, ESPMode::ThreadSafe> State, int32 Baud, bool DTR, bool RTS)
{
    ON_SCOPE_EXIT { State->Connected = false; State->Done = true; };
    const FString Name = FString::Printf(TEXT("\\\\.\\COM%d"), State->Port);
    HANDLE Port = CreateFileW(*Name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (Port == INVALID_HANDLE_VALUE)
    {
        UE_LOG(LogTemp, Warning, TEXT("SwitchingBox: COM%d offline (open error %lu); game continues."), State->Port, GetLastError());
        return;
    }
    ON_SCOPE_EXIT { CancelIoEx(Port, nullptr); CloseHandle(Port); };
    if (State->Stop) return;
    DCB Config{};
    Config.DCBlength = sizeof(Config);
    if (!GetCommState(Port, &Config)) return;
    Config.BaudRate = Baud;
    Config.ByteSize = 8;
    Config.Parity = NOPARITY;
    Config.StopBits = ONESTOPBIT;
    Config.fBinary = true;
    Config.fParity = false;
    Config.fOutxCtsFlow = false;
    Config.fOutxDsrFlow = false;
    Config.fDsrSensitivity = false;
    Config.fOutX = false;
    Config.fInX = false;
    Config.fDtrControl = DTR ? DTR_CONTROL_ENABLE : DTR_CONTROL_DISABLE;
    Config.fRtsControl = RTS ? RTS_CONTROL_ENABLE : RTS_CONTROL_DISABLE;
    COMMTIMEOUTS Timeouts{};
    Timeouts.ReadIntervalTimeout = MAXDWORD;
    Timeouts.WriteTotalTimeoutConstant = 100;
    if (!SetCommState(Port, &Config) || !SetCommTimeouts(Port, &Timeouts) || !SetupComm(Port, 4096, 4096))
    {
        UE_LOG(LogTemp, Warning, TEXT("SwitchingBox: COM%d setup failed (%lu); game continues."), State->Port, GetLastError());
        return;
    }
    HANDLE Event = CreateEventW(nullptr, true, false, nullptr);
    if (!Event) return;
    ON_SCOPE_EXIT { CloseHandle(Event); };
    // Many USB controllers reboot when DTR changes. Never sleep on the game thread.
    for (int32 I = 0; I < 100 && !State->Stop; ++I) FPlatformProcess::Sleep(0.01f);
    if (State->Stop) return;
    if (!SendText(Port, Event, "16\n21\n31\n")) return;
    State->Connected = true;
    UE_LOG(LogTemp, Display, TEXT("SwitchingBox: COM%d connected asynchronously; outputs initialized OFF."), State->Port);
    bool Healthy = true;
    while (!State->Stop && Healthy)
    {
        DWORD Errors = 0;
        COMSTAT Status{};
        if (!ClearCommError(Port, &Errors, &Status)) { Healthy = false; break; }
        TArray<uint8> Message;
        if (State->Outgoing.Dequeue(Message))
        {
            --State->Pending;
            DWORD Count = 0;
            Healthy = Transfer(Port, Event, Message.GetData(), Message.Num(), false, Count);
        }
        if (Healthy && Status.cbInQue)
        {
            uint8 Bytes[256];
            DWORD Count = 0;
            Healthy = Transfer(Port, Event, Bytes, FMath::Min<DWORD>(Status.cbInQue, 256), true, Count);
            if (Healthy && Count)
            {
                FScopeLock Lock(&State->ReceiveLock);
                if (State->Received.Num() + static_cast<int32>(Count) <= 8192) State->Received.Append(Bytes, Count);
            }
        }
        FPlatformProcess::Sleep(0.01f);
    }
    State->Connected = false;
    if (Healthy) SendText(Port, Event, "16\n21\n31\n"); // best effort shutdown, background only
    else UE_LOG(LogTemp, Warning, TEXT("SwitchingBox: COM%d disconnected or timed out; hardware disabled for this session. Game continues."), State->Port);
    // No reconnect/replay: expired fan or heater commands must not be delivered later.
}
}

void ShutdownSerialWorkers()
{
    for (auto& Job : Jobs) { Job.State->Stop = true; Job.State->Connected = false; }
    // DLL unloading must not race worker code. This is engine exit only, not EndPlay.
    for (auto& Job : Jobs) Job.Future.Wait();
    Jobs.Empty();
}

USerialCom::USerialCom()
    : WriteLineEnd(ELineEnd::n), m_hIDComDev(nullptr), m_OverlappedRead(nullptr),
      m_OverlappedWrite(nullptr), m_Port(-1), m_Baud(-1) {}
USerialCom::~USerialCom() { Close(); }

USerialCom* USerialCom::OpenComPortWithFlowControl(bool& bOpened, int32 Port, int32 BaudRate, bool DTR, bool RTS)
{
    USerialCom* Serial = NewObject<USerialCom>();
    bOpened = Serial->OpenWFC(Port, BaudRate, DTR, RTS);
    return Serial;
}
USerialCom* USerialCom::OpenComPort(bool& bOpened, int32 Port, int32 BaudRate)
{
    return OpenComPortWithFlowControl(bOpened, Port, BaudRate, true, true);
}
bool USerialCom::OpenWFC(int32 Port, int32 BaudRate, bool DTR, bool RTS)
{
    check(IsInGameThread());
    if (!FPlatformProcess::SupportsMultithreading() || Port < 1 || BaudRate <= 0 || AsyncState.IsValid()) return false;
    for (int32 I = Jobs.Num() - 1; I >= 0; --I)
    {
        if (Jobs[I].Future.IsReady()) Jobs.RemoveAt(I);
        else if (Jobs[I].State->Port == Port) return false; // previous session still closing
    }
    m_Port = Port;
    m_Baud = BaudRate;
    AsyncState = MakeShared<FSerialAsyncState, ESPMode::ThreadSafe>();
    AsyncState->Port = Port;
    FSerialJob Job;
    Job.State = AsyncState;
    Job.Future = Async(EAsyncExecution::Thread, [State = AsyncState, BaudRate, DTR, RTS]() { RunSerial(State, BaudRate, DTR, RTS); });
    Jobs.Add(MoveTemp(Job));
    // True means the connection REQUEST was accepted. IsOpened reports actual readiness.
    return true;
}
void USerialCom::Close()
{
    if (AsyncState) { AsyncState->Connected = false; AsyncState->Stop = true; AsyncState.Reset(); }
}
bool USerialCom::IsOpened() { return AsyncState && AsyncState->Connected && !AsyncState->Stop; }
bool USerialCom::WriteBytes(TArray<uint8> Buffer)
{
    check(IsInGameThread());
    if (!IsOpened() || Buffer.IsEmpty() || Buffer.Num() > 4096 || AsyncState->Pending >= 64) return false;
    ++AsyncState->Pending;
    AsyncState->Outgoing.Enqueue(MoveTemp(Buffer));
    return true; // queued, not a delivery acknowledgement
}
TArray<uint8> USerialCom::ReadBytes(int32 Limit)
{
    TArray<uint8> Result;
    if (!AsyncState || Limit <= 0) return Result;
    FScopeLock Lock(&AsyncState->ReceiveLock);
    const int32 Count = FMath::Min(Limit, AsyncState->Received.Num());
    Result.Append(AsyncState->Received.GetData(), Count);
    AsyncState->Received.RemoveAt(0, Count, EAllowShrinking::No);
    return Result;
}
FString USerialCom::ReadStringUntil(bool& bSuccess, uint8 Terminator)
{
    bSuccess = false;
    if (!AsyncState) return FString();
    TArray<uint8> Bytes;
    {
        FScopeLock Lock(&AsyncState->ReceiveLock);
        if (AsyncState->Received.IsEmpty()) return FString();
        int32 End = AsyncState->Received.Find(Terminator);
        const int32 Count = End == INDEX_NONE ? AsyncState->Received.Num() : End;
        Bytes.Append(AsyncState->Received.GetData(), Count);
        AsyncState->Received.RemoveAt(0, Count + (End != INDEX_NONE ? 1 : 0), EAllowShrinking::No);
    }
    if (Terminator == '\n' && !Bytes.IsEmpty() && Bytes.Last() == '\r') Bytes.Pop(EAllowShrinking::No);
    Bytes.Add(0);
    bSuccess = true;
    return FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Bytes.GetData())));
}
FString USerialCom::ReadString(bool& Ok) { return ReadStringUntil(Ok, 0); }
FString USerialCom::Readln(bool& Ok) { return ReadStringUntil(Ok, '\n'); }
float USerialCom::ReadFloat(bool& Ok)
{
    auto Bytes = ReadBytes(4); Ok = Bytes.Num() == 4;
    return Ok ? BytesToFloat(Bytes) : 0.0f;
}
int32 USerialCom::ReadInt(bool& Ok)
{
    auto Bytes = ReadBytes(4); Ok = Bytes.Num() == 4;
    return Ok ? BytesToInt(Bytes) : 0;
}
uint8 USerialCom::ReadByte(bool& Ok)
{
    auto Bytes = ReadBytes(1); Ok = Bytes.Num() == 1; return Ok ? Bytes[0] : 0;
}
void USerialCom::Flush()
{
    if (AsyncState) { FScopeLock Lock(&AsyncState->ReceiveLock); AsyncState->Received.Reset(); }
}
bool USerialCom::Print(FString String)
{
    FTCHARToUTF8 Text(*String); TArray<uint8> Bytes;
    Bytes.Append(reinterpret_cast<const uint8*>(Text.Get()), Text.Length());
    return WriteBytes(MoveTemp(Bytes));
}
bool USerialCom::Println(FString String) { return Print(String + LineEndToStr(WriteLineEnd)); }
bool USerialCom::WriteInt(int32 Value) { return WriteBytes(IntToBytes(Value)); }
bool USerialCom::WriteFloat(float Value) { return WriteBytes(FloatToBytes(Value)); }
bool USerialCom::WriteByte(uint8 Value) { return WriteBytes(TArray<uint8>{Value}); }
TArray<uint8> USerialCom::IntToBytes(const int32& Value)
{
    TArray<uint8> Bytes; Bytes.Append(reinterpret_cast<const uint8*>(&Value), 4); return Bytes;
}
TArray<uint8> USerialCom::FloatToBytes(const float& Value)
{
    TArray<uint8> Bytes; Bytes.Append(reinterpret_cast<const uint8*>(&Value), 4); return Bytes;
}
int32 USerialCom::BytesToInt(TArray<uint8> Bytes)
{
    int32 Value = 0; if (Bytes.Num() == 4) FMemory::Memcpy(&Value, Bytes.GetData(), 4); return Value;
}
float USerialCom::BytesToFloat(TArray<uint8> Bytes)
{
    float Value = 0; if (Bytes.Num() == 4) FMemory::Memcpy(&Value, Bytes.GetData(), 4); return Value;
}
FString USerialCom::LineEndToStr(ELineEnd End)
{
    switch (End) { case ELineEnd::rn: return TEXT("\r\n"); case ELineEnd::n: return TEXT("\n");
    case ELineEnd::r: return TEXT("\r"); case ELineEnd::nr: return TEXT("\n\r"); default: return FString(); }
}

