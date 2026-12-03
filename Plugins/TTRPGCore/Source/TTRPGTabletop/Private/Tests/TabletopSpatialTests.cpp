#include "TabletopModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

using namespace TTRPG::Tabletop;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialLayoutTest, "TTRPG.Tabletop.Spatial.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopSpatialLayoutTest::RunTest(const FString&)
{
    FBoardModel Board;
    const int32 MapId = Board.AddMap(TEXT("Three-story keep"), 12, 12, EGrid::Square);
    const FIntVector Ground(4, 4, 0), Upper(4, 4, 1), Sky(4, 4, 2), Ledge(10, 10, 3);
    if (!TestTrue(TEXT("Map was created"), MapId != INDEX_NONE)) return false;
    TestFalse(TEXT("Tactical maps do not accept elevated cells"), Board.Map().ContainsSpace(Upper));
    TestTrue(TEXT("DM enables spatial map editing"), Board.SetMapPresentation(EMapPresentation::Spatial));
    TestTrue(TEXT("Highest supported level is in bounds"), Board.Map().ContainsSpace({4, 4, FMapData::MaxLevel}));
    TestFalse(TEXT("Levels above the editable volume are out of bounds"), Board.Map().ContainsSpace({4, 4, FMapData::MaxLevel + 1}));
    TestFalse(TEXT("Negative levels are out of bounds"), Board.Map().ContainsSpace({4, 4, -1}));
    TestTrue(TEXT("Ground stairs are a spatial edit"), Board.PaintSpatial({Ground}, ESpatialTile::Stairs));
    TestFalse(TEXT("A ground wall cannot overwrite stairs"), Board.PaintWall({4, 4}, true));
    TestTrue(TEXT("Upper floor is a separate edit"), Board.PaintSpatial({Upper, Ledge}, ESpatialTile::Floor));
    TestFalse(TEXT("Shrink cannot cut off the ledge"), Board.ResizeMap(8, 8));

    if (!TestTrue(TEXT("Place a prop on the upper floor"), Board.PlaceSpatial(ETokenKind::Prop, Upper))) return false;
    const int32 PropId = Board.SelectedId;
    if (!TestTrue(TEXT("A token can occupy the same column at ground level"), Board.PlaceSpatial(ETokenKind::NPC, Ground))) return false;
    const FToken* GroundToken = Board.TokenAt({4, 4});
    const FToken* UpperToken = Board.TokenAtSpatial(Upper);
    TestTrue(TEXT("Ground lookup retains the ground token"), GroundToken && GroundToken->Id == Board.SelectedId);
    TestTrue(TEXT("Spatial lookup finds the upper token"), UpperToken && UpperToken->Id == PropId);
    TestFalse(TEXT("Grounded token cannot be placed in unsupported air"), Board.PlaceSpatial(ETokenKind::NPC, Sky));
    TestFalse(TEXT("Erasing a supporting floor fails atomically"), Board.PaintSpatial({Upper, Ledge}, ESpatialTile::Empty));
    TestTrue(TEXT("The other floor was preserved"), Board.Map().HasFloor(Ledge));
    TestFalse(TEXT("Undo cannot drop a grounded token"), Board.UndoLayout());
    TestTrue(TEXT("DM can set a prop to float"), Board.SetTokenTravel(PropId, ETokenTravel::Floating));
    TestTrue(TEXT("Floating prop can move into open air"), Board.MoveSpatial(PropId, Sky));
    TestFalse(TEXT("A floating prop cannot be grounded in midair"), Board.SetTokenTravel(PropId, ETokenTravel::Grounded));

    TestTrue(TEXT("Undo removes the floor edit as a unit"), Board.UndoLayout());
    TestFalse(TEXT("Upper floor was removed"), Board.Map().HasFloor(Upper));
    TestFalse(TEXT("Ledge was removed"), Board.Map().HasFloor(Ledge));
    TestTrue(TEXT("Undo removes the ground stairs"), Board.UndoLayout());
    TestFalse(TEXT("Ground stairs were removed"), Board.Map().SpatialCells.Contains(Ground));
    TestFalse(TEXT("A map with a floating prop cannot become flat"), Board.SetMapPresentation(EMapPresentation::Diorama));
    TestTrue(TEXT("Redo restores the stairs"), Board.RedoLayout());
    TestTrue(TEXT("Redo restores the floor"), Board.RedoLayout());
    TestTrue(TEXT("Floating prop can land on a floor"), Board.MoveSpatial(PropId, Upper));
    TestTrue(TEXT("The prop can be grounded on the floor"), Board.SetTokenTravel(PropId, ETokenTravel::Grounded));
    const int32 DuplicateId = Board.DuplicateMap(MapId);
    if (!TestTrue(TEXT("Duplicate spatial map"), DuplicateId != INDEX_NONE)) return false;
    TestTrue(TEXT("Duplicate retains the elevated layout"), Board.Map().HasFloor(Ledge));
    TestNotNull(TEXT("Duplicate retains placed props at altitude"), Board.TokenAtSpatial(Upper));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialMovementTest, "TTRPG.Tabletop.Spatial.MovementAndSight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopSpatialMovementTest::RunTest(const FString&)
{
    FBoardModel Board;
    const FIntVector Ground(6, 12, 0), Overhead(6, 12, 1), Sky(6, 12, 2), Nearby(7, 12, 3);
    TestTrue(TEXT("Enable spatial rules on the player map"), Board.SetMapPresentation(EMapPresentation::Spatial));
    TestTrue(TEXT("Build a floor above the player's token"), Board.PaintSpatial({Overhead}, ESpatialTile::Floor));
    TestTrue(TEXT("Place the token on that floor"), Board.PlaceSpatial(ETokenKind::NPC, Overhead));
    const int32 ObserverId = Board.SelectedId;
    Board.Map().bVision = true;
    Board.Map().bLimitMovement = true;
    Board.Map().MovementLimit = 10.f;
    Board.SetRole(ERole::Player);
    TestFalse(TEXT("The overhead floor blocks sight from beneath"), Board.IsSpaceVisible(Overhead));
    TestNull(TEXT("Hidden elevated tokens cannot be hit-tested"), Board.TokenAtSpatial(Overhead));
    TestFalse(TEXT("Players cannot enable flying"), Board.SetTokenTravel(1, ETokenTravel::Flying));
    TestFalse(TEXT("Players cannot move another token in three dimensions"), Board.MoveSpatial(2, Sky));
    TestFalse(TEXT("Grounded player cannot reach air"), Board.MoveSpatial(1, Sky));

    Board.SetRole(ERole::DM);
    TestTrue(TEXT("Clear the overhead floor occupant"), Board.MoveSpatial(ObserverId, {7, 13, 0}));
    TestEqual(TEXT("A grounded token cannot jump through the floor above it"), Board.SpatialPathDistance(*Board.Find(1), Overhead), -1.f);
    TestTrue(TEXT("The DM grants flight"), Board.SetTokenTravel(1, ETokenTravel::Flying));
    TestTrue(TEXT("Flight must detour around a closed floor"), Board.SpatialPathDistance(*Board.Find(1), Sky) > 10.f);
    TestTrue(TEXT("Stairs open the floor boundary"), Board.PaintSpatial({Ground}, ESpatialTile::Stairs));
    TestTrue(TEXT("Stairwell permits vertical sight"), Board.HasSpaceSight(Board.Map(), Ground, Sky));
    TestEqual(TEXT("A direct two-level flight costs ten units"), Board.SpatialPathDistance(*Board.Find(1), Sky), 10.f);
    TestTrue(TEXT("A flying token can walk before takeoff"), Board.SetTokenTravel(1, ETokenTravel::Grounded));

    Board.SetRole(ERole::Player);
    TestTrue(TEXT("Grounded token can climb one flight of stairs"), Board.MoveSpatial(1, Overhead));
    TestEqual(TEXT("Walking up stairs spends the vertical distance"), Board.RemainingMovement(*Board.Find(1)), 5.f);
    TestFalse(TEXT("Grounded token cannot climb into open air"), Board.MoveSpatial(1, Sky));
    Board.SetRole(ERole::DM);
    Board.ResetMovement();
    TestTrue(TEXT("Walk back to the ground level"), Board.MoveSpatial(1, Ground));
    TestTrue(TEXT("Enable flight again"), Board.SetTokenTravel(1, ETokenTravel::Flying));
    Board.SetRole(ERole::Player);
    TestTrue(TEXT("Flying player climbs two levels"), Board.MoveSpatial(1, Sky));
    TestEqual(TEXT("Vertical flight consumes the movement budget"), Board.RemainingMovement(*Board.Find(1)), 0.f);
    TestFalse(TEXT("Flight beyond the movement budget fails"), Board.MoveSpatial(1, Nearby));
    TestEqual(TEXT("Rejected flight leaves token position unchanged"), Board.Find(1)->Space(), Sky);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialApprovalTest, "TTRPG.Tabletop.Spatial.ApprovalRevalidatesAltitude",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopSpatialApprovalTest::RunTest(const FString&)
{
    FBoardModel Board;
    TestTrue(TEXT("Enable spatial rules"), Board.SetMapPresentation(EMapPresentation::Spatial));
    TestTrue(TEXT("Both heroes can change altitude"), Board.SetTokenTravel(1, ETokenTravel::Flying)
        && Board.SetTokenTravel(2, ETokenTravel::Floating));
    Board.ToggleCombat();
    Board.SetRole(ERole::Player);
    const FIntVector Destination(9, 12, 2);
    const int32 First = Board.RequestForcedMoveSpatial(2, Destination);
    if (!TestTrue(TEXT("Submit a change in the target's altitude"), First != INDEX_NONE)) return false;
    Board.SetRole(ERole::DM);
    TestTrue(TEXT("The target can move vertically while approval is pending"), Board.MoveSpatial(2, {9, 12, 1}));
    TestFalse(TEXT("A change in the target's altitude invalidates approval"), Board.ResolveForcedMove(First, true));

    Board.SetRole(ERole::Player);
    const int32 Second = Board.RequestForcedMoveSpatial(2, Destination);
    if (!TestTrue(TEXT("Submit again from the updated position"), Second != INDEX_NONE)) return false;
    TestTrue(TEXT("The actor can change altitude during their turn"), Board.MoveSpatial(1, {6, 12, 1}));
    Board.SetRole(ERole::DM);
    TestFalse(TEXT("A change in the actor's altitude invalidates approval"), Board.ResolveForcedMove(Second, true));

    Board.SetRole(ERole::Player);
    const int32 Third = Board.RequestForcedMoveSpatial(2, Destination);
    Board.SetRole(ERole::DM);
    TestTrue(TEXT("Revalidated approval updates all three coordinates"), Board.ResolveForcedMove(Third, true));
    TestEqual(TEXT("Approval reaches the requested altitude"), Board.Find(2)->Space(), Destination);
    TestEqual(TEXT("Forced movement preserves the target's allowance"), Board.Find(2)->MovementSpent, 0.f);
    return true;
}
#endif
