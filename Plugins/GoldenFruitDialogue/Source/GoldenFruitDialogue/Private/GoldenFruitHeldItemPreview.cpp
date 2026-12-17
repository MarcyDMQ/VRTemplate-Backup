#include "GoldenFruitHeldItemPreview.h"

#if WITH_EDITOR

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailsViewArgs.h"
#include "EditorViewportClient.h"
#include "Engine/TextureCube.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GoldenFruitDialogueStation.h"
#include "GoldenFruitEnding.h"
#include "GoldenFruitTabletVisuals.h"
#include "GoldenFruitTabletWidget.h"
#include "GoldenFruitVRCharacter.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "IDetailsView.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "PreviewScene.h"
#include "ProceduralMeshComponent.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "SEditorViewport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GoldenFruitHeldItemPreview"

namespace
{
class FGoldenFruitPreviewViewportClient final : public FEditorViewportClient
{
public:
    FGoldenFruitPreviewViewportClient(const TSharedRef<FPreviewScene>& InScene, const TSharedRef<SEditorViewport>& Viewport)
        : FEditorViewportClient(nullptr, &InScene.Get(), Viewport), Scene(InScene)
    {
        SetViewMode(VMI_Lit);
        EngineShowFlags.SetGrid(false);
        EngineShowFlags.SetSelectionOutline(false);
        bDrawAxes = false;
        OverrideNearClipPlane(1.0f);
        EnableCameraLock(true);
        SetRealtime(true);
    }

