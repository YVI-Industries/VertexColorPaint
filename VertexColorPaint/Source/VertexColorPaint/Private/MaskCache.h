#pragma once
#include "SurfacePainter.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Hash/xxhash.h"
#include "TextureResource.h"
#include "RHI.h"
#include "Misc/Compression.h"
#if WITH_EDITOR
#include "MeshPaintHelpers.h"
#endif

#line 12 "VertexColorPaint/Private/MaskCache.h"
// Coordinates shared with MF_VCP_SurfaceMask. No UVs, render-LOD IDs or world positions.
// Only pages intersecting marks consume storage. Page 0 means all-zero, including for erasers.
struct FVCPMaskCache
{
    static constexpr int Width=1024, TableRows=32, TableSize=Width*TableRows;
    static constexpr int PageSize=4096, PageRows=4, Budget=2048;
    TArray<FColor> Atlas;
    TArray<int32> Dirty;
    TBitArray<> Changed;
    struct FPass
    {
        int32 Stroke=0;
        int32 Mode=0;
        TArray<uint8> Amount;
    };
    TMap<int32,FPass> Passes;
    FVector3f Origin=FVector3f::ZeroVector;
    float Scale=0;
    int32 Pages=0,Applied=0,Allocated=0,Resolution=512;
    bool TableDirty=false,Resize=false;
    // Only the GPU view may alias identical pages. Brush and undo page IDs stay private.
    TArray<uint16> UploadIds;
    int32 UploadPages=0;
    bool bSharedPages=false;
    FVector3f LocalMin=FVector3f::ZeroVector;
    float Extent=0;
    FIntVector MaxCell=FIntVector::ZeroValue;
    FVector3f LocalSize=FVector3f::ZeroVector;
    // Keep a small, bounded undo delta for interactive strokes. The authored data
    // remains authoritative on disk and for edits older than the delta window.
    // Only the game thread creates deltas. Retain compressed pre-edit pages
    // across models with a shared payload budget, never a per-mesh reservation.
    struct FDelta
    {
        int32 Begin=0,Stroke=0;
        TMap<int32,TArray<uint8>> Before;
        bool Valid=true;
        static void Reserve(const TSharedPtr<FDelta>& Current,int32 Size)
        {
            struct FEntry { TWeakPtr<FDelta> Owner; int64 Bytes; };
            static TArray<FEntry> Queue;
            static int64 Total=0;
            if(Queue.IsEmpty() || Queue.Last().Owner.Pin()!=Current)
            {
                for(int32 I=Queue.Num()-1;I>=0;--I)
                    if(!Queue[I].Owner.IsValid()){Total-=Queue[I].Bytes;Queue.RemoveAt(I);}
                Queue.Add(FEntry{Current,0});
            }
            Queue.Last().Bytes+=Size;
            Total+=Size;
            while(Total>128LL*1024*1024 && Queue.Num())
            {
                if(auto Old=Queue[0].Owner.Pin()){Old->Before.Empty();Old->Valid=false;}
                Total-=Queue[0].Bytes;
                Queue.RemoveAt(0);
            }
        }
    };
    TArray<TSharedPtr<FDelta>> Deltas;
    void RememberPage(int32 Page)
    {
        auto& Delta=Deltas.Last();
        if(!Delta->Valid || Delta->Before.Contains(Page))return;
        constexpr int32 Bytes=PageSize*sizeof(FColor);
        uint8 Packed[Bytes];
        int32 Size=Bytes;
        const auto* Raw=reinterpret_cast<const uint8*>(Atlas.GetData()+TableSize+Page*PageSize);
        const bool Compressed=FCompression::CompressMemory(NAME_LZ4,Packed,Size,Raw,Bytes) && Size<Bytes;
        if(!Compressed)Size=Bytes;
        FDelta::Reserve(Delta,Size);
        if(Delta->Valid)Delta->Before.Add(Page).Append(Compressed?Packed:Raw,Size);
    }
    TArray<FVCPSceneDab> Baked;
    bool Interactive=false;

