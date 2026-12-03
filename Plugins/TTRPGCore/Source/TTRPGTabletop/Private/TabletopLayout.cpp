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
    if (Map().Walls.Contains(Cell)) return {ELayoutCellKind::Wall, 0};
    const FMapLight* Light = Map().Lights.FindByPredicate([Cell](const FMapLight& L) { return L.Cell == Cell; });
    return Light ? FLayoutCellState{ELayoutCellKind::Light, Light->Range} : FLayoutCellState{};
}

bool FBoardModel::CanSetWall(FIntPoint Cell, bool bAdd) const
{
    return IsInside(Cell) && (!bAdd || (LayoutCell(Cell).Kind != ELayoutCellKind::Light && !TokenAt(Cell, false)));
}

bool FBoardModel::CollectWallStroke(FIntPoint From, FIntPoint To, bool bAdd, TSet<FIntPoint>& Cells) const
{
    if (!CanEditMap() || !IsInside(From) || !IsInside(To)) return false;

    const FVector2D Start = Map().Center(From);
    const FVector2D End = Map().Center(To);
    const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start).Size() * 3));
    bool bHasEditableCell = false;
    for (int32 Step = 0; Step <= Steps; ++Step)
    {
        const FIntPoint Cell = Map().CellFromPoint(FMath::Lerp(Start, End, double(Step) / Steps));
        if (!CanSetWall(Cell, bAdd)) continue;

        bHasEditableCell = true;
        if (Map().Walls.Contains(Cell) != bAdd) Cells.Add(Cell);
    }
    return bHasEditableCell;
}

void FBoardModel::CollectWallRectangle(FIntPoint From, FIntPoint To, bool bAdd, TSet<FIntPoint>& Cells) const
{
    if (!CanEditMap() || !IsInside(From) || !IsInside(To)) return;

    const FIntPoint Min(FMath::Min(From.X, To.X), FMath::Min(From.Y, To.Y));
    const FIntPoint Max(FMath::Max(From.X, To.X), FMath::Max(From.Y, To.Y));
    for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
    {
        for (int32 X = Min.X; X <= Max.X; ++X)
        {
            const FIntPoint Cell(X, Y);
            if (Map().Walls.Contains(Cell) != bAdd && CanSetWall(Cell, bAdd)) Cells.Add(Cell);
        }
    }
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

    const FLayoutCellState Wall{ELayoutCellKind::Wall, 0};
    const FLayoutCellState Empty;
    FLayoutEdit Edit;
    for (const FIntPoint Cell : Cells)
    {
        if (Map().Walls.Contains(Cell) != bAdd && CanSetWall(Cell, bAdd))
            Edit.Add({Cell, bAdd ? Empty : Wall, bAdd ? Wall : Empty});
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
    const FLayoutCellState After = bRemove ? FLayoutCellState{} : FLayoutCellState{ELayoutCellKind::Light, Range};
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
        if (!IsInside(Change.Cell) || Actual.Kind != Expected.Kind || Actual.LightRange != Expected.LightRange
            || (Target.Kind == ELayoutCellKind::Wall && TokenAt(Change.Cell, false))) return false;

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
