#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
namespace
{
constexpr int32 MaxLayoutEditsPerMap = 32;
constexpr int32 MaxMapLights = 32;
}

FBoardModel::FLayoutCellState FBoardModel::LayoutCell(FIntPoint Cell) const
{
    const FMapData& Board = Map();
    FLayoutCellState State;
    State.Terrain = Board.Terrain.FindRef(Cell);
    if (Board.Walls.Contains(Cell)) State.Kind = ELayoutCellKind::Wall;
    else if (const FMapLight* Light = Board.Lights.FindByPredicate([Cell](const FMapLight& L) { return L.Cell == Cell; }))
    {
        State.Kind = ELayoutCellKind::Light;
        State.LightRange = Light->Range;
    }
    return State;
}

bool FBoardModel::CanSetWall(FIntPoint Cell, bool bAdd) const
{
    return IsInside(Cell) && (!bAdd || (LayoutCell(Cell).Kind != ELayoutCellKind::Light && !TokenAt(Cell, false)
        && Map().SpatialCells.FindRef({Cell.X, Cell.Y, 0}).Tile != ESpatialTile::Stairs));
}

bool FBoardModel::VisitLayoutStroke(FIntPoint From, FIntPoint To, TFunctionRef<bool(FIntPoint)> Visit) const
{
    if (!CanEditMap() || !IsInside(From) || !IsInside(To)) return false;

    const FMapData& Board = Map();
    const FVector2D Start = Board.Center(From);
    const FVector2D End = Board.Center(To);
    const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start).Size() * 3));
    bool bHasEditableCell = false;
    for (int32 Step = 0; Step <= Steps; ++Step)
    {
        const FIntPoint Cell = Board.CellFromPoint(FMath::Lerp(Start, End, double(Step) / Steps));
        if (Board.Contains(Cell)) bHasEditableCell |= Visit(Cell);
    }
    return bHasEditableCell;
}

void FBoardModel::VisitLayoutRectangle(FIntPoint From, FIntPoint To, TFunctionRef<void(FIntPoint)> Visit) const
{
    if (!CanEditMap() || !IsInside(From) || !IsInside(To)) return;

    const FIntPoint Min(FMath::Min(From.X, To.X), FMath::Min(From.Y, To.Y));
    const FIntPoint Max(FMath::Max(From.X, To.X), FMath::Max(From.Y, To.Y));
    for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
    {
        for (int32 X = Min.X; X <= Max.X; ++X)
        {
            Visit(FIntPoint(X, Y));
        }
    }
}

bool FBoardModel::CollectWallStroke(FIntPoint From, FIntPoint To, bool bAdd, TSet<FIntPoint>& Cells) const
{
    return VisitLayoutStroke(From, To, [this, bAdd, &Cells](FIntPoint Cell)
    {
        if (!CanSetWall(Cell, bAdd)) return false;
        if (Map().Walls.Contains(Cell) != bAdd) Cells.Add(Cell);
        return true;
    });
}

void FBoardModel::CollectWallRectangle(FIntPoint From, FIntPoint To, bool bAdd, TSet<FIntPoint>& Cells) const
{
    VisitLayoutRectangle(From, To, [this, bAdd, &Cells](FIntPoint Cell)
    {
        if (Map().Walls.Contains(Cell) != bAdd && CanSetWall(Cell, bAdd)) Cells.Add(Cell);
    });
}

bool FBoardModel::PaintWall(FIntPoint Cell, bool bAdd)
{
    if (!CanEditMap() || !CanSetWall(Cell, bAdd)) return false;

    if (Map().Walls.Contains(Cell) != bAdd)
    {
        TSet<FIntPoint> Cells;
        Cells.Add(Cell);
        return PaintWalls(Cells, bAdd);
    }
    return true;
}

bool FBoardModel::PaintStroke(FIntPoint From, FIntPoint To, bool bAdd)
{
    TSet<FIntPoint> Cells;
    const bool bHasEditableCell = CollectWallStroke(From, To, bAdd, Cells);
    return Cells.IsEmpty() ? bHasEditableCell : PaintWalls(Cells, bAdd);
}

