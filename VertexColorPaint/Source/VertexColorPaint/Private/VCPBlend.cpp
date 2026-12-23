#include "VCPBlend.h"
#if WITH_EDITOR
#include "CoreMinimal.h"
#include "Misc/EngineVersionComparison.h"
#include "Internationalization/Culture.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "VCPBlendGraph.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "ContentBrowserModule.h"
#include "ContentBrowserMenuContexts.h"
#include "IContentBrowserSingleton.h"
#include "FileHelpers.h"
#include "ToolMenus.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "AssetThumbnail.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"
#include "RHI.h"
#include "TextureCompiler.h"

namespace VCPBlend
{
static bool Zh(){return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName()==TEXT("zh");}
#define BLTXT(E,C) (Zh()?TEXT(C):TEXT(E))
static const TCHAR* Role[]={TEXT("B"),TEXT("N"),TEXT("ORM")};
static const TCHAR* Keys[]={TEXT("BaseColorTexture"),TEXT("NormalTexture"),TEXT("MetallicRoughnessTexture")};

static int32 PickSlot(UStaticMesh* Mesh)
{
    TArray<int32> Indices;
    for(int32 I=0;I<Mesh->GetStaticMaterials().Num();++I)
        if(Mesh->GetMaterial(I))Indices.Add(I);
    if(Indices.Num()<2)return Indices.IsEmpty()?INDEX_NONE:Indices[0];
    int32 Choice=INDEX_NONE;
    auto Window=SNew(SWindow).Title(FText::FromString(Mesh->GetName()+BLTXT(" - Select material slot"," · 选择材质槽")))
        .ClientSize(FVector2D(500,280)).SupportsMaximize(false).SupportsMinimize(false);
    TWeakPtr<SWindow> Weak=Window;
    auto List=SNew(SScrollBox);
    TArray<TSharedPtr<FAssetThumbnail>> Thumbnails;
    for(int32 I:Indices)
    {
        FString Label=FString::Printf(TEXT("[%d]  %s     %s"),I,*Mesh->GetStaticMaterials()[I].MaterialSlotName.ToString(),*Mesh->GetMaterial(I)->GetName());
        auto Thumb=MakeShared<FAssetThumbnail>(Mesh->GetMaterial(I),48,48,UThumbnailManager::Get().GetSharedThumbnailPool());
        Thumbnails.Add(Thumb);
        List->AddSlot().Padding(5)[SNew(SButton).OnClicked_Lambda([Weak,I,&Choice]{
            Choice=I;if(auto W=Weak.Pin())W->RequestDestroyWindow();return FReply::Handled();
        })[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(48).HeightOverride(48)[Thumb->MakeThumbnailWidget()]]
            +SHorizontalBox::Slot().Padding(8,0).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Label))]]];
    }
    Window->SetContent(List);
    FSlateApplication::Get().AddModalWindow(Window,nullptr);
    return Choice;
}

static UTexture2D* ReadMap(UMaterialInterface* Mat,int32 J)
{
    UTexture* Tex=nullptr;
    if(Mat->GetTextureParameterValue(FMaterialParameterInfo(FName(Keys[J])),Tex) && Tex)
        return Cast<UTexture2D>(Tex);
    TArray<FMaterialParameterInfo> Params;TArray<FGuid> Guids;
    Mat->GetAllTextureParameterInfo(Params,Guids);
    UTexture2D* Single=nullptr;
    for(const FMaterialParameterInfo& P:Params)
    {
        Tex=nullptr;
        if(Mat->GetTextureParameterValue(P,Tex) && Tex && Tex->GetName().EndsWith(FString(TEXT("_"))+Role[J]))
        {
            if(Single && Single!=Tex)return nullptr;
            Single=Cast<UTexture2D>(Tex);
        }
    }
    return Single;
}

