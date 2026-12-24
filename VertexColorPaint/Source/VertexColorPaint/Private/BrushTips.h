#pragma once
#include "ImageUtils.h"
#include "ImageCore.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "IPropertyUtilities.h"

#line 20 "VertexColorPaint/Private/BrushTips.h"
namespace VCPTips
{
inline FVCPBrushPreset Capture(const AVCPSurfacePainter& A)
{
    FVCPBrushPreset P;
    P.Shape=A.TipShape; P.Source=A.TipSource; P.Texture=FSoftObjectPath(A.TipTexture.Get());
    P.Angle=A.TipAngle; P.Aspect=A.TipAspect; P.Gain=A.TipGain; P.Contrast=A.TipContrast;
    P.FlipX=A.TipFlipX; P.FlipY=A.TipFlipY;
    P.Flow=A.bEnableFlow;
    P.Radius=A.Radius; P.Strength=A.Strength; P.Falloff=A.Falloff;
    return P;
}

inline bool Match(const FVCPBrushPreset& A,const FVCPBrushPreset& B)
{
    return A.Shape==B.Shape && A.Source==B.Source && A.Texture==B.Texture &&
        A.Gain==B.Gain && A.Contrast==B.Contrast && A.FlipX==B.FlipX && A.FlipY==B.FlipY;
}

inline FVCPTip Decode(const FVCPBrushPreset& P,UTexture2D* Tex)
{
    FVCPTip Out;
    constexpr int S=FVCPTip::Side;
    if(P.Shape==EVCPShape::Cloud)
    {
        static FVCPTip Default;
        if(!Default.Valid())
        {
            FImage Src,Resized;
            auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VertexColorPaint"));
            if(!Plugin || !FImageUtils::LoadImage(*(Plugin->GetBaseDir()/TEXT("Resources/02.png")),Src))return Out;
            Src.GammaSpace=EGammaSpace::Linear;
            Src.ResizeTo(Resized,S,S,ERawImageFormat::BGRA8,EGammaSpace::Linear);
            for(const FColor& Pixel:Resized.AsBGRA8())Default.Pixels.Add(Pixel.R);
        }
        return Default;
    }
    if(P.Shape!=EVCPShape::Custom)return Out;
    FImage Src,Small;
    if(!Tex || !Tex->Source.IsValid() || Tex->Source.GetNumBlocks()!=1 ||
        !Tex->Source.GetMipImage(Src,0) || Src.NumSlices!=1)return Out;
    Src.GammaSpace=EGammaSpace::Linear;
    Src.ResizeTo(Small,S,S,ERawImageFormat::BGRA8,EGammaSpace::Linear);
    const auto Bytes=Small.AsBGRA8();
    bool Alpha=P.Source==EVCPSource::Alpha;
    if(P.Source==EVCPSource::Auto)
        for(const FColor& C:Bytes)if(C.A!=255){Alpha=true;break;}
    Out.Pixels.Reserve(S*S);
    for(const FColor& C:Bytes)
    {
        float Value=(C.R*.299f+C.G*.587f+C.B*.114f);
        if(Alpha)Value=C.A;
        else if(P.Source==EVCPSource::Red)Value=C.R;
        else if(P.Source==EVCPSource::Green)Value=C.G;
        else if(P.Source==EVCPSource::Blue)Value=C.B;
        Out.Pixels.Add(FMath::Clamp(FMath::RoundToInt(Value),0,255));
    }
    return Out;
}

inline const FVCPTip* Current(const AVCPSurfacePainter& A)
{
    if(A.TipShape==EVCPShape::Round)return nullptr;
    static FVCPBrushPreset Last;
    static FGuid Id;
    static FVCPTip Raw,Adjusted;
    const auto P=Capture(A);
    auto* T=A.TipTexture.Get();
    const FGuid NewId=T?T->Source.GetId():FGuid();
    if(Id!=NewId || !Match(Last,P))
    {
        if(Id!=NewId || Last.Shape!=P.Shape || Last.Source!=P.Source || Last.Texture!=P.Texture)
            Raw=Decode(P,T);
        Id=NewId; Last=P; Adjusted=Raw;
        constexpr int S=FVCPTip::Side;
        if(Raw.Valid())for(int Y=0;Y<S;++Y)for(int X=0;X<S;++X)
        {
            float V=Raw.Pixels[(P.FlipY?S-1-Y:Y)*S+(P.FlipX?S-1-X:X)];
            Adjusted.Pixels[Y*S+X]=V==0?0:FMath::Clamp(FMath::RoundToInt(((V-127.5f)*P.Contrast+127.5f)*P.Gain),0,255);
        }
    }
    return Adjusted.Valid()?&Adjusted:nullptr;
}

// Frame fixed to the tangent plane. Store the inverse axes in scaled mesh space.
inline void Frame(const AVCPSurfacePainter& A,FVector N,FVector& X,FVector& Y)
{
    X=(FVector::UpVector^N).GetSafeNormal();
    if(X.IsNearlyZero())X=FVector::RightVector;
    X=X.RotateAngleAxis(-A.TipAngle,N);
    Y=(X^N)*FMath::Min(1.,1./FMath::Max(.1,double(A.TipAspect)));
    X*=FMath::Min(1.f,A.TipAspect);
}
inline bool Apply(AVCPSurfacePainter& A,const FVCPBrushPreset& P)
{
    auto* Texture=P.Shape==EVCPShape::Custom?Cast<UTexture2D>(P.Texture.TryLoad()):nullptr;
    if(!Texture && P.Shape==EVCPShape::Custom)
    {
        A.Status=VCP_LABEL("Missing brush texture","预设贴图缺失，请重新指定");
        return false;
    }
    A.Modify();
    A.bEnableFlow=P.Flow;
    A.TipShape=P.Shape;
    if(P.Shape!=EVCPShape::Round)
    {
        A.TipTexture=Texture;
        A.TipSource=P.Source;
    A.TipAngle=P.Angle; A.TipAspect=FMath::Clamp(P.Aspect,.1f,10.f);
    A.TipGain=P.Gain; A.TipContrast=P.Contrast; A.TipFlipX=P.FlipX; A.TipFlipY=P.FlipY;
    }
    A.Radius=FMath::Clamp(P.Radius,.1f,50000.f); A.Strength=P.Strength; A.Falloff=P.Falloff;
    if(GEditor)GEditor->RedrawLevelEditingViewports();
    return true;
}
}
