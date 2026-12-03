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
    FTabletopBoardProjection(const FMapData& Map, FVector2D ViewSize, FVector2D Pan, float Zoom,
        double Yaw = 25., double Pitch = 46., int32 FocusLevel = 0);

    FVector2D ToScreen(FVector2D Point) const;
    FVector2D FromScreen(FVector2D Point) const;
    FVector2D ToScreenAtLevel(FVector2D Point, double Level) const;
    FVector2D FromScreenAtLevel(FVector2D Point, double Level) const;
    double Depth(FVector2D Point, double Level) const;
    FVector2D ZoomPanDelta(FVector2D Anchor, float NewZoom) const;
    float CellSize() const { return Scale; }
    bool IsDiorama() const { return bDiorama; }
    float VerticalLift() const { return float(Lift); }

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
    double Lift = 0.;
    FVector DepthAxis = FVector(0.,1.,1.);
};
}