static bool Extract(UObject* Obj,FLayer& Layer,FString& Error)
{
    UMaterialInterface* Mat=Cast<UMaterialInterface>(Obj);
    if(auto* Mesh=Cast<UStaticMesh>(Obj))
    {
        const int32 I=PickSlot(Mesh);
        if(I==INDEX_NONE)
        {
            if(!Mesh->GetStaticMaterials().ContainsByPredicate([](const FStaticMaterial& S){return S.MaterialInterface!=nullptr;}))
                Error=Mesh->GetName()+BLTXT(" has no material."," 没有有效材质。");
            return false;
        }
        Mat=Mesh->GetMaterial(I);
    }
    if(!Mat){Error=BLTXT("Cannot read material.","无法读取材质。");return false;}
    Layer.Name=Mat->GetName();
    Layer.Source=Mat;
    Mat->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Tiling")),Layer.Tiling);
    Layer.Folder=FPackageName::GetLongPackagePath(Mat->GetOutermost()->GetName());
    if(const UMaterial* Parent=Mat->GetMaterial())
    {
        const FString Path=Parent->GetOutermost()->GetName();
        if(Path.StartsWith(TEXT("/Game/Fab/Materials/VT/M_MS_")))Layer.FabVT=true;
        if(Path.StartsWith(TEXT("/Game/Fab/Materials/Standard/M_MS_")))Layer.FabVT=false;
    }
    for(int32 J=0;J<3;++J)
    {
        Layer.Maps[J]=ReadMap(Mat,J);
        if(!Layer.Maps[J])
        {
            Error=Layer.Name+BLTXT(" - Missing or ambiguous texture: "," · 缺少或无法唯一识别贴图 ")+Role[J];
            return false;
        }
    }
    return true;
}

struct FPlan
{
    bool TargetVT=false;
    bool Fallback=false;
    TArray<UTexture2D*> Copies;
    FString Prompt;
    bool Prepare(const TArray<FLayer>& Layers,bool Enabled,FString& Error)
    {
        *this=FPlan{};
        if(Layers.IsEmpty() || Layers.Num()>4)return false;
        // Use Fab's actual parent template; other materials follow the base colour map.
        const bool FirstVT=Layers[0].FabVT.Get(bool(Layers[0].Maps[0]->VirtualTextureStreaming));
        TargetVT=FirstVT && Enabled;
        Fallback=FirstVT && !Enabled;
        FString Details;
        for(const auto& L:Layers)
        {
            for(UTexture2D* T:L.Maps)
            {
                if(bool(T->VirtualTextureStreaming)==TargetVT || Copies.Contains(T))continue;
                if(!T->Source.IsValid() || T->Source.GetNumBlocks()!=1 || T->Source.GetNumLayers()!=1 ||
                   (TargetVT && (!T->Source.AreAllBlocksPowerOfTwo() || T->MipGenSettings==TMGS_NoMipmaps || T->LODGroup==TEXTUREGROUP_ColorLookupTable)) ||
                   (!TargetVT && FMath::Max(T->Source.GetSizeX(),T->Source.GetSizeY())>int32(GetMax2DTextureDimension())))
                {
                    Error=T->GetName()+BLTXT(" cannot safely convert. Check dimensions, source data, mips and UDIM."," 无法安全转换，请检查原图、尺寸、Mip 和 UDIM 分块。");
                    return false;
                }
                Copies.Add(T);
                Details+=TEXT("\n")+T->GetName();
            }
        }
        if(Fallback && Copies.IsEmpty())
            Prompt=BLTXT("VT is unavailable. All input maps are regular. Create a regular blend?","当前工程不支持 VT。所选贴图都是普通贴图，是否创建普通混合材质？");
        if(!Copies.IsEmpty())
        {
            Prompt=Layers[0].Name+(TargetVT?TEXT(" → VT\n"):BLTXT(" → Regular\n"," → 普通贴图\n"));
            if(Fallback)Prompt+=BLTXT("The first layer uses VT but this project currently cannot render VT.\n","第一层使用 VT，当前工程未启用或不支持 VT。\n");
            Prompt+=FString(TargetVT?
                BLTXT("Duplicate %d regular textures and convert the copies to VT?","是否复制 %d 张普通贴图，转成 VT 后使用？"):
                BLTXT("Duplicate %d VT textures and convert the copies to regular textures?","是否复制 %d 张 VT 贴图，转成普通贴图后使用？")).Replace(TEXT("%d"),*FString::FromInt(Copies.Num()));
            Prompt+=Details+TEXT("\n\n")+Layers[0].Folder+TEXT("/BlendTextures\n")+
                BLTXT("Originals and project settings will remain unchanged. No cancels creation.","原贴图和工程设置保持不变。选择“否”取消创建。");
        }
        return true;
    }
};

