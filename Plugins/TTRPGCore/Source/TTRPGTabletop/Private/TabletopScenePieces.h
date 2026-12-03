#pragma once

#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
struct FSceneTriangle
{
    FVector3f A;
    FVector3f B;
    FVector3f C;
    FLinearColor Material;
};

using FSceneMesh = TArray<FSceneTriangle>;

FLinearColor TerrainSurfaceColor(ETerrainSurface Surface);
FLinearColor TerrainTintColor(ETerrainTint Tint);
FLinearColor ApplyTerrainTint(FLinearColor Color, ETerrainTint Tint);
const FSceneMesh& TerrainPieceMesh(ETerrainPiece Piece);
const FSceneMesh& BuiltInTokenMesh(ETokenKind Kind, bool bChest);
}
