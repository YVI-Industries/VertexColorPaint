#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SurfacePainter.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UStaticMesh;
class UTexture2D;


UENUM(BlueprintType)
enum class EVCPInk : uint8 { Red, Green, Blue, Alpha UMETA(Hidden) };

USTRUCT()
struct FVCPMark
{
    GENERATED_BODY()
    UPROPERTY() int32 Face = -1;
    UPROPERTY() FVector3f Bary = FVector3f::ZeroVector;
    UPROPERTY() float Radius = 5;
    UPROPERTY() float Weight = 1;
    UPROPERTY() EVCPInk Ink = EVCPInk::Red;
    UPROPERTY() bool Join = false;
    UPROPERTY() bool Continuation = false;
    // Derived data for cooked assets without source triangles.
    UPROPERTY() FVector3f Point = FVector3f::ZeroVector;
    UPROPERTY() FVector3f Normal = FVector3f::ZeroVector;
};

UENUM(BlueprintType)
enum class EVCPMaskChannel : uint8 { R, G, B, A UMETA(DisplayName="A | Restore") };

UENUM(BlueprintType)
enum class EVCPEraseChannel : uint8 { R, G, B, A UMETA(DisplayName="A | Restore all"), Follow UMETA(DisplayName="Follow paint channel") };

USTRUCT()
struct FVCPSceneDab
{
    GENERATED_BODY()
    UPROPERTY() FVCPMark Mark;
    UPROPERTY() int32 Stroke = 0;
    UPROPERTY() int64 Batch = 0;
    UPROPERTY() float Hardness = .64f;
    // Absent on saved v2 samples, which replay with the original max/min blending.
    UPROPERTY() bool bAdditive = false;
    // Versioned per sample so saved v2-v4 masks keep their original footprints.
    UPROPERTY() bool bMeshBrush = false;
    // Older saved dabs keep independent channels until painted over.
    UPROPERTY() bool bReplaceChannels = false;
    // A was paintable through v0.6. Never reinterpret a saved alpha stroke as an eraser.
    UPROPERTY() bool bRestoreAll = false;
    UPROPERTY() uint8 TargetValue = 255;
    UPROPERTY() FVector3f Metric = FVector3f::OneVector;
};

USTRUCT()
struct FVCPSceneLayer
{
    GENERATED_BODY()
    UPROPERTY() TSoftObjectPtr<UStaticMeshComponent> Target;
    UPROPERTY() TObjectPtr<UStaticMesh> Mesh;
    UPROPERTY() uint32 Hash = 0;
    UPROPERTY() TArray<FVCPSceneDab> Dabs;
};

// Never written to the map or copied into editor transaction history.
USTRUCT()
struct FVCPSceneBinding
{
    GENERATED_BODY()
    UPROPERTY() TWeakObjectPtr<UStaticMeshComponent> Target;
    UPROPERTY() TObjectPtr<UTexture2D> Texture;
    UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Overrides;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Instances;
    TSharedPtr<struct FVCPMaskCache> Cache;
    void Restore(bool bRetain=false);
    void Display(const FVCPSceneLayer& Layer, AActor* Owner, UMaterialInterface* Preview);
};

