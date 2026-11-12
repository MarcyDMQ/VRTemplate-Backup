#include "SERIALCOMModule.h"
#include "SerialAsync.h"

IMPLEMENT_MODULE(SERIALCOMModule, SERIALCOM);

#define LOCTEXT_NAMESPACE "SERIALCOM"

SERIALCOMModule::SERIALCOMModule()
{
}

void SERIALCOMModule::StartupModule()
{
	// Startup LOG MSG
	UE_LOG(SERIALCOMLog, Warning, TEXT("SERIALCOM: Log Started"));
}

void SERIALCOMModule::ShutdownModule()
{
	ShutdownSerialWorkers();
	// Shutdown LOG MSG
	UE_LOG(SERIALCOMLog, Warning, TEXT("SERIALCOM: Log Ended"));
}
