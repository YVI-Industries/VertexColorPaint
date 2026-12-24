#pragma once
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Application/SlateApplication.h"
#include "IDetailGroup.h"
#include "Misc/Base64.h"
#include "Misc/FeedbackContext.h"
#include "ScopedTransaction.h"
#include "Widgets/Layout/SBox.h"

#line 20 "VertexColorPaint/Private/TipPanel.h"
namespace VCPTips
{
struct FLibrary
{
    TArray<FVCPBrushPreset> Entries;
    TArray<TStrongObjectPtr<UTexture2D>> Icons;
    TArray<TSharedPtr<FSlateBrush>> Brushes;
    TWeakObjectPtr<AVCPSurfacePainter> Actor;
    TFunction<void()> Refresh;
    const TCHAR* Section=TEXT("VertexColorPaint.PersonalBrushes");
    FLibrary()
    {
        TArray<FString> Lines;
        GConfig->GetArray(Section,TEXT("Preset"),Lines,GEditorPerProjectIni);
        for(const FString& Line:Lines)
        {
            FVCPBrushPreset P;
            if(FVCPBrushPreset::StaticStruct()->ImportText(*Line,&P,nullptr,PPF_None,GWarn,TEXT("Preset")))
            {
                if(!P.Thumbnail.IsEmpty())FBase64::Decode(P.Thumbnail,P.Icon);
                P.Thumbnail.Reset();
                Entries.Add(MoveTemp(P));
            }
        }
    }
    void Save()
    {
        TArray<FString> Lines;
        for(auto P:Entries)
        {
            if(P.Icon.Num()==4096)
            {
                P.Thumbnail=FBase64::Encode(P.Icon);
                P.Icon.Reset();
            }
            FString Line;
            FVCPBrushPreset::StaticStruct()->ExportText(Line,&P,nullptr,nullptr,PPF_None,nullptr);
            Lines.Add(Line);
        }
        GConfig->RemoveKey(Section,TEXT("Preset"),GEditorPerProjectIni);
        if(!Lines.IsEmpty())GConfig->SetArray(Section,TEXT("Preset"),Lines,GEditorPerProjectIni);
        GConfig->Flush(false,GEditorPerProjectIni);
    }
    const FSlateBrush* Icon(const FVCPBrushPreset& P)
    {
        const int S=P.Icon.Num()==4096?64:32;
        if(P.Icon.Num()!=S*S)return nullptr;
        auto* T=UTexture2D::CreateTransient(S,S,PF_B8G8R8A8);
        if(!T)return nullptr;
        Icons.Emplace(T);
        auto& Bulk=T->GetPlatformData()->Mips[0].BulkData;
        auto* Data=static_cast<FColor*>(Bulk.Lock(LOCK_READ_WRITE));
        for(uint8 V:P.Icon)*Data++=FColor(V,V,V);
        Bulk.Unlock();
        T->UpdateResource();
        TSharedPtr<FSlateBrush> B=MakeShared<FSlateBrush>();
        B->SetResourceObject(T);
        B->DrawAs=ESlateBrushDrawType::Image;
        Brushes.Add(B);
        return B.Get();
    }
    static bool Snapshot(AVCPSurfacePainter& A,FVCPBrushPreset& P)
    {
        const auto* Tip=Current(A);
        if(!Tip && A.TipShape!=EVCPShape::Round)return false;
        P=Capture(A);
        if(!Tip || P.Shape!=EVCPShape::Custom)P.Texture.Reset();
        const float Radians=FMath::DegreesToRadians(P.Angle);
        float S,C; FMath::SinCos(&S,&C,Radians);
        for(int Y=0;Y<64;Y++)for(int X=0;X<64;X++)
        {
            const float Fit=Tip?FMath::Max(1.f,FMath::Abs(S)+FMath::Abs(C)):1.f;
            float U=(X-31.5f)*Fit/32.f,V=(Y-31.5f)*Fit/32.f;
            float B=(U*C+V*S)/FMath::Min(1.f,P.Aspect);
            float D=(V*C-U*S)*FMath::Max(1.f,P.Aspect);
            float Dist=Tip?FMath::Max(FMath::Abs(B),FMath::Abs(D)):FMath::Sqrt(U*U+V*V);
            float W=Dist>1?0:Tip?Tip->Sample(B,D):1.f;
            if(P.Falloff>0)W*=FMath::Clamp((1-Dist)/P.Falloff,0.f,1.f);
            P.Icon.Add(uint8(FMath::Clamp(W*P.Strength*P.Strength,0.f,1.f)*255));
        }
        return true;
    }
};
inline FString ActivePreset;
inline bool MatchesActive(const AVCPSurfacePainter& A,const FVCPBrushPreset& P)
{
    if(ActivePreset!=P.Label || P.Shape!=A.TipShape || P.Strength!=A.Strength ||
        P.Falloff!=A.Falloff || P.Radius!=A.Radius || P.Flow!=A.bEnableFlow)return false;
    return P.Shape==EVCPShape::Round || (P.Angle==A.TipAngle && P.Aspect==A.TipAspect && Match(P,Capture(A)));
}
inline void Choose(TSharedRef<FLibrary> Lib,int I)
{
    if(!Lib->Actor.IsValid() || !Lib->Entries.IsValidIndex(I))return;
    FScopedTransaction Tx(FText::FromString(VCP_LABEL("Apply brush","应用笔刷")));
    if(Apply(*Lib->Actor,Lib->Entries[I]))ActivePreset=Lib->Entries[I].Label;
}
inline bool Taken(const FLibrary& Lib,const FString& Label)
{
    return Label.IsEmpty() || Lib.Entries.ContainsByPredicate([&](const auto& Entry){return Entry.Label==Label;});
}
inline FReply Menu(TSharedRef<FLibrary> Lib,int I,const FPointerEvent& Event)
{
    if(Event.GetEffectingButton()!=EKeys::RightMouseButton || !Lib->Entries.IsValidIndex(I))return FReply::Unhandled();
    FMenuBuilder Options(true,nullptr);
    auto Add=[&](const TCHAR* Label,TFunction<void()> Run)
    {
        Options.AddMenuEntry(FText::FromString(Label),FText::GetEmpty(),FSlateIcon(),
            FUIAction(FExecuteAction::CreateLambda([Lib,I,Run](){
                if(Lib->Actor.IsValid() && Lib->Entries.IsValidIndex(I))Run();
            })));
    };
    Add(VCP_LABEL("Apply","应用预设"),[Lib,I](){Choose(Lib,I);});
    Add(VCP_LABEL("Overwrite with current brush","使用当前设置覆盖"),[Lib,I](){
        FVCPBrushPreset P;
        if(!FLibrary::Snapshot(*Lib->Actor,P))return;
        ActivePreset=P.Label=Lib->Entries[I].Label;
        Lib->Entries[I]=MoveTemp(P);Lib->Save();Lib->Refresh();
    });
    Options.AddWidget(SNew(SEditableTextBox).Text(FText::FromString(Lib->Entries[I].Label))
        .SelectAllTextWhenFocused(true)
        .OnTextCommitted_Lambda([Lib,I](const FText& Text,ETextCommit::Type How){
            if(How!=ETextCommit::OnEnter || !Lib->Entries.IsValidIndex(I))return;
            FString Label=Text.ToString().TrimStartAndEnd();
            if(Taken(*Lib,Label))return;
            if(ActivePreset==Lib->Entries[I].Label)ActivePreset=Label;
            Lib->Entries[I].Label=Label; Lib->Save();Lib->Refresh();
            FSlateApplication::Get().DismissAllMenus();
        }),FText::FromString(VCP_LABEL("Rename (Enter)","重命名（回车）")));
    Add(VCP_LABEL("Duplicate","复制预设"),[Lib,I](){
        auto P=Lib->Entries[I];int Number=2;
        do{P.Label=Lib->Entries[I].Label+FString::Printf(TEXT(" %d"),Number++);}while(Taken(*Lib,P.Label));
        Lib->Entries.Add(MoveTemp(P));Lib->Save();Lib->Refresh();
    });
    Options.AddMenuSeparator();
    Add(VCP_LABEL("Delete","删除预设"),[Lib,I](){
        if(ActivePreset==Lib->Entries[I].Label)ActivePreset.Reset();
        Lib->Entries.RemoveAt(I);Lib->Save();Lib->Refresh();
    });
    if(const auto* Path=Event.GetEventPath())
        FSlateApplication::Get().PushMenu(Path->GetLastWidget(),*Path,Options.MakeWidget(),
            Event.GetScreenSpacePosition(),FPopupTransitionEffect::ContextMenu);
    return FReply::Handled();
}

inline void Panel(IDetailLayoutBuilder& Layout,IDetailCategoryBuilder& Category,TWeakObjectPtr<AVCPSurfacePainter> Actor)
{
    auto Lib=MakeShared<FLibrary>();
    Lib->Actor=Actor;
    Lib->Refresh=[Weak=TWeakPtr<IPropertyUtilities>(Layout.GetPropertyUtilities())](){
        if(auto U=Weak.Pin())U->RequestForceRefresh();
    };
    auto* Class=AVCPSurfacePainter::StaticClass();
    Layout.HideProperty("TipShape",Class);
    Layout.HideProperty("TipFlipX",Class);
    Layout.HideProperty("TipFlipY",Class);
    const FText Types=FText::FromString(VCP_LABEL("Brush Type","笔刷类型"));
    auto Type=[Actor](bool Round)
    {
        return SNew(SCheckBox).Style(FAppStyle::Get(),"ToggleButtonCheckbox")
            .ToolTipText(FText::FromString(Round?VCP_LABEL("Round","圆形笔刷"):VCP_LABEL("Alpha","遮罩笔刷")))
            .IsChecked_Lambda([Actor,Round](){
                return Actor.IsValid() && (Actor->TipShape==EVCPShape::Round)==Round?
                    ECheckBoxState::Checked:ECheckBoxState::Unchecked;
            })
            .OnCheckStateChanged_Lambda([Actor,Round](ECheckBoxState){
                if(auto* A=Actor.Get())
                {
                    A->TipShape=Round?EVCPShape::Round:(A->TipTexture?EVCPShape::Custom:EVCPShape::Cloud);
                    if(GEditor)GEditor->RedrawLevelEditingViewports();
                }
            })
            [SNew(SImage).Image(FAppStyle::GetBrush(Round?"LandscapeEditor.CircleBrush":"LandscapeEditor.AlphaBrush_Pattern"))];
    };
    Category.AddCustomRow(Types).NameContent()[SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(Types)]
        .ValueContent()[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()[Type(true)]
        +SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Type(false)]];
    Category.AddProperty("TipTexture",Class).DisplayName(FText::FromString(VCP_LABEL("Custom texture","自定义贴图")))
        .ToolTip(FText::FromString(VCP_LABEL("Drop a texture to use it. Clear to restore the built-in Alpha.","拖入贴图后自动使用，清空恢复内置遮罩。")));
    auto& Group=Category.AddGroup("VCPTipSettings",FText::FromString(VCP_LABEL("Alpha Settings","Alpha 设置")),false,false);
    auto Field=[&](FName Key,const TCHAR* Label)
    {
        Group.AddPropertyRow(Layout.GetProperty(Key,Class)).DisplayName(FText::FromString(Label));
    };
    Field("TipSource",VCP_LABEL("Read channel","读取通道"));
    Field("TipAngle",VCP_LABEL("Rotation (°)","旋转角度（°）"));
    Field("TipAspect",VCP_LABEL("Aspect ratio","宽高比"));
    auto Mirror=[Actor](bool X)
    {
        return SNew(SCheckBox).Style(FAppStyle::Get(),"ToggleButtonCheckbox")
            .IsChecked_Lambda([Actor,X](){
                return Actor.IsValid() && (X?Actor->TipFlipX:Actor->TipFlipY)?ECheckBoxState::Checked:ECheckBoxState::Unchecked;
            })
            .OnCheckStateChanged_Lambda([Actor,X](ECheckBoxState State){
                if(auto* A=Actor.Get())
                {
                    (X?A->TipFlipX:A->TipFlipY)=State==ECheckBoxState::Checked;
                    if(GEditor)GEditor->RedrawLevelEditingViewports();
                }
            })[SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(FText::FromString(
                X?VCP_LABEL("Horizontal","水平镜像"):VCP_LABEL("Vertical","垂直镜像")))];
    };
    Group.AddWidgetRow().NameContent()[SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(FText::FromString(VCP_LABEL("Mirror","镜像")))]
        .ValueContent()[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()[Mirror(true)]
        +SHorizontalBox::Slot().AutoWidth().Padding(3,0)[Mirror(false)]];
    Field("TipGain",VCP_LABEL("Gray intensity","灰度强度"));
    Field("TipContrast",VCP_LABEL("Contrast","灰度对比度"));
    auto Name=SNew(SEditableTextBox).HintText(FText::FromString(VCP_LABEL("New preset","新预设名称")));
    auto Save=[Lib,Name](){
        FString Label=Name->GetText().ToString().TrimStartAndEnd();
        if(!Lib->Actor.IsValid())return FReply::Handled();
        FVCPBrushPreset P;
        if(Taken(*Lib,Label) || !FLibrary::Snapshot(*Lib->Actor,P))
        {
            Lib->Actor->Status=VCP_LABEL("Check name or texture","请检查名称是否为空、重复或贴图缺失");
            return FReply::Handled();
        }
        ActivePreset=P.Label=Label;
        Lib->Entries.Add(MoveTemp(P));Lib->Save();Lib->Refresh();
        return FReply::Handled();
    };
    const auto SaveText=FText::FromString(VCP_LABEL("Save preset","保存预设"));
    Category.AddCustomRow(SaveText).WholeRowContent()[
        SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(1)[Name]
        +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(SaveText).OnClicked_Lambda(Save)]
        +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(VCP_LABEL("Reset Alpha","重置 Alpha")))
        .OnClicked_Lambda([Actor](){
            if(auto* A=Actor.Get())
            {
                A->TipAngle=0;A->TipGain=A->TipAspect=A->TipContrast=1;
                A->TipFlipX=A->TipFlipY=false;A->TipSource=EVCPSource::Auto;
                if(GEditor)GEditor->RedrawLevelEditingViewports();
            }
            return FReply::Handled();
        })]
    ];
    if(Lib->Entries.IsEmpty())return;
    auto Grid=SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(5,5));
    for(int I=0;I<Lib->Entries.Num();++I)
    {
        const auto& P=Lib->Entries[I];
        const auto* Image=Lib->Icon(P);
        auto Info=FString::Printf(TEXT("%s\n%s %.1f cm\n%s %.2f   %s %.2f\n%s %.1f°   %s %.2f"),
            *P.Label,VCP_LABEL("Radius","半径"),P.Radius,VCP_LABEL("Strength","强度"),P.Strength,
            VCP_LABEL("Falloff","衰减"),P.Falloff,VCP_LABEL("Angle","旋转"),P.Angle,VCP_LABEL("Aspect","宽高比"),P.Aspect);
        auto Tip=SNew(SToolTip)[SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [SNew(SBox).WidthOverride(112).HeightOverride(112)[SNew(SImage).Image_Lambda([Lib,Image](){return Image;})]]
            +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Info))]];
        Grid->AddSlot()[
            SNew(SBox).WidthOverride(72)[
            SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).Padding(2)
            .BorderBackgroundColor_Lambda([Lib,I](){
                return Lib->Actor.IsValid() && Lib->Entries.IsValidIndex(I) && MatchesActive(*Lib->Actor,Lib->Entries[I])
                    ?FSlateColor(FLinearColor(.01f,.28f,1.f)):FSlateColor(FLinearColor(.025f,.025f,.025f));
            })
            .OnMouseButtonUp_Lambda([Lib,I](const FGeometry&,const FPointerEvent& E){return Menu(Lib,I,E);})
            [SNew(SButton).ToolTip(Tip).ContentPadding(2).HAlign(HAlign_Center)
                .OnClicked_Lambda([Lib,I](){Choose(Lib,I);return FReply::Handled();})
                [SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                [SNew(SBox).WidthOverride(60).HeightOverride(60)[SNew(SImage).Image(Image)]]
                +SVerticalBox::Slot().AutoHeight()
                [SNew(STextBlock).Text(FText::FromString(P.Label)).Font(IDetailLayoutBuilder::GetDetailFont())
                    .Justification(ETextJustify::Center).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
            ]]]
        ];
    }
    auto Title=FText::FromString(FString(VCP_LABEL("My brushes","我的笔刷"))+FString::Printf(TEXT(" (%d)"),Lib->Entries.Num()));
    Category.AddGroup("VCPBrushShelf",Title,false,true).AddWidgetRow().WholeRowContent()[Grid];
}
}
