#include "TabletopTerrain.h"
#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
bool FTerrainCell::IsValid() const
{
    return Surface < ETerrainSurface::Count && Piece < ETerrainPiece::Count
        && SurfaceTint < ETerrainTint::Count && PieceTint < ETerrainTint::Count && Rotation < 4
        && (Surface != ETerrainSurface::None || SurfaceTint == ETerrainTint::Natural)
        && (Piece != ETerrainPiece::None || (PieceTint == ETerrainTint::Natural && Rotation == 0));
}

bool FTerrainBrush::IsValid() const
{
    return (Layer == ETerrainLayer::Surface || Layer == ETerrainLayer::Piece)
        && Surface < ETerrainSurface::Count && Piece < ETerrainPiece::Count && Tint < ETerrainTint::Count && Rotation < 4;
}

FTerrainCell FTerrainBrush::Apply(FTerrainCell Cell) const
{
    if (Layer == ETerrainLayer::Surface)
    {
        Cell.Surface = Surface;
        Cell.SurfaceTint = Surface == ETerrainSurface::None ? ETerrainTint::Natural : Tint;
    }
    else if (Layer == ETerrainLayer::Piece)
    {
        Cell.Piece = Piece;
        Cell.PieceTint = Piece == ETerrainPiece::None ? ETerrainTint::Natural : Tint;
        Cell.Rotation = Piece == ETerrainPiece::None ? 0 : Rotation;
    }
    return Cell;
}

bool FBoardModel::CollectTerrainStroke(FIntPoint From, FIntPoint To, const FTerrainBrush& Brush, TSet<FIntPoint>& Cells) const
{
    if (!Brush.IsValid()) return false;

    const FMapData& Board = Map();
    return VisitLayoutStroke(From, To, [&Board, &Brush, &Cells](FIntPoint Cell)
    {
        const FTerrainCell Existing = Board.Terrain.FindRef(Cell);
        if (Brush.Apply(Existing) != Existing) Cells.Add(Cell);
        return true;
    });
}

void FBoardModel::CollectTerrainRectangle(FIntPoint From, FIntPoint To, const FTerrainBrush& Brush, TSet<FIntPoint>& Cells) const
{
    if (!Brush.IsValid()) return;

    const FMapData& Board = Map();
    VisitLayoutRectangle(From, To, [&Board, &Brush, &Cells](FIntPoint Cell)
    {
        const FTerrainCell Existing = Board.Terrain.FindRef(Cell);
        if (Brush.Apply(Existing) != Existing) Cells.Add(Cell);
    });
}

bool FBoardModel::PaintTerrain(const TSet<FIntPoint>& Cells, const FTerrainBrush& Brush)
{
    if (!CanEditMap() || !Brush.IsValid() || Cells.Num() > Map().Width * Map().Height) return false;

    TArray<FLayoutCellChange> Edit;
    Edit.Reserve(Cells.Num());
    for (FIntPoint Cell : Cells)
    {
        if (!IsInside(Cell)) return false;
        const FLayoutCellState Before = LayoutCell(Cell);
        FLayoutCellState After = Before;
        After.Terrain = Brush.Apply(Before.Terrain);
        if (Before != After) Edit.Add({Cell, Before, After});
    }
    if (!CommitLayoutEdit(MoveTemp(Edit))) return false;

    Log(Brush.Layer == ETerrainLayer::Surface ? TEXT("Terrain surface updated.") : TEXT("Terrain pieces updated."));
    return true;
}
}