    virtual FLinearColor GetBackgroundColor() const override
    {
        return FLinearColor(0.055f, 0.06f, 0.07f);
    }

private:
    // The scene viewport can keep its client alive after the Slate viewport releases it.
    TSharedRef<FPreviewScene> Scene;
};

class SGoldenFruitHeldItemViewport final : public SEditorViewport
{
public:
    SLATE_BEGIN_ARGS(SGoldenFruitHeldItemViewport) {}
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs, AActor& InTarget)
    {
        Target = &InTarget;
        const AGoldenFruitDialogueStation* Tablet = Cast<AGoldenFruitDialogueStation>(&InTarget);
        PhysicalScale = UHeadMountedDisplayFunctionLibrary::GetWorldToMetersScale(&InTarget) / 100.0f;
        PreviewScene = MakeShared<FPreviewScene>(FPreviewScene::ConstructionValues()
            .SetCreatePhysicsScene(false).SetTransactional(false).SetSkyBrightness(1.4f));
        PreviewScene->SetSkyCubemap(LoadObject<UTextureCube>(nullptr,
            TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap")));
        UWorld* World = PreviewScene->GetWorld();

        Hand = NewObject<USkeletalMeshComponent>(World, NAME_None, RF_Transient);
        const UClass* PawnClass = GetDefault<AGoldenFruitVRGameMode>()->DefaultPawnClass.Get();
        const AGoldenFruitVRCharacter* Player = PawnClass
            ? Cast<AGoldenFruitVRCharacter>(PawnClass->GetDefaultObject()) : nullptr;
        if (!Player)
        {
            Player = GetDefault<AGoldenFruitVRCharacter>();
        }
        Player->ConfigurePreviewHand(*Hand, Tablet != nullptr, PhysicalScale);
        Hand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        PreviewScene->AddComponent(Hand, Hand->GetRelativeTransform());

        Mount = NewObject<USceneComponent>(World, NAME_None, RF_Transient);
        PreviewScene->AddComponent(Mount, FTransform::Identity);
        if (Tablet)
        {
            auto* Body = NewObject<UProceduralMeshComponent>(World, NAME_None, RF_Transient);
            Body->SetupAttachment(Mount);
            GoldenFruitTabletVisuals::ConfigureBody(*Body);
            PreviewScene->AddComponent(Body, FTransform::Identity);
            Item = Body;

            Screen = NewObject<UWidgetComponent>(World, NAME_None, RF_Transient);
            Screen->SetupAttachment(Mount);
            GoldenFruitTabletVisuals::ConfigureScreen(*Screen);
            Screen->SetWidgetClass(Tablet->TabletWidgetClass.LoadSynchronous());
            Screen->SetEditTimeUsable(true);
            Screen->SetManuallyRedraw(true);
            Screen->SetWindowFocusable(false);
            PreviewScene->AddComponent(Screen, FTransform::Identity);
            Screen->RequestRenderUpdate();
        }
        else if (const AGoldenFruitEnding* Ending = Cast<AGoldenFruitEnding>(&InTarget))
        {
            const UStaticMeshComponent* Source = Ending->GetWorldFruitMesh();
            auto* Fruit = NewObject<UStaticMeshComponent>(World, NAME_None, RF_Transient);
            Fruit->SetupAttachment(Mount);
            Fruit->SetStaticMesh(Source->GetStaticMesh());
            Fruit->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            for (int32 Index = 0; Index < Source->GetNumMaterials(); ++Index)
            {
                Fruit->SetMaterial(Index, Source->GetMaterial(Index));
            }
            PreviewScene->AddComponent(Fruit, FTransform::Identity);
            Item = Fruit;
        }

        UpdatePose();
        SEditorViewport::Construct(SEditorViewport::FArguments());
        ResetView();
    }

    virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override
    {
        if (bNeedsLightCapture)
        {
            PreviewScene->UpdateCaptureContents();
            bNeedsLightCapture = false;
        }
        UpdatePose();
        if (Screen)
        {
            if (!bScreenReady && Screen->GetRenderTarget())
            {
                // Refresh the scene proxy after the first offscreen draw creates its texture.
                Screen->MarkRenderStateDirty();
                bScreenReady = true;
            }
            PreviewScene->GetWorld()->Tick(LEVELTICK_All, DeltaTime);
        }
        SEditorViewport::Tick(Geometry, CurrentTime, DeltaTime);
    }

    FReply ResetView()
    {
        const FBox Bounds = Hand->Bounds.GetBox() + Item->Bounds.GetBox();
        const TSharedPtr<FEditorViewportClient> Viewport = GetViewportClient();
        const FVector ViewDirection = Screen
            ? -Mount->GetForwardVector() + Mount->GetRightVector() * 0.38 - Mount->GetUpVector() * 0.25
            : FVector(1.0, -0.55, -0.35);
        Viewport->SetViewRotation(Screen
            ? FRotationMatrix::MakeFromXZ(ViewDirection, Mount->GetUpVector()).Rotator()
            : ViewDirection.Rotation());
        Viewport->SetViewLocationForOrbiting(Bounds.GetCenter(), FMath::Max(20.0, Bounds.GetExtent().Size() * 1.8));
        Invalidate();
        return FReply::Handled();
    }

protected:
    virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
    {
        return MakeShared<FGoldenFruitPreviewViewportClient>(PreviewScene.ToSharedRef(), SharedThis(this));
    }

private:
    void UpdatePose()
    {
        const AActor* Actor = Target.Get();
        Mount->SetVisibility(Actor != nullptr, true);
        if (!Actor)
        {
            return;
        }

        const AGoldenFruitDialogueStation* Tablet = Cast<AGoldenFruitDialogueStation>(Actor);
        const FTransform Pose = Tablet ? Tablet->GetVRTabletTransform(PhysicalScale)
            : CastChecked<AGoldenFruitEnding>(Actor)->GetVRHeldFruitTransform(PhysicalScale);
        if (!Mount->GetRelativeTransform().Equals(Pose))
        {
            Mount->SetRelativeTransform(Pose);
        }
    }

    TWeakObjectPtr<AActor> Target;
    TSharedPtr<FPreviewScene> PreviewScene;
    // Registered components are referenced by the preview scene.
    USkeletalMeshComponent* Hand = nullptr;
    USceneComponent* Mount = nullptr;
    UPrimitiveComponent* Item = nullptr;
    UWidgetComponent* Screen = nullptr;
    float PhysicalScale = 1.0f;
    bool bNeedsLightCapture = true;
    bool bScreenReady = false;
};

const FName HeldPoseCategory(TEXT("HeldItemPose"));

class FGoldenFruitPoseDetails final : public IDetailCustomization
{
public:
    explicit FGoldenFruitPoseDetails(bool bTablet) : bTablet(bTablet) {}

    virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
    {
        TArray<FName> Categories;
        Layout.GetCategoryNames(Categories);
        for (const FName Category : Categories)
        {
            Layout.HideCategory(Category);
        }

        IDetailCategoryBuilder& Pose = Layout.EditCategory(HeldPoseCategory, LOCTEXT("PoseCategory", "Hand Pose"));
        const TArray<TPair<FName, FText>> Fields = bTablet
            ? TArray<TPair<FName, FText>>{
                {GET_MEMBER_NAME_CHECKED(AGoldenFruitDialogueStation, LeftHandTabletOffset), LOCTEXT("TabletPosition", "Position")},
                {GET_MEMBER_NAME_CHECKED(AGoldenFruitDialogueStation, LeftHandTabletRotation), LOCTEXT("TabletRotation", "Rotation")},
                {GET_MEMBER_NAME_CHECKED(AGoldenFruitDialogueStation, VRTabletScale), LOCTEXT("TabletScale", "Scale")}}
            : TArray<TPair<FName, FText>>{{TEXT("RightHandFruitTransform"), LOCTEXT("FruitTransform", "Fruit Transform")}};
        for (const TPair<FName, FText>& Field : Fields)
        {
            Pose.AddProperty(Layout.GetProperty(Field.Key)).DisplayName(Field.Value).ShouldAutoExpand();
        }
    }

private:
    bool bTablet;
};

TSharedRef<IDetailsView> MakePoseDetails(AActor& Target, bool bTablet)
{
    FDetailsViewArgs Args;
    Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
    Args.bAllowSearch = false;
    Args.bShowOptions = false;
    Args.bShowPropertyMatrixButton = false;
    Args.bAllowFavoriteSystem = false;
    Args.bShowSectionSelector = false;
    Args.ColumnWidth = 0.7f;

    TSharedRef<IDetailsView> Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
    Details->RegisterInstancedCustomPropertyLayout(Target.GetClass(), FOnGetDetailCustomizationInstance::CreateLambda([bTablet]
    {
        return MakeShared<FGoldenFruitPoseDetails>(bTablet);
    }));
    Details->SetIsCustomRowVisibleDelegate(FIsCustomRowVisible::CreateLambda([](FName, FName Category)
    {
        return Category == HeldPoseCategory;
    }));
    Details->SetObject(&Target);
    return Details;
}
}

void GoldenFruitHeldItemPreview::Open(AActor& Target)
{
    if (!FSlateApplication::IsInitialized() || !Target.GetWorld() || Target.GetWorld()->WorldType != EWorldType::Editor)
    {
        return;
    }

    const AGoldenFruitEnding* Ending = Cast<AGoldenFruitEnding>(&Target);
    const bool bTablet = Target.IsA<AGoldenFruitDialogueStation>();
    if (!Ending && !bTablet)
    {
        return;
    }
    if (Ending)
    {
        const UStaticMeshComponent* Source = Ending->GetWorldFruitMesh();
        if (!Source || !Source->GetStaticMesh())
        {
            FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("MissingFruit", "Assign a World Fruit with a static mesh to preview the held fruit."));
            return;
        }
    }

