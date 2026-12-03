#include "TabletopModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

using namespace TTRPG::Tabletop;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopWallGestureTest, "TTRPG.Tabletop.Layout.WallGestures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopWallGestureTest::RunTest(const FString&)
{
    FBoardModel Board;
    const int32 MapId = Board.AddMap(TEXT("Workshop"), 12, 12, EGrid::Hex);
    if (!TestTrue(TEXT("A workshop map was created"), MapId != INDEX_NONE)) return false;
    TestTrue(TEXT("An occupied cell is available for the test"), Board.Place(ETokenKind::NPC, {3, 3}));
    const int32 TokenId = Board.SelectedId;
    TestTrue(TEXT("Place a light before the rectangle"), Board.PlaceLight({4, 3}, 20));
    TestTrue(TEXT("Place a wall before the rectangle"), Board.PaintWall({2, 2}, true));

    TSet<FIntPoint> Cells;
    Board.CollectWallRectangle({5, 4}, {2, 2}, true, Cells);
    TestEqual(TEXT("Preview excludes the token, light, and existing wall"), Cells.Num(), 9);
    TestEqual(TEXT("The preview does not modify the board"), Board.Map().Walls.Num(), 1);
    TestTrue(TEXT("The rectangle is applied"), Board.PaintWalls(Cells, true));
    TestEqual(TEXT("Existing and new walls are present"), Board.Map().Walls.Num(), 10);
    TestTrue(TEXT("Undo removes the rectangle in one step"), Board.UndoLayout());
    TestEqual(TEXT("Undo retains the earlier wall"), Board.Map().Walls.Num(), 1);

    TestTrue(TEXT("A token can move into a previously painted cell"), Board.Move(TokenId, {4, 2}));
    TestFalse(TEXT("Redo cannot put a wall under a token"), Board.RedoLayout());
    TestEqual(TEXT("A blocked redo applies no walls"), Board.Map().Walls.Num(), 1);
    TestTrue(TEXT("Blocked redo stays available"), Board.CanRedoLayout());
    TestTrue(TEXT("Move the token clear again"), Board.Move(TokenId, {3, 3}));
    TestTrue(TEXT("The original rectangle can now be redone"), Board.RedoLayout());
    TestEqual(TEXT("The entire rectangle was restored"), Board.Map().Walls.Num(), 10);

    Cells.Reset();
    Board.CollectWallRectangle({2, 2}, {5, 4}, false, Cells);
    TestTrue(TEXT("Eraser applies in a single edit"), Board.PaintWalls(Cells, false));
    TestEqual(TEXT("Eraser clears all rectangle walls"), Board.Map().Walls.Num(), 0);
    TestEqual(TEXT("Eraser leaves the light in place"), Board.Map().Lights.Num(), 1);
    TestTrue(TEXT("Undo restores all erased walls"), Board.UndoLayout());

    const int32 SecondMapId = Board.AddMap(TEXT("Cellar"), 12, 12, EGrid::Square);
    TestFalse(TEXT("A different map has a separate history"), Board.CanUndoLayout());
    TestTrue(TEXT("A square-grid fast stroke spans every intermediate cell"), Board.PaintStroke({2, 5}, {7, 5}, true));
    TestEqual(TEXT("Fast stroke paints six cells"), Board.Map().Walls.Num(), 6);
    TestTrue(TEXT("Stroke is one undo step"), Board.UndoLayout());
    TestEqual(TEXT("Undo clears the entire stroke"), Board.Map().Walls.Num(), 0);
    TestTrue(TEXT("Return to the edited map"), Board.SwitchMap(MapId));
    TestTrue(TEXT("The earlier map retains redo"), Board.CanRedoLayout());
    TestTrue(TEXT("Reopen the second map"), Board.SwitchMap(SecondMapId));
    TestTrue(TEXT("Resize succeeds"), Board.ResizeMap(10, 10));
    TestFalse(TEXT("Resize clears old geometry history"), Board.CanRedoLayout());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopLayoutHistoryTest, "TTRPG.Tabletop.Layout.LightAndHistoryAuthority",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopLayoutHistoryTest::RunTest(const FString&)
{
    FBoardModel Board;
    const int32 MapId = Board.AddMap(TEXT("Lighting"), 12, 12, EGrid::Square);
    if (!TestTrue(TEXT("A lighting test map was created"), MapId != INDEX_NONE)) return false;
    TestTrue(TEXT("Light placed"), Board.PlaceLight({2, 2}, 25));
    TestTrue(TEXT("Light updated"), Board.PlaceLight({2, 2}, 30));
    TestTrue(TEXT("Light update undone"), Board.UndoLayout());
    TestEqual(TEXT("Undo restores the original light range"),
        Board.Map().Lights.IsValidIndex(0) ? Board.Map().Lights[0].Range : -1.f, 25.f);
    TestTrue(TEXT("Reapplying the same value succeeds"), Board.PlaceLight({2, 2}, 25));
    TestTrue(TEXT("An unchanged light does not discard redo"), Board.CanRedoLayout());
    TestTrue(TEXT("Light range update redone"), Board.RedoLayout());
    TestEqual(TEXT("Redo restores the new light range"),
        Board.Map().Lights.IsValidIndex(0) ? Board.Map().Lights[0].Range : -1.f, 30.f);

    Board.SetWorkspace(EWorkspace::Gameplay);
    TestFalse(TEXT("Locked gameplay cannot undo the draft"), Board.UndoLayout());
    Board.SetWorkspace(EWorkspace::MapEditor);
    TestTrue(TEXT("Return to editing and undo the update"), Board.UndoLayout());
    TestTrue(TEXT("A new light clears the redo stack"), Board.PlaceLight({3, 2}, 20));
    TestFalse(TEXT("The discarded light update cannot be redone"), Board.CanRedoLayout());
    Board.SetRole(ERole::Player);
    TestFalse(TEXT("A player cannot undo layout"), Board.UndoLayout());

    Board.SetRole(ERole::DM);
    const FString Save = Board.ToJson();
    TestTrue(TEXT("Loading the session succeeds"), Board.LoadJson(Save));
    TestTrue(TEXT("Imported map can be reopened"), Board.SwitchMap(MapId));
    TestFalse(TEXT("Undo reflects the current session's edits only"), Board.CanUndoLayout());
    TestEqual(TEXT("Load retains approved lights"), Board.Map().Lights.Num(), 2);
    return true;
}
#endif