    void Validate(const FVCPSceneLayer& Layer)
    {
        const auto Box=Layer.Mesh->GetBoundingBox();
        const FVector3f NewMin(Box.Min),NewSize(Box.GetSize());
        bool Rebuild=NewMin!=LocalMin || LocalSize!=NewSize || !Scale;
        LocalMin=NewMin;LocalSize=NewSize;
        Extent=FMath::Max(.01f,NewSize.GetMax());
        for(int32 I=0;!Rebuild && I<FMath::Min(Applied,Layer.Dabs.Num());++I)
        {
            const auto& A=Baked[I];
            const auto& B=Layer.Dabs[I];
            const auto& X=A.Mark;
            const auto& Y=B.Mark;
            Rebuild=A.bFilterTip!=B.bFilterTip || A.TipIndex!=B.TipIndex || A.TipX!=B.TipX || A.TipY!=B.TipY || A.Stroke!=B.Stroke || A.Hardness!=B.Hardness || A.bAdditive!=B.bAdditive ||
                A.bMeshBrush!=B.bMeshBrush || A.Metric!=B.Metric || A.TargetValue!=B.TargetValue ||
                A.bReplaceChannels!=B.bReplaceChannels || A.bRestoreAll!=B.bRestoreAll ||
                X.Ink!=Y.Ink || X.Weight!=Y.Weight || X.Radius!=Y.Radius || X.Join!=Y.Join ||
                X.Point!=Y.Point || X.Normal!=Y.Normal;
        }
        while(!Rebuild && Applied>Layer.Dabs.Num())
        {
            if(!Deltas.Num() || !Deltas.Last()->Valid || Deltas.Last()->Begin<Layer.Dabs.Num())
            { Rebuild=true;break; }
            const auto& Change=*Deltas.Last();
            for(const auto& Item:Change.Before)
            {
                auto* Dest=Atlas.GetData()+TableSize+Item.Key*PageSize;
                constexpr int32 Bytes=PageSize*sizeof(FColor);
                if(Item.Value.Num()==Bytes)FMemory::Memcpy(Dest,Item.Value.GetData(),Bytes);
                else if(!FCompression::UncompressMemory(NAME_LZ4,Dest,Bytes,Item.Value.GetData(),Item.Value.Num()))
                {Rebuild=true;break;}
                if(!Changed[Item.Key]){Changed[Item.Key]=true;Dirty.Add(Item.Key);}
            }
            if(Rebuild)break;
            Applied=Change.Begin;
            Baked.SetNum(Applied);
            Deltas.Pop();Passes.Reset();
        }
        if(Rebuild)Reset(512);
    }