UCLASS(Blueprintable,meta=(DisplayName="Vertex Color Paint"))
class VERTEXCOLORPAINT_API AVCPSurfacePainter : public AActor
{
    GENERATED_BODY()
public:
    AVCPSurfacePainter();

    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="01 Paint",meta=(DisplayName="Enable masks"))
    bool bEnabled = true;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="01 Paint",meta=(DisplayName="Preview painted masks in RGB"))
    bool bPreviewMask = false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Paint channel",ToolTip="R, G and B replace other weights. A restores the original material."))
    EVCPMaskChannel Channel = EVCPMaskChannel::R;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Radius (cm)",ClampMin="0.1",UIMax="1000",ClampMax="50000"))
    float Radius = 12;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Strength",ClampMin="0",ClampMax="1"))
    float Strength = .8f;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Falloff (0 hard, 1 soft)",ToolTip="0 is uniform and 1 fades from the center. Applies to both paint and erase.",ClampMin="0",ClampMax="1"))
    float Falloff = .8f;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Enable flow"))
    bool bEnableFlow = false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Ignore back-facing hits"))
    bool bOnlyFrontFacingTriangles = false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Erase channel | Shift",ToolTip="Shift erases R, G or B individually. A restores all. Defaults to the paint channel."))
    EVCPEraseChannel EraseChannel = EVCPEraseChannel::Follow;
    EVCPMaskChannel EffectiveChannel(bool Erase) const
    {
        return Erase && EraseChannel!=EVCPEraseChannel::Follow ? static_cast<EVCPMaskChannel>(EraseChannel) : Channel;
    }
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Paint across meshes"))
    bool bAcrossMeshes = true;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="02 Brush",meta=(DisplayName="Selected meshes only",ToolTip="Restrict painting to the picked actor or the current selection."))
    bool bSelectedOnly = false;
    UPROPERTY(EditInstanceOnly,Transient,NonTransactional,Category="03 Data",meta=(DisplayName="Target actor (optional)",ToolTip="Pick one actor to clear or restrict painting. Leave blank for the editor selection."))
    TSoftObjectPtr<AActor> FocusModel;
    UPROPERTY(VisibleAnywhere,Transient,Category="03 Data",meta=(DisplayName="Status"))
    FString Status;

    UFUNCTION(BlueprintCallable,CallInEditor,Category="01 Paint",meta=(DisplayName="01  Start painting",DisplayPriority="1"))
    void StartPainting();
    UFUNCTION(BlueprintCallable,CallInEditor,Category="01 Paint",meta=(DisplayName="02  Stop painting (Esc)",DisplayPriority="2"))
    void StopPainting();
    UFUNCTION(BlueprintCallable,CallInEditor,Category="01 Paint",meta=(DisplayName="03  Undo stroke",DisplayPriority="3"))
    void UndoStroke();
    UFUNCTION(BlueprintCallable,CallInEditor,Category="01 Paint",meta=(DisplayName="04  Redo",DisplayPriority="4"))
    void RedoStroke();
    UFUNCTION(BlueprintCallable,CallInEditor,Category="03 Data",meta=(DisplayName="Refresh materials and anchors"))
    void RefreshMasks();
    UFUNCTION(BlueprintCallable,CallInEditor,Category="03 Data",meta=(DisplayName="Clear target or selected masks"))
    void ClearSelected();
    UFUNCTION(CallInEditor,Category="03 Data",meta=(DisplayName="Clear all masks",ToolTip="Remove all masks and stroke history on this controller. Ctrl+Z to undo."))
    void ConfirmClearAll();
    UFUNCTION(BlueprintCallable,Category="VCP")
    void ClearAllMasks();
    UFUNCTION(BlueprintCallable,Category="VCP")
    bool PaintRay(FVector Origin,FVector Direction,bool Erase,bool ContinueStroke);
    UFUNCTION(BlueprintPure,Category="VCP")
    int32 GetPaintedCount() const { return PaintLayers.Num(); }
    UFUNCTION(BlueprintPure,Category="VCP")
    int32 GetDabCount(UStaticMeshComponent* Target) const;
    UFUNCTION(BlueprintPure,Category="VCP")
    static bool AcceptsMask(UMaterialInterface* Material);
    virtual void PostRegisterAllComponents() override;
    virtual void PostUnregisterAllComponents() override;
    virtual void Destroyed() override;
    virtual void BeginPlay() override;
#if WITH_EDITOR
    virtual void PreEditUndo() override;
    virtual void PostEditUndo() override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
    bool BrushHit(FVector O,FVector D,FVector& Hit,FVector& Normal);
    bool PaintSample(FVector O,FVector D,bool Erase,bool ContinueStroke,bool Flow);
    void SwapBrushChannels();
#endif
private:
    UPROPERTY() TArray<FVCPSceneLayer> PaintLayers;
    UPROPERTY(Transient) TArray<FVCPSceneLayer> Redo;
    UPROPERTY() int32 StrokeId = 0;
    UPROPERTY(Transient,DuplicateTransient,NonTransactional) TArray<FVCPSceneBinding> Live;
    friend struct FVCPSceneBinding;
    // Construction scripts can reinstall a previous preview after component registration.
    // Weak keys and values must not keep either map alive.
    TMap<TWeakObjectPtr<UMaterialInstanceDynamic>,TWeakObjectPtr<UMaterialInterface>> PreviewOverrides;
    bool bRefreshingMasks=false;
    void RestoreAll(bool bRetain=false);
    void Rebind(int32 I);
    void Stats();
    void ShutdownPainter(bool bRetain=false);
#if WITH_EDITOR
    TSharedPtr<struct FVCPPicker> Picker;
    void HistoryStep(bool bForward);
    void ApplyHistory(bool bForward);
    void GeometryChanged();
    void Compiled(const TArray<struct FAssetCompileData>& Assets);
    friend struct FVCPTransfers;
    void BeforeSave(UWorld*,FObjectPreSaveContext);
    void AfterSave(UWorld*,FObjectPostSaveContext);
    void SavingActors(UWorld*);
    void SavedActors(UWorld*);
    int32 SaveDepth=0;
#endif
};
