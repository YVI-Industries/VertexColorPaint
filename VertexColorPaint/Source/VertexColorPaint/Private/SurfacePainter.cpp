#include "SurfacePainter.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"
#include "Modules/ModuleManager.h"
#include "Engine/Engine.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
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
#include "SceneManagement.h"
#include "SceneView.h"
#include "Engine/Engine.h"
#endif

// Use a portable file name for Slate's compiled-in diagnostic locations.
#line 52 "VertexColorPaint/Private/SurfacePainter.cpp"
static bool VCPChinese()
{
    return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName()==TEXT("zh");
}
#define VCP_LABEL(EN, ZH) (VCPChinese() ? TEXT(ZH) : TEXT(EN))

namespace VCPScene
{
    const FName OriginName("VCP_GridOrigin_v3");
    const FName DataName("VCP_SurfaceDabs_v2");
    const FName CountName("VCP_SurfaceCount_v2");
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
    float Count=0;
    UTexture* Tex=nullptr;
    return IsValid(Material) && Material->GetScalarParameterValue(FHashedMaterialParameterInfo(CountName),Count)
        && Material->GetTextureParameterValue(FHashedMaterialParameterInfo(DataName),Tex);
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
        if(!AVCPSurfacePainter::AcceptsMask(Base))continue;
        Overrides[I]=C->OverrideMaterials.IsValidIndex(I)?C->OverrideMaterials[I].Get():nullptr;
        auto* MID=UMaterialInstanceDynamic::Create(Preview?Preview:Base,Owner);
        MID->SetFlags(RF_Transient|RF_DuplicateTransient);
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
            if(Texture)MID->SetTextureParameterValue(DataName,Texture);
            // Retain the existing scalar parameter GUID. Zero means an unpainted material.
            MID->SetVectorParameterValue(OriginName,FLinearColor(Cache->Origin.X,Cache->Origin.Y,Cache->Origin.Z,0.f));
            MID->SetScalarParameterValue(CountName,Cache->Scale);
            if(C->GetMaterial(I)!=MID)C->SetMaterial(I,MID);
        }
}