    void Reset(int32 NewResolution)
    {
        UploadIds.Reset();
        Baked.Reset();Deltas.Reset();
        Resolution=NewResolution;
        Scale=(Resolution-4)/Extent;
        Origin=LocalMin-FVector3f(1.5f/Scale);
        MaxCell=FIntVector(FMath::CeilToInt(LocalSize.X*Scale+2),FMath::CeilToInt(LocalSize.Y*Scale+2),FMath::CeilToInt(LocalSize.Z*Scale+2));
        Pages=Applied=0;
        Allocated=8;
        Atlas.Reset();
        Atlas.SetNumZeroed(TableSize+Allocated*PageSize);
        Changed.Init(false,Budget);
        Dirty.Reset(); Passes.Reset();
        TableDirty=Resize=true;
    }
    static float Smooth(float X)
    {
        X=FMath::Clamp(X,0.f,1.f);
        return X*X*(3.f-2.f*X);
    }
    // Replay the same additive brush stamps for slow and fast viewport drags.
    bool Stamp(const FVCPSceneDab& Dab,const FVCPMark* Prior,bool* RestoreHit=nullptr,const FVCPTip* Tip=nullptr)
    {
        if(!Dab.bMeshBrush || !Prior || !Dab.Mark.Join)return Deposit(Dab,Prior,RestoreHit,Tip);
        const float Distance=((Dab.Mark.Point-Prior->Point)*Dab.Metric).Size();
        const int Steps=FMath::Clamp(FMath::RoundToInt(Distance/FMath::Max(.001f,.25f*Dab.Mark.Radius)),1,32);
        FVCPSceneDab Part=Dab;
        for(int I=1;I<Steps;++I)
        {
            const float T=float(I)/Steps;
            Part.Mark.Point=FMath::Lerp(Prior->Point,Dab.Mark.Point,T);
            Part.Mark.Normal=FMath::Lerp(Prior->Normal,Dab.Mark.Normal,T).GetSafeNormal();
            if(!Deposit(Part,nullptr,RestoreHit,Tip))return false;
            if(RestoreHit && *RestoreHit)return true;
        }
        return Deposit(Dab,nullptr,RestoreHit,Tip);
    }
    // Use the exact same interpolated footprint and quantized weight for the
    // read-only restore probe. Never allocate a page or touch undo for a miss.
    bool Deposit(const FVCPSceneDab& Dab,const FVCPMark* Prior,bool* RestoreHit=nullptr,const FVCPTip* Tip=nullptr)
    {
        const auto& M=Dab.Mark;
        const int32 Channel=int32(M.Ink);
        if(Channel<0 || Channel>3 || M.Radius<=0 || M.Weight==0)return true;
        const bool Native=Dab.bMeshBrush;
        const bool Joined=!Native && M.Join && Prior;
        const FVector3f P=(M.Point-Origin)*Scale;
        const FVector3f Q=Joined?(Prior->Point-Origin)*Scale:P;
        const FVector3f D=Q-P;
        const float InvLen=1.f/FMath::Max(D.SizeSquared(),1.e-10f);
        const float R=FMath::Min(FMath::Max(M.Radius*Scale,1.1f),2048.f);
        const float Hard=FMath::Clamp(Dab.Hardness,0.f,.9999f);
        const float Feather=FMath::Max(.001f,(1.f-Hard)*R);
        const bool Erase=M.Weight<0;
        const int Mode=Channel+(Erase?4:0);
        const int Max=Resolution-1;
        const FVector3f Metric=Native?Dab.Metric.ComponentMax(FVector3f(1.e-6f)):FVector3f::OneVector;
        const FVector3f N=(M.Normal/Metric).GetSafeNormal();
        const FVector3f Span=Native?(FVector3f((Tip?1.733f:1.415f)*R)/Metric).ComponentMin(FVector3f(1024)):FVector3f(R);
        const FVector3f MinP=P.ComponentMin(Q)-Span;
        const FVector3f MaxP=P.ComponentMax(Q)+Span;
#if WITH_EDITOR
        // No engine object lookups on the parallel replay workers.
        auto* Brush=Native && IsInGameThread() && GEngine ? GEngine->GetEngineSubsystem<UMeshPaintingSubsystem>() : nullptr;
#endif
        const float InnerRadius=FMath::Clamp(Dab.Hardness,0.f,1.f)*R;
        const float Range=R-InnerRadius;
        // Sample a projected cell footprint for small tips only. Keep old stamps exact.
        const float Du=Tip && Dab.bFilterTip ? (Dab.TipX*Metric).Size()/R : 0.f;
        const float Dv=Tip && Dab.bFilterTip ? (Dab.TipY*Metric).Size()/R : 0.f;
        const int Count=FMath::Max(Du,Dv)>.20f?5:FMath::Max(Du,Dv)>.055f?3:1;
        auto Floor=[Max](float X){return FMath::Clamp(FMath::FloorToInt(X),0,Max);};
        const FIntVector Lo(Floor(MinP.X),Floor(MinP.Y),Floor(MinP.Z));
        const FIntVector Hi(FMath::Min(MaxCell.X,Floor(MaxP.X)),FMath::Min(MaxCell.Y,Floor(MaxP.Y)),FMath::Min(MaxCell.Z,Floor(MaxP.Z)));
        const float Depth=FMath::Max(1.6f,.22f*R);
        auto PlaneDistance=[&](FVector3f V)
        {
            const float A=FMath::Abs((V-P)|M.Normal);
            return Joined?FMath::Min(A,FMath::Abs((V-Q)|Prior->Normal)):A;
        };
        auto SegDistanceSq=[&](FVector3f V)
        {
            const FVector3f Delta=V-P;
            return (Delta-D*FMath::Clamp((Delta|D)*InvLen,0.f,1.f)).SizeSquared();
        };
        for(int Bz=Lo.Z/16;Bz<=Hi.Z/16;Bz++)
        for(int By=Lo.Y/16;By<=Hi.Y/16;By++)
        for(int Bx=Lo.X/16;Bx<=Hi.X/16;Bx++)
        {
            const FVector3f Center(16*Bx+7.5f,16*By+7.5f,16*Bz+7.5f);
            if(Native)
            {
                const FVector3f V=(Center-P)*Metric;
                const float Z=V|N;
                if(FMath::Abs(Z)>R+13.f || V.SizeSquared()-Z*Z>FMath::Square((Tip?1.415f:1.f)*R+13.f))continue;
            }
            else if(PlaneDistance(Center)>Depth+13.f || SegDistanceSq(Center)>FMath::Square(R+13.f))continue;
            const int Index=Bx+32*By+1024*Bz;
            int Page=Atlas[Index].R+256*Atlas[Index].G-1;
            if(Page<0 && (RestoreHit || (Native?Dab.TargetValue==0:Erase)))continue;
            const int EndX=FMath::Min(Bx*16+15,Hi.X),EndY=FMath::Min(By*16+15,Hi.Y),EndZ=FMath::Min(Bz*16+15,Hi.Z);
            FPass* Pass=nullptr;
            for(int Z=FMath::Max(Bz*16,Lo.Z);Z<=EndZ;Z++)
            for(int Y=FMath::Max(By*16,Lo.Y);Y<=EndY;Y++)
            for(int X=FMath::Max(Bx*16,Lo.X);X<=EndX;X++)
            {
                const FVector3f V(X,Y,Z);
                float W;
                if(Native)
                {
                    const FVector3f Relative=(V-P)*Metric;
                    const float Plane=FMath::Abs(Relative|N);
                    float RadialSq=FMath::Max(0.f,Relative.SizeSquared()-Plane*Plane);
                    float Opacity=1;
                    if(Tip)
                    {
                        const float U=Relative|Dab.TipX,VCoord=Relative|Dab.TipY;
                        RadialSq=FMath::Max(U*U,VCoord*VCoord);
                        if(Plane>R || RadialSq>R*R)continue;
                        Opacity=Tip->Sample(U/R,VCoord/R);
                        if(Count>1 && Opacity<1)
                        {
                            float Peak=Opacity,Sum=0;
                            for(int J=-Count/2;J<=Count/2;++J)
                            for(int I=-Count/2;I<=Count/2;++I)
                            {
                                const float A=Tip->Sample(U/R+I*(Du/Count),VCoord/R+J*(Dv/Count));
                                Sum+=A; Peak=FMath::Max(Peak,A);
                            }
                            Opacity=FMath::Max(Opacity,.5f*(Peak+Sum/(Count*Count)));
                        }
                        if(Opacity<=0)continue;
                    }
                    if(Plane>R || RadialSq>R*R)continue;
                    // Vertex Paint passes BrushDepth (radius) as inner depth. Only
                    // tangent distance fades within that depth, in both directions.
#if WITH_EDITOR
                    if(Brush)W=Brush->ComputePaintMultiplier(RadialSq,FMath::Abs(M.Weight),InnerRadius,Range,R,Range,Plane);
                    else
#endif
                    {
                        const float Dist=RadialSq>KINDA_SMALL_NUMBER?FMath::Sqrt(RadialSq):0.f;
                        W=(Dist>InnerRadius && Range>0 ? 1.f-(Dist-InnerRadius)/Range : 1.f)*FMath::Abs(M.Weight);
                    }
                    W*=Opacity;
                }
                else
                {
                    const float Dist2=SegDistanceSq(V);
                    if(Dist2>=R*R)continue;
                    const float Plane=PlaneDistance(V);
                    if(Plane>=Depth)continue;
                    const float T=FMath::Clamp((R-FMath::Sqrt(Dist2))/Feather,0.f,1.f);
                    const float Inner=FMath::Max(.8f,.06f*R);
                    const float Slab=1.f-Smooth((Plane-Inner)/(Depth-Inner));
                    W=(Dab.bAdditive?T:Smooth(T))*Slab*FMath::Abs(M.Weight);
                }
                const int Amount=FMath::Clamp(FMath::RoundToInt(W*255.f),0,255);
                if(!Amount)continue;
                const int Cell=(X&15)+16*(Y&15)+256*(Z&15);
                if(RestoreHit)
                {
                    if(Atlas[TableSize+Page*PageSize+Cell]==FColor::Transparent)continue;
                    *RestoreHit=true;
                    return true;
                }
                if(Page<0)
                {
                    if(Pages>=Budget)return false;
                    Page=Pages++;
                    if(Pages>Allocated)
                    {
                        Allocated=FMath::Min(Budget,Allocated*2);
                        Atlas.SetNumZeroed(TableSize+Allocated*PageSize);
                        Resize=true;
                    }
                    Atlas[Index]=FColor(Pages&255,Pages>>8,0,255);
                    TableDirty=true;
                }
                FColor& Texel=Atlas[TableSize+Page*PageSize+Cell];
                FColor Next=Texel;
                uint8& Selected=Channel==0?Next.R:Channel==1?Next.G:Channel==2?Next.B:Next.A;
                const int Old=Selected;
                int Value;
                if(Native)
                {
                    // Native vertex color painting moves the channel toward its
                    // chosen target. Shift changes only the target color.
                    Value=FMath::Clamp(int(Dab.TargetValue),int(Old)-Amount,int(Old)+Amount);
                }
                else if(Dab.bAdditive)
                {
                    // A continuous pass must have the same edge at 30 Hz and 144 Hz.
                    if(!Pass)
                    {
                        Pass=&Passes.FindOrAdd(Page);
                        if(Pass->Stroke!=Dab.Stroke || Pass->Mode!=Mode || !Pass->Amount.Num())
                        {
                            Pass->Stroke=Dab.Stroke;Pass->Mode=Mode;
                            Pass->Amount.Reset();Pass->Amount.AddZeroed(PageSize);
                        }
                    }
                    const int Delta=Amount-Pass->Amount[Cell];
                    if(Delta<=0)continue;
                    Pass->Amount[Cell]=Amount;
                    Value=FMath::Clamp(int(Old)+(Erase?-Delta:Delta),0,255);
                }
                else Value=Erase?FMath::Min(int(Old),255-Amount):FMath::Max(int(Old),Amount);
                if(Dab.bReplaceChannels)
                {
                    // Only the feather can share weight. Full radial coverage
                    // evicts every other channel, even for a low-strength stroke.
                    Selected=0;
                    const int Total=Next.R+Next.G+Next.B+Next.A;
                    if(Total)
                    {
                        const int Coverage=FMath::Clamp(FMath::RoundToInt(255.f*W/FMath::Abs(M.Weight)),0,255);
                        const int Remaining=255-FMath::Max(Value,Coverage);
                        if(!Remaining)Next=FColor::Transparent;
                        else if(Total>Remaining)
                        {
                            // Preserve existing ratios, with an exact byte budget
                            // across RGBA (including alpha, which is a paint layer).
                            int Carry=Total/2;
                            for(uint8* Component:{&Next.R,&Next.G,&Next.B,&Next.A})
                            {
                                Carry+=int(*Component)*Remaining;
                                *Component=uint8(Carry/Total);
                                Carry%=Total;
                            }
                        }
                    }
                }
                if(Dab.bRestoreAll)
                {
                    // Apply the existing eraser to all four channels in one undoable dab.
                    // Retain exactly the same strength and radial falloff as Shift.
                    auto Reduce=[Amount](uint8 Previous){return uint8(FMath::Max(0,int(Previous)-Amount));};
                    Next=FColor(Reduce(Texel.R),Reduce(Texel.G),Reduce(Texel.B),Reduce(Texel.A));
                }
                else Selected=uint8(Value);
                if(Next==Texel)continue;
                if(Interactive && Deltas.Num())RememberPage(Page);
                Texel=Next;
                if(!Changed[Page]){Changed[Page]=true;Dirty.Add(Page);}
            }
        }
        return true;
    }

