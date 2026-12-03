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
    return IsInside(Cell) && (!bAdd || (LayoutCell(Cell).Kind != ELayoutCellKind::Light && !TokenAt(Cell, false)));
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

    FLayoutEdit Edit;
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
    int32 LightCount = Map().Lights.Num();
    for (const FLayoutCellChange& Change : Edit)
    {
        const FLayoutCellState& Expected = bUndo ? Change.After : Change.Before;
        const FLayoutCellState& Target = bUndo ? Change.Before : Change.After;
        const FLayoutCellState Actual = LayoutCell(Change.Cell);
        if (!IsInside(Change.Cell) || Actual != Expected
            || (Target.Kind == ELayoutCellKind::Wall && Actual.Kind != ELayoutCellKind::Wall && TokenAt(Change.Cell, false))) return false;

        LightCount -= Actual.Kind == ELayoutCellKind::Light;
        LightCount += Target.Kind == ELayoutCellKind::Light;
    }
    if (LightCount > MaxMapLights) return false;

    FMapData& Board = Map();
    for (const FLayoutCellChange& Change : Edit)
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
    return true;
}

bool FBoardModel::CommitLayoutEdit(FLayoutEdit Edit)
{
    if (Edit.IsEmpty() || !ApplyLayoutEdit(Edit, false)) return false;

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