#if WITH_EDITOR
struct FVCPPicker
{
    TMap<TWeakObjectPtr<UStaticMesh>,TSharedPtr<FVCPSurfaceIndex>> Accel;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> Candidates;
    TWeakObjectPtr<UStaticMeshComponent> First,Previous;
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
            if(Owner->bSelectedOnly && (Owner->FocusModel.IsNull()? !C->GetOwner()->IsSelected():Owner->FocusModel.Get()!=C->GetOwner()))continue;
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
    Status=(VCPChinese()?FString::Printf(TEXT("已画 %d 个模型    显示 %d    历史 %d 点"),PaintLayers.Num(),Shown,Num):FString::Printf(TEXT("Painted %d    Visible %d    Samples %d"),PaintLayers.Num(),Shown,Num));
}
void AVCPSurfacePainter::Rebind(int32 I)
{
    if(!bEnabled || !PaintLayers.IsValidIndex(I))return;
    if(Live.Num()<PaintLayers.Num())Live.SetNum(PaintLayers.Num());
    UMaterialInterface* Preview=nullptr;
#if WITH_EDITOR
    if(bPreviewMask && !GetWorld()->IsGameWorld())
        Preview=LoadObject<UMaterialInterface>(nullptr,TEXT("/VertexColorPaint/M_BrushPreview.M_BrushPreview"));
#endif
    Live[I].Display(PaintLayers[I],this,Preview);
}
void AVCPSurfacePainter::RefreshMasks()
{
    RestoreAll(true);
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
    ParallelFor(Ready.Num(),[&](int32 N)
    {
        const int32 I=Ready[N];
        Live[I].Cache->Apply(PaintLayers[I],false);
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
    if(W && W->GetWorld()==GetWorld() && ++SaveDepth==1)RestoreAll(true);
}
void AVCPSurfacePainter::SavedActors(UWorld* W)
{
    if(W && W->GetWorld()==GetWorld() && SaveDepth>0 && --SaveDepth==0)RefreshMasks();
}
void AVCPSurfacePainter::PreEditUndo(){RestoreAll(true);Super::PreEditUndo();}
void AVCPSurfacePainter::PostEditUndo(){Super::PostEditUndo();if(IsValid(this) && GetWorld())RefreshMasks();}
void AVCPSurfacePainter::PostEditChangeProperty(FPropertyChangedEvent& E)
{
    Super::PostEditChangeProperty(E);
    if(IsValid(this) && !IsTemplate() && GetWorld())
    {
        if(E.GetPropertyName()==GET_MEMBER_NAME_CHECKED(AVCPSurfacePainter,bEnabled) ||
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
    if(!bEnabled || !Picker)return false;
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
    if(!bEnabled || !GetWorld() || SaveDepth>0 || Strength<=0)return false;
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
    int32 I=PaintLayers.IndexOfByPredicate([C](const auto& L){return L.Target.Get()==C;});
    const EVCPMaskChannel Active=EffectiveChannel(Erase);
    const bool Restore=Active==EVCPMaskChannel::A;
    const bool Removing=Erase || Restore;
    const int32 TargetValue=Removing?0:255;
    if(I<0 && TargetValue==0){Picker->Previous.Reset();return false;}
    const bool NewStroke=!ContinueStroke || !Picker->First.IsValid();
    const FVector3f AbsScale=FVector3f(C->GetComponentScale()).GetAbs().ComponentMax(FVector3f(.0001f));
    const FVector3f Metric=AbsScale/AbsScale.GetMax();
    M.Radius=FMath::Max(.1f,Radius)/AbsScale.GetMax();
    M.Ink=static_cast<EVCPInk>(Active);
    M.Weight=FMath::Square(FMath::Clamp(Strength,.0f,1.f))*(Removing?-1:1);
    if(I>=0)
    {
        const auto& L=PaintLayers[I];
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
    if(Restore)
    {
        if(!Live.IsValidIndex(I) || !Live[I].Cache)RefreshMasks();
        bool HitInk=false;
        if(Live.IsValidIndex(I) && Live[I].Cache && Live[I].Target.Get()==C)
        {
            const auto& History=PaintLayers[I].Dabs;
            Live[I].Cache->Stamp(Sample,History.Num()?&History.Last().Mark:nullptr,&HitInk);
        }
        if(!HitInk){Picker->Previous.Reset();return false;}
    }
    Modify();
    if(NewStroke){++StrokeId;Picker->First=C;}
    Picker->Previous=C;
    Redo.Reset();
    if(I<0)
    {
        I=PaintLayers.AddDefaulted();
        PaintLayers[I].Target=C;
        PaintLayers[I].Mesh=C->GetStaticMesh();
        PaintLayers[I].Hash=Hash;
        auto& Changed=PaintLayers[I].Mesh->GetOnMeshChanged();
        if(!Changed.IsBoundToObject(this))Changed.AddUObject(this,&AVCPSurfacePainter::GeometryChanged);
    }
    Sample.Stroke=StrokeId;
    PaintLayers[I].Dabs.Add(Sample);
    Rebind(I);
    Stats();
    return true;
}
#endif

void AVCPSurfacePainter::UndoStroke()
{
#if WITH_EDITOR
    int32 Latest=0;
    for(auto& L:PaintLayers)if(L.Dabs.Num())Latest=FMath::Max(Latest,L.Dabs.Last().Stroke);
    if(!Latest)return;
    FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Undo stroke","撤回场景遮罩笔触")));
    Modify();
    for(int I=PaintLayers.Num()-1;I>=0;--I)
    {
        auto& L=PaintLayers[I];
        int Start=L.Dabs.Num();
        while(Start && L.Dabs[Start-1].Stroke==Latest)--Start;
        if(Start==L.Dabs.Num())continue;
        auto& Saved=Redo.AddDefaulted_GetRef();
        Saved.Target=L.Target;Saved.Mesh=L.Mesh;Saved.Hash=L.Hash;
        Saved.Dabs.Append(L.Dabs.GetData()+Start,L.Dabs.Num()-Start);
        L.Dabs.SetNum(Start);
        if(!Start)PaintLayers.RemoveAt(I);
    }
    RefreshMasks();
#endif
}
void AVCPSurfacePainter::RedoStroke()
{
#if WITH_EDITOR
    if(Redo.IsEmpty())return;
    FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Redo stroke","重做场景遮罩笔触")));
    Modify();
    const int32 Last=Redo.Last().Dabs[0].Stroke;
    while(Redo.Num() && Redo.Last().Dabs[0].Stroke==Last)
    {
        auto Saved=Redo.Pop();
        auto* L=PaintLayers.FindByPredicate([&](const auto& X){return X.Target==Saved.Target;});
        if(L)L->Dabs.Append(MoveTemp(Saved.Dabs));
        else PaintLayers.Add(MoveTemp(Saved));
    }
    RefreshMasks();
#endif
}
void AVCPSurfacePainter::ClearSelected()
{
#if WITH_EDITOR
    FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Clear selected masks","清除选中模型遮罩")));
    Modify();
    int Removed=PaintLayers.RemoveAll([this](const auto& L)
    {
        auto* C=L.Target.Get();
        return C && (FocusModel.IsNull()? C->GetOwner()->IsSelected():FocusModel.Get()==C->GetOwner());
    });
    if(Removed){Redo.Reset();RefreshMasks();}
    else Status=VCP_LABEL("Pick a painted actor with the eyedropper.","请用指定模型吸管选择已有笔迹的模型");
#endif
}

void AVCPSurfacePainter::ConfirmClearAll()
{
#if WITH_EDITOR
    if(PaintLayers.IsEmpty() && Redo.IsEmpty()){Stats();return;}
    const FText Question=FText::Format(FText::FromString(VCP_LABEL("Clear all masks, strokes and redo history for all {1} meshes on {0}?\nSelection is ignored. Use Ctrl+Z to undo.","确定清除「{0}」下全部 {1} 个模型的 RGBA 遮罩、历史点和重做记录？\n不受当前选择限制。清除后可按 Ctrl+Z 恢复。")),
        FText::FromString(GetActorLabel()),FText::AsNumber(PaintLayers.Num()));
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
        int32 Total=0,Enabled=0;
        for(TActorIterator<AVCPSurfacePainter> It(World,AVCPSurfacePainter::StaticClass(),EActorIteratorFlags::SkipPendingKill);It;++It)
        {
            if(It->bIsEditorPreviewActor)continue;
            ++Total;
            if(It->bEnabled)++Enabled;
            if(!Found || It->bEnabled)Found=*It;
        }
        if(Total>1 && Enabled!=1)
        {
            Error=FText::FromString(VCP_LABEL("Enable exactly one paint controller in this world.","当前场景有多个遮罩控制器，请只启用一个，再重新进入绘制。"));
            return nullptr;
        }
        ULevel* Level=Found?Found->GetLevel():World->PersistentLevel.Get();
        if(!Level || FLevelUtils::IsLevelLocked(Level) || !FLevelUtils::IsLevelVisible(Level))
        {
            Error=FText::FromString(VCP_LABEL("Show and unlock the level containing the paint controller.","请先显示并解锁遮罩控制器所在的关卡，再重新进入绘制。"));
            return nullptr;
        }
        if(Found)return Found;
        FScopedTransaction Transaction(FText::FromString(VCP_LABEL("Create vertex color paint data","创建场景遮罩数据")));
        FActorSpawnParameters Params;
        Params.OverrideLevel=Level;
        Params.ObjectFlags|=RF_Transactional;
        Level->Modify();
        Found=World->SpawnActor<AVCPSurfacePainter>(Params);
        if(Found)
        {
            Found->SetActorLabel(VCP_LABEL("Vertex Color Paint Data","顶点色绘制数据"));
            Found->MarkPackageDirty();
        }
        else Error=FText::FromString(VCP_LABEL("Cannot create paint data. Check the persistent level.","无法创建遮罩数据，请检查持久关卡。"));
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
            return Category==TEXT("01 Paint") || Category==TEXT("02 Brush") || Category==TEXT("03 Data");
        }));
        ModeDetailsView->SetObject(Painter);
        Panel=SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(8,6)
            [
                SNew(STextBlock).AutoWrapText(true)
                .ColorAndOpacity(FLinearColor(.26f,.80f,.94f))
                .Text_Lambda([Weak=TWeakObjectPtr<AVCPSurfacePainter>(Painter)]()
                {
                    const auto* A=Weak.Get();
                    if(!A)return FText::GetEmpty();
                    if(GLevelEditorModeTools().IsModeActive(FBuiltinEditorModes::EM_ActorPicker))
                        return FText::FromString(VCP_LABEL("Picking a model | Esc cancels", "选取模型中 · Esc 取消选取"));
                    const bool Erase=FSlateApplication::Get().GetModifierKeys().IsShiftDown();
                    const auto Ch=A->EffectiveChannel(Erase);
                    const TCHAR* Action=Ch==EVCPMaskChannel::A?VCP_LABEL("Restore","还原"):(Erase?VCP_LABEL("Erase","擦除"):VCP_LABEL("Paint","绘制"));
                    const FString Values=FString::Printf(TEXT("%s  [%c]    %.1f cm    %s %.2f    %s %.2f"),Action,TEXT("RGBA")[int(Ch)],A->Radius,
                        VCP_LABEL("Strength","强度"),A->Strength,VCP_LABEL("Falloff","衰减"),A->Falloff);
                    return FText::FromString(Values+TEXT("\\n")+A->Status);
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
        VC->Invalidate();
    }
public:
    virtual bool UsesToolkits() const override{return true;}
    virtual void Enter() override
    {
        FEdMode::Enter();
        FText Error;
        auto* Painter=VCPScene::ResolvePainter(GetWorld(),Error);
        ActiveScenePainter=Painter;
        if(Painter)Painter->RefreshMasks();
        if(Owner->HasToolkitHost())
        {
            auto Panel=MakeShared<FVCPMaskToolkit>();
            Toolkit=Panel;
            Panel->Open(Owner->GetToolkitHost(),Painter,Error);
        }
    }
    virtual void Exit() override
    {
        Stroke.Reset();
        ActiveScenePainter.Reset();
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
        if(!A || !A->bEnableFlow || !Stroke || !VC || !VC->Viewport || VC->Viewport!=StrokeViewport ||
            IsPicking() || !VC->Viewport->KeyState(EKeys::LeftMouseButton) || FPlatformTime::Seconds()<NextFlow)return;
        DrawAt(VC,VC->Viewport,LastXY.X,LastXY.Y,true);
    }
    virtual bool UsesTransformWidget(UE::Widget::EWidgetMode) const override{return false;}
    virtual bool LostFocus(FEditorViewportClient*,FViewport*) override{Stroke.Reset();return false;}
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
        VC->Invalidate();
        return true;
    }
    virtual bool MouseMove(FEditorViewportClient* VC,FViewport* VP,int X,int Y) override
    {
        if(IsPicking()){Stroke.Reset();Continue=false;return false;}
        if(Stroke && VP->KeyState(EKeys::LeftMouseButton))DrawAt(VC,VP,X,Y);
        else {Stroke.Reset();VC->Invalidate();}
        return Stroke.IsValid();
    }
    virtual bool CapturedMouseMove(FEditorViewportClient* VC,FViewport* VP,int X,int Y) override{return MouseMove(VC,VP,X,Y);}
    virtual void Render(const FSceneView* View,FViewport* VP,FPrimitiveDrawInterface* PDI) override
    {
        auto* A=ActiveScenePainter.Get();
        if(IsPicking() || !A || !VP || !VP->GetClient() || (!VP->HasMouseCapture() && !VP->HasFocus()))return;
        auto* VC=static_cast<FEditorViewportClient*>(VP->GetClient());
        if(A->GetWorld()!=VC->GetWorld())return;
        const FViewportCursorLocation Ray(View,VC,VP->GetMouseX(),VP->GetMouseY());
        FVector Hit,N,X,Y;
        if(!A->BrushHit(Ray.GetOrigin(),Ray.GetDirection(),Hit,N))return;
        N.FindBestAxisVectors(X,Y);
        const FLinearColor Colors[]={FLinearColor::Red,FLinearColor::Green,FLinearColor::Blue,FLinearColor::White};
        DrawCircle(PDI,Hit,X,Y,FLinearColor::Black,A->Radius,64,SDPG_Foreground,3.f);
        const bool Erase=VP->KeyState(EKeys::LeftShift)||VP->KeyState(EKeys::RightShift);
        DrawCircle(PDI,Hit,X,Y,Colors[int(A->EffectiveChannel(Erase))],A->Radius,64,SDPG_Foreground,1.6f);
        const float Inner=A->Radius*(1.f-A->Falloff);
        if(Inner>.01f && A->Falloff>.01f)
            DrawCircle(PDI,Hit,X,Y,FLinearColor::White,Inner,48,SDPG_Foreground,1.f);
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
        if(auto* Field=Class->FindPropertyByName(TEXT("FocusModel")))Field->SetMetaData(TEXT("ToolTip"),TEXT("用吸管指定单个模型来清除，或配合仅画选中模型使用。留空时使用大纲选择。"));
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
    for(TActorIterator<AVCPSurfacePainter> It(GetWorld());It;++It)
        if(*It!=this && It->bEnabled){Status=VCP_LABEL("Enable only one paint controller per world.","同一世界请只启用一个场景控制器");return;}
    if(!IsRunningCommandlet() && GEditor)
    {
        auto& Tools=GLevelEditorModeTools();
        if(!Tools.IsModeActive(VCPScene::Mode))Tools.ActivateMode(VCPScene::Mode);
        else RefreshMasks();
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
public:
    virtual void StartupModule() override
    {
#if WITH_EDITOR
        if(!IsRunningCommandlet() && GIsEditor)
        {
            VCPRegisterSceneMode();
        }
#endif
    }
    virtual void ShutdownModule() override
    {
#if WITH_EDITOR
        if(!IsRunningCommandlet() && GIsEditor)
        {
            VCPUnregisterSceneMode();
        }
#endif
    }
};
IMPLEMENT_MODULE(FVertexColorPaint,VertexColorPaint)