bool FBoardModel::PaintWalls(const TSet<FIntPoint>& Cells, bool bAdd)
{
    if (!CanEditMap()) return false;

    TArray<FLayoutCellChange> Edit;
    for (const FIntPoint Cell : Cells)
    {
        if (Map().Walls.Contains(Cell) != bAdd && CanSetWall(Cell, bAdd))
        {
            const FLayoutCellState Before = LayoutCell(Cell);
            FLayoutCellState After = Before;
            After.Kind = bAdd ? ELayoutCellKind::Wall : ELayoutCellKind::Empty;
            Edit.Add({Cell, Before, After});
        }
    }
    if (!CommitLayoutEdit(MoveTemp(Edit))) return false;

    Log(bAdd ? TEXT("Walls painted. They block movement and line of sight.") : TEXT("Walls erased."));
    return true;
}

bool FBoardModel::PlaceLight(FIntPoint Cell, float Range, bool bRemove)
{
    if (!CanEditMap() || !IsInside(Cell)) return false;

    const FLayoutCellState Before = LayoutCell(Cell);
    if (bRemove && Before.Kind != ELayoutCellKind::Light) return true;
    if (!bRemove)
    {
        if (Before.Kind == ELayoutCellKind::Wall || !FMath::IsFinite(Range) || Range < 1 || Range > 500) return false;
        if (Before.Kind == ELayoutCellKind::Light && Before.LightRange == Range) return true;
    }
    FLayoutCellState After = Before;
    After.Kind = bRemove ? ELayoutCellKind::Empty : ELayoutCellKind::Light;
    After.LightRange = bRemove ? 0 : Range;
    if (!CommitLayoutEdit({{Cell, Before, After}})) return false;

    Log(bRemove ? TEXT("Light removed.") : TEXT("Light placed. Walls block illumination."));
    return true;
}

bool FBoardModel::ApplyLayoutEdit(const FLayoutEdit& Edit, bool bUndo)
{
    FMapData& Board = Map();
    int32 LightCount = Board.Lights.Num();
    for (const FLayoutCellChange& Change : Edit.Ground)
    {
        const FLayoutCellState& Expected = bUndo ? Change.After : Change.Before;
        const FLayoutCellState& Target = bUndo ? Change.Before : Change.After;
        const FLayoutCellState Actual = LayoutCell(Change.Cell);
        if (!IsInside(Change.Cell) || Actual != Expected
            || (Target.Kind == ELayoutCellKind::Wall && Actual.Kind != ELayoutCellKind::Wall && !CanSetWall(Change.Cell, true))) return false;

        LightCount -= Actual.Kind == ELayoutCellKind::Light;
        LightCount += Target.Kind == ELayoutCellKind::Light;
    }
    if (LightCount > MaxMapLights) return false;

    int32 SpatialCount = Board.SpatialCells.Num();
    for (const FSpatialCellChange& Change : Edit.Spatial)
    {
        const FSpatialCell& Expected = bUndo ? Change.After : Change.Before;
        const FSpatialCell& Target = bUndo ? Change.Before : Change.After;
        const FSpatialCell Actual = Board.SpatialCells.FindRef(Change.Position);
        if (Board.Presentation != EMapPresentation::Spatial || !Board.ContainsSpace(Change.Position) || Actual != Expected
            || !Target.IsValid()) return false;
        if (Change.Position.Z == 0 && !Target.IsEmpty()
            && (Target.Tile != ESpatialTile::Stairs || !Target.Terrain.IsEmpty() || Board.HasSpaceWall(Change.Position))) return false;

        const FToken* Token = TokenAtSpatial(Change.Position, false);
        const bool bSupportsToken = Change.Position.Z == 0 || Target.Tile == ESpatialTile::Floor || Target.Tile == ESpatialTile::Stairs;
        if (Token && (Target.Tile == ESpatialTile::Wall || (Token->Travel == ETokenTravel::Grounded && !bSupportsToken))) return false;
        SpatialCount -= !Actual.IsEmpty();
        SpatialCount += !Target.IsEmpty();
    }
    if (SpatialCount > FMapData::MaxSpatialTiles) return false;

    for (const FLayoutCellChange& Change : Edit.Ground)
    {
        const FLayoutCellState& Previous = bUndo ? Change.After : Change.Before;
        const FLayoutCellState& Target = bUndo ? Change.Before : Change.After;
        if (Target.Kind == ELayoutCellKind::Wall) Board.Walls.Add(Change.Cell);
        else if (Previous.Kind == ELayoutCellKind::Wall) Board.Walls.Remove(Change.Cell);

        if (Target.Kind == ELayoutCellKind::Light)
        {
            FMapLight* Light = Board.Lights.FindByPredicate([&Change](const FMapLight& L) { return L.Cell == Change.Cell; });
            if (Light) Light->Range = Target.LightRange;
            else Board.Lights.Add({Change.Cell, Target.LightRange});
        }
        else if (Previous.Kind == ELayoutCellKind::Light)
        {
            Board.Lights.RemoveAll([&Change](const FMapLight& L) { return L.Cell == Change.Cell; });
        }

        if (Target.Terrain != Previous.Terrain)
        {
            if (Target.Terrain.IsEmpty()) Board.Terrain.Remove(Change.Cell);
            else Board.Terrain.Add(Change.Cell, Target.Terrain);
        }
    }
    for (const FSpatialCellChange& Change : Edit.Spatial)
    {
        const FSpatialCell& Target = bUndo ? Change.Before : Change.After;
        if (Target.IsEmpty()) Board.SpatialCells.Remove(Change.Position);
        else Board.SpatialCells.Add(Change.Position, Target);
    }
    return true;
}

