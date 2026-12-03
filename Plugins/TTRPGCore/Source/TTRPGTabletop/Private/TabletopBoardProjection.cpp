#include "TabletopBoardProjection.h"

#include "Layout/Geometry.h"
#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
FTabletopBoardProjection::FTabletopBoardProjection(const FMapData& Map, FVector2D ViewSize, FVector2D Pan, float Zoom,
    double Yaw, double Pitch, int32 FocusLevel)
    : ScreenCenter(ViewSize * .5 + Pan), ZoomFactor(Zoom), bDiorama(Map.Presentation != EMapPresentation::Tactical)
{
    const bool bSpatial = Map.Presentation == EMapPresentation::Spatial;
    if (bDiorama)
    {
        const double Angle = FMath::DegreesToRadians(bSpatial ? Yaw : 25.);
        const double Incline = FMath::DegreesToRadians(FMath::Clamp(Pitch, 18., 80.));
        const double Tilt = bSpatial ? FMath::Sin(Incline) : .66;
        Lift = bSpatial ? FMath::Cos(Incline) : .77;
        const double Cos = FMath::Cos(Angle);
        const double Sin = FMath::Sin(Angle);
        Basis = FMatrix2x2d(Cos, Tilt * Sin, -Sin, Tilt * Cos);
        InverseBasis = Basis.Inverse();
        DepthAxis = FVector(Sin * Lift, Cos * Lift, Tilt);
    }

    const FVector2D Extent = Map.Extent();
    const FVector2D Horizontal = Basis.TransformVector(FVector2D(Extent.X, 0));
    const FVector2D Vertical = Basis.TransformVector(FVector2D(0, Extent.Y));
    const FVector2D FitSize(
        FMath::Abs(Horizontal.X) + FMath::Abs(Vertical.X) + 2.,
        FMath::Abs(Horizontal.Y) + FMath::Abs(Vertical.Y) + (bSpatial ? 3. : 2.));
    Scale = FMath::Max(3.f, FMath::Min(float(ViewSize.X / FitSize.X), float(ViewSize.Y / FitSize.Y))) * Zoom;
    ScreenOrigin = ScreenCenter - Basis.TransformVector(Extent * .5) * Scale;
    if (bSpatial) ScreenOrigin.Y += double(FocusLevel) * Lift * Scale;
}

FVector2D FTabletopBoardProjection::ToScreen(FVector2D Point) const
{
    return ScreenOrigin + Basis.TransformVector(Point) * Scale;
}

FVector2D FTabletopBoardProjection::FromScreen(FVector2D Point) const
{
    return InverseBasis.TransformVector((Point - ScreenOrigin) / Scale);
}

FVector2D FTabletopBoardProjection::ToScreenAtLevel(FVector2D Point, double Level) const
{
    return ToScreen(Point) - FVector2D(0., Level * Lift * Scale);
}

FVector2D FTabletopBoardProjection::FromScreenAtLevel(FVector2D Point, double Level) const
{
    return FromScreen(Point + FVector2D(0., Level * Lift * Scale));
}

double FTabletopBoardProjection::Depth(FVector2D Point, double Level) const
{
    return FVector::DotProduct(DepthAxis, FVector(Point.X, Point.Y, Level));
}

FVector2D FTabletopBoardProjection::ZoomPanDelta(FVector2D Anchor, float NewZoom) const
{
    return (Anchor - ScreenCenter) * (1. - double(NewZoom) / ZoomFactor);
}

FPaintGeometry FTabletopBoardProjection::PaintGeometry(const FGeometry& Geometry, FVector2D BoardOrigin,
    FVector2D BoardSize, FVector2D ScreenOffset) const
{
    const FVector2f Size(BoardSize * Scale);
    const FSlateLayoutTransform Placement(FVector2f(ToScreen(BoardOrigin) + ScreenOffset));
    if (!bDiorama) return Geometry.ToPaintGeometry(Size, Placement);

    const FVector2f X(Basis.TransformVector(FVector2D(1, 0)));
    const FVector2f Y(Basis.TransformVector(FVector2D(0, 1)));
    const FSlateRenderTransform Shape(FMatrix2x2f(X.X, X.Y, Y.X, Y.Y));
    return Geometry.ToPaintGeometry(Size, Placement, Shape, FVector2f::ZeroVector);
}
}