// Do not publish or save packages until all converted copies and bindings validate.
struct FBatch
{
    TArray<UObject*> Pending;
    bool Published=false;
    ~FBatch()
    {
        if(Published)return;
        for(UObject* Obj:Pending)
        {
            Obj->ClearFlags(RF_Public|RF_Standalone);
            Obj->GetOutermost()->SetDirtyFlag(false);
            Obj->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional|REN_DoNotDirty);
        }
    }
    FString Unique(const FString& Base)
    {
        FString Package,Name;
        FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().CreateUniqueAssetName(Base,TEXT(""),Package,Name);
        return Package;
    }
    template<class T> T* Create(const FString& Path,T* Source=nullptr)
    {
        auto* Pkg=CreatePackage(*Path);
        FName Name(*FPackageName::GetLongPackageAssetName(Path));
        T* Created=Source?DuplicateObject<T>(Source,Pkg,Name):NewObject<T>(Pkg,Name,RF_Transactional);
        Created->SetFlags(RF_Public|RF_Standalone|RF_Transactional);
        Pending.Add(Created);
        return Created;
    }
    bool Save()
    {
        TArray<UPackage*> Packages;
        for(UObject* Obj:Pending)
        {
            FAssetRegistryModule::AssetCreated(Obj);
            Obj->MarkPackageDirty();
            Packages.Add(Obj->GetOutermost());
        }
        Published=true;
        return UEditorLoadingAndSavingUtils::SavePackages(Packages,false);
    }
};

static void CopyControls(const FLayer& Layer,int32 I,UMaterialInstanceConstant* MI)
{
    MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Parameter(I,3)),Layer.Tiling);
    if(!Layer.Source)return;
    for(const TCHAR* Key:{TEXT("Brightness"),TEXT("Contrast"),TEXT("Saturation"),TEXT("AO Strength"),TEXT("Specular"),TEXT("Normal Intensity"),TEXT("Min Roughness"),TEXT("Max Roughness")})
    {
        float Val=0;
        if(Layer.Source->GetScalarParameterValue(FMaterialParameterInfo(FName(Key)),Val))
            MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Setting(I,Key)),Val);
    }
    FLinearColor Tint;
    if(Layer.Source->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BaseColor Tint")),Tint))
        MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Setting(I,TEXT("BaseColor Tint"))),Tint);
    bool AO=false,DefaultAO=false;
    FGuid Guid;
    const FName Key=Setting(I,TEXT("Enable Material AO"));
    if(Layer.Source->GetStaticSwitchParameterValue(FMaterialParameterInfo(TEXT("Enable Material AO")),AO,Guid) &&
       MI->GetStaticSwitchParameterValue(FMaterialParameterInfo(Key),DefaultAO,Guid) && DefaultAO!=AO)
        MEL::SetMaterialInstanceStaticSwitchParameterValue(MI,Key,AO);
}

