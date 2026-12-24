#include "SurfacePainter.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"
#include "Modules/ModuleManager.h"
#include "UObject/CoreRedirects.h"
#include "Engine/Engine.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Misc/PackageName.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RHI.h"
#include "MaskCache.h"
#include "Async/ParallelFor.h"
#include "EngineUtils.h"
#if WITH_EDITOR
#include "SurfaceIndex.h"
#include "AssetCompilingManager.h"
#include "UObject/ObjectSaveContext.h"
#include "Editor.h"
#include "EditorLevelUtils.h"
#include "Editor/UnrealEdEngine.h"
#include "UnrealEdGlobals.h"
#include "Engine/Selection.h"
#include "Containers/Ticker.h"
#include "EditorModeManager.h"
#include "EditorModeRegistry.h"
#include "EditorModes.h"
#include "BaseMeshPaintingToolProperties.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "DetailLayoutBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "VCPBlend.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SBoxPanel.h"
#include "LevelUtils.h"
#include "Misc/MessageDialog.h"
#include "Toolkits/BaseToolkit.h"
#include "Toolkits/ToolkitManager.h"
#include "IDetailsView.h"
#include "PropertyEditorDelegates.h"
#include "Styling/AppStyle.h"
#include "Widgets/Text/STextBlock.h"
#include "EdMode.h"
#include "EditorViewportClient.h"
#include "ScopedTransaction.h"
#include "Misc/ITransaction.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "BrushOverlay.h"
#include "Engine/Engine.h"
#endif

// Use a portable file name for Slate's compiled-in diagnostic locations.
#line 52 "VertexColorPaint/Private/SurfacePainter.cpp"
static bool VCPChinese()
{
    return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName()==TEXT("zh");
}
#define VCP_LABEL(EN, ZH) (VCPChinese() ? TEXT(ZH) : TEXT(EN))

#if WITH_EDITOR
#include "BrushTips.h"
#include "TipPanel.h"
#endif
namespace VCPScene
{
    // The surface function shipped with two parameter namespaces but one atlas layout.
    struct FMaskParameters
    {
        FName Origin,Data,Count;
        bool Matches(UMaterialInterface* Material) const
        {
            float Value=0;
            UTexture* Tex=nullptr;
            return Material->GetScalarParameterValue(FHashedMaterialParameterInfo(Count),Value)
                && Material->GetTextureParameterValue(FHashedMaterialParameterInfo(Data),Tex);
        }
    };
    const FMaskParameters Parameters[]={
        {TEXT("VCP_GridOrigin_v3"),TEXT("VCP_SurfaceDabs_v2"),TEXT("VCP_SurfaceCount_v2")},
        {TEXT("ZZZ_GridOrigin_v3"),TEXT("ZZZ_SurfaceDabs_v2"),TEXT("ZZZ_SurfaceCount_v2")}
    };
#if WITH_EDITOR
    const FName Mode("EM_VCPScenePainter");
    TWeakObjectPtr<AVCPSurfacePainter> ActiveScenePainter;
#endif
}
using namespace VCPScene;

AVCPSurfacePainter::AVCPSurfacePainter()
{
    RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("PainterRoot"));
    PrimaryActorTick.bCanEverTick=false;
#if WITH_EDITORONLY_DATA
    SetIsSpatiallyLoaded(false);
#endif
}
bool AVCPSurfacePainter::AcceptsMask(UMaterialInterface* Material)
{
    if(!IsValid(Material))return false;
    for(const auto& Names:VCPScene::Parameters)if(Names.Matches(Material))return true;
    return false;
}

void FVCPSceneBinding::Restore(bool bRetain)
{
    if(auto* C=Target.Get())
        for(int I=0;I<Instances.Num();++I)
            if(Instances[I] && C->GetMaterial(I)==Instances[I]) C->SetMaterial(I,Overrides[I]);
    Instances.Reset();
    Overrides.Reset();
    if(bRetain)return;
    Cache.Reset();
    Texture=nullptr;
    Target.Reset();
}
void FVCPSceneBinding::Display(const FVCPSceneLayer& Layer,AActor* Owner,UMaterialInterface* Preview)
{
    auto* C=Layer.Target.Get();
    if(!C || C->GetWorld()!=Owner->GetWorld() || C->GetStaticMesh()!=Layer.Mesh || Layer.Dabs.IsEmpty())return;
    if(Target.Get()!=C || Instances.Num()!=C->GetNumMaterials())
    {
        Restore(Target.Get()==C);
        Target=C;
        Instances.SetNum(C->GetNumMaterials());
        Overrides.SetNum(C->GetNumMaterials());
    }
    bool HasSlot=false;
    for(int I=0;I<Instances.Num();++I)
    {
        auto* Base=C->GetMaterial(I);
        if(Instances[I] && Base==Instances[I]){HasSlot=true;continue;}
        Instances[I]=nullptr;
        auto* Painter=CastChecked<AVCPSurfacePainter>(Owner);
        UMaterialInterface* Original=C->OverrideMaterials.IsValidIndex(I)?C->OverrideMaterials[I].Get():nullptr;
        if(auto* Previous=Cast<UMaterialInstanceDynamic>(Base))
        {
            if(const auto* Remembered=Painter->PreviewOverrides.Find(Previous))
            {
                Original=Remembered->Get();
                Base=Original?Original:C->GetStaticMesh()->GetMaterial(I);
            }
        }
        if(!AVCPSurfacePainter::AcceptsMask(Base))continue;
        Overrides[I]=Original;
        // A dynamic instance cannot be the parent of a second dynamic instance.
        auto* DynamicBase=Cast<UMaterialInstanceDynamic>(Base);
        if(DynamicBase)Base=DynamicBase->Parent.Get();
        if(!Base || Base->IsA<UMaterialInstanceDynamic>())continue;
        // Never let a material slot retain a controller (and its world) in another map.
        auto* MID=UMaterialInstanceDynamic::Create(Preview?Preview:Base,C);
        MID->SetFlags(RF_Transient|RF_DuplicateTransient|RF_TextExportTransient);
        Painter->PreviewOverrides.Add(MID,Original);
        if(DynamicBase && !Preview)MID->CopyParameterOverrides(DynamicBase);
        Instances[I]=MID;
        HasSlot=true;
    }
    if(!HasSlot)return;
    if(!Cache)
    {
        Cache=MakeShared<FVCPMaskCache>();
        Cache->Validate(Layer);
    }
    Cache->Apply(Layer,true);
    if(FApp::CanEverRender())Cache->Upload(Texture);
    for(int I=0;I<Instances.Num();++I)
        if(auto* MID=Instances[I].Get())
        {
            // A legacy slot can use a current preview MID. Consult the actual destination.
            for(const auto& Names:VCPScene::Parameters)
            {
                if(!Names.Matches(MID))continue;
                if(Texture)MID->SetTextureParameterValue(Names.Data,Texture);
                MID->SetVectorParameterValue(Names.Origin,FLinearColor(Cache->Origin.X,Cache->Origin.Y,Cache->Origin.Z,0.f));
                MID->SetScalarParameterValue(Names.Count,Cache->Scale);
            }
            if(C->GetMaterial(I)!=MID)C->SetMaterial(I,MID);
        }
}

#if WITH_EDITOR
namespace VCPScene
{
    static TArray<AVCPSurfacePainter*> Controllers(UWorld* World)
    {
        TArray<AVCPSurfacePainter*> Result;
        if(World)
            for(TActorIterator<AVCPSurfacePainter> It(World,AVCPSurfacePainter::StaticClass(),EActorIteratorFlags::SkipPendingKill);It;++It)
                if(!It->bIsEditorPreviewActor && IsValid(*It) && It->GetLevel())Result.Add(*It);
        return Result;
    }
    static bool Editable(ULevel* Level)
    {
        return Level && FLevelUtils::IsLevelVisible(Level) && !FLevelUtils::IsLevelLocked(Level);
    }
    static AVCPSurfacePainter* CreatePainter(UWorld* World,ULevel* Level)
    {
        FActorSpawnParameters Params;
        Params.OverrideLevel=Level;
        Params.ObjectFlags|=RF_Transactional;
        Level->Modify();
        auto* Found=World->SpawnActor<AVCPSurfacePainter>(Params);
        if(Found)
        {
            Found->SetActorLabel(VCP_LABEL("Vertex Color Paint Data","顶点色绘制数据"));
            Found->MarkPackageDirty();
        }
        return Found;
    }
    static void RefreshVisible(UWorld* World)
    {
        // EditorDestroyWorld clears components before it closes the mode, while
        // bIsTearingDown may still be false. Never reinstall the detached MIDs.
        if(!World || World->bIsTearingDown || World->WorldType!=EWorldType::Editor)return;
        for(auto* P:Controllers(World))
            if(P->GetRootComponent() && P->GetRootComponent()->IsRegistered() &&
               FLevelUtils::IsLevelVisible(P->GetLevel()))P->RefreshMasks();
    }
}
// All transfer state is short-lived or weak. Never retain actors across map changes.
struct FVCPTransfers
{
    using FPainter=AVCPSurfacePainter;
    struct FMove
    {
        TWeakObjectPtr<FPainter> Source;
        TWeakObjectPtr<ULevel> Destination;
        FSoftObjectPath OldTarget;
        FString Component;
        uint32 Id;
    };
    TArray<FMove> Moves;
    TMap<FName,TWeakObjectPtr<AActor>> Copies;
    TSet<TWeakObjectPtr<FPainter>> Detached;
    bool Installed=false;
    bool Busy=false;
    FTSTicker::FDelegateHandle Deferred;

    void Install()
    {
        if(Installed || !GUnrealEd || !GEditor || IsRunningCommandlet())return;
        Installed=true;
        UEditorLevelUtils::OnMoveActorsToLevelEvent.AddRaw(this,&FVCPTransfers::Moving);
        PRAGMA_DISABLE_DEPRECATION_WARNINGS
        GEditor->OnFilterCopiedActors().AddRaw(this,&FVCPTransfers::Exporting);
        PRAGMA_ENABLE_DEPRECATION_WARNINGS
        GUnrealEd->OnPasteActorsEnd().AddRaw(this,&FVCPTransfers::Pasted);
        FEditorDelegates::OnEditCopyActorsBegin.AddRaw(this,&FVCPTransfers::CopySelection);
        FEditorDelegates::OnEditCopyActorsEnd.AddRaw(this,&FVCPTransfers::FinishCopy);
        FEditorDelegates::OnEditPasteActorsEnd.AddRaw(this,&FVCPTransfers::PastedSelection);
        FEditorDelegates::PreSaveWorldWithContext.AddRaw(this,&FVCPTransfers::BeforeSave);
    }
    void Uninstall()
    {
        if(!Installed)return;
        FTSTicker::GetCoreTicker().RemoveTicker(Deferred);
        RemoveMarkers();
        UEditorLevelUtils::OnMoveActorsToLevelEvent.RemoveAll(this);
        PRAGMA_DISABLE_DEPRECATION_WARNINGS
        if(GEditor)GEditor->OnFilterCopiedActors().RemoveAll(this);
        PRAGMA_ENABLE_DEPRECATION_WARNINGS
        if(GUnrealEd)GUnrealEd->OnPasteActorsEnd().RemoveAll(this);
        FEditorDelegates::OnEditCopyActorsBegin.RemoveAll(this);
        FEditorDelegates::OnEditCopyActorsEnd.RemoveAll(this);
        FEditorDelegates::OnEditPasteActorsEnd.RemoveAll(this);
        FEditorDelegates::PreSaveWorldWithContext.RemoveAll(this);
        Installed=false;
    }