    static TWeakPtr<SWindow> ActiveWindow;
    if (const TSharedPtr<SWindow> Previous = ActiveWindow.Pin())
    {
        Previous->RequestDestroyWindow();
    }

    const TSharedRef<SGoldenFruitHeldItemViewport> Viewport = SNew(SGoldenFruitHeldItemViewport, Target);
    const TSharedRef<SWindow> Window = SNew(SWindow)
        .Title(bTablet ? LOCTEXT("TabletWindow", "Held Tablet Preview") : LOCTEXT("FruitWindow", "Held Fruit Preview"))
        .ClientSize(FVector2D(920, 540))
        .SupportsMaximize(true)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(12, 8)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SButton)
                    .Text(LOCTEXT("ResetView", "Reset View"))
                    .OnClicked(Viewport, &SGoldenFruitHeldItemViewport::ResetView)
                ]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12, 0)
                [
                    SNew(STextBlock).Text(LOCTEXT("Controls", "Drag to orbit  ·  Scroll to zoom  ·  Save the level to keep edits"))
                ]
            ]
            + SVerticalBox::Slot().FillHeight(1)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)
                [
                    Viewport
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBox).WidthOverride(350)
                    [
                        MakePoseDetails(Target, bTablet)
                    ]
                ]
            ]
        ];

    ActiveWindow = Window;
    FSlateApplication& Slate = FSlateApplication::Get();
    if (const TSharedPtr<SWindow> Parent = FGlobalTabmanager::Get()->GetRootWindow())
    {
        Slate.AddWindowAsNativeChild(Window, Parent.ToSharedRef());
    }
    else
    {
        Slate.AddWindow(Window);
    }
}

#undef LOCTEXT_NAMESPACE
#endif