static UMaterialInstanceConstant* Generate(TArray<FLayer> Layers,const FPlan& Plan,FString& Error)
{
    const bool VT=Plan.TargetVT;
    FString ParentPath=VT?TEXT("/Game/Fab/Materials/VT/M_MS_SurfaceBlend_VT"):TEXT("/Game/Fab/Materials/Standard/M_MS_SurfaceBlend");
    const FString Folder=Layers[0].Folder;
    if(!Folder.StartsWith(TEXT("/Game/")) && Folder!=TEXT("/Game"))
    { Error=BLTXT("First material must be in project Content.","首个材质需要保存在工程 Content 中。");return nullptr; }
    auto LoadMaster=[](const FString& Path)->UMaterial*
    {
        const FString ObjectPath=Path+TEXT(".")+FPackageName::GetLongPackageAssetName(Path);
        if(!FPackageName::DoesPackageExist(Path))return FindObject<UMaterial>(nullptr,*ObjectPath);
        return LoadObject<UMaterial>(nullptr,*ObjectPath);
    };
    UMaterial* Master=LoadMaster(ParentPath);
    float Brightness=0;
    if(Master && !Master->GetScalarParameterValue(FMaterialParameterInfo(Setting(0,TEXT("Brightness"))),Brightness))
    {
        // Never replace an artist's edited master or a 0.2.0 graph.
        ParentPath+=TEXT("_Layers");
        Master=LoadMaster(ParentPath);
    }
    UMaterial* Fab=nullptr;
    if(!Master)
    {
        if(FPackageName::DoesPackageExist(ParentPath))
        {Error=ParentPath+BLTXT(" is occupied."," 路径已被其他资源占用。");return nullptr;}
        const FString Template=VT?TEXT("/Materials/VT/M_MS_Base_VT"):TEXT("/Materials/Standard/M_MS_Base");
        Fab=LoadMaster(TEXT("/Game/Fab")+Template);
        if(!Fab && FPackageName::MountPointExists(TEXT("/Fab/")))Fab=LoadMaster(TEXT("/Fab")+Template);
        if(!Fab){Error=BLTXT("Missing Fab master. Import a Fab surface first. ","缺少 Fab 母材质，请先导入 Fab 资产。 ")+Template;return nullptr;}
    }
    else
    {
        for(int32 I=0;I<4;++I)
            for(int32 J=0;J<3;++J)
            {
                UTexture* T=nullptr;
                if(!Master->GetTextureParameterValue(FMaterialParameterInfo(Parameter(I,J)),T) || !T || bool(T->VirtualTextureStreaming)!=VT)
                {
                    Error=ParentPath+BLTXT(" lacks a compatible parameter: "," 缺少匹配的贴图参数 ")+Parameter(I,J).ToString();
                    return nullptr;
                }
            }
    }
    auto* Mask=LoadObject<UMaterialFunctionInterface>(nullptr,TEXT("/VertexColorPaint/MF_SurfaceMask.MF_SurfaceMask"));
    if(!Mask){Error=TEXT("MF_SurfaceMask");return nullptr;}
    FBatch Batch;
    TMap<UTexture2D*,UTexture2D*> Replaced;
    for(UTexture2D* Original:Plan.Copies)
    {
        FString Path=Batch.Unique(Folder/TEXT("BlendTextures")/(Original->GetName()+(VT?TEXT("_VT"):TEXT("_Regular"))));
        UTexture2D* Copy=Batch.Create<UTexture2D>(Path,Original);
        Copy->PreEditChange(nullptr);
        Copy->VirtualTextureStreaming=VT;
        FPropertyChangedEvent E(UTexture::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UTexture,VirtualTextureStreaming)));
        Copy->PostEditChangeProperty(E);
        TArray<UTexture*> Wait{Copy};
        FTextureCompilingManager::Get().FinishCompilation(Wait);
        if(bool(Copy->VirtualTextureStreaming)!=VT || Copy->IsCurrentlyVirtualTextured()!=VT)
        { Error=Original->GetName()+BLTXT(" conversion failed."," 转换失败。");return nullptr; }
        Replaced.Add(Original,Copy);
    }
    for(auto& L:Layers)
        for(UTexture2D*& T:L.Maps)
            if(auto** New=Replaced.Find(T))T=*New;
    if(!Master)
    {
        Master=Batch.Create<UMaterial>(ParentPath);
        FGraph Graph{Master};
        if(!Graph.Build(Fab,Mask)){Error=BLTXT("Material connection failed.","混合材质连线失败。");return nullptr;}
    }
    FString Name=Layers[0].Name;
    if(!Name.StartsWith(TEXT("MI_")))Name=TEXT("MI_")+Name;
    auto* MI=Batch.Create<UMaterialInstanceConstant>(Batch.Unique(Folder/(Name+TEXT("_Blend"))));
    MI->SetParentEditorOnly(Master);
    for(int32 I=0;I<4;++I)
    {
        const FLayer& L=Layers.IsValidIndex(I)?Layers[I]:Layers[0];
        CopyControls(L,I,MI);
        for(int32 J=0;J<3;++J)
        {
            FName Key=Parameter(I,J);
            MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Key),L.Maps[J]);
        }
    }
    MEL::UpdateMaterialInstance(MI);
    for(int32 I=0;I<4;++I)
        for(int32 J=0;J<3;++J)
        {
            UTexture* Actual=nullptr;
            if(!MI->GetTextureParameterValue(FMaterialParameterInfo(Parameter(I,J)),Actual) ||
               Actual!=Layers[Layers.IsValidIndex(I)?I:0].Maps[J])
            {Error=BLTXT("Texture binding failed: ","贴图绑定失败 ")+Parameter(I,J).ToString();return nullptr;}
        }
    if(!Batch.Save()){Error=BLTXT("Some new assets could not be saved. Check permissions.","部分新资产未保存，请检查写入权限。");return nullptr;}
    return MI;
}