    // Move and paste both run inside UE's actor transaction. Keep the original
    // record until the replacement component has been matched unambiguously.
    static bool Transfer(FPainter* From,const FSoftObjectPath& Path,UStaticMeshComponent* To,
                         bool Copy,TSet<FPainter*>& Dirty)
    {
        if(!IsValid(From) || !IsValid(To) || !To->GetOwner() || From->GetWorld()!=To->GetWorld())return false;
        auto* Level=To->GetOwner()->GetLevel();
        if(!Editable(Level) || From->SaveDepth || (!Copy && !Editable(From->GetLevel())))return false;
        int32 I=From->PaintLayers.IndexOfByPredicate([&](const auto& L){return L.Target.ToSoftObjectPath()==Path;});
        if(I<0 || !To->GetStaticMesh() || From->PaintLayers[I].Mesh!=To->GetStaticMesh())return false;
        FPainter* Dest=nullptr;
        for(auto* P:Controllers(From->GetWorld()))
        {
            if(P->GetDabCount(To)>0 && (P!=From || Copy || P->PaintLayers[I].Target.Get()!=To))return false;
            if(P->GetLevel()==Level && (!Dest || (!Dest->bEnabled && P->bEnabled)))Dest=P;
        }
        if(!Dest)Dest=CreatePainter(From->GetWorld(),Level);
        if(!Dest || Dest->SaveDepth || !From->PaintLayers.IsValidIndex(I))return false;
        if(!Copy && From==Dest && From->PaintLayers[I].Target.Get()==To)return false;
        if(!Copy)
        {
            From->Modify();
            Dirty.Add(From);
            if(From->Live.IsValidIndex(I))From->Live[I].Restore();
        }
        Dest->Modify();
        Dirty.Add(Dest);
        FVCPSceneLayer Data=From->PaintLayers[I];
        Data.Target=To;
        if(!Copy)
        {
            From->PaintLayers.RemoveAt(I);
            if(From->Live.IsValidIndex(I))From->Live.RemoveAt(I);
            From->Redo.Reset();
        }
        // Each controller has its own stroke counter. Preserve shared gesture IDs
        // on moves, but never let undo of a copy erase strokes on the original.
        int32 Last=INDEX_NONE;
        for(auto& Dab:Data.Dabs)
        {
            if(Last!=Dab.Stroke)
            {
                Last=Dab.Stroke;
                ++Dest->StrokeId;
            }
            Dab.Stroke=Dest->StrokeId;
            if(Copy)Dab.Batch=0;
        }
        Dest->PaintLayers.Add(MoveTemp(Data));
        Dest->Redo.Reset();
        return true;
    }
    static void Refresh(const TSet<FPainter*>& Dirty)
    {
        for(auto* P:Dirty)if(IsValid(P))P->RefreshMasks();
    }
    void Rehome(UWorld* World)
    {
        if(Busy || !World || World->WorldType!=EWorldType::Editor || !GEditor || GEditor->PlayWorld || GIsTransacting)return;
        TGuardValue<bool> Guard(Busy,true);
        TUniquePtr<FScopedTransaction> Transaction;
        TSet<FPainter*> Dirty;
        for(auto* P:Controllers(World))
        {
            if(!P->bEnabled || !Editable(P->GetLevel()))continue;
            for(int32 I=P->PaintLayers.Num()-1;I>=0;--I)
            {
                auto* C=P->PaintLayers[I].Target.Get();
                if(!C || !C->GetOwner() || C->GetWorld()!=World || C->GetOwner()->GetLevel()==P->GetLevel() ||
                   !Editable(C->GetOwner()->GetLevel()))continue;
                if(!Transaction)Transaction=MakeUnique<FScopedTransaction>(FText::FromString(
                    VCP_LABEL("Move existing paint to mesh levels","将已有笔迹移至模型所在关卡")));
                const auto Path=P->PaintLayers[I].Target.ToSoftObjectPath();
                Transfer(P,Path,C,false,Dirty);
            }
        }
        Refresh(Dirty);
    }
    void Schedule()
    {
        if(Deferred.IsValid())return;
        Deferred=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this,&FVCPTransfers::Flush));
    }
    bool Flush(float)
    {
        Deferred.Reset();
        Moves.Reset();
        FinishCopy();
        return false;
    }
    void RemoveMarkers()
    {
        for(auto It=Copies.CreateIterator();It;++It)
        {
            if(auto* A=It.Value().Get())A->Tags.Remove(It.Key());
            else It.RemoveCurrent();
        }
    }
    void BeforeSave(UWorld*,FObjectPreSaveContext){RemoveMarkers();}
    void FinishCopy()
    {
        RemoveMarkers();
        auto Pending=MoveTemp(Detached);
        for(auto Weak:Pending)if(auto* P=Weak.Get())P->RefreshMasks();
    }
    void Moving(const TArray<AActor*>& Actors,const ULevel* Destination)
    {
        Moves.Reset();
        if(!Destination || Busy)return;
        for(auto* P:Controllers(Destination->GetWorld()))
        {
            for(int32 I=0;I<P->PaintLayers.Num();++I)
            {
                const auto& L=P->PaintLayers[I];
                auto* C=L.Target.Get();
                auto* A=C?C->GetOwner():nullptr;
                if(!A || !Actors.Contains(A) || A->CopyPasteId==uint32(INDEX_NONE))continue;
                P->Modify();
                Moves.Add(FMove{P,const_cast<ULevel*>(Destination),L.Target.ToSoftObjectPath(),C->GetPathName(A),A->CopyPasteId});
                if(P->Live.IsValidIndex(I))P->Live[I].Restore(true);
                Detached.Add(P);
            }
        }
        if(Moves.Num())Schedule();
    }
    void CopySelection()
    {
        TArray<AActor*> Selected;
        if(GEditor)GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
        Exporting(Selected);
    }
    void Exporting(TArray<AActor*>& Actors)
    {
        if(Busy || Actors.IsEmpty() || !Actors[0])return;
        UWorld* World=Actors[0]->GetWorld();
        if(!World || World->WorldType!=EWorldType::Editor)return;
        for(auto* P:Controllers(World))
        {
            for(int32 I=0;I<P->PaintLayers.Num();++I)
            {
                auto* C=P->PaintLayers[I].Target.Get();
                auto* A=C?C->GetOwner():nullptr;
                if(!A || !Actors.Contains(A))continue;
                if(Moves.ContainsByPredicate([&](const FMove& M){return M.Id==A->CopyPasteId;}))continue;
                // A transient marker in the UE export identifies the exact source
                // even for a selection of many instances of the same mesh.
                const FName* Key=Copies.FindKey(TWeakObjectPtr<AActor>(A));
                const FName Id=Key?*Key:FName(*(TEXT("VCP_Copy_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)));
                Copies.Add(Id,A);
                A->Tags.AddUnique(Id);
                if(P->Live.IsValidIndex(I))P->Live[I].Restore(true);
                Detached.Add(P);
                Schedule();
            }
        }
    }
    void PastedSelection()
    {
        TArray<AActor*> Selected;
        if(GEditor)GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
        Pasted(Selected);
    }
    void Pasted(const TArray<AActor*>& Actors)
    {
        if(Busy)return;
        TGuardValue<bool> Guard(Busy,true);
        TSet<FPainter*> Dirty;
        for(auto* A:Actors)
        {
            if(!IsValid(A) || !A->GetWorld() || A->GetWorld()->WorldType!=EWorldType::Editor)continue;
            for(const auto& M:Moves)
            {
                if(M.Id!=A->CopyPasteId || M.Destination.Get()!=A->GetLevel())continue;
                auto* C=FindObject<UStaticMeshComponent>(A,*M.Component);
                Transfer(M.Source.Get(),M.OldTarget,C,false,Dirty);
            }
            for(int32 K=A->Tags.Num()-1;K>=0;--K)
            {
                const auto* Weak=Copies.Find(A->Tags[K]);
                if(!Weak)continue;
                auto* Source=Weak->Get();
                A->Tags.RemoveAt(K);
                if(!Source || Source==A || Source->GetWorld()!=A->GetWorld())continue;
                for(auto* P:Controllers(A->GetWorld()))
                {
                    const int32 Num=P->PaintLayers.Num();
                    for(int32 I=0;I<Num;++I)
                    {
                        auto* C=P->PaintLayers[I].Target.Get();
                        if(!C || C->GetOwner()!=Source)continue;
                        const auto Path=P->PaintLayers[I].Target.ToSoftObjectPath();
                        Transfer(P,Path,FindObject<UStaticMeshComponent>(A,*C->GetPathName(Source)),true,Dirty);
                    }
                }
            }
        }
        Moves.Reset();
        for(auto* P:Dirty)Detached.Remove(P);
        FinishCopy();
        Refresh(Dirty);
    }
};
static FVCPTransfers Transfers;

// Track accepted strokes per editor world. A drag may touch several controllers.
// A retired transaction is a no-op, never an expired command (UE would skip it
// and could undo an unrelated level edit on the same key press).
struct FVCPWindow
{
    TArray<int64> Recent;
    int64 Floor=0;
    static FVCPWindow& For(UWorld* World)
    {
        static TMap<TWeakObjectPtr<UWorld>,FVCPWindow> Worlds;
        for(auto It=Worlds.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
        return Worlds.FindOrAdd(World);
    }
    void Push(int64 Batch)
    {
        if(Batch<=Floor || Recent.Contains(Batch))return;
        if(Recent.Num()==50){Floor=Recent[0];Recent.RemoveAt(0);}
        Recent.Add(Batch);
    }
};

// Keep the actor's normal Pre/PostEditUndo path for structural edits. A pure
// stroke targets a transient child so it cannot re-register the whole actor.
UObject* AVCPSurfacePainter::TransactionTarget()
{
    if(!StrokeProxy.IsValid())StrokeProxy=NewObject<UVCPStrokeTarget>(this,NAME_None,RF_Transient|RF_Transactional);
    return StrokeProxy.Get();
}
void AVCPSurfacePainter::UpdateStrokeLayer(int32 I)
{
    if(!PaintLayers.IsValidIndex(I))return;
    const auto& L=PaintLayers[I];
    auto* C=L.Target.Get();
    if(!C || !L.Mesh || C->GetStaticMesh()!=L.Mesh || C->GetWorld()!=GetWorld() || !bEnabled || SaveDepth)return;
    if(Live.IsValidIndex(I) && Live[I].Cache && Live[I].Target.Get()==C)
        Live[I].Cache->Validate(L);
    Rebind(I);
}

// Painting only appends samples, tips and layers. Capture the append boundaries
// once per controller. The actual tails move to this command only on Ctrl+Z.
// Keep map serialization and the panel's separate undo history unchanged.
struct FVCPStrokeChange final : FCommandChange
{
    TArray<FIntPoint> Starts;
    TMap<int32,FVCPSceneLayer> Tails;
    TArray<FVCPSceneLayer> Added,PreviousRedo;
    int32 Stroke;
    int64 Batch;
    bool bReverted=false;

    explicit FVCPStrokeChange(const AVCPSurfacePainter& P,int64 InBatch) : Stroke(P.StrokeId),Batch(InBatch)
    {
        Starts.Reserve(P.PaintLayers.Num());
        for(const auto& L:P.PaintLayers)Starts.Emplace(L.Dabs.Num(),L.Tips.Num());
    }
    virtual FString ToString() const override {return TEXT("Vertex Color Paint stroke");}
    virtual void AddReferencedObjects(FReferenceCollector& Collector) override
    {
        for(auto& L:Added)Collector.AddReferencedObject(L.Mesh);
        for(auto& L:PreviousRedo)Collector.AddReferencedObject(L.Mesh);
    }
    virtual void Revert(UObject* Object) override
    {
        auto& P=*CastChecked<AVCPSurfacePainter>(Object->GetOuter());
        auto& Window=FVCPWindow::For(P.GetWorld());
        if(Batch<=Window.Floor){P.Status=VCP_LABEL("50 stroke limit","已达 50 笔撤销上限");return;}
        auto& Layers=P.PaintLayers;
        if(!ensure(Layers.Num()>=Starts.Num()))return;
        for(int32 I=0;I<Starts.Num();++I)
            if(!ensure(Layers[I].Dabs.Num()>=Starts[I].X && Layers[I].Tips.Num()>=Starts[I].Y))return;
        for(int32 I=0;I<Starts.Num();++I)
        {
            auto& L=Layers[I];
            const auto Start=Starts[I];
            if(L.Dabs.Num()==Start.X && L.Tips.Num()==Start.Y)continue;
            auto& Tail=Tails.Add(I);
            if(L.Dabs.Num()>Start.X)Tail.Dabs.Append(L.Dabs.GetData()+Start.X,L.Dabs.Num()-Start.X);
            for(int32 J=Start.Y;J<L.Tips.Num();++J)Tail.Tips.Add(MoveTemp(L.Tips[J]));
            L.Dabs.SetNum(Start.X);
            L.Tips.SetNum(Start.Y);
        }
        for(int32 I=Starts.Num();I<Layers.Num();++I)Added.Add(MoveTemp(Layers[I]));
        if(P.Live.Num()>Starts.Num())
        {
            for(int32 I=Starts.Num();I<P.Live.Num();++I)P.Live[I].Restore();
            P.Live.SetNum(Starts.Num());
        }
        Layers.SetNum(Starts.Num());
        for(const auto& Pair:Tails)P.UpdateStrokeLayer(Pair.Key);
        Window.Recent.Remove(Batch);
        bReverted=true;
        P.Stats();
        Swap(Stroke,P.StrokeId);
        Swap(PreviousRedo,P.Redo);
    }
    virtual void Apply(UObject* Object) override
    {
        auto& P=*CastChecked<AVCPSurfacePainter>(Object->GetOuter());
        if(!bReverted || !ensure(P.PaintLayers.Num()==Starts.Num()))return;
        bReverted=false;
        FVCPWindow::For(P.GetWorld()).Push(Batch);
        for(auto& Pair:Tails)
        {
            auto& L=P.PaintLayers[Pair.Key];
            L.Tips.Append(MoveTemp(Pair.Value.Tips));
            L.Dabs.Append(MoveTemp(Pair.Value.Dabs));
        }
        for(const auto& Pair:Tails)P.UpdateStrokeLayer(Pair.Key);
        Tails.Reset();
        P.PaintLayers.Append(MoveTemp(Added));
        for(int32 I=Starts.Num();I<P.PaintLayers.Num();++I)P.UpdateStrokeLayer(I);
        P.Stats();
        Swap(Stroke,P.StrokeId);
        Swap(PreviousRedo,P.Redo);
    }
};

struct FVCPPicker
{
    TSet<TWeakObjectPtr<AVCPSurfacePainter>> Recorded;
    TMap<TWeakObjectPtr<UStaticMesh>,TSharedPtr<FVCPSurfaceIndex>> Accel;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> Candidates;
    TWeakObjectPtr<UStaticMeshComponent> First,Previous;
    TSet<TWeakObjectPtr<AVCPSurfacePainter>> Touched;
    int64 Batch=0;
    bool Gathered=false;
    void AddActor(AActor* A)
    {
        if(!IsValid(A))return;
        TInlineComponentArray<UStaticMeshComponent*> Components(A);
        for(auto* C:Components)
            if(C && !C->IsA<UInstancedStaticMeshComponent>() && !C->IsEditorOnly())
                Candidates.Add(C);
    }
    void Gather(UWorld* World)
    {
        Candidates.Reset();
        for(TActorIterator<AActor> It(World);It;++It)AddActor(*It);
        Gathered=true;
    }
    TSharedPtr<FVCPSurfaceIndex> Geometry(UStaticMesh* Mesh,AVCPSurfacePainter* Owner)
    {
        if(!Mesh || Mesh->IsCompiling())return nullptr;
        if(auto* Existing=Accel.Find(Mesh))return *Existing;
        auto Index=MakeShared<FVCPSurfaceIndex>();
        if(!Index->Read(Mesh))return nullptr;
        // Avoid unbounded retention when painting many different large Nanite meshes.
        if(Accel.Num()>=12)Accel.Reset();
        Accel.Add(Mesh,Index);
        return Index;
    }
    UStaticMeshComponent* Find(AVCPSurfacePainter* Owner,FVector O,FVector D,FVCPMark& BestMark,uint32& Hash)
    {
        if(!Gathered)Gather(Owner->GetWorld());
        D=D.GetSafeNormal();
        if(D.IsNearlyZero())return nullptr;
        struct FHitBox { UStaticMeshComponent* C; double Near; };
        TArray<FHitBox,TInlineAllocator<32>> Broad;
        for(auto Weak:Candidates)
        {
            auto* C=Weak.Get();
            if(!C || !C->IsRegistered() || !C->IsVisible() || !C->GetStaticMesh() || C->GetOwner()->IsHiddenEd())continue;
            const auto B=C->Bounds.GetBox().ExpandBy(0.01);
            if(!FMath::LineBoxIntersection(B,O,O+D*1.e8,D*1.e8))continue;
            Broad.Add({C,B.ComputeSquaredDistanceToPoint(O)});
        }
        Broad.Sort([](const FHitBox& L,const FHitBox& R){return L.Near<R.Near;});
        float Best=1.e8f;
        UStaticMeshComponent* Result=nullptr;
        for(const FHitBox& Box:Broad)
        {
            if(Box.Near>double(Best)*Best)break;
            auto* C=Box.C;
            auto Index=Geometry(C->GetStaticMesh(),Owner);
            if(!Index)
            {
                if(C->GetStaticMesh()->IsCompiling())
                {
                    Owner->Status=VCP_LABEL("Mesh compiling. Try again when ready.","模型正在编译，完成后可绘制");
                    return nullptr;
                }
                continue;
            }
            const auto& T=C->GetComponentTransform();
            FVCPMark Hit;
            Index->Prepare();
            Index->Pick(0,FVector3f(T.InverseTransformPosition(O)),FVector3f(T.InverseTransformVector(D)),Best,Hit);
            if(Hit.Face<0)continue;
            // An opaque, non-participating mesh blocks painting through its surface.
            Result=nullptr;
            if(Owner->bSelectedOnly)
            {
                if(!GEditor)continue;
                // Num() counts typed elements, including non-components. Only an
                // explicitly selected mesh on this actor narrows the actor selection.
                TArray<UStaticMeshComponent*> Meshes;
                if(auto* Selection=GEditor->GetSelectedComponents())
                    Selection->GetSelectedObjects<UStaticMeshComponent>(Meshes);
                if(!Meshes.Contains(C))
                {
                    if(Meshes.ContainsByPredicate([C](const auto* Other){return Other->GetOwner()==C->GetOwner();}) ||
                        !GEditor->GetSelectedActors()->IsSelected(C->GetOwner()))continue;
                }
            }
            const int Slot=Index->Slots[Hit.Face];
            if(!Owner->AcceptsMask(C->GetMaterial(Slot)))continue;
            Index->Resolve(Hit);
            if(Owner->bOnlyFrontFacingTriangles && (FVector(Hit.Normal)|T.InverseTransformVector(D))<=0)continue;
            BestMark=Hit; Hash=Index->Hash;
            Result=C;
        }
        return Result;
    }
};
#endif

void AVCPSurfacePainter::RestoreAll(bool bRetain)
{
    for(auto& B:Live)B.Restore(bRetain);
    if(!bRetain)Live.Reset();
}
void AVCPSurfacePainter::Stats()
{
    int32 Num=0,Shown=0;
    for(const auto& L:PaintLayers)Num+=L.Dabs.Num();
    for(const auto& B:Live)if(B.Instances.ContainsByPredicate([](const auto& M){return M!=nullptr;}))++Shown;
    Status=(GetLevel()?FPackageName::GetShortName(GetLevel()->GetOutermost()->GetName()):FString())+TEXT(" | ")+(VCPChinese()?FString::Printf(TEXT("已画 %d 个模型    显示 %d    历史 %d 点"),PaintLayers.Num(),Shown,Num):FString::Printf(TEXT("Painted %d    Visible %d    Samples %d"),PaintLayers.Num(),Shown,Num));
}
void AVCPSurfacePainter::Rebind(int32 I)
{
    if(!bEnabled || !PaintLayers.IsValidIndex(I) || !GetWorld() || GetWorld()->bIsTearingDown ||
       !GetRootComponent() || !GetRootComponent()->IsRegistered())return;
    if(Live.Num()<PaintLayers.Num())Live.SetNum(PaintLayers.Num());
    UMaterialInterface* Preview=nullptr;
#if WITH_EDITOR
    const auto* Panel=ActiveScenePainter.Get();
    const bool PreviewOn=(Panel && Panel->GetWorld()==GetWorld())?Panel->bPreviewMask:bPreviewMask;
    if(PreviewOn && !GetWorld()->IsGameWorld())
        Preview=LoadObject<UMaterialInterface>(nullptr,TEXT("/VertexColorPaint/M_BrushPreview.M_BrushPreview"));
#endif
    Live[I].Display(PaintLayers[I],this,Preview);
}
void AVCPSurfacePainter::RefreshMasks()
{
    if(bRefreshingMasks)return;
    TGuardValue<bool> RefreshGuard(bRefreshingMasks,true);
    for(auto It=PreviewOverrides.CreateIterator();It;++It)
        if(!It.Key().IsValid())It.RemoveCurrent();
    RestoreAll(true);
    if(!GetWorld() || GetWorld()->bIsTearingDown || !GetRootComponent() || !GetRootComponent()->IsRegistered())return;
#if WITH_EDITOR
    if(!Picker)Picker=MakeShared<FVCPPicker>();
    Picker->Accel.Reset();
    Picker->Gathered=false;
    Picker->Previous.Reset();
    // The Content Browser loads source maps into inactive worlds for duplication
    // and migration. A transient preview MID must never replace an asset there.
    const UWorld* World=GetWorld();
    if(SaveDepth>0 || !World || IsRunningCommandlet() ||
       (World->WorldType!=EWorldType::Editor && !World->IsGameWorld()))return;
#endif
    TArray<FVCPSceneBinding> Prev=MoveTemp(Live);
    TMap<UStaticMeshComponent*,int32> Existing;
    for(int32 I=0;I<Prev.Num();++I)if(auto* C=Prev[I].Target.Get())Existing.Add(C,I);
    if(bEnabled)Live.SetNum(PaintLayers.Num());
    TArray<int32> Ready;
    int32 Invalid=0,Pending=0;
    for(int I=0;bEnabled && I<PaintLayers.Num();++I)
    {
        auto& L=PaintLayers[I];
        auto* C=L.Target.Get();
        if(!C || C->GetWorld()!=GetWorld() || !L.Mesh || C->GetStaticMesh()!=L.Mesh)continue;
#if WITH_EDITOR
        L.Mesh->GetOnMeshChanged().RemoveAll(this);
        L.Mesh->GetOnMeshChanged().AddUObject(this,&AVCPSurfacePainter::GeometryChanged);
        if(L.Mesh->IsCompiling()){++Pending;continue;}
        auto Index=Picker->Geometry(L.Mesh,this);
        if(!Index || Index->Hash!=L.Hash){++Invalid;continue;}
        bool Valid=true;
        for(auto& S:L.Dabs)
        {
            if(!Index->Faces.IsValidIndex(S.Mark.Face)){Valid=false;break;}
            Index->Resolve(S.Mark);
            if(S.Mark.Normal.IsNearlyZero()){Valid=false;break;}
        }
        if(!Valid){++Invalid;continue;}
#endif
        auto& B=Live[I];
        if(const int32* OldIndex=Existing.Find(C))B=MoveTemp(Prev[*OldIndex]);
        B.Target=C;
        if(!B.Cache)B.Cache=MakeShared<FVCPMaskCache>();
        B.Cache->Validate(L);
        Ready.Add(I);
    }
    // All mesh reads, textures and dynamic materials stay on the game thread.
    const bool bPrepareUpload=FApp::CanEverRender();
    ParallelFor(Ready.Num(),[&](int32 N)
    {
        const int32 I=Ready[N];
        Live[I].Cache->Apply(PaintLayers[I],false);
        if(bPrepareUpload)Live[I].Cache->PrepareInitialUpload();
    });
    for(int32 I:Ready)Rebind(I);
    Stats();
    if(Pending)Status+=(VCPChinese()?FString::Printf(TEXT(" · 等待 %d 个模型编译"),Pending):FString::Printf(TEXT(" | Waiting for %d meshes"),Pending));
    if(Invalid)Status+=(VCPChinese()?FString::Printf(TEXT(" · %d 个模型源面不可用或拓扑已变，暂停显示"),Invalid):FString::Printf(TEXT(" | %d meshes paused (source unavailable or topology changed)"),Invalid));
}
void AVCPSurfacePainter::PostRegisterAllComponents()
{
    Super::PostRegisterAllComponents();
    if(!GetWorld() || IsTemplate())return;
#if WITH_EDITOR
    if(!FEditorDelegates::PreSaveWorldWithContext.IsBoundToObject(this))
    {
        FAssetCompilingManager::Get().OnAssetPostCompileEvent().AddUObject(this,&AVCPSurfacePainter::Compiled);
        if(GetWorld()->WorldType==EWorldType::Editor)Transfers.Install();
        FEditorDelegates::PreSaveWorldWithContext.AddUObject(this,&AVCPSurfacePainter::BeforeSave);
        FEditorDelegates::PostSaveWorldWithContext.AddUObject(this,&AVCPSurfacePainter::AfterSave);
        FEditorDelegates::PreSaveExternalActors.AddUObject(this,&AVCPSurfacePainter::SavingActors);
        FEditorDelegates::PostSaveExternalActors.AddUObject(this,&AVCPSurfacePainter::SavedActors);
    }
#endif
    GetWorld()->OnLevelsChanged().RemoveAll(this);
    GetWorld()->OnLevelsChanged().AddUObject(this,&AVCPSurfacePainter::RefreshMasks);
    RefreshMasks();
}
void AVCPSurfacePainter::BeginPlay(){Super::BeginPlay();RefreshMasks();}
void AVCPSurfacePainter::ShutdownPainter(bool bRetain)
{
    RestoreAll(bRetain);
    if(GetWorld())GetWorld()->OnLevelsChanged().RemoveAll(this);
#if WITH_EDITOR
    FAssetCompilingManager::Get().OnAssetPostCompileEvent().RemoveAll(this);

    FEditorDelegates::PreSaveWorldWithContext.RemoveAll(this);
    FEditorDelegates::PostSaveWorldWithContext.RemoveAll(this);
    FEditorDelegates::PreSaveExternalActors.RemoveAll(this);
    FEditorDelegates::PostSaveExternalActors.RemoveAll(this);
    for(auto& L:PaintLayers)if(IsValid(L.Mesh))L.Mesh->GetOnMeshChanged().RemoveAll(this);
    SaveDepth=0;
    Picker.Reset();
#endif
}
void AVCPSurfacePainter::PostUnregisterAllComponents()
{
    // Editing a Blueprint actor property re-registers its components. Detach the
    // MIDs, but keep the CPU pages and uploaded texture for the next registration.
    ShutdownPainter(!IsActorBeingDestroyed() && IsValid(this));
    Super::PostUnregisterAllComponents();
}
void AVCPSurfacePainter::Destroyed(){StopPainting();ShutdownPainter();Super::Destroyed();}
#if WITH_EDITOR
void AVCPSurfacePainter::BeforeSave(UWorld* W,FObjectPreSaveContext){SavingActors(W);}
void AVCPSurfacePainter::AfterSave(UWorld* W,FObjectPostSaveContext){SavedActors(W);}
void AVCPSurfacePainter::SavingActors(UWorld* W)
{
    if(W && (W==GetWorld() || W==GetLevel()->GetOuter() || (W->PersistentLevel && W->PersistentLevel->GetWorld()==GetWorld())) && ++SaveDepth==1)RestoreAll(true);
}
void AVCPSurfacePainter::SavedActors(UWorld* W)
{
    if(W && (W==GetWorld() || W==GetLevel()->GetOuter() || (W->PersistentLevel && W->PersistentLevel->GetWorld()==GetWorld())) && SaveDepth>0 && --SaveDepth==0)RefreshMasks();
}
void AVCPSurfacePainter::PreEditUndo(){RestoreAll(true);Super::PreEditUndo();}
void AVCPSurfacePainter::PostEditUndo(){Super::PostEditUndo();if(IsValid(this) && GetWorld())RefreshMasks();}
void AVCPSurfacePainter::PostEditChangeProperty(FPropertyChangedEvent& E)
{
    Super::PostEditChangeProperty(E);
    if(IsValid(this) && !IsTemplate() && GetWorld())
    {
        if(E.GetPropertyName()==GET_MEMBER_NAME_CHECKED(AVCPSurfacePainter,TipTexture))
        {
            TipShape=TipTexture?EVCPShape::Custom:EVCPShape::Cloud;
            if(GEditor)GEditor->RedrawLevelEditingViewports();
        }
        if(ActiveScenePainter.Get()==this && E.GetPropertyName()==GET_MEMBER_NAME_CHECKED(AVCPSurfacePainter,bPreviewMask))
            RefreshVisible(GetWorld());
        else if(E.GetPropertyName()==GET_MEMBER_NAME_CHECKED(AVCPSurfacePainter,bEnabled) ||
           E.GetPropertyName()==GET_MEMBER_NAME_CHECKED(AVCPSurfacePainter,bPreviewMask))RefreshMasks();
    }
}
void AVCPSurfacePainter::GeometryChanged(){RefreshMasks();}
void AVCPSurfacePainter::Compiled(const TArray<FAssetCompileData>& Assets)
{
    if(!bEnabled || PaintLayers.IsEmpty() || !GetWorld())return;
    for(const auto& Item:Assets)
    {
        UStaticMesh* Mesh=Cast<UStaticMesh>(Item.Asset.Get());
        if(Mesh && PaintLayers.ContainsByPredicate([Mesh](const auto& L){return L.Mesh==Mesh;}))
        {
            RefreshMasks();break;
        }
    }
}
#endif
int32 AVCPSurfacePainter::GetDabCount(UStaticMeshComponent* C) const
{
    if(C)for(const auto& L:PaintLayers)if(L.Target.Get()==C)return L.Dabs.Num();
    return 0;
}
#if WITH_EDITOR
bool AVCPSurfacePainter::BrushHit(FVector O,FVector D,FVector& Hit,FVector& Normal)
{
    if(!bEnabled || !GetWorld())return false;
    if(!Picker)Picker=MakeShared<FVCPPicker>();
    FVCPMark M;
    uint32 Hash=0;
    auto* C=Picker->Find(this,O,D,M,Hash);
    if(!C)return false;
    const auto& T=C->GetComponentTransform();
    Hit=T.TransformPosition(FVector(M.Point));
    Normal=T.TransformVectorNoScale(FVector(M.Normal)*FTransform::GetSafeScaleReciprocal(T.GetScale3D())).GetSafeNormal();
    return true;
}
#endif
bool AVCPSurfacePainter::PaintRay(FVector O,FVector D,bool Erase,bool ContinueStroke)
{
#if WITH_EDITOR
    return PaintSample(O,D,Erase,ContinueStroke,false);
#else
    return false;
#endif
}
#if WITH_EDITOR
void AVCPSurfacePainter::SwapBrushChannels()
{
    if(EffectiveChannel(true)==Channel)return;
    FScopedTransaction T(FText::FromString(VCP_LABEL("Swap paint and erase channels","交换绘制与擦除通道")));
    Modify();
    const auto Last=Channel;
    Channel=EffectiveChannel(true);
    EraseChannel=static_cast<EVCPEraseChannel>(Last);
}
bool AVCPSurfacePainter::PaintSample(FVector O,FVector D,bool Erase,bool ContinueStroke,bool Flow)
{
    if(!bEnabled || !GetWorld() || SaveDepth>0 || Strength<=0 || GetWorld()->bIsTearingDown ||
       !GetRootComponent() || !GetRootComponent()->IsRegistered())return false;
    if(!Picker)Picker=MakeShared<FVCPPicker>();
    if(!ContinueStroke)
    {
        Picker->Gather(GetWorld());
        Picker->First.Reset(); Picker->Previous.Reset();
    }
    uint32 Hash=0;
    FVCPMark M;
    auto* C=Picker->Find(this,O,D,M,Hash);
    if(!C || (!bAcrossMeshes && Picker->First.IsValid() && Picker->First.Get()!=C))
    {
        Picker->Previous.Reset();return false;
    }
    // Existing soft references take precedence, including legacy cross-level paintings.
    // Never route data by the level currently highlighted in the Levels panel.
    auto* TargetLevel=C->GetOwner()->GetLevel();
    const auto All=Controllers(GetWorld());
    AVCPSurfacePainter* Dest=nullptr;
    AVCPSurfacePainter* Local=nullptr;
    int32 I=INDEX_NONE;
    for(auto* P:All)
    {
        if(P->GetLevel()==TargetLevel && (!Local || (!Local->bEnabled && P->bEnabled)))Local=P;
        const int32 Index=P->PaintLayers.IndexOfByPredicate([C](const auto& L){return L.Target.Get()==C;});
        if(Index==INDEX_NONE)continue;
        if(Dest)
        {
            Status=VCP_LABEL("Two records for this mesh. No changes made.","同一模型有两份绘制记录，已暂停写入");
            Picker->Previous.Reset();return false;
        }
        Dest=P;I=Index;
    }
    if(!Dest)Dest=Local;
    const EVCPMaskChannel Active=EffectiveChannel(Erase);
    const bool Restore=Active==EVCPMaskChannel::A;
    const bool Removing=Erase || Restore;
    const int32 TargetValue=Removing?0:255;
    if(I<0 && TargetValue==0){Picker->Previous.Reset();return false;}
    if(!Editable(TargetLevel) || (Dest && (!Dest->bEnabled || Dest->SaveDepth || !Editable(Dest->GetLevel()))))
    {
        Status=VCP_LABEL("Check level visibility, locks and mask enablement.","请检查模型和绘制数据所在关卡的显示、锁定及遮罩启用状态");
        Picker->Previous.Reset();return false;
    }
    if(!Dest)Dest=CreatePainter(GetWorld(),TargetLevel);
    if(!Dest || !Dest->GetRootComponent() || !Dest->GetRootComponent()->IsRegistered())
    {
        Picker->Previous.Reset();return false;
    }
    const bool NewStroke=!ContinueStroke || !Picker->First.IsValid() || !Picker->Batch;
    const FVector3f AbsScale=FVector3f(C->GetComponentScale()).GetAbs().ComponentMax(FVector3f(.0001f));
    const FVector3f Metric=AbsScale/AbsScale.GetMax();
    M.Radius=FMath::Max(.1f,Radius)/AbsScale.GetMax();
    M.Ink=static_cast<EVCPInk>(Active);
    M.Weight=FMath::Square(FMath::Clamp(Strength,.0f,1.f))*(Removing?-1:1);
    if(I>=0)
    {
        const auto& L=Dest->PaintLayers[I];
        if(L.Mesh!=C->GetStaticMesh() || L.Hash!=Hash){Status=VCP_LABEL("Mesh or topology changed. Existing strokes kept. Painting paused.","模型或拓扑已改变，保留旧笔迹，暂停绘制");return false;}
        if(!NewStroke && Picker->Previous.Get()==C && L.Dabs.Num())
        {
            const FVCPMark& Last=L.Dabs.Last().Mark;
            const float Distance=((Last.Point-M.Point)*Metric).Size();
            const bool Same=Last.Ink==M.Ink && Last.Weight==M.Weight && L.Dabs.Last().TargetValue==TargetValue;
            if(!Flow && Same && Distance<.25f*M.Radius)return false;
            M.Join=Same && Distance<8*M.Radius && (M.Normal|Last.Normal)>.4f;
        }
    }
    FVCPSceneDab Sample;
    Sample.Mark=M; Sample.Hardness=1.f-FMath::Clamp(Falloff,0.f,1.f); Sample.bAdditive=true;
    Sample.bMeshBrush=true; Sample.Metric=Metric; Sample.TargetValue=uint8(TargetValue);
    Sample.bReplaceChannels=!Removing;
    Sample.bRestoreAll=Restore;
    const auto* Tip=VCPTips::Current(*this);
    if(TipShape!=EVCPShape::Round && !Tip)
    {
        Status=VCP_LABEL("Choose a readable brush texture","请选择可读取的笔刷贴图");
        Picker->Previous.Reset();return false;
    }
    if(Tip)
    {
        Sample.bFilterTip=true;
        const auto& Transform=C->GetComponentTransform();
        const FVector Sign=Transform.GetScale3D().GetSignVector();
        FVector X,Y;
        VCPTips::Frame(*this,Transform.TransformVectorNoScale(FVector(M.Normal/Metric)*Sign).GetSafeNormal(),X,Y);
        Sample.TipX=FVector3f(Transform.InverseTransformVectorNoScale(X/X.SizeSquared())*Sign);
        Sample.TipY=FVector3f(Transform.InverseTransformVectorNoScale(Y/Y.SizeSquared())*Sign);
    }
    if(Restore)
    {
        if(!Dest->Live.IsValidIndex(I) || !Dest->Live[I].Cache)Dest->RefreshMasks();
        bool HitInk=false;
        if(Dest->Live.IsValidIndex(I) && Dest->Live[I].Cache && Dest->Live[I].Target.Get()==C)
        {
            const auto& History=Dest->PaintLayers[I].Dabs;
            Dest->Live[I].Cache->Stamp(Sample,History.Num()?&History.Last().Mark:nullptr,&HitInk,Tip);
        }
        if(!HitInk){Picker->Previous.Reset();return false;}
    }
    auto Record=[this](AVCPSurfacePainter* P)
    {
        if(Picker->Recorded.Contains(P))return;
        Picker->Recorded.Add(P);
        if(GUndo && P->HasAnyFlags(RF_Transactional) && !P->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor))
        {
            auto Change=MakeUnique<FVCPStrokeChange>(*P,Picker->Batch);
            if(P->bEnabled && Editable(P->GetLevel()))Change->PreviousRedo=MoveTemp(P->Redo);
            GUndo->StoreUndo(P->TransactionTarget(),MoveTemp(Change));
            P->MarkPackageDirty();
        }
        else P->Modify();
    };
    if(NewStroke)
    {
        static int64 LastTime=0;
        LastTime=FMath::Max(LastTime+1,FDateTime::UtcNow().GetTicks());
        Picker->Batch=LastTime;
        FVCPWindow::For(GetWorld()).Push(LastTime);
        Picker->Touched.Reset();
        Picker->Recorded.Reset();
        Picker->First=C;
        for(auto* P:All)if(!P->Redo.IsEmpty() && P->bEnabled && Editable(P->GetLevel()))
        {
            Record(P);
            P->Redo.Reset();
        }
    }
    Record(Dest);
    if(!Picker->Touched.Contains(Dest))
    {
        ++Dest->StrokeId;
        Picker->Touched.Add(Dest);
    }
    Sample.Batch=Picker->Batch;
    Picker->Previous=C;

    if(I<0)
    {
        I=Dest->PaintLayers.AddDefaulted();
        Dest->PaintLayers[I].Target=C;
        Dest->PaintLayers[I].Mesh=C->GetStaticMesh();
        Dest->PaintLayers[I].Hash=Hash;
        auto& Changed=Dest->PaintLayers[I].Mesh->GetOnMeshChanged();
        if(!Changed.IsBoundToObject(Dest))Changed.AddUObject(Dest,&AVCPSurfacePainter::GeometryChanged);
    }
    Sample.Stroke=Dest->StrokeId;
    if(Tip)
    {
        auto& Tips=Dest->PaintLayers[I].Tips;
        Sample.TipIndex=Tips.IndexOfByPredicate([Tip](const auto& T){return T.Pixels==Tip->Pixels;});
        if(Sample.TipIndex==INDEX_NONE)Sample.TipIndex=Tips.Add(*Tip);
    }
    Dest->PaintLayers[I].Dabs.Add(Sample);
    Dest->Rebind(I);
    Dest->Stats();
    if(Dest!=this)Status=Dest->Status;
    return true;
}
#endif

void AVCPSurfacePainter::UndoStroke()
{
#if WITH_EDITOR
    HistoryStep(false);
#endif
}
void AVCPSurfacePainter::RedoStroke()
{
#if WITH_EDITOR
    HistoryStep(true);
#endif
}
#if WITH_EDITOR
struct FVCPPanelChange final : FCommandChange
{
    bool Forward;
    int64 Batch;
    FVCPPanelChange(bool InForward,int64 InBatch):Forward(InForward),Batch(InBatch){}
    virtual FString ToString() const override {return TEXT("Paint history");}
    void Run(UObject* Object,bool Direction)
    {
        auto* P=CastChecked<AVCPSurfacePainter>(Object->GetOuter());
        if(FVCPWindow::For(P->GetWorld()).Recent.Contains(Batch))P->ApplyHistory(Direction);
    }
    virtual void Revert(UObject* Object) override {Run(Object,!Forward);}
    virtual void Apply(UObject* Object) override {Run(Object,Forward);}
};
void AVCPSurfacePainter::HistoryStep(bool bForward)
{
    // Local stroke counters are independent, especially in imported maps. A zero
    // batch is a legacy stroke and must never group unrelated level histories.
    TArray<AVCPSurfacePainter*> Group;
    int64 Best=0;
    for(auto* P:Controllers(GetWorld()))
    {
        if(!P->bEnabled || !FLevelUtils::IsLevelVisible(P->GetLevel()))continue;
        const FVCPSceneDab* Tail=nullptr;
        if(bForward)
        {
            if(P->Redo.Num() && P->Redo.Last().Dabs.Num())Tail=&P->Redo.Last().Dabs[0];
        }
        else for(const auto& L:P->PaintLayers)
            if(L.Dabs.Num() && (!Tail || L.Dabs.Last().Stroke>Tail->Stroke))Tail=&L.Dabs.Last();
        if(!Tail)continue;
        if(Group.IsEmpty() || (bForward?Tail->Batch<Best:Tail->Batch>Best) || (!Best && !Tail->Batch && P==this))
        {
            Best=Tail->Batch;
            Group.Reset();
            Group.Add(P);
        }
        else if(Best && Tail->Batch==Best)Group.Add(P);
    }
    if(!Group.Num())return;
    if(!FVCPWindow::For(GetWorld()).Recent.Contains(Best))
    {
        Status=VCP_LABEL("No more strokes in this session","本次会话没有更多可撤销的笔迹");return;
    }
    for(auto* P:Group)if(!Editable(P->GetLevel()) || P->SaveDepth)
    {
        Status=VCP_LABEL("Unlock the affected levels first.","请先解锁笔触涉及的关卡");return;
    }
    FScopedTransaction Transaction(FText::FromString(bForward?VCP_LABEL("Redo stroke","重做笔触"):VCP_LABEL("Undo stroke","撤回笔触")));
    for(auto* P:Group)
    {
        if(GUndo)GUndo->StoreUndo(P->TransactionTarget(),MakeUnique<FVCPPanelChange>(bForward,Best));
        P->MarkPackageDirty();
        P->ApplyHistory(bForward);
        if(P!=this)Status=P->Status;
    }
}
void AVCPSurfacePainter::ApplyHistory(bool bForward)
{
    if(bForward)
    {
        if(Redo.IsEmpty())return;
        const int32 Last=Redo.Last().Dabs[0].Stroke;
        while(Redo.Num() && Redo.Last().Dabs[0].Stroke==Last)
        {
            auto Saved=Redo.Pop();
            auto* L=PaintLayers.FindByPredicate([&](const auto& X){return X.Target==Saved.Target;});
            if(L)L->Dabs.Append(MoveTemp(Saved.Dabs));
            else {PaintLayers.Add(MoveTemp(Saved));L=&PaintLayers.Last();}
            UpdateStrokeLayer(int32(L-PaintLayers.GetData()));
        }
        Stats();
        return;
    }
    int32 Latest=0;
    for(auto& L:PaintLayers)if(L.Dabs.Num())Latest=FMath::Max(Latest,L.Dabs.Last().Stroke);
    if(!Latest)return;
    for(int I=PaintLayers.Num()-1;I>=0;--I)
    {
        auto& L=PaintLayers[I];
        int Start=L.Dabs.Num();
        while(Start && L.Dabs[Start-1].Stroke==Latest)--Start;
        if(Start==L.Dabs.Num())continue;
        auto& Saved=Redo.AddDefaulted_GetRef();
        Saved.Target=L.Target;Saved.Mesh=L.Mesh;Saved.Hash=L.Hash;
        if(Start==0)Saved.Tips=MoveTemp(L.Tips);
        Saved.Dabs.Append(L.Dabs.GetData()+Start,L.Dabs.Num()-Start);
        L.Dabs.SetNum(Start);
        if(!Start)
        {
            if(Live.IsValidIndex(I)){Live[I].Restore();Live.RemoveAt(I);}
            PaintLayers.RemoveAt(I);
        }
        else UpdateStrokeLayer(I);
    }
    Stats();
}
#endif
void AVCPSurfacePainter::ClearSelected()
{
#if WITH_EDITOR
    FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Clear selected masks","清除选中模型遮罩")));
    bool Removed=false;
    for(auto* P:Controllers(GetWorld()))
    {
        if(!P->bEnabled || !Editable(P->GetLevel()) || P->SaveDepth)continue;
        auto Selected=[this](const auto& L)
        {
            auto* C=L.Target.Get();
            return C && Editable(C->GetOwner()->GetLevel()) &&
                (FocusModel.IsNull()?C->GetOwner()->IsSelected():FocusModel.Get()==C->GetOwner());
        };
        if(!P->PaintLayers.ContainsByPredicate(Selected))continue;
        P->Modify();
        P->PaintLayers.RemoveAll(Selected);
        P->Redo.Reset();
        P->RefreshMasks();
        Removed=true;
        Status=P->Status;
    }
    if(!Removed)Status=VCP_LABEL("Pick a painted actor with the eyedropper.","请用指定模型吸管选择已有笔迹的模型");
#endif
}

void AVCPSurfacePainter::ConfirmClearAll()
{
#if WITH_EDITOR
    if(PaintLayers.IsEmpty() && Redo.IsEmpty()){Stats();return;}
    const FText Question=FText::Format(FText::FromString(VCP_LABEL("Clear all masks, strokes and redo history for all {1} meshes on {0}?\nSelection is ignored. Use Ctrl+Z to undo.","确定清除「{0}」下全部 {1} 个模型的 RGBA 遮罩、历史点和重做记录？\n不受当前选择限制。清除后可按 Ctrl+Z 恢复。")),
        FText::FromString(FPackageName::GetShortName(GetLevel()->GetOutermost()->GetName())+TEXT(" / ")+GetActorLabel()),FText::AsNumber(PaintLayers.Num()));
    if(FMessageDialog::Open(EAppMsgType::YesNo,EAppReturnType::No,Question)==EAppReturnType::Yes)
        ClearAllMasks();
#endif
}

void AVCPSurfacePainter::ClearAllMasks()
{
#if WITH_EDITOR
    if(IsTemplate() || !GetWorld() || SaveDepth || FLevelUtils::IsLevelLocked(this) ||
        (PaintLayers.IsEmpty() && Redo.IsEmpty()))return;
    FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Clear all masks","清除全部场景遮罩")));
    Modify();
    for(auto& L:PaintLayers)if(IsValid(L.Mesh))L.Mesh->GetOnMeshChanged().RemoveAll(this);
    RestoreAll();
    PaintLayers.Reset();
    Redo.Reset();
    StrokeId=0;
    Picker=MakeShared<FVCPPicker>();
    Stats();
    if(GEditor)GEditor->RedrawLevelEditingViewports();
#endif
}

#if WITH_EDITOR
namespace VCPScene
{
    // Search loaded sublevels too, even when the current editing level differs.
    static AVCPSurfacePainter* ResolvePainter(UWorld* World,FText& Error)
    {
        if(!World || World->WorldType!=EWorldType::Editor || !World->PersistentLevel ||
           !GEditor || GEditor->PlayWorld)
        {
            Error=FText::FromString(VCP_LABEL("Stop play before entering Vertex Color Paint.","请在关卡编辑器中停止运行后再进入绘制。"));
            return nullptr;
        }
        AVCPSurfacePainter* Found=nullptr;
        bool HasVisible=false;
        for(auto* P:Controllers(World))
        {
            if(!FLevelUtils::IsLevelVisible(P->GetLevel()))continue;
            HasVisible=true;
            if(!Editable(P->GetLevel()))continue;
            if(!Found || (P->bEnabled && (!Found->bEnabled || P->GetLevel()==World->PersistentLevel.Get())))Found=P;
        }
        if(Found)return Found;
        if(HasVisible || !Editable(World->PersistentLevel.Get()))
        {
            Error=FText::FromString(VCP_LABEL("Show and unlock a paint level.","请先显示并解锁绘制数据所在关卡。"));
            return nullptr;
        }
        FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Create vertex color paint data","创建场景遮罩数据")));
        Found=CreatePainter(World,World->PersistentLevel.Get());
        if(!Found)Error=FText::FromString(VCP_LABEL("Cannot create paint data.","无法创建绘制数据。"));
        return Found;
    }
}

// Let the mode host UE's Mesh Painting property set. Only the stored settings
// and the surface destination belong to the level, never the editor tool object.
class FSceneBrushDetails final : public IDetailCustomization
{
    TWeakObjectPtr<AVCPSurfacePainter> Actor;
    TStrongObjectPtr<UMeshPaintingToolProperties> Brush;
    void ReadSettings()
    {
        auto* A=Actor.Get();
        if(!A || !Brush.IsValid())return;
        Brush->bSpecifyRadius=true;
        Brush->BrushRadius=A->Radius;
        Brush->BrushStrength=A->Strength;
        Brush->BrushFalloffAmount=A->Falloff;
        Brush->bEnableFlow=A->bEnableFlow;
        Brush->bOnlyFrontFacingTriangles=A->bOnlyFrontFacingTriangles;
    }
    void WriteSettings()
    {
        auto* A=Actor.Get();
        if(!A || !Brush.IsValid() || GIsTransacting)return;
        A->Modify();
        A->Radius=Brush->BrushRadius;
        A->Strength=Brush->BrushStrength;
        A->Falloff=Brush->BrushFalloffAmount;
        A->bEnableFlow=Brush->bEnableFlow;
        A->bOnlyFrontFacingTriangles=Brush->bOnlyFrontFacingTriangles;
        if(GEditor)GEditor->RedrawLevelEditingViewports();
    }
public:
    virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
    {
        TArray<TWeakObjectPtr<UObject>> Objects;
        Layout.GetObjectsBeingCustomized(Objects);
        if(Objects.Num()!=1)return;
        Actor=Cast<AVCPSurfacePainter>(Objects[0].Get());
        if(!Actor.IsValid())return;
        Brush.Reset(NewObject<UMeshPaintingToolProperties>(GetTransientPackage(),NAME_None,RF_Transactional|RF_Transient));
        ReadSettings();
        Layout.HideProperty("Status",AVCPSurfacePainter::StaticClass());
        Layout.EditCategory(TEXT("01 Paint"),FText::FromString(VCP_LABEL("01 Paint","01 绘制"))).SetSortOrder(1);
        Layout.EditCategory(TEXT("03 Data"),FText::FromString(VCP_LABEL("03 Data","03 数据"))).SetSortOrder(2);
        auto& Mixer=Layout.EditCategory(TEXT("04 Material Mixer"),FText::FromString(VCP_LABEL("04 Material Mixer","04 材质混合器")));
        Mixer.SetSortOrder(3);
        const FText EnableLabel=FText::FromString(VCP_LABEL("Enable material mixer","启用材质混合器"));
        Mixer.AddCustomRow(EnableLabel)
        .NameContent()[SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(EnableLabel)]
        .ValueContent()[
            SNew(SCheckBox)
            .ToolTipText(FText::FromString(VCP_LABEL(
                "Ctrl-click Base, R, G, B in order. Re-enabling restores the order if the selection has not changed.",
                "开启后，按住 Ctrl 依次选择底层、R、G、B。关闭期间未更换选择，重新开启可恢复编号。重启后默认关闭。")))
            .IsChecked_Lambda([]{return VCPBlend::IsEnabled()?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
            .OnCheckStateChanged_Lambda([](ECheckBoxState State){VCPBlend::SetEnabled(State==ECheckBoxState::Checked);})
        ];
        Mixer.AddCustomRow(EnableLabel)
        .Visibility(TAttribute<EVisibility>::CreateLambda([]{return VCPBlend::NeedsReselection()?EVisibility::Visible:EVisibility::Collapsed;}))
        .WholeRowContent()[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1,.65f,.05f))
            .Text(FText::FromString(VCP_LABEL("Order unknown. Click Base, then Ctrl-click each overlay.",
                "无法确认顺序。请单击底层，再按住 Ctrl 逐个选择覆盖层。")))];
        auto& Category=Layout.EditCategory(TEXT("02 Brush"),FText::FromString(VCP_LABEL("02 Brush","02 笔刷")));
        Category.SetSortOrder(0);
        auto Row=[&](FName Original,FName Native,const TCHAR* Name,const TCHAR* Tip)
        {
            auto* Item=Category.AddExternalObjectProperty({Brush.Get()},Native,EPropertyLocation::Default);
            if(!Item)return;
            Layout.HideProperty(Original,AVCPSurfacePainter::StaticClass());
            Item->DisplayName(FText::FromString(Name)).ToolTip(FText::FromString(Tip));
            auto Handle=Item->GetPropertyHandle();
            auto Update=FSimpleDelegate::CreateSP(this,&FSceneBrushDetails::WriteSettings);
            Handle->SetOnPropertyValueChanged(Update);
            Handle->SetOnChildPropertyValueChanged(Update);
        };
        Row("Radius","BrushRadius",VCP_LABEL("Radius (cm)","半径（厘米）"),VCP_LABEL("World radius. Adjust with [ or ].","世界空间半径，按 [ 或 ] 调整。"));
        Row("Strength","BrushStrength",VCP_LABEL("Strength","强度"),VCP_LABEL("Painting and Shift erasing share squared strength.","绘制与 Shift 擦除共用。重叠笔迹按强度平方逐次累积。"));
        Row("Falloff","BrushFalloffAmount",VCP_LABEL("Falloff (0 hard, 1 soft)","衰减（0 硬 · 1 软）"),VCP_LABEL("0 gives uniform strength. 1 fades from the center.","0 整个圆内强度一致，1 从中心开始逐渐变软。"));
        VCPTips::Panel(Layout,Category,Actor);
        Row("bEnableFlow","bEnableFlow",VCP_LABEL("Enable flow","启用笔刷流动"),VCP_LABEL("Keep painting or erasing while the mouse is held still.","按住左键静止时也会持续绘制，Shift 同样生效。"));
        Row("bOnlyFrontFacingTriangles","bOnlyFrontFacingTriangles",VCP_LABEL("Ignore back-facing hits","忽略背面命中"),VCP_LABEL("Start on front faces only. Thin walls can still pick up paint.","只从正面开始落笔。薄壁仍可能受笔刷深度影响。"));
        Category.AddProperty("Channel",AVCPSurfacePainter::StaticClass());
        Category.AddProperty("EraseChannel",AVCPSurfacePainter::StaticClass());
        Category.AddCustomRow(FText::FromString(VCP_LABEL("Swap","交换"))).WholeRowContent()
        [
            SNew(SButton).HAlign(HAlign_Center).Text(FText::FromString(VCP_LABEL("Swap paint and erase channels","交换绘制和擦除通道")))
            .IsEnabled_Lambda([Weak=Actor](){return Weak.IsValid() && Weak->EffectiveChannel(true)!=Weak->Channel;})
            .OnClicked_Lambda([Weak=Actor](){if(Weak.IsValid())Weak->SwapBrushChannels();return FReply::Handled();})
        ];
    }
    void UpdatePanel(){ReadSettings();}
};

class FVCPMaskToolkit final : public FModeToolkit
{
    TSharedPtr<SWidget> Panel;
    TWeakPtr<FSceneBrushDetails> Controls;
public:
    void SwitchTo(AVCPSurfacePainter* Painter){ModeDetailsView->SetObject(Painter);}
    void UpdatePanel(){if(auto P=Controls.Pin())P->UpdatePanel();}
    virtual FName GetToolkitFName() const override{return TEXT("VCPMaskToolkit");}
    virtual FText GetBaseToolkitName() const override{return FText::FromString(VCP_LABEL("Vertex Color Paint","顶点色绘制"));}
    virtual FEdMode* GetEditorMode() const override
    {
        // Slate can query the tab label as the level editor host is being destroyed.
        return IsHosted()?GetEditorModeManager().GetActiveMode(VCPScene::Mode):nullptr;
    }
    virtual TSharedPtr<SWidget> GetInlineContent() const override{return Panel;}
    void Open(const TSharedPtr<IToolkitHost>& Host,AVCPSurfacePainter* Painter,const FText& Error)
    {
        FModeToolkit::Init(Host);
        if(!Painter)
        {
            Panel=SNew(STextBlock).Text(Error).AutoWrapText(true);
            return;
        }
        ModeDetailsView->RegisterInstancedCustomPropertyLayout(AVCPSurfacePainter::StaticClass(),
            FOnGetDetailCustomizationInstance::CreateSP(this,&FVCPMaskToolkit::CreateBrushDetails));
        ModeDetailsView->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([](const FPropertyAndParent& P)
        {
            auto* Class=P.Property.GetOwnerClass();
            return Class==AVCPSurfacePainter::StaticClass() || Class==UMeshPaintingToolProperties::StaticClass() ||
                Class==UBrushBaseProperties::StaticClass() || P.Property.GetOwnerStruct()==TBaseStructure<FLinearColor>::Get();
        }));
        ModeDetailsView->SetIsCustomRowVisibleDelegate(FIsCustomRowVisible::CreateLambda([](FName,FName Category)
        {
            return Category==TEXT("01 Paint") || Category==TEXT("02 Brush") || Category==TEXT("03 Data") || Category==TEXT("04 Material Mixer");
        }));
        ModeDetailsView->SetObject(Painter);
        Panel=SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(8,6)
            [
                SNew(STextBlock).AutoWrapText(true)
                .ColorAndOpacity(FLinearColor(.26f,.80f,.94f))
                .Text_Lambda([]()
                {
                    const auto* A=ActiveScenePainter.Get();
                    if(!A)return FText::GetEmpty();
                    if(GLevelEditorModeTools().IsModeActive(FBuiltinEditorModes::EM_ActorPicker))
                        return FText::FromString(VCP_LABEL("Picking a model | Esc cancels", "选取模型中 · Esc 取消选取"));
                    const bool Erase=FSlateApplication::Get().GetModifierKeys().IsShiftDown();
                    const auto Ch=A->EffectiveChannel(Erase);
                    const TCHAR* Action=Ch==EVCPMaskChannel::A?VCP_LABEL("Restore","还原"):(Erase?VCP_LABEL("Erase","擦除"):VCP_LABEL("Paint","绘制"));
                    const FString Values=FString::Printf(TEXT("%s  [%c]    %.1f cm    %s %.2f    %s %.2f"),Action,TEXT("RGBA")[int(Ch)],A->Radius,
                        VCP_LABEL("Strength","强度"),A->Strength,VCP_LABEL("Falloff","衰减"),A->Falloff);
                    return FText::FromString(Values+TEXT("\n")+A->Status);
                })
            ]
            +SVerticalBox::Slot().AutoHeight().Padding(8,0,8,7)
            [
                SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(VCP_LABEL(
                    "Shift erase   [ ] radius   Ctrl+Z undo   Esc exit","Shift 擦除    [ ] 调半径    Ctrl+Z 撤销    Esc 退出")))
            ]
            +SVerticalBox::Slot().FillHeight(1)[ModeDetailsView.ToSharedRef()];
    }
    TSharedRef<IDetailCustomization> CreateBrushDetails()
    {
        auto Details=MakeShared<FSceneBrushDetails>();
        Controls=Details;
        return Details;
    }
};