    void Apply(const FVCPSceneLayer& L,bool bInteractive)
    {
        if(Applied<L.Dabs.Num())UploadIds.Reset();
        Interactive=bInteractive;
        while(Applied<L.Dabs.Num())
        {
            if(Interactive && (!Deltas.Num() || Deltas.Last()->Stroke!=L.Dabs[Applied].Stroke))
            {
                if(Deltas.Num()>=50)Deltas.RemoveAt(0);
                auto& Change=*Deltas.Add_GetRef(MakeShared<FDelta>());
                Change.Begin=Applied;
                Change.Stroke=L.Dabs[Applied].Stroke;
            }
            const int32 TipId=L.Dabs[Applied].TipIndex;
            const auto* Tip=L.Tips.IsValidIndex(TipId)?&L.Tips[TipId]:nullptr;
            if(TipId!=INDEX_NONE && (!Tip || !Tip->Valid()))
            {
                // Invalid references cannot be fixed by reducing resolution.
                Baked.Add(L.Dabs[Applied++]);
                continue;
            }
            if(!Stamp(L.Dabs[Applied],Applied?&L.Dabs[Applied-1].Mark:nullptr,nullptr,Tip))
            {
                // At 128^3 there are only 512 possible pages. Never discard history to meet the budget.
                Reset(Resolution/2);Interactive=false;
                continue;
            }
            Baked.Add(L.Dabs[Applied]);
            ++Applied;
        }
    }
    // Run on the existing parallel history-replay workers, before any texture is created.
    void PrepareInitialUpload()
    {
        if(!Resize)return;
        Allocated=FMath::Max(4,(Pages+3)&~3);
        Atlas.SetNum(TableSize+Allocated*PageSize);
        Atlas.Shrink();
        UploadIds.Reset();
        UploadPages=0;
        if(Pages<8)return;
        TMap<uint64,int32> Seen;
        Seen.Reserve(Pages);
        UploadIds.Reserve(Pages);
        constexpr int32 Bytes=PageSize*sizeof(FColor);
        for(int32 I=0;I<Pages;++I)
        {
            const FColor* Data=Atlas.GetData()+TableSize+I*PageSize;
            const uint64 Key=FXxHash64::HashBuffer(Data,Bytes).Hash;
            const int32* Match=Seen.Find(Key);
            if(Match && !FMemory::Memcmp(Data,Atlas.GetData()+TableSize+(*Match)*PageSize,Bytes))
            {
                const uint16 ExistingId=UploadIds[*Match];
                UploadIds.Add(ExistingId);
                continue;
            }
            Seen.Add(Key,I);
            UploadIds.Add(uint16(++UploadPages));
        }
        if(UploadPages==Pages)UploadIds.Empty();
    }
    void Upload(TObjectPtr<UTexture2D>& Texture)
    {
        // On the first edit of a packed mask, detach it once. Subsequent edits use dirty rows.
        if(!Texture || Resize || (bSharedPages && (TableDirty || Dirty.Num())))
        {
            // Supplying pixels to CreateTransient immediately initializes the RHI resource.
            // Configure the linear mask and fill mip 0 first so there is just one upload.
            bSharedPages=!UploadIds.IsEmpty();
            const int32 Count=bSharedPages?UploadPages:Allocated;
            Texture=UTexture2D::CreateTransient(Width,TableRows+PageRows*Count,PF_B8G8R8A8);
            Texture->SRGB=false; Texture->Filter=TF_Nearest; Texture->NeverStream=true;
            auto& Data=Texture->GetPlatformData()->Mips[0].BulkData;
            auto* Pixels=static_cast<FColor*>(Data.Lock(LOCK_READ_WRITE));
            if(!bSharedPages)FMemory::Memcpy(Pixels,Atlas.GetData(),Atlas.Num()*sizeof(FColor));
            else
            {
                for(int32 I=0;I<TableSize;++I)
                {
                    const auto Entry=Atlas[I];
                    const int32 Id=Entry.R+256*Entry.G;
                    const int32 Packed=Id?UploadIds[Id-1]:0;
                    Pixels[I]=FColor(Packed&255,Packed>>8,Entry.B,Entry.A);
                }
                int32 Written=0;
                for(int32 I=0;I<Pages;++I)
                {
                    if(UploadIds[I]<=Written)continue;
                    FMemory::Memcpy(Pixels+TableSize+Written*PageSize,
                        Atlas.GetData()+TableSize+I*PageSize,PageSize*sizeof(FColor));
                    ++Written;
                }
                UploadIds.Empty();
            }
            Data.Unlock();
            Texture->UpdateResource();
        }
        else if(Dirty.Num() || TableDirty)
        {
            auto Rows=[&](int Start,int Num)
            {
                const uint32 Bytes=Num*Width*sizeof(FColor);
                auto* Buffer=(uint8*)FMemory::Malloc(Bytes);
                FMemory::Memcpy(Buffer,Atlas.GetData()+Start*Width,Bytes);
                Texture->UpdateTextureRegions(0,1,new FUpdateTextureRegion2D(0,Start,0,0,Width,Num),
                    Width*4,4,Buffer,[](uint8* Source,const FUpdateTextureRegion2D* Regions)
                    { FMemory::Free(Source);delete Regions; });
            };
            if(TableDirty)Rows(0,TableRows);
            Dirty.Sort();
            for(int I=0;I<Dirty.Num();)
            {
                const int First=Dirty[I++];
                int Last=First;
                while(I<Dirty.Num() && Dirty[I]==Last+1)Last=Dirty[I++];
                Rows(TableRows+First*PageRows,(Last-First+1)*PageRows);
            }
        }
        for(int Index:Dirty)Changed[Index]=false;
        Resize=TableDirty=false;
        Dirty.Reset();
    }
};