static bool Supported(const FAssetData& A)
{
    return A.AssetClassPath==UMaterialInstanceConstant::StaticClass()->GetClassPathName() ||
           A.AssetClassPath==UMaterial::StaticClass()->GetClassPathName() ||
           A.AssetClassPath==UStaticMesh::StaticClass()->GetClassPathName();
}

// Content Browser selection is a set. Only append a single unambiguous addition.
struct FOrder
{
    TArray<FName> KeysInOrder;
    bool Known=true;
    void Update(const TArray<FAssetData>& Assets)
    {
        if(Assets.Num()<=1){KeysInOrder.Reset();Known=true;}
        else if(!Known)return;
        KeysInOrder.RemoveAll([&](FName Path){return !Assets.ContainsByPredicate([&](const FAssetData& A){return A.PackageName==Path;});});
        if(Assets.Num()-KeysInOrder.Num()>1 || Assets.Num()>128){KeysInOrder.Reset();Known=false;return;}
        for(const FAssetData& A:Assets)KeysInOrder.AddUnique(A.PackageName);
    }
    bool Resolve(const TArray<FAssetData>& Assets,TArray<FAssetData>& Out)const
    {
        Out.Reset();
        if(Assets.Num()==1){Out=Assets;return true;}
        if(!Known||KeysInOrder.Num()!=Assets.Num())return false;
        for(FName Path:KeysInOrder)
        {
            const auto* A=Assets.FindByPredicate([&](const FAssetData& Item){return Item.PackageName==Path;});
            if(!A)return false;
            Out.Add(*A);
        }
        return !Out.IsEmpty();
    }
};
static FOrder Order;
static FDelegateHandle Selection,Icons,InvalidateSnapshot,ModuleChanges;
bool IsEnabled(){return Selection.IsValid();}
bool NeedsReselection(){return IsEnabled() && !Order.Known;}

