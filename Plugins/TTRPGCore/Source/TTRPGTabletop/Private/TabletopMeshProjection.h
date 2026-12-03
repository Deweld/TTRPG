#pragma once

#include "TabletopScenePieces.h"

namespace TTRPG::Tabletop
{
class FTabletopBoardProjection;

struct FProjectedSceneFace
{
    FVector2f Corners[3];
    FLinearColor Material;
    float Depth;
};

class FTabletopMeshProjection
{
public:
    explicit FTabletopMeshProjection(const FTabletopBoardProjection& Projection);

    TArray<FProjectedSceneFace> Project(const FSceneMesh& Mesh, float Degrees) const;
    TArray<FProjectedSceneFace> Project(const FTabletopMiniature& Mesh, float Degrees, FLinearColor Material) const;

    static constexpr float HeightScale = .77f;
    static constexpr float MinimumDetailedScale = 15.f;

private:
    void AddFace(TArray<FProjectedSceneFace>& Faces, FVector3f A, FVector3f B, FVector3f C,
        FLinearColor Material) const;

    FVector2f East;
    FVector2f South;
    float Lift;
    FVector3f DepthAxis;
};
}
