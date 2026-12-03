#include "TabletopMeshProjection.h"
#include "TabletopBoardProjection.h"

namespace TTRPG::Tabletop
{
namespace
{
FVector3f Rotate(FVector3f V,float Cos,float Sin)
{
    return FVector3f(V.X*Cos-V.Y*Sin,V.X*Sin+V.Y*Cos,V.Z);
}

void SortFaces(TArray<FProjectedSceneFace>& Faces)
{
    Faces.Sort([](const FProjectedSceneFace& A,const FProjectedSceneFace& B){return A.Depth<B.Depth;});
}
}

FTabletopMeshProjection::FTabletopMeshProjection(const FTabletopBoardProjection& Projection)
    : East((Projection.ToScreen(FVector2D(1,0))-Projection.ToScreen(FVector2D::ZeroVector))/Projection.CellSize()),
      South((Projection.ToScreen(FVector2D(0,1))-Projection.ToScreen(FVector2D::ZeroVector))/Projection.CellSize()),
      Lift(Projection.VerticalLift()),
      DepthAxis(Projection.Depth(FVector2D(1,0),0),Projection.Depth(FVector2D(0,1),0),Projection.Depth(FVector2D::ZeroVector,1))
{
}

void FTabletopMeshProjection::AddFace(TArray<FProjectedSceneFace>& Faces,FVector3f A,FVector3f B,FVector3f C,FLinearColor Material) const
{
    auto ProjectPoint=[this](FVector3f V){return East*V.X+South*V.Y-FVector2f(0,V.Z*Lift);};
    const FVector2f P=ProjectPoint(A),Q=ProjectPoint(B),R=ProjectPoint(C);
    const FVector2f U=Q-P,V=R-P;
    if(FMath::Abs(U.X*V.Y-U.Y*V.X)<1.e-7f) return;

    const FVector3f Normal=FVector3f::CrossProduct(B-A,C-A).GetSafeNormal();
    const FVector3f Sun(-.48f,-.31f,.82f);
    const float Shade=.47f+.53f*FMath::Abs(FVector3f::DotProduct(Normal,Sun));
    const float Depth=FVector3f::DotProduct(DepthAxis,(A+B+C)/3.f);
    Faces.Add({{P,Q,R},(Material*Shade).CopyWithNewOpacity(1.f),Depth});
}

TArray<FProjectedSceneFace> FTabletopMeshProjection::Project(const FSceneMesh& Mesh,float Degrees) const
{
    float Sin,Cos;
    FMath::SinCos(&Sin,&Cos,FMath::DegreesToRadians(Degrees));
    TArray<FProjectedSceneFace> Faces;
    Faces.Reserve(Mesh.Num());
    for(const auto& Face:Mesh) AddFace(Faces,Rotate(Face.A,Cos,Sin),Rotate(Face.B,Cos,Sin),Rotate(Face.C,Cos,Sin),Face.Material);
    SortFaces(Faces);
    return Faces;
}

TArray<FProjectedSceneFace> FTabletopMeshProjection::Project(const FTabletopMiniature& Mesh,float Degrees,FLinearColor Material) const
{
    float Sin,Cos;
    FMath::SinCos(&Sin,&Cos,FMath::DegreesToRadians(Degrees));
    TArray<FVector3f> Rotated;
    Rotated.Reserve(Mesh.Vertices.Num());
    for(const FVector3f V:Mesh.Vertices) Rotated.Add(Rotate(V,Cos,Sin));

    TArray<FProjectedSceneFace> Faces;
    Faces.Reserve(Mesh.Triangles.Num());
    for(const FIntVector& Face:Mesh.Triangles) AddFace(Faces,Rotated[Face.X],Rotated[Face.Y],Rotated[Face.Z],Material);
    SortFaces(Faces);
    return Faces;
}
}