bool FBoardModel::CommitLayoutEdit(TArray<FLayoutCellChange> Edit)
{
    return !Edit.IsEmpty() && StoreLayoutEdit({MoveTemp(Edit), {}});
}

bool FBoardModel::CommitSpatialEdit(TArray<FSpatialCellChange> Edit)
{
    return !Edit.IsEmpty() && StoreLayoutEdit({{}, MoveTemp(Edit)});
}

bool FBoardModel::StoreLayoutEdit(FLayoutEdit Edit)
{
    if (!ApplyLayoutEdit(Edit, false)) return false;

    FLayoutHistory& History = LayoutHistory.FindOrAdd(ActiveMapId);
    History.Redo.Reset();
    if (History.Undo.Num() >= MaxLayoutEditsPerMap) History.Undo.RemoveAt(0);
    History.Undo.Add(MoveTemp(Edit));
    return true;
}

bool FBoardModel::CanUndoLayout() const
{
    const FLayoutHistory* History = LayoutHistory.Find(ActiveMapId);
    return CanEditMap() && History && !History->Undo.IsEmpty();
}

bool FBoardModel::CanRedoLayout() const
{
    const FLayoutHistory* History = LayoutHistory.Find(ActiveMapId);
    return CanEditMap() && History && !History->Redo.IsEmpty();
}

bool FBoardModel::StepLayoutHistory(bool bUndo)
{
    if (!CanEditMap()) return false;

    FLayoutHistory* History = LayoutHistory.Find(ActiveMapId);
    if (!History) return false;

    TArray<FLayoutEdit>& Source = bUndo ? History->Undo : History->Redo;
    TArray<FLayoutEdit>& Destination = bUndo ? History->Redo : History->Undo;
    if (Source.IsEmpty()) return false;

    if (!ApplyLayoutEdit(Source.Last(), bUndo))
    {
        Status = TEXT("That layout edit conflicts with the current map. Check for tokens in affected cells.");
        return false;
    }

    Destination.Add(Source.Pop(EAllowShrinking::No));
    Log(bUndo ? TEXT("Layout edit undone.") : TEXT("Layout edit redone."));
    return true;
}

bool FBoardModel::UndoLayout()
{
    return StepLayoutHistory(true);
}

bool FBoardModel::RedoLayout()
{
    return StepLayoutHistory(false);
}
}