// Content Browser constructs the overlay slots once per row. Keep empty slots
// inert and update only when selection changes, never on a Slate cursor query.
struct FNumberSlot
{
    FName Id;
    TWeakPtr<SBox> Box;
    int32 Last=INDEX_NONE;
    void Update()
    {
        const int32 Index=IsEnabled()?Order.KeysInOrder.IndexOfByKey(Id):INDEX_NONE;
        auto Widget=Box.Pin();
        if(!Widget || Index==Last)return;
        Last=Index;
        if(Index==INDEX_NONE)
        {
            Widget->SetVisibility(EVisibility::Collapsed);
            Widget->SetContent(SNullWidget::NullWidget);
            return;
        }
        Widget->SetContent(SNew(SBorder)
            .BorderImage(FAppStyle::GetBrush("WhiteBrush"))
            .BorderBackgroundColor(Index>=4?FLinearColor::Red:FLinearColor(1,.48f,.008f))
            .Padding(FMargin(5,1))
            [SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",11))
            .ColorAndOpacity(FLinearColor::Black).Text(FText::AsNumber(Index+1))]);
        Widget->SetVisibility(EVisibility::HitTestInvisible);
    }
};
static TArray<FNumberSlot> Slots;
static void PruneSlots()
{
    Slots.RemoveAllSwap([](const FNumberSlot& Item){return !Item.Box.IsValid();});
}
static void UpdateSlots()
{
    PruneSlots();
    for(auto& Slot:Slots)Slot.Update();
}
static void Changed(const TArray<FAssetData>& Assets,bool)
{
    Order.Update(Assets);
    UpdateSlots();
}
static TSharedRef<SWidget> Badge(const FAssetData& Asset)
{
    if(!Supported(Asset))return SNullWidget::NullWidget;
    if(Slots.Num()%128==0)PruneSlots();
    auto Box=SNew(SBox).Visibility(EVisibility::Collapsed);
    Slots.Add_GetRef(FNumberSlot{Asset.PackageName,Box}).Update();
    return Box;
}

// An existing 0.2.0 instance stores all four sets of maps and tiling, but
// doesn't retain the source material instances. Preserve exactly what it has.
static bool ReadLegacyLayers(UMaterialInstanceConstant* Old,TArray<FLayer>& Layers)
{
    if(!Old)return false;
    float Existing=0;
    if(Old->GetScalarParameterValue(FMaterialParameterInfo(Setting(0,TEXT("Brightness"))),Existing))return false;
    TArray<FLayer> Found;
    for(int32 I=0;I<4;++I)
    {
        FLayer& L=Found.AddDefaulted_GetRef();
        L.Folder=FPackageName::GetLongPackagePath(Old->GetOutermost()->GetName());
        L.Name=Old->GetName()+TEXT("_Editable");
        if(!Old->GetScalarParameterValue(FMaterialParameterInfo(Parameter(I,3)),L.Tiling))return false;
        for(int32 J=0;J<3;++J)
        {
            UTexture* Map=nullptr;
            if(!Old->GetTextureParameterValue(FMaterialParameterInfo(Parameter(I,J)),Map))return false;
            L.Maps[J]=Cast<UTexture2D>(Map);
            if(!L.Maps[J])return false;
        }
    }
    Layers=MoveTemp(Found);
    return true;
}

