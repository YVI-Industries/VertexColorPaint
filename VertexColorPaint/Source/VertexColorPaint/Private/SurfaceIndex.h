#pragma once
#if WITH_EDITOR
#include "SurfacePainter.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Misc/Crc.h"
#include <algorithm>
// The index only accelerates picking. Stable face numbers refer to source LOD0.
struct FVCPSurfaceIndex
{
    struct FCell
    {
        FBox3f Box{ForceInit};
        int32 First=0, Count=0, Left=-1, Right=-1;
    };
    TArray<FVector3f> V;
    TArray<FIntVector> Faces;
    TArray<int32> Slots;
    TArray<int32> Order;
    TArray<FCell> Cells;
    uint32 Hash=0;
    int32 Build(int32 Start, int32 N)
    {
        int32 I=Cells.AddDefaulted();
        FCell Node;
        Node.First=Start; Node.Count=N;
        for(int32 J=Start; J<Start+N; ++J)
        {
            const FIntVector F=Faces[Order[J]];
            Node.Box+=V[F.X]; Node.Box+=V[F.Y]; Node.Box+=V[F.Z];
        }
        Node.Box=Node.Box.ExpandBy(0.001f);
        if(N>12)
        {
            const FVector3f S=Node.Box.GetSize();
            const int Axis=S.X>S.Y ? (S.X>S.Z?0:2) : (S.Y>S.Z?1:2);
            auto Center=[&](int A){const auto T=Faces[A];return V[T.X][Axis]+V[T.Y][Axis]+V[T.Z][Axis];};
            auto* Begin=Order.GetData()+Start;
            std::nth_element(Begin,Begin+N/2,Begin+N,[&](int A,int B){return Center(A)<Center(B);});
            Node.Left=Build(Start,N/2);
            Node.Right=Build(Start+N/2,N-N/2);
        }
        Cells[I]=Node;
        return I;
    }
    void Prepare()
    {
        if(Cells.Num())return;
        Order.Reserve(Faces.Num());
        for(int I=0;I<Faces.Num();++I)Order.Add(I);
        Build(0,Order.Num());
    }
    bool Read(UStaticMesh* M)
    {
        if(!M->IsMeshDescriptionValid(0)) return false;
        const FMeshDescription* D=M->GetMeshDescription(0);
        if(!D || !D->Triangles().Num()) return false;
        FVector3f Scale(M->GetSourceModel(0).BuildSettings.BuildScale3D);
        V.SetNumZeroed(D->Vertices().GetArraySize());
        for(FVertexID Id:D->Vertices().GetElementIDs()) V[Id.GetValue()]=D->GetVertexPosition(Id)*Scale;
        Faces.Reserve(D->Triangles().Num());
        FStaticMeshConstAttributes Attributes(*D);
        const auto Names=Attributes.GetPolygonGroupMaterialSlotNames();
        TMap<int32,int32> Materials;
        int32 Section=0;
        for (auto Group:D->PolygonGroups().GetElementIDs())
        {
            int32 Slot=M->GetMaterialIndexFromImportedMaterialSlotName(Names[Group]);
            if (Slot<0) Slot=M->GetMaterialIndex(Names[Group]);
            if (Slot<0) Slot=Section;
            Materials.Add(Group.GetValue(),Slot);
            ++Section;
        }
        Slots.Reserve(D->Triangles().Num());
        for(FTriangleID Id:D->Triangles().GetElementIDs())
        {
            const auto T=D->GetTriangleVertices(Id);
            Slots.Add(Materials.FindRef(D->GetTrianglePolygonGroup(Id).GetValue()));
            Faces.Emplace(T[0].GetValue(),T[1].GetValue(),T[2].GetValue());
        }
        Hash=FCrc::MemCrc32(Faces.GetData(),Faces.Num()*sizeof(FIntVector),V.Num());
        return true;
    }
    void Resolve(FVCPMark& M) const
    {
        const auto F=Faces[M.Face];
        const FVector3f A=V[F.X],B=V[F.Y],C=V[F.Z];
        M.Point=A*M.Bary.X+B*M.Bary.Y+C*M.Bary.Z;
        M.Normal=((B-A)^(C-A)).GetSafeNormal();
    }
    void Pick(int32 I,FVector3f O,FVector3f D,float& Best,FVCPMark& Hit) const
    {
        const FCell& Cell=Cells[I];
        float Near=0,Far=Best;
        for(int J=0;J<3;++J)
        {
            if(FMath::Abs(D[J])<1e-10f)
            {
                if(O[J]<Cell.Box.Min[J] || O[J]>Cell.Box.Max[J])return;
                continue;
            }
            float L=(Cell.Box.Min[J]-O[J])/D[J],H=(Cell.Box.Max[J]-O[J])/D[J];
            Near=FMath::Max(Near,FMath::Min(L,H));
            Far=FMath::Min(Far,FMath::Max(L,H));
            if(Far<Near)return;
        }
        if(Cell.Left>=0){Pick(Cell.Left,O,D,Best,Hit);Pick(Cell.Right,O,D,Best,Hit);return;}
        for(int J=Cell.First;J<Cell.First+Cell.Count;++J)
        {
            const auto F=Faces[Order[J]];
            const FVector3f E=V[F.Y]-V[F.X],G=V[F.Z]-V[F.X],P=D^G,Q=O-V[F.X],R=Q^E;
            const float Det=E|P;
            if(FMath::Abs(Det)<1e-9f)continue;
            const float U=(Q|P)/Det,W=(D|R)/Det,T=(G|R)/Det;
            if(U<0 || W<0 || U+W>1 || T<=0 || T>=Best)continue;
            Best=T;Hit.Face=Order[J];Hit.Bary=FVector3f(1-U-W,U,W);
        }
    }
};
#endif
