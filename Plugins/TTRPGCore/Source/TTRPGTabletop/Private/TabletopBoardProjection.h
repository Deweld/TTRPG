#pragma once

#include "Math/TransformCalculus2D.h"

struct FGeometry;
struct FPaintGeometry;

namespace TTRPG::Tabletop
{
struct FMapData;

// Converts between board units and widget-local pixels. The inverse is shared by every board interaction.
class FTabletopBoardProjection
{
public:
    FTabletopBoardProjection(const FMapData& Map, FVector2D ViewSize, FVector2D Pan, float Zoom);

    FVector2D ToScreen(FVector2D Point) const;
    FVector2D FromScreen(FVector2D Point) const;
    FVector2D ZoomPanDelta(FVector2D Anchor, float NewZoom) const;
    float CellSize() const { return Scale; }
    bool IsDiorama() const { return bDiorama; }

    FPaintGeometry PaintGeometry(const FGeometry& Geometry, FVector2D BoardOrigin, FVector2D BoardSize,
        FVector2D ScreenOffset = FVector2D::ZeroVector) const;

private:
    FMatrix2x2d Basis;
    FMatrix2x2d InverseBasis;
    FVector2D ScreenCenter;
    FVector2D ScreenOrigin;
    float ZoomFactor;
    float Scale;
    bool bDiorama;
};
}