static void Start(const TArray<FAssetData>& Assets)
{
    if(!IsEnabled())return;
    TArray<FAssetData> Sorted;
    auto Alert=[](const FString& Msg){if(!Msg.IsEmpty())FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Msg));};
    if(!Order.Resolve(Assets,Sorted))
    {
        Alert(BLTXT("Click the first asset, then Ctrl-click each overlay in order.","当前选择无法确认顺序。请先单击底层，再按住 Ctrl 逐一选择 R、G、B。"));
        return;
    }
    FString Error;
    TArray<FLayer> Layers;
    TArray<TStrongObjectPtr<UObject>> Keep;
    for(const FAssetData& A:Sorted)
    {
        Keep.Emplace(A.GetAsset());
        if(Sorted.Num()==1 && ReadLegacyLayers(Cast<UMaterialInstanceConstant>(Keep.Last().Get()),Layers))break;
        if(!Extract(Keep.Last().Get(),Layers.AddDefaulted_GetRef(),Error)){Alert(Error);return;}
    }
    FPlan Plan;
    if(!Plan.Prepare(Layers,UTexture::IsVirtualTexturingEnabled(),Error)){Alert(Error);return;}
    if(!Plan.Prompt.IsEmpty() && FMessageDialog::Open(EAppMsgType::YesNo,EAppReturnType::No,FText::FromString(Plan.Prompt))!=EAppReturnType::Yes)return;
    auto* Result=Generate(Layers,Plan,Error);
    if(!Result){Alert(Error);return;}
    TArray<FAssetData> Targets{FAssetData(Result)};
    FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().SyncBrowserToAssets(Targets);
}
static void Menus()
{
    FToolMenuOwnerScoped Owner(TEXT("VCPBlendTools"));
    // Insert after the inherited material action on the concrete class menus.
    // A mixed selection only has a common asset menu.
    for(const TCHAR* MenuName : {TEXT("ContentBrowser.AssetContextMenu"),TEXT("ContentBrowser.AssetContextMenu.Material"),TEXT("ContentBrowser.AssetContextMenu.MaterialInstanceConstant")})
    {
    auto* Menu=UToolMenus::Get()->ExtendMenu(MenuName);
    const bool Specific=FString(MenuName)!=TEXT("ContentBrowser.AssetContextMenu");
    Menu->FindOrAddSection("GetAssetActions").AddDynamicEntry(Specific?"VCPBlendMaterial":"VCPBlendSelection",FNewToolMenuSectionDelegate::CreateLambda([Specific](FToolMenuSection& Section)
    {
        const auto* Context=Section.FindContext<UContentBrowserAssetContextMenuContext>();
        if(!Context || Context->SelectedAssets.IsEmpty())return;
        const auto& Assets=Context->SelectedAssets;
        for(const auto& A:Assets)if(!Supported(A))return;
        const bool UniformMaterial=Assets[0].AssetClassPath!=UStaticMesh::StaticClass()->GetClassPathName() &&
            !Assets.ContainsByPredicate([&](const FAssetData& A){return A.AssetClassPath!=Assets[0].AssetClassPath;});
        if(Specific!=UniformMaterial)return;
        bool Valid=Assets.Num()<=4;
        FString Hint=Valid?BLTXT("Ctrl-click in sequence: Base, R, G, B. Convert mismatched textures on copies only.","依次选择底层、R、G、B。贴图类型不匹配时可转换副本。"):BLTXT("Choose at most four assets.","最多选择四个资产。");
        TArray<FAssetData> Sorted;
        if(Valid && Order.Resolve(Assets,Sorted))for(int32 I=0;I<Sorted.Num();++I)
            Hint+=FString::Printf(TEXT("\n%d  %s"),I+1,*Sorted[I].AssetName.ToString());
        FToolMenuEntry Entry=FToolMenuEntry::InitMenuEntry("VCPCreateBlend",FText::FromString(BLTXT("Create Blend Material","创建混合材质")),FText::FromString(Hint),FSlateIcon(FAppStyle::GetAppStyleSetName(),"ClassIcon.MaterialInstanceConstant"),
            FUIAction(FExecuteAction::CreateLambda([Selected=Assets](){Start(Selected);}),FCanExecuteAction::CreateLambda([Valid]{return Valid && IsEnabled();})));
        if(Specific)
            Entry.InsertPosition=FToolMenuInsert("Material_NewMIC",EToolMenuInsertType::After);
        Section.AddEntry(Entry);
    }));
    }
}
// UE constructs the extra-icon area only when the row is created. Its private
// widget tree isn't always traversable (notably in the drawer). Never rebuild
// browser lists or steal hover. An empty slot has no input or selection hooks.
static void RegisterSlots(FContentBrowserModule& CB)
{
    if(!Icons.IsValid())
        Icons=CB.AddAssetViewExtraStateGenerator(FAssetViewExtraStateGenerator(
            FOnGenerateAssetViewExtraStateIndicators::CreateStatic(&Badge),FOnGenerateAssetViewExtraStateIndicators()));
}
void PrepareThumbnailSlots()
{
    if(ModuleChanges.IsValid())return;
    ModuleChanges=FModuleManager::Get().OnModulesChanged().AddLambda([](FName Name,EModuleChangeReason Reason)
    {
        if(Name!=TEXT("ContentBrowser"))return;
        if(Reason==EModuleChangeReason::ModuleLoaded)
        {
            if(auto* CB=FModuleManager::GetModulePtr<FContentBrowserModule>(Name))RegisterSlots(*CB);
        }
        else if(Reason==EModuleChangeReason::ModuleUnloaded)
        {
            Selection.Reset();
            Icons.Reset();
            InvalidateSnapshot.Reset();
            Order=FOrder{};
            Slots.Reset();
        }
    });
    if(auto* CB=FModuleManager::GetModulePtr<FContentBrowserModule>("ContentBrowser"))RegisterSlots(*CB);
}

