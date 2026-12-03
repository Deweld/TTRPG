#include "TabletopSessionMiniatures.h"

namespace TTRPG::Tabletop
{
namespace
{
bool ValidTriangle(const FIntVector& Face, const TArray<FVector3f>& Vertices)
{
    return Vertices.IsValidIndex(Face.X) && Vertices.IsValidIndex(Face.Y) && Vertices.IsValidIndex(Face.Z)
        && Face.X != Face.Y && Face.X != Face.Z && Face.Y != Face.Z;
}

TSharedPtr<FTabletopMiniature> ClusterMiniature(const FTabletopMiniature& Original, int32 CellsAcross)
{
    struct FVertexCluster
    {
        FVector3f Sum = FVector3f::ZeroVector;
        int32 Count = 0;
    };

    TArray<FVertexCluster> Clusters;
    TMap<FIntVector, int32> ClusterIndices;
    TArray<int32> VerticesToClusters;
    VerticesToClusters.Reserve(Original.Vertices.Num());
    for (const FVector3f& Vertex : Original.Vertices)
    {
        const FIntVector Cell(FMath::FloorToInt(Vertex.X * CellsAcross), FMath::FloorToInt(Vertex.Y * CellsAcross),
            FMath::FloorToInt(Vertex.Z * CellsAcross));
        int32* ExistingIndex = ClusterIndices.Find(Cell);
        const int32 Index = ExistingIndex ? *ExistingIndex : Clusters.AddDefaulted();
        if (!ExistingIndex)
        {
            if (Clusters.Num() > MaxSessionMiniatureVertices) return nullptr;
            ClusterIndices.Add(Cell, Index);
        }
        FVertexCluster& Cluster = Clusters[Index];
        Cluster.Sum += Vertex;
        ++Cluster.Count;
        VerticesToClusters.Add(Index);
    }

    auto Result = MakeShared<FTabletopMiniature>();
    Result->Vertices.Reserve(Clusters.Num());
    for (const FVertexCluster& Cluster : Clusters) Result->Vertices.Add(Cluster.Sum / float(Cluster.Count));

    TSet<FIntVector> Faces;
    for (const FIntVector& Triangle : Original.Triangles)
    {
        const FIntVector Face(VerticesToClusters[Triangle.X], VerticesToClusters[Triangle.Y], VerticesToClusters[Triangle.Z]);
        if (!ValidTriangle(Face, Result->Vertices)) continue;

        const int32 Min = FMath::Min3(Face.X, Face.Y, Face.Z);
        const int32 Max = FMath::Max3(Face.X, Face.Y, Face.Z);
        bool bDuplicate = false;
        Faces.Add(FIntVector(Min, Face.X + Face.Y + Face.Z - Min - Max, Max), &bDuplicate);
        if (bDuplicate) continue;
        Result->Triangles.Add(Face);
        if (Result->Triangles.Num() > MaxSessionMiniatureTriangles) return nullptr;
    }
    if (Result->Triangles.IsEmpty()) return nullptr;
    return Result;
}
}

int32 SessionMiniatureWireBytes(const FTabletopMiniature& Miniature)
{
    constexpr int32 GuidBytes = 4 * sizeof(uint32);
    constexpr int32 ArrayCountBytes = 2 * sizeof(int32);
    constexpr int32 CoordinateBytes = 3 * sizeof(uint16);
    return GuidBytes + ArrayCountBytes + CoordinateBytes * (Miniature.Vertices.Num() + Miniature.Triangles.Num());
}

bool IsSessionMiniatureVertex(const FVector3f& Vertex)
{
    return FMath::Abs(Vertex.X) <= .5f && FMath::Abs(Vertex.Y) <= .5f && Vertex.Z >= 0.f && Vertex.Z <= 1.5f;
}

TSharedPtr<const FTabletopMiniature> BuildSessionMiniature(const FTabletopMiniature& Miniature)
{
    if (Miniature.Vertices.IsEmpty() || Miniature.Triangles.IsEmpty()
        || Miniature.Vertices.ContainsByPredicate([](const FVector3f& Vertex) { return !IsSessionMiniatureVertex(Vertex); })
        || Miniature.Triangles.ContainsByPredicate([&](const FIntVector& Face) { return !ValidTriangle(Face, Miniature.Vertices); }))
        return nullptr;

    if (Miniature.Vertices.Num() <= MaxSessionMiniatureVertices && Miniature.Triangles.Num() <= MaxSessionMiniatureTriangles)
    {
        auto Simplified = MakeShared<FTabletopMiniature>();
        Simplified->Vertices = Miniature.Vertices;
        Simplified->Triangles = Miniature.Triangles;
        return Simplified;
    }
    for (int32 CellsAcross : {16, 12, 8, 6, 4})
        if (auto Clustered = ClusterMiniature(Miniature, CellsAcross)) return Clustered;
    return nullptr;
}
}