class FVCPScenePaintMode : public FEdMode
{
    TUniquePtr<FScopedTransaction> Stroke;
    bool Continue=false;
    FIntPoint LastXY=FIntPoint::ZeroValue;
    bool IsPicking() const {return Owner->IsModeActive(FBuiltinEditorModes::EM_ActorPicker);}
    double NextFlow=0;
    FViewport* StrokeViewport=nullptr;
    FViewport* HoverViewport=nullptr; // Identity only, never dereferenced.
    bool HadPanel=false;
    void DrawAt(FEditorViewportClient* VC,FViewport* VP,int X,int Y,bool Flow=false)
    {
        auto* A=ActiveScenePainter.Get();
        if(!A || A->GetWorld()!=VC->GetWorld())return;
        const bool Erase=VP->KeyState(EKeys::LeftShift)||VP->KeyState(EKeys::RightShift);
        FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(VP,VC->GetScene(),VC->EngineShowFlags).SetRealtimeUpdate(VC->IsRealtime()));
        FSceneView* View=VC->CalcSceneView(&Family);
        if(!View)return;
        const FIntPoint Now(X,Y);
        const int Steps=Continue?FMath::Clamp(FMath::CeilToInt((Now-LastXY).Size()/6.f),1,24):1;
        for(int K=1;K<=Steps;K++)
        {
            const auto P=LastXY+(Now-LastXY)*K/Steps;
            const FViewportCursorLocation Ray(View,VC,P.X,P.Y);
            A->PaintSample(Ray.GetOrigin(),Ray.GetDirection(),Erase,Continue,Flow);
            Continue=true;
        }
        LastXY=Now;
        NextFlow=FPlatformTime::Seconds()+1./15.;
        VC->Invalidate(false,false);
    }
