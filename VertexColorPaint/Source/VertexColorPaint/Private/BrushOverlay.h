#pragma once

#include "BatchedElements.h"
#include "CanvasTypes.h"
#include "GlobalRenderResources.h"
#include "Misc/EngineVersionComparison.h"
#include "SceneView.h"

// Draw after the scene resolve, with no depth, temporal jitter or hit proxies.
// Project the tangent circle first, then give each edge a fixed pixel width.
struct FVCPBrushOverlay
{
    const FSceneView& View;
    FCanvas& Canvas;
    FVector4 Center,AxisX,AxisY;

    FVCPBrushOverlay(const FSceneView& InView,FCanvas& InCanvas,FVector Hit,FVector X,FVector Y)
        :View(InView),Canvas(InCanvas)
    {
        const auto& Matrices=View.ViewMatrices;
#if UE_VERSION_OLDER_THAN(5,8,0)
        const FMatrix Transform=Matrices.GetViewMatrix()*Matrices.ComputeProjectionNoAAMatrix();
#else
        const FMatrix Transform=Matrices.GetWorldToView()*Matrices.ComputeProjectionNoAAMatrix();
#endif
        Center=Transform.TransformPosition(Hit);
        AxisX=Transform.TransformVector(X);
        AxisY=Transform.TransformVector(Y);
    }

    void Preview(const FVCPTip& Tip,double Radius,float Falloff,FLinearColor Color) const
    {
        constexpr int Steps=48;
        int Row[Steps+1];
        auto* Batch=Canvas.GetBatchedElements(FCanvas::ET_Triangle,nullptr,GWhiteTexture,
            SE_BLEND_Translucent,FDepthFieldGlowInfo(),false);
        for(int Y=0;Y<=Steps;++Y)
        {
            int Prev=-1,Above=-1;
            for(int X=0;X<=Steps;++X)
            {
                float U=2.f*X/Steps-1,V=2.f*Y/Steps-1;
                FVector4 Clip=Center+AxisX*(U*Radius)+AxisY*(V*Radius);
                FVector2D Pt;
                int Id=-1,Top=Y?Row[X]:-1;
                if(Clip.W>.001 && Clip.Z<=Clip.W && View.ScreenToPixel(Clip,Pt))
                {
                    float D=FMath::Max(FMath::Abs(U),FMath::Abs(V));
                    Color.A=.55f*Tip.Sample(U,V)*(Falloff>0?FMath::Min(1.f,(1-D)/Falloff):1.f);
                    Id=Batch->AddVertex(FVector4(Pt.X,Pt.Y,0,1),FVector2D::ZeroVector,Color,FHitProxyId());
                    if(Prev>=0 && Above>=0 && Top>=0)
                    {
                        Batch->AddTriangle(Above,Top,Id,GWhiteTexture,SE_BLEND_Translucent);
                        Batch->AddTriangle(Above,Id,Prev,GWhiteTexture,SE_BLEND_Translucent);
                    }
                }
                Above=Top; Prev=Row[X]=Id;
            }
        }
    }

    void Ring(double Radius,float Width,FLinearColor Color) const
    {
        constexpr int32 Steps=96;
        FVector2D Points[Steps];
        bool Visible[Steps];
        for(int32 I=0;I<Steps;++I)
        {
            const double Angle=I*(2.*UE_DOUBLE_PI/Steps);
            const FVector4 Clip=Center+AxisX*(Radius*FMath::Cos(Angle))+AxisY*(Radius*FMath::Sin(Angle));
            Visible[I]=Clip.W>0.001 && Clip.Z<=Clip.W && View.ScreenToPixel(Clip,Points[I]);
        }
        auto* Batch=Canvas.GetBatchedElements(FCanvas::ET_Triangle,nullptr,GWhiteTexture,
            SE_BLEND_Translucent,FDepthFieldGlowInfo(),false);
        // The two outer vertices fade to transparent over one physical pixel.
        const float Edge=(Width+1.f)*.5f, Core=(Width-1.f)*.5f;
        const float Offset[]={-Edge,-Core,Core,Edge};
        int32 Last=INDEX_NONE;
        for(int32 I=0;I<=Steps;++I)
        {
            const int32 K=I%Steps,Prev=(K+Steps-1)%Steps,Next=(K+1)%Steps;
            if(!Visible[K] || (!Visible[Prev] && !Visible[Next])){Last=INDEX_NONE;continue;}
            const FVector2D Tangent=(Points[Visible[Next]?Next:K]-Points[Visible[Prev]?Prev:K]).GetSafeNormal();
            const FVector2D Normal(-Tangent.Y,Tangent.X);
            int32 First=INDEX_NONE;
            for(int32 J=0;J<4;++J)
            {
                const FVector2D Pos=Points[K]+Normal*Offset[J];
                Color.A=(J==0 || J==3)?0.f:1.f;
                const int32 Id=Batch->AddVertex(FVector4(Pos.X,Pos.Y,0,1),FVector2D::ZeroVector,Color,FHitProxyId());
                if(J==0)First=Id;
            }
            if(Last!=INDEX_NONE)for(int32 J=0;J<3;++J)
            {
                if(J==1 && Core==0.f)continue;
                Batch->AddTriangle(Last+J,Last+J+1,First+J,GWhiteTexture,SE_BLEND_Translucent);
                Batch->AddTriangle(First+J,Last+J+1,First+J+1,GWhiteTexture,SE_BLEND_Translucent);
            }
            Last=First;
        }
    }
};
