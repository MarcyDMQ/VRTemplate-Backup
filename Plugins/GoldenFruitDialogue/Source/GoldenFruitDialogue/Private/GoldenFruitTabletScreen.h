#pragma once

#include "Components/WidgetComponent.h"
#include "GoldenFruitTabletScreen.generated.h"

// Desktop mouse hit testing is enabled before registration; VR keeps controller input.
UCLASS()
class UGoldenFruitTabletScreen : public UWidgetComponent
{
    GENERATED_BODY()

public:
    void ConfigureHardwareInput(bool bEnabled)
    {
        check(!IsRegistered());
        bReceiveHardwareInput = bEnabled;
    }
};