public:
    virtual bool UsesToolkits() const override{return true;}
    virtual void Enter() override
    {
        FEdMode::Enter();
        FText Error;
        Transfers.Rehome(GetWorld());
        auto* Painter=VCPScene::ResolvePainter(GetWorld(),Error);
        HadPanel=Painter!=nullptr;
        ActiveScenePainter=Painter;
        if(Painter)RefreshVisible(GetWorld());
        if(Owner->HasToolkitHost())
        {
            auto Panel=MakeShared<FVCPMaskToolkit>();
            Toolkit=Panel;
            Panel->Open(Owner->GetToolkitHost(),Painter,Error);
        }
    }
    virtual void Exit() override
    {
        HoverViewport=nullptr;
        Stroke.Reset();
        auto* Previous=ActiveScenePainter.Get();
        ActiveScenePainter.Reset();
        if(Previous && Previous->GetWorld()==GetWorld() && Previous->GetRootComponent() &&
           Previous->GetRootComponent()->IsRegistered())RefreshVisible(GetWorld());
        if(Toolkit)FToolkitManager::Get().CloseToolkit(Toolkit.ToSharedRef());
        Toolkit.Reset();
        FEdMode::Exit();
    }
    virtual bool UsesTransformWidget() const override{return false;}
    virtual void Tick(FEditorViewportClient* VC,float DeltaTime) override
    {
        FEdMode::Tick(VC,DeltaTime);
        if(Toolkit)StaticCastSharedPtr<FVCPMaskToolkit>(Toolkit)->UpdatePanel();
        auto* A=ActiveScenePainter.Get();
        if(HadPanel && (!A || A->GetWorld()!=GetWorld() || !Editable(A->GetLevel())))
        {
            Stroke.Reset();
            Continue=false;
            A=nullptr;
            for(auto* P:Controllers(GetWorld()))if(P->bEnabled && Editable(P->GetLevel())){A=P;break;}
            if(A!=ActiveScenePainter.Get())
            {
                ActiveScenePainter=A;
                if(Toolkit)StaticCastSharedPtr<FVCPMaskToolkit>(Toolkit)->SwitchTo(A);
                if(A)RefreshVisible(GetWorld());
            }
        }
        if(!A || !A->bEnableFlow || !Stroke || !VC || !VC->Viewport || VC->Viewport!=StrokeViewport ||
            IsPicking() || !VC->Viewport->KeyState(EKeys::LeftMouseButton) || FPlatformTime::Seconds()<NextFlow)return;
        DrawAt(VC,VC->Viewport,LastXY.X,LastXY.Y,true);
    }
    virtual bool UsesTransformWidget(UE::Widget::EWidgetMode) const override{return false;}
    virtual bool LostFocus(FEditorViewportClient*,FViewport* VP) override
    {
        if(StrokeViewport==VP){Stroke.Reset();Continue=false;}
        if(HoverViewport==VP)HoverViewport=nullptr;
        return false;
    }
    virtual bool MouseLeave(FEditorViewportClient* VC,FViewport* VP) override
    {
        if(HoverViewport==VP){HoverViewport=nullptr;VC->Invalidate(false,false);}
        return false;
    }
    virtual bool GetCursor(EMouseCursor::Type& OutCursor) const override
    {
        // Viewport queries only. Leave the picker and all Slate windows alone.
        const auto* A=ActiveScenePainter.Get();
        if(!HoverViewport || !A || !A->bEnabled || IsPicking())return false;
        OutCursor=EMouseCursor::Crosshairs;
        return true;
    }
    virtual bool InputKey(FEditorViewportClient* VC,FViewport* VP,FKey K,EInputEvent E) override
    {
        // UE dispatches input to both modes, even if the picker handled the press.
        if(IsPicking()){Stroke.Reset();Continue=false;return false;}
        if(K==EKeys::Escape && E==IE_Pressed){Owner->DeactivateMode(VCPScene::Mode);return true;}
        // Leave letter keys (including camera navigation and Ctrl+Z) to the editor.
        if(K!=EKeys::LeftMouseButton && K!=EKeys::LeftBracket && K!=EKeys::RightBracket)return false;
        auto* A=ActiveScenePainter.Get();
        if(!A || !A->bEnabled || VC->GetWorld()!=A->GetWorld() || FLevelUtils::IsLevelLocked(A))return false;
        if(K==EKeys::LeftMouseButton)
        {
            if(E==IE_Released){bool Was=Stroke.IsValid();Stroke.Reset();return Was;}
            if(VP->KeyState(EKeys::LeftAlt)||VP->KeyState(EKeys::RightAlt))return false;
            if(E==IE_Pressed || E==IE_DoubleClick)
            {
                Stroke=MakeUnique<FScopedTransaction>(FText::FromString(VCP_LABEL("Paint stroke","场景遮罩笔触")));
                StrokeViewport=VP;
                HoverViewport=VP;
                Continue=false; LastXY=FIntPoint(VP->GetMouseX(),VP->GetMouseY());
                DrawAt(VC,VP,LastXY.X,LastXY.Y);
            }
            return true;
        }
        if(E!=IE_Pressed || VP->KeyState(EKeys::LeftControl)||VP->KeyState(EKeys::RightControl)
           || VP->KeyState(EKeys::RightMouseButton) || VP->KeyState(EKeys::LeftAlt))return false;
        if(K==EKeys::LeftBracket)A->Radius=FMath::Max(.1f,A->Radius/1.2f);
        else if(K==EKeys::RightBracket)A->Radius=FMath::Min(50000.f,A->Radius*1.2f);
        else return false;
        VC->Invalidate(false,false);
        return true;
    }
    virtual bool MouseMove(FEditorViewportClient* VC,FViewport* VP,int X,int Y) override
    {
        HoverViewport=VP;
        if(IsPicking()){Stroke.Reset();Continue=false;return false;}
        if(Stroke && VP==StrokeViewport && VP->KeyState(EKeys::LeftMouseButton))DrawAt(VC,VP,X,Y);
        else {Stroke.Reset();VC->Invalidate(false,false);}
        return Stroke.IsValid();
    }
    virtual bool CapturedMouseMove(FEditorViewportClient* VC,FViewport* VP,int X,int Y) override{return MouseMove(VC,VP,X,Y);}
    virtual void DrawHUD(FEditorViewportClient* VC,FViewport* VP,const FSceneView* View,FCanvas* Canvas) override
    {
        FEdMode::DrawHUD(VC,VP,View,Canvas);
        auto* A=ActiveScenePainter.Get();
        if(!A || !VC || !VP || !View || !Canvas || Canvas->IsHitTesting() || IsPicking() ||
           HoverViewport!=VP || A->GetWorld()!=VC->GetWorld() || !VP->IsCursorVisible())return;
        const FIntPoint Mouse(VP->GetMouseX(),VP->GetMouseY());
        if(!View->UnscaledViewRect.Contains(Mouse))return;
        const FViewportCursorLocation Ray(View,VC,Mouse.X,Mouse.Y);
        FVector Hit,N,X,Y;
        if(!A->BrushHit(Ray.GetOrigin(),Ray.GetDirection(),Hit,N))return;
        N.FindBestAxisVectors(X,Y);
        const FLinearColor Colors[]={FLinearColor::Red,FLinearColor::Green,FLinearColor::Blue,FLinearColor::White};
        // Radius follows the hit surface in cm. Only the stroke width is in pixels.
        const bool Erase=VP->KeyState(EKeys::LeftShift)||VP->KeyState(EKeys::RightShift);
        const FVCPBrushOverlay Overlay(*View,*Canvas,Hit,X,Y);
        if(A->TipShape!=EVCPShape::Round)
        {
            VCPTips::Frame(*A,N,X,Y);
            if(const auto* Tip=VCPTips::Current(*A))
                FVCPBrushOverlay(*View,*Canvas,Hit,X,Y).Preview(*Tip,A->Radius,A->Falloff,Colors[int(A->EffectiveChannel(Erase))]);
            return;
        }
        Overlay.Ring(A->Radius,1.5f,Colors[int(A->EffectiveChannel(Erase))]);
        const float Inner=A->Radius*(1.f-A->Falloff);
        if(Inner>.01f && A->Falloff>.01f)
            Overlay.Ring(Inner,1.f,FLinearColor::White);
    }
};
void VCPRegisterSceneMode()
{
    if(VCPChinese())
    {
        auto* Class=AVCPSurfacePainter::StaticClass();
        StaticEnum<EVCPMaskChannel>()->SetMetaData(TEXT("DisplayName"),TEXT("A · 还原笔刷"),3);
        StaticEnum<EVCPEraseChannel>()->SetMetaData(TEXT("DisplayName"),TEXT("A · 全通道还原"),3);
        StaticEnum<EVCPEraseChannel>()->SetMetaData(TEXT("DisplayName"),TEXT("跟随绘制通道"),4);
        Class->SetMetaData(TEXT("DisplayName"),TEXT("顶点色绘制"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bEnabled")))Field->SetMetaData(TEXT("DisplayName"),TEXT("启用场景遮罩"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bPreviewMask")))Field->SetMetaData(TEXT("DisplayName"),TEXT("用示例色预览已绘制遮罩"));
        const TCHAR* Shapes[]={TEXT("圆形（无 Alpha）"),TEXT("自定义"),TEXT("云雾")};
        const TCHAR* Sources[]={TEXT("自动"),TEXT("灰度"),TEXT("透明度 A"),TEXT("R"),TEXT("G"),TEXT("B")};
        for(int Index=0;Index<UE_ARRAY_COUNT(Shapes);++Index)
            StaticEnum<EVCPShape>()->SetMetaData(TEXT("DisplayName"),Shapes[Index],Index);
        for(int Index=0;Index<UE_ARRAY_COUNT(Sources);++Index)
            StaticEnum<EVCPSource>()->SetMetaData(TEXT("DisplayName"),Sources[Index],Index);
        if(auto* Field=Class->FindPropertyByName(TEXT("Channel")))Field->SetMetaData(TEXT("DisplayName"),TEXT("绘制通道"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Channel")))Field->SetMetaData(TEXT("ToolTip"),TEXT("R、G、B 覆盖绘制。A 还原笔刷会擦除笔刷范围内的全部遮罩，露出材质原本的效果。"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Radius")))Field->SetMetaData(TEXT("DisplayName"),VCP_LABEL("Radius (cm)","半径（厘米）"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Strength")))Field->SetMetaData(TEXT("DisplayName"),VCP_LABEL("Strength","强度"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Falloff")))Field->SetMetaData(TEXT("DisplayName"),VCP_LABEL("Falloff (0 hard, 1 soft)","衰减（0 硬 · 1 软）"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Falloff")))Field->SetMetaData(TEXT("ToolTip"),TEXT("0 无衰减，1 从中心开始线性衰减。绘制与 Shift 擦除共用。"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bEnableFlow")))Field->SetMetaData(TEXT("DisplayName"),VCP_LABEL("Enable flow","启用笔刷流动"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bOnlyFrontFacingTriangles")))Field->SetMetaData(TEXT("DisplayName"),VCP_LABEL("Ignore back-facing hits","忽略背面命中"));
        if(auto* Field=Class->FindPropertyByName(TEXT("EraseChannel")))Field->SetMetaData(TEXT("DisplayName"),TEXT("擦除通道 · Shift"));
        if(auto* Field=Class->FindPropertyByName(TEXT("EraseChannel")))Field->SetMetaData(TEXT("ToolTip"),TEXT("Shift 可单擦 R、G 或 B，选 A 时同时擦除全部遮罩。默认跟随绘制通道。"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bAcrossMeshes")))Field->SetMetaData(TEXT("DisplayName"),TEXT("允许跨模型拖画"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bSelectedOnly")))Field->SetMetaData(TEXT("DisplayName"),TEXT("仅画选中模型"));
        if(auto* Field=Class->FindPropertyByName(TEXT("bSelectedOnly")))Field->SetMetaData(TEXT("ToolTip"),TEXT("进入绘制后在大纲中选择目标，取消勾选可直接全场景绘制"));
        if(auto* Field=Class->FindPropertyByName(TEXT("FocusModel")))Field->SetMetaData(TEXT("DisplayName"),TEXT("指定模型 · 可选"));
        if(auto* Field=Class->FindPropertyByName(TEXT("FocusModel")))Field->SetMetaData(TEXT("ToolTip"),TEXT("只用于清除指定模型。留空时使用大纲选择。"));
        if(auto* Field=Class->FindPropertyByName(TEXT("Status")))Field->SetMetaData(TEXT("DisplayName"),TEXT("状态"));
        if(auto* Field=Class->FindFunctionByName(TEXT("StartPainting")))Field->SetMetaData(TEXT("DisplayName"),TEXT("01  开始绘制"));
        if(auto* Field=Class->FindFunctionByName(TEXT("StopPainting")))Field->SetMetaData(TEXT("DisplayName"),TEXT("02  结束绘制 · Esc"));
        if(auto* Field=Class->FindFunctionByName(TEXT("UndoStroke")))Field->SetMetaData(TEXT("DisplayName"),TEXT("03  撤回上一笔"));
        if(auto* Field=Class->FindFunctionByName(TEXT("RedoStroke")))Field->SetMetaData(TEXT("DisplayName"),TEXT("04  重做"));
        if(auto* Field=Class->FindFunctionByName(TEXT("RefreshMasks")))Field->SetMetaData(TEXT("DisplayName"),TEXT("刷新材质与锚点"));
        if(auto* Field=Class->FindFunctionByName(TEXT("ClearSelected")))Field->SetMetaData(TEXT("DisplayName"),TEXT("清除指定或选中模型的遮罩"));
        if(auto* Field=Class->FindFunctionByName(TEXT("ConfirmClearAll")))Field->SetMetaData(TEXT("DisplayName"),TEXT("清除全部遮罩"));
        if(auto* Field=Class->FindFunctionByName(TEXT("ConfirmClearAll")))Field->SetMetaData(TEXT("ToolTip"),TEXT("清除本控制器所有模型的 RGBA 遮罩及笔触记录。可用 Ctrl+Z 撤销。"));
    }
    FEditorModeRegistry::Get().RegisterMode<FVCPScenePaintMode>(VCPScene::Mode,
        FText::FromString(VCP_LABEL("Vertex Color Paint","顶点色绘制")),
        FSlateIcon(FAppStyle::GetAppStyleSetName(),"LevelEditor.MeshPaintMode.TexturePaint"),true);
}
void VCPUnregisterSceneMode(){FEditorModeRegistry::Get().UnregisterMode(VCPScene::Mode);}
#endif
void AVCPSurfacePainter::StartPainting()
{
#if WITH_EDITOR
    if(!bEnabled){Status=VCP_LABEL("Enable the mask first.","请先启用场景遮罩");return;}
    if(!IsRunningCommandlet() && GEditor)
    {
        auto& Tools=GLevelEditorModeTools();
        if(!Tools.IsModeActive(VCPScene::Mode))Tools.ActivateMode(VCPScene::Mode);
        else if(auto* Painter=ActiveScenePainter.Get())Painter->RefreshMasks();
    }
    else RefreshMasks();
#endif
}
void AVCPSurfacePainter::StopPainting()
{
#if WITH_EDITOR
    if(ActiveScenePainter.Get()==this && !IsRunningCommandlet() && GEditor)GLevelEditorModeTools().DeactivateMode(VCPScene::Mode);
    if(Picker){Picker->Candidates.Reset();Picker->Accel.Reset();Picker->Gathered=false;}
#endif
}