void SetEnabled(bool bEnable)
{
    if(bEnable==IsEnabled())return;
    if(bEnable)
    {
        auto& CB=FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
        RegisterSlots(CB);
        CB.GetOnAssetSelectionChanged().Remove(InvalidateSnapshot);
        InvalidateSnapshot.Reset();
        if(Order.KeysInOrder.IsEmpty())
        {
            TArray<FAssetData> Current;
#if !UE_VERSION_OLDER_THAN(5,8,0)
            // Asking the primary browser can switch its active source away from Fab.
            CB.Get().GetAllSelectedAssets(Current);
#else
            CB.Get().GetSelectedAssets(Current);
#endif
            Order=FOrder{};
            Order.Update(Current);
        }
        Selection=CB.GetOnAssetSelectionChanged().AddStatic(&Changed);
        Menus();
    }
    else
    {
        if(auto* CB=FModuleManager::GetModulePtr<FContentBrowserModule>("ContentBrowser"))
        {
            CB->GetOnAssetSelectionChanged().Remove(Selection);
            // Forget the snapshot on the first real change while off. Never
            // record new clicks or infer their order from UE's unordered set.
            if(!Order.KeysInOrder.IsEmpty() && !IsEngineExitRequested())
                InvalidateSnapshot=CB->GetOnAssetSelectionChanged().AddLambda([](const TArray<FAssetData>& Assets,bool)
                {
                    TArray<FAssetData> Sorted;
                    if(Assets.Num()==Order.KeysInOrder.Num() && Order.Resolve(Assets,Sorted) &&
                       (Assets.Num()!=1 || Assets[0].PackageName==Order.KeysInOrder[0]))return;
                    Order=FOrder{};
                    if(auto* Browser=FModuleManager::GetModulePtr<FContentBrowserModule>("ContentBrowser"))
                        Browser->GetOnAssetSelectionChanged().Remove(InvalidateSnapshot);
                    InvalidateSnapshot.Reset();
                });
        }
        Selection.Reset();
        UToolMenus::UnregisterOwner(TEXT("VCPBlendTools"));
    }
    UpdateSlots();
}
void Shutdown()
{
    FModuleManager::Get().OnModulesChanged().Remove(ModuleChanges);
    ModuleChanges.Reset();
    SetEnabled(false);
    if(auto* CB=FModuleManager::GetModulePtr<FContentBrowserModule>("ContentBrowser"))
    {
        CB->GetOnAssetSelectionChanged().Remove(InvalidateSnapshot);
        CB->RemoveAssetViewExtraStateGenerator(Icons);
    }
    InvalidateSnapshot.Reset();
    Icons.Reset();
    Slots.Reset();
    Order=FOrder{};
}
#undef BLTXT
}
#endif
