#pragma once
#if WITH_EDITOR
#include "Runtime/Launch/Resources/Version.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionParameter.h"
#include "Materials/MaterialExpressionMakeMaterialAttributes.h"
#include "Materials/MaterialExpressionBlendMaterialAttributes.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionSaturate.h"

namespace VCPBlend
{
using MEL = UMaterialEditingLibrary;
using Expr = UMaterialExpression;

struct FLayer
{
    UTexture2D* Maps[3]{};
    FString Folder, Name;
    TOptional<bool> FabVT;
    UMaterialInterface* Source=nullptr;
    float Tiling=1.f;
};

static FName Parameter(int32 Layer,int32 Map)
{
    static const TCHAR* Layers[]={TEXT("Base"),TEXT("R"),TEXT("G"),TEXT("B")};
    static const TCHAR* Maps[]={TEXT("B"),TEXT("N"),TEXT("ORM"),TEXT("Tiling")};
    return FName(*FString::Printf(TEXT("VCP_%s_%s"),Layers[Layer],Maps[Map]));
}

// Namespace the parameters and the named reroutes, keeping Fab's actual function
// calls, defaults, output indices, input masks and layer-local texture sampling.
static FName Setting(int32 I,FName Original)
{
    static const TCHAR* Prefix[]={TEXT("Base"),TEXT("R"),TEXT("G"),TEXT("B")};
    return FName(*FString::Printf(TEXT("VCP_%s_%s"),Prefix[I],*Original.ToString()));
}

struct FGraph
{
    UMaterial* Master;
    bool Valid=true;
    int32 Layer=0;
    int32 DX=0,DY=0;
    TMap<Expr*,Expr*> Copied;
    explicit FGraph(UMaterial* In):Master(In){}
    template<class T> T* Node(int32 X,int32 Y)
    {
        return CastChecked<T>(MEL::CreateMaterialExpression(Master,T::StaticClass(),X,Y));
    }
    void Link(Expr* From,Expr* To,const TCHAR* Input=TEXT(""),const TCHAR* Output=TEXT(""))
    {
        Valid &= MEL::ConnectMaterialExpressions(From,Output,To,Input);
    }
    template<class T> Expr* Pair(Expr* A,Expr* B,int32 X,int32 Y)
    {
        auto* N=Node<T>(X,Y);
        Link(A,N,TEXT("A"));Link(B,N,TEXT("B"));
        return N;
    }
    Expr* Clone(Expr* Original)
    {
        if(!Original)return nullptr;
        if(auto** Found=Copied.Find(Original))return *Found;
        Expr* Copy=MEL::DuplicateMaterialExpression(Master,nullptr,Original);
        if(!Copy){Valid=false;return nullptr;}
        Copied.Add(Original,Copy);
        Copy->MaterialExpressionEditorX=Original->MaterialExpressionEditorX+DX;
        Copy->MaterialExpressionEditorY=Original->MaterialExpressionEditorY+DY;
        if(auto* Decl=Cast<UMaterialExpressionNamedRerouteDeclaration>(Copy))
        {
            Decl->VariableGuid=FGuid::NewGuid();
            Decl->Name=Setting(Layer,CastChecked<UMaterialExpressionNamedRerouteDeclaration>(Original)->Name);
        }
        if(auto* Use=Cast<UMaterialExpressionNamedRerouteUsage>(Copy))
        {
            Use->Declaration=Cast<UMaterialExpressionNamedRerouteDeclaration>(
                Clone(CastChecked<UMaterialExpressionNamedRerouteUsage>(Original)->Declaration));
            if(!Use->Declaration){Valid=false;return Copy;}
            Use->DeclarationGuid=Use->Declaration->VariableGuid;
            return Copy;
        }
        const FName Param=Original->GetParameterName();
        if(auto* Value=Cast<UMaterialExpressionParameter>(Copy))
        {
            Value->ParameterName=Setting(Layer,Param);
            Value->ExpressionGUID=FGuid::NewGuid();
            Value->Group=Group;
        }
        if(auto* Tex=Cast<UMaterialExpressionTextureSampleParameter>(Copy))
        {
            const int32 Slot=Param=="BaseColorTexture"?0:Param=="NormalTexture"?1:Param=="MetallicRoughnessTexture"?2:-1;
            Tex->ParameterName=Slot>=0?Parameter(Layer,Slot):Setting(Layer,Param);
            Tex->ExpressionGUID=FGuid::NewGuid();
            Tex->Group=Group;
            Tex->SamplerSource=SSM_Wrap_WorldGroupSettings;
        }
        for(FExpressionInputIterator It(Original);It;++It)
        {
            auto* Dest=Copy->GetInput(It.Index);
            if(!Dest){Valid=false;continue;}
            Dest->Expression=Clone(It.Input->Expression);
        }
        if(auto* Tex=Cast<UMaterialExpressionTextureSampleParameter2D>(Copy))
            if(!Tex->Coordinates.Expression)Tex->Coordinates.Connect(0,Coords);
        return Copy;
    }
    FName Group;
    Expr* Coords=nullptr;
    bool Build(UMaterial* Fab,UMaterialFunctionInterface* Mask)
    {
        if(!Fab||Fab->bUseMaterialAttributes)return false;
        int32 MinY=0,MaxY=0,MinX=0,MaxX=0;
        for(Expr* E:Fab->GetExpressions())if(E)
        {
            MinY=FMath::Min(MinY,E->MaterialExpressionEditorY);
            MaxY=FMath::Max(MaxY,E->MaterialExpressionEditorY);
            MinX=FMath::Min(MinX,E->MaterialExpressionEditorX);
            MaxX=FMath::Max(MaxX,E->MaterialExpressionEditorX);
        }
        auto* Fn=Node<UMaterialExpressionMaterialFunctionCall>(-2080,-1150);
        if(!Fn->SetMaterialFunction(Mask))return false;
        Expr* Weights[4]{};
        for(int I=1;I<=3;++I)
        {
            Weights[I]=Node<UMaterialExpressionSaturate>(-1720,-1280+I*155);
            Link(Fn,Weights[I],TEXT(""),I==1?TEXT("R"):I==2?TEXT("G"):TEXT("B"));
        }
        using Add=UMaterialExpressionAdd;
        auto* Total=Pair<Add>(Pair<Add>(Weights[1],Weights[2],-1520,-1240),Weights[3],-1320,-1190);
        auto* Sat=Node<UMaterialExpressionSaturate>(-1120,-1190);Link(Total,Sat);
        Weights[0]=Node<UMaterialExpressionOneMinus>(-910,-1190);Link(Sat,Weights[0]);
        Expr* Result=nullptr;
        Expr* Accumulated=Weights[0];
        for(Layer=0;Layer<4;++Layer)
        {
            Copied.Reset();
            const int32 Y=(MaxY-MinY+960)*Layer;
            DX=-2800-MaxX; DY=Y-MinY;
            Group=FName(*FString::Printf(TEXT("%d - %s"),Layer+1,Layer==0?TEXT("Base"):Layer==1?TEXT("R"):Layer==2?TEXT("G"):TEXT("B")));
            auto* UV=Node<UMaterialExpressionTextureCoordinate>(MinX+DX-730,Y);
            auto* Scale=Node<UMaterialExpressionScalarParameter>(MinX+DX-730,Y+220);
            Scale->ParameterName=Parameter(Layer,3);Scale->DefaultValue=1.f;Scale->Group=Group;
            Coords=Pair<UMaterialExpressionMultiply>(UV,Scale,MinX+DX-390,Y+110);
            auto* Make=Node<UMaterialExpressionMakeMaterialAttributes>(-2200,Y);
            Make->Desc=Group.ToString();
            auto ConnectOutput=[&](EMaterialProperty Property,FExpressionInput& Input)
            {
                FExpressionInput* Src=Fab->GetExpressionInputForProperty(Property);
                if(Src && Src->Expression)
                {
                    Input=*Src;
                    Input.Expression=Clone(Src->Expression);
                }
            };
            ConnectOutput(MP_BaseColor,Make->BaseColor);
            ConnectOutput(MP_Metallic,Make->Metallic);
            ConnectOutput(MP_Specular,Make->Specular);
            ConnectOutput(MP_Roughness,Make->Roughness);
            ConnectOutput(MP_Normal,Make->Normal);
            ConnectOutput(MP_AmbientOcclusion,Make->AmbientOcclusion);
            ConnectOutput(MP_EmissiveColor,Make->EmissiveColor);
            ConnectOutput(MP_WorldPositionOffset,Make->WorldPositionOffset);
            ConnectOutput(MP_PixelDepthOffset,Make->PixelDepthOffset);
            ConnectOutput(MP_Displacement,Make->Displacement);
            if(!Valid || !Make->BaseColor.Expression || !Make->Normal.Expression || !Make->Roughness.Expression)return false;
            if(!Result){Result=Make;continue;}
            // Normalize the running weights so the order of the Blend nodes
            // cannot bias a soft edge between any pair of paint channels.
            const int32 X=-1610+420*(Layer-1);
            Accumulated=Pair<Add>(Accumulated,Weights[Layer],X,Y+380);
            auto* Safe=Node<UMaterialExpressionMax>(X,Y+555);Safe->ConstB=0.00001f;
            Link(Accumulated,Safe,TEXT("A"));
            auto* Alpha=Pair<UMaterialExpressionDivide>(Weights[Layer],Safe,X+190,Y+440);
            auto* Blend=Node<UMaterialExpressionBlendMaterialAttributes>(X+180,Y+30);
            Link(Result,Blend,TEXT("A")); Link(Make,Blend,TEXT("B")); Link(Alpha,Blend,TEXT("Alpha"));
            Result=Blend;
        }
        if(!Valid)return false;
        Master->bUseMaterialAttributes=true;
        Master->GetEditorOnlyData()->MaterialAttributes.Connect(0,Result);
#if ENGINE_MAJOR_VERSION==5 && ENGINE_MINOR_VERSION>=8
        Master->SetMaterialUsage(MATUSAGE_Nanite);
#else
        bool Recompile=false;
        Master->SetMaterialUsage(Recompile,MATUSAGE_Nanite);
#endif
        MEL::RecompileMaterial(Master);
        return true;
    }
};
}
#endif