class FVertexColorPaint : public IModuleInterface
{
    TArray<FCoreRedirect> LegacyRedirects;
    void RegisterLegacyTypes()
    {
        // Only take over script imports when the original module is absent.
        if(FModuleManager::Get().IsModuleLoaded(TEXT("ZZZSurfacePaint")) ||
            FModuleManager::Get().ModuleExists(TEXT("ZZZSurfacePaint")))return;
        using Flags=ECoreRedirectFlags;
        const FString OldPackage=TEXT("/Script/ZZZSurfacePaint");
        const FString NewPackage=TEXT("/Script/VertexColorPaint");
        auto Redirect=[&](Flags Type,const FString& From,const FString& To)->FCoreRedirect&
        {
            return LegacyRedirects.Emplace_GetRef(Type,OldPackage+TEXT(".")+From,NewPackage+TEXT(".")+To);
        };
        Redirect(Flags::Type_Class,TEXT("ZZZSurfacePainter"),TEXT("VCPSurfacePainter"));
        Redirect(Flags::Type_Object,TEXT("Default__ZZZSurfacePainter"),TEXT("Default__VCPSurfacePainter"));
        Redirect(Flags::Type_Struct,TEXT("ZZZMark"),TEXT("VCPMark"));
        Redirect(Flags::Type_Struct,TEXT("ZZZSceneDab"),TEXT("VCPSceneDab"));
        Redirect(Flags::Type_Struct,TEXT("ZZZSceneLayer"),TEXT("VCPSceneLayer"));
        Redirect(Flags::Type_Struct,TEXT("ZZZSceneBinding"),TEXT("VCPSceneBinding"));
        auto Enum=[&](const FString& From,const FString& To,std::initializer_list<const TCHAR*> Entries)
        {
            auto& R=Redirect(Flags::Type_Enum,From,To);
            for(const TCHAR* Entry:Entries)
                R.ValueChanges.Add(From+TEXT("::")+Entry,To+TEXT("::")+Entry);
        };
        Enum(TEXT("EZZZInk"),TEXT("EVCPInk"),{TEXT("Red"),TEXT("Green"),TEXT("Blue"),TEXT("Alpha")});
        Enum(TEXT("EZZZMaskChannel"),TEXT("EVCPMaskChannel"),{TEXT("R"),TEXT("G"),TEXT("B"),TEXT("A")});
        Enum(TEXT("EZZZEraseChannel"),TEXT("EVCPEraseChannel"),{TEXT("R"),TEXT("G"),TEXT("B"),TEXT("A"),TEXT("Follow")});
        LegacyRedirects.Emplace(Flags::Type_Package,OldPackage,NewPackage);
        FCoreRedirects::AddRedirectList(LegacyRedirects,TEXT("VertexColorPaint.LegacyScene"));
    }
public:
    virtual void StartupModule() override
    {
        RegisterLegacyTypes();
#if WITH_EDITOR
        if(!IsRunningCommandlet() && GIsEditor)
        {
            VCPRegisterSceneMode();
            VCPBlend::PrepareThumbnailSlots();
        }
#endif
    }
    virtual void ShutdownModule() override
    {
        if(LegacyRedirects.Num())
        {
            // UE retains redirects with value remaps for the lifetime of the process.
            LegacyRedirects.RemoveAll([](const FCoreRedirect& Entry){return Entry.HasValueChanges();});
            FCoreRedirects::RemoveRedirectList(LegacyRedirects,TEXT("VertexColorPaint.LegacyScene"));
            LegacyRedirects.Reset();
        }
#if WITH_EDITOR
        if(!IsRunningCommandlet() && GIsEditor)
        {
            VCPBlend::Shutdown();
            Transfers.Uninstall();
            VCPUnregisterSceneMode();
        }
#endif
    }
};
IMPLEMENT_MODULE(FVertexColorPaint,VertexColorPaint)



