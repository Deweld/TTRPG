#include "TabletopSession.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TabletopSessionMiniatures.h"

using namespace TTRPG::Tabletop;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionAuthorityTest, "TTRPG.Tabletop.Session.HostCommands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionAuthorityTest::RunTest(const FString&)
{
    FBoardModel Host;
    Host.EnterSession(ERole::DM, 2);
    Host.SwitchMap(2);
    Host.SetWorkspace(EWorkspace::MapEditor);
    Host.SelectedId = 17;
    FTabletopSession Session(Host);

    const FPlayerCommand Move{EPlayerCommand::Move, 1, 0, {6, 13}, {}};
    TestFalse(TEXT("Unknown transport identity cannot issue commands"), Session.ApplyPlayerCommand(3, 1, Move));
    TestFalse(TEXT("Player 2 cannot move Player 1's token"), Session.ApplyPlayerCommand(2, 1, Move));
    TestFalse(TEXT("A flat map rejects movement with an explicit level"),
        Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Move, 1, 0, {6, 13}, {}, 0}));
    TestTrue(TEXT("Player moves an owned token on their assigned map"), Session.ApplyPlayerCommand(1, 1, Move));
    TestEqual(TEXT("Host state records accepted location"), Host.Find(1)->Cell, FIntPoint(6, 13));
    TestEqual(TEXT("Host keeps browsing map"), Host.ActiveMapId, 2);
    TestEqual(TEXT("Host keeps viewed player"), Host.ViewingPlayerId, 2);
    TestTrue(TEXT("Host keeps role and workspace"), Host.IsDM() && Host.Workspace == EWorkspace::MapEditor);
    TestEqual(TEXT("Host keeps selection"), Host.SelectedId, 17);

    TestTrue(TEXT("Owned HP is editable"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::SetHP, 1, 17, {}, {}}));
    TestTrue(TEXT("Owned name is editable"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Rename, 1, 0, {}, TEXT("Named character")}));
    TestEqual(TEXT("Rename preserves latest HP"), Host.Find(1)->HP, 17);
    TestFalse(TEXT("Player cannot exceed DM-owned max HP"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::SetHP, 1, 999, {}, {}}));
    TestFalse(TEXT("Unknown dice are rejected"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Roll, 1, 21, {}, {}}));
    TestTrue(TEXT("A standard die rolls on the host"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Roll, 1, 8, {}, {}}));

    FTabletopPlayerSnapshot OtherPlayer;
    TestTrue(TEXT("Another player on the same map gets a snapshot"), Session.BuildSnapshot(2, OtherPlayer));
    TestTrue(TEXT("Same-map visible rolls are shared"), OtherPlayer.Activity.Num() == 1 && OtherPlayer.Activity[0].Contains(TEXT("rolled d8")));
    TestTrue(TEXT("Host can transfer the second player"), Host.AssignPlayer(2, 2));
    TestFalse(TEXT("An action from the prior map is denied after transfer"), Session.ApplyPlayerCommand(2, 1, {EPlayerCommand::SetHP, 2, 5, {}, {}}));
    TestTrue(TEXT("An action from the newly assigned map works"), Session.ApplyPlayerCommand(2, 2, {EPlayerCommand::SetHP, 2, 5, {}, {}}));
    TestTrue(TEXT("Transferred player still gets a snapshot"), Session.BuildSnapshot(2, OtherPlayer));
    TestTrue(TEXT("Rolls from another map are omitted"), OtherPlayer.Activity.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionPrivacyTest, "TTRPG.Tabletop.Session.FilteredSnapshotAndWire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionPrivacyTest::RunTest(const FString&)
{
    FBoardModel Host;
    Host.EnterSession(ERole::DM);
    Host.Map().ImagePath = TEXT("private-background.png");
    Host.Map().Presentation = EMapPresentation::Diorama;
    Host.Map().bVision = true;
    Host.Map().Links = {{TEXT("Player link"), TEXT("https://example.com/player"), true}, {TEXT("Private link"), TEXT("https://example.com/dm"), false}};
    Host.Map().bCombat = true;
    Host.Map().TurnOrder = {4, 1, 2, 3};
    Host.Map().TurnIndex = 0;
    Host.Tokens[0].VisionRange = 10;
    Host.Tokens[0].Sheet.Notes = TEXT("Own notes");
    Host.Tokens[1].Cell = {7, 12};
    Host.Tokens[1].Sheet.Notes = TEXT("Private notes");
    Host.Tokens[1].Attributes.Add(TEXT("secret"), 42);
    const FIntPoint VisibleTerrainCell(7, 12);
    const FIntPoint UnseenTerrainCell(16, 7);
    const FTerrainCell Terrain{ETerrainSurface::Wood, ETerrainPiece::Arch, ETerrainTint::Gold, ETerrainTint::Slate, 3};
    Host.Map().Terrain.Add(VisibleTerrainCell, Terrain);
    Host.Map().Terrain.Add(UnseenTerrainCell, Terrain);

    FTabletopScript Shared;
    Shared.Id = 1;
    Shared.Name = TEXT("Shared macro");
    Shared.Source = TEXT("assert(token(2).attrs.secret == nil); set_attr(self_id,'hp',12); log('Private macro result')");
    Shared.bPlayerCallable = true;
    Host.Scripts.Add(Shared);
    FTabletopScript Private = Shared;
    Private.Id = 2;
    Private.Name = TEXT("Private macro");
    Private.bPlayerCallable = false;
    Host.Scripts.Add(Private);
    Host.Touch();

    FTabletopSession Session(Host);
    FString MacroMessage = TEXT("Stale output from a prior call");
    TestFalse(TEXT("Private macro stays uncallable"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Macro, 1, 2, {}, {}}, &MacroMessage));
    TestTrue(TEXT("Rejected macro does not return private diagnostics or stale output"), MacroMessage.IsEmpty());
    TestTrue(TEXT("Published macro executes under player visibility and permissions"), Session.ApplyPlayerCommand(1, 1, {EPlayerCommand::Macro, 1, 1, {}, {}}, &MacroMessage));
    TestEqual(TEXT("Macro updated the invoking token on the host"), Host.Find(1)->HP, 12);
    TestTrue(TEXT("Published macro returns its newly generated output"), MacroMessage.Contains(TEXT("Private macro result")));

    FTabletopPlayerSnapshot Snapshot;
    TestTrue(TEXT("Known player receives a projection"), Session.BuildSnapshot(1, Snapshot));
    TestEqual(TEXT("Token visibility filters hidden and out-of-sight NPCs"), Snapshot.Tokens.Num(), 2);
    TestEqual(TEXT("A hidden combatant never appears as active"), Snapshot.Map.TurnIndex, INDEX_NONE);
    TestFalse(TEXT("Unseen walls are omitted"), Snapshot.Map.Walls.Contains(FIntPoint(22, 5)));
    TestEqual(TEXT("Only published links are included"), Snapshot.Map.Links.Num(), 1);
    TestTrue(TEXT("Managed image reference stays local"), Snapshot.Map.ImagePath.IsEmpty());
    TestTrue(TEXT("Host presentation is included in the projection"), Snapshot.Map.Presentation == EMapPresentation::Diorama);
    TestTrue(TEXT("Caller-only macro output does not enter the snapshot activity"), Snapshot.Activity.IsEmpty());
    TestTrue(TEXT("Only visible terrain reaches the projection"), Snapshot.Map.Terrain.Num() == 1
        && Snapshot.Map.Terrain.FindRef(VisibleTerrainCell) == Terrain && !Snapshot.Map.Terrain.Contains(UnseenTerrainCell));

    TArray<uint8> Bytes;
    TestTrue(TEXT("Projection encodes successfully"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes));
    FTabletopPlayerSnapshot Decoded;
    TestTrue(TEXT("Projection decodes successfully"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));
    TestTrue(TEXT("Macro name is present without source"), Decoded.Macros.Num() == 1 && Decoded.Macros[0].Name == Shared.Name && Decoded.Macros[0].Source.IsEmpty());
    if (Bytes.IsEmpty()) return false;
    const uint8 WireVersion = Bytes[0];
    Bytes[0] = 3;
    TestFalse(TEXT("Older snapshots need a matching build"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));
    Bytes[0] = WireVersion;
    Bytes.Pop();
    TestFalse(TEXT("Incomplete snapshot is rejected"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));

    FBoardModel Guest;
    TestTrue(TEXT("First projection enters a guest as their player"), FTabletopSession::ApplySnapshot(Guest, MoveTemp(Decoded)));
    TestEqual(TEXT("Guest only has one assigned map"), Guest.Maps.Num(), 1);
    TestTrue(TEXT("Guest sees the assigned map presentation"), Guest.Map().Presentation == EMapPresentation::Diorama);
    TestTrue(TEXT("Guest receives both terrain layers, their tints and rotation"), Guest.Map().Terrain.FindRef(VisibleTerrainCell) == Terrain);
    TestFalse(TEXT("Guest cannot switch to DM"), Guest.IsDMEntry());
    TestTrue(TEXT("Visibility mask matches the host"), Guest.IsCellVisible({7, 12}) && !Guest.IsCellVisible({16, 7}));
    const FToken* Owned = Guest.Find(1);
    const FToken* Other = Guest.Find(2);
    TestTrue(TEXT("Owned sheet retains notes"), Owned && Owned->Sheet.Notes == TEXT("Own notes"));
    TestTrue(TEXT("Another player's notes, custom attributes and owner ID are excluded"), Other && Other->Sheet.Notes.IsEmpty() && Other->Attributes.IsEmpty() && Other->OwnerId == 0);

    Guest.Status = MacroMessage;
    TestTrue(TEXT("A later board projection is applied"), FTabletopSession::ApplySnapshot(Guest, MoveTemp(Snapshot)));
    TestEqual(TEXT("Later projections preserve caller-only macro output"), Guest.Status, MacroMessage);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionTerrainWireTest, "TTRPG.Tabletop.Session.TerrainWireValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionTerrainWireTest::RunTest(const FString&)
{
    FTabletopPlayerSnapshot Snapshot;
    const FIntPoint First(4, 5), Second(5, 5);
    const FTerrainCell Grass{ETerrainSurface::Grass, ETerrainPiece::None, ETerrainTint::Moss, ETerrainTint::Natural, 0};
    const FTerrainCell Rock{ETerrainSurface::None, ETerrainPiece::Boulder, ETerrainTint::Natural, ETerrainTint::Slate, 1};
    Snapshot.Map.Terrain.Add(First, Grass);
    Snapshot.Map.Terrain.Add(Second, Rock);
    TArray<uint8> Ordered;
    TestTrue(TEXT("Projection encodes a paint layer and a shape layer"), FTabletopSession::EncodeSnapshot(Snapshot, Ordered));

    Snapshot.Map.Terrain.Reset();
    Snapshot.Map.Terrain.Add(Second, Rock);
    Snapshot.Map.Terrain.Add(First, Grass);
    TArray<uint8> Reordered;
    TestTrue(TEXT("Terrain insertion order does not affect wire bytes"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered) && Ordered == Reordered);

    Snapshot.Map.Terrain.FindChecked(Second).Rotation = 4;
    TestFalse(TEXT("Impossible piece rotation is rejected"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    Snapshot.Map.Terrain.FindChecked(Second) = Rock;
    Snapshot.Map.bVision = true;
    Snapshot.VisibleCells = {First};
    TestFalse(TEXT("A projection cannot serialize terrain outside its visibility mask"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionMiniatureWireTest, "TTRPG.Tabletop.Session.MiniatureWireValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionMiniatureWireTest::RunTest(const FString&)
{
    constexpr int32 Side = 30;
    FTabletopMiniature Dense;
    Dense.Name = TEXT("Private source filename");
    for (int32 Y = 0; Y < Side; ++Y)
    {
        for (int32 X = 0; X < Side; ++X)
        {
            Dense.Vertices.Emplace(float(X) * .025f - .3625f, float(Y) * .025f - .3625f, .2f);
            if (X == 0 || Y == 0) continue;
            const int32 Index = Y * Side + X;
            Dense.Triangles.Emplace(Index, Index - 1, Index - Side);
            Dense.Triangles.Emplace(Index - Side, Index - 1, Index - Side - 1);
        }
    }
    const auto Mesh = BuildSessionMiniature(Dense);
    if (!TestTrue(TEXT("Dense tabletop geometry reduces to a bounded display mesh"), Mesh.IsValid())) return false;
    TestTrue(TEXT("Projected model fits a single asset slot"), Mesh->Triangles.Num() <= MaxSessionMiniatureTriangles
        && Mesh->Vertices.Num() <= MaxSessionMiniatureVertices && !Mesh->Triangles.IsEmpty());
    TestTrue(TEXT("Projection retains shape without the source filename"), Mesh->Name.IsEmpty());

    FTabletopPlayerSnapshot Snapshot;
    Snapshot.Player.MapId = Snapshot.Map.Id;
    FToken& Token = Snapshot.Tokens.AddDefaulted_GetRef();
    Token.Id = 1;
    Token.Cell = FIntPoint(1, 1);
    const FGuid Id = FGuid::NewGuid();
    Token.MiniatureId = Id;
    Snapshot.Miniatures.Add(Id, Mesh);
    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("Visible mesh can travel as a bounded dictionary entry"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes))) return false;
    FTabletopPlayerSnapshot Decoded;
    if (!TestTrue(TEXT("Mesh projection decodes"), FTabletopSession::DecodeSnapshot(Bytes, Decoded))) return false;
    const auto DecodedMesh = Decoded.Miniatures.FindRef(Id);
    if (!TestTrue(TEXT("Decoded geometry is retained by its ID"), DecodedMesh.IsValid())) return false;
    TestTrue(TEXT("Mesh vertex and face counts round trip"), DecodedMesh->Triangles == Mesh->Triangles
        && DecodedMesh->Vertices.Num() == Mesh->Vertices.Num());
    TestTrue(TEXT("Wire positions preserve the display shape to the quantization tolerance"),
        DecodedMesh->Vertices[0].Equals(Mesh->Vertices[0], .001f));

    FBoardModel Guest;
    TestTrue(TEXT("Projection updates a guest board"), FTabletopSession::ApplySnapshot(Guest, MoveTemp(Decoded)));
    TestTrue(TEXT("Guest resolves the visible attachment without a local file"), Guest.ResolveMiniature(Id).IsValid());
    Snapshot.Tokens[0].MiniatureId.Invalidate();
    TestFalse(TEXT("An unattached miniature must never enter the wire payload"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes));
    Snapshot.Tokens[0].MiniatureId = Id;
    auto Malformed = MakeShared<FTabletopMiniature>(*Mesh);
    Malformed->Triangles[0].X = 65536;
    Snapshot.Miniatures.Add(Id, Malformed);
    TestFalse(TEXT("Out-of-range face indexes are rejected before integer packing"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes));
    Snapshot.Miniatures.Reset();
    TestFalse(TEXT("A reference without its mesh is rejected"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes));
    Snapshot.Tokens[0].MiniatureId.Invalidate();
    TestTrue(TEXT("Applying the next projection removes hidden geometry from guest state"),
        FTabletopSession::ApplySnapshot(Guest, MoveTemp(Snapshot)) && !Guest.ResolveMiniature(Id));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionSpatialTest, "TTRPG.Tabletop.Session.SpatialFlightAndVisibility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionSpatialTest::RunTest(const FString&)
{
    FBoardModel Host;
    Host.EnterSession(ERole::DM);
    Host.SetWorkspace(EWorkspace::MapEditor);
    const int32 MapId = Host.AddMap(TEXT("Floating courtyard"), 12, 12, EGrid::Square);
    if (!TestTrue(TEXT("Host creates a spatial map for the participants"), MapId != INDEX_NONE
        && Host.SetMapPresentation(EMapPresentation::Spatial) && Host.AssignPlayer(1, MapId) && Host.AssignPlayer(2, MapId))) return false;
    if (!TestTrue(TEXT("Host prepares one flyer and one grounded token"),
        Host.MoveSpatial(1, {3, 3, 0}) && Host.MoveSpatial(2, {9, 9, 0}) && Host.SetTokenTravel(1, ETokenTravel::Flying))) return false;

    FTabletopSession Session(Host);
    const FPlayerCommand Rise{EPlayerCommand::Move, 1, 0, {3, 3}, {}, 2};
    TestFalse(TEXT("Another participant cannot fly the owner's token"), Session.ApplyPlayerCommand(2, MapId, Rise));
    TestFalse(TEXT("Stale map identifiers cannot move a spatial token"), Session.ApplyPlayerCommand(1, 1, Rise));
    TestFalse(TEXT("A grounded guest cannot rise into unsupported air"),
        Session.ApplyPlayerCommand(2, MapId, {EPlayerCommand::Move, 2, 0, {9, 9}, {}, 1}));
    TestFalse(TEXT("An out-of-range elevation request is denied"),
        Session.ApplyPlayerCommand(1, MapId, {EPlayerCommand::Move, 1, 0, {3, 3}, {}, FMapData::MaxLevel + 1}));
    TestTrue(TEXT("Guest rises to an explicitly selected level"), Session.ApplyPlayerCommand(1, MapId, Rise));
    TestEqual(TEXT("Host updates the requested altitude"), Host.Find(1)->Space(), FIntVector(3, 3, 2));

    if (!TestTrue(TEXT("Host enables floating for the other token"), Host.SetTokenTravel(2, ETokenTravel::Floating))) return false;
    Host.ToggleCombat();
    const FPlayerCommand Lift{EPlayerCommand::ForcedMove, 2, 0, {9, 9}, {}, 1};
    TestFalse(TEXT("The guest whose turn is inactive cannot propose forced movement"),
        Session.ApplyPlayerCommand(2, MapId, {EPlayerCommand::ForcedMove, 1, 0, {3, 3}, {}, 3}));
    if (!TestTrue(TEXT("The active guest can propose a forced change in altitude"),
        Session.ApplyPlayerCommand(1, MapId, Lift) && Host.ForcedMoves.Num() == 1)) return false;
    const FForcedMove& Proposal = Host.ForcedMoves[0];
    TestTrue(TEXT("The proposal preserves actor, target, and requested altitudes"),
        Proposal.ActorLevel == 2 && Proposal.TargetLevel == 0 && Proposal.DestinationLevel == 1);
    TestEqual(TEXT("A pending proposal leaves the target on the ground"), Host.Find(2)->Level, 0);
    TestTrue(TEXT("The DM can approve the request"), Host.ResolveForcedMove(Proposal.Id, true));
    TestEqual(TEXT("The target moves to the approved level"), Host.Find(2)->Space(), FIntVector(9, 9, 1));
    Host.ToggleCombat();

    const FIntVector VisibleFloor(4, 3, 2);
    const FIntVector HiddenFloor(11, 11, 10);
    Host.Map().SpatialCells.Add(VisibleFloor, {ESpatialTile::Floor, {}});
    Host.Map().SpatialCells.Add(HiddenFloor, {ESpatialTile::Floor, {}});
    Host.Tokens[0].VisionRange = 10.f;
    Host.Map().bVision = true;
    Host.Touch();
    FTabletopPlayerSnapshot Snapshot;
    if (!TestTrue(TEXT("Host can project a spatial map"), Session.BuildSnapshot(1, Snapshot))) return false;
    TestTrue(TEXT("Guest receives only observed elevated layout"), Snapshot.Map.SpatialCells.Contains(VisibleFloor)
        && !Snapshot.Map.SpatialCells.Contains(HiddenFloor));
    TestTrue(TEXT("An unseen participant is absent"), Snapshot.Tokens.Num() == 1 && Snapshot.Tokens[0].Id == 1);

    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("Spatial snapshot encodes"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes))) return false;
    FTabletopPlayerSnapshot Decoded;
    if (!TestTrue(TEXT("Spatial snapshot decodes"), FTabletopSession::DecodeSnapshot(Bytes, Decoded))) return false;
    FBoardModel Guest;
    if (!TestTrue(TEXT("Guest applies the spatial projection"), FTabletopSession::ApplySnapshot(Guest, MoveTemp(Decoded)))) return false;
    const FToken* Flyer = Guest.Find(1);
    TestTrue(TEXT("Guest retains token elevation and travel mode"),
        Flyer && Flyer->Space() == FIntVector(3, 3, 2) && Flyer->Travel == ETokenTravel::Flying);
    TestTrue(TEXT("Guest respects the host's per-level visibility"),
        Guest.IsSpaceVisible(VisibleFloor) && !Guest.IsSpaceVisible(HiddenFloor));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSessionSpatialWireValidationTest, "TTRPG.Tabletop.Session.SpatialWireValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSessionSpatialWireValidationTest::RunTest(const FString&)
{
    FTabletopPlayerSnapshot Snapshot;
    Snapshot.Map.Presentation = EMapPresentation::Spatial;
    Snapshot.Map.bVision = true;
    const FIntVector GroundStair(1, 2, 0), UpperLanding(1, 2, 1), FloatingToken(2, 2, 1);
    Snapshot.VisibleCells.Add({1, 2});
    Snapshot.VisibleUpperSpaces = {UpperLanding, FloatingToken};
    Snapshot.Map.SpatialCells.Add(GroundStair, {ESpatialTile::Stairs, {}});
    Snapshot.Map.SpatialCells.Add(UpperLanding, {ESpatialTile::Floor, {}});
    FToken& Token = Snapshot.Tokens.AddDefaulted_GetRef();
    Token.Id = 1;
    Token.Cell = {FloatingToken.X, FloatingToken.Y};
    Token.Level = FloatingToken.Z;
    Token.Travel = ETokenTravel::Floating;
    TArray<uint8> Bytes;
    TestTrue(TEXT("Floating token and visible staircase have a canonical representation"),
        FTabletopSession::EncodeSnapshot(Snapshot, Bytes));

    Swap(Snapshot.VisibleUpperSpaces[0], Snapshot.VisibleUpperSpaces[1]);
    TArray<uint8> Reordered;
    TestTrue(TEXT("Upper visibility packs into a deterministic mask"),
        FTabletopSession::EncodeSnapshot(Snapshot, Reordered) && Reordered == Bytes);
    Snapshot.VisibleUpperSpaces.Add(FloatingToken);
    TestFalse(TEXT("Duplicate visibility coordinates are rejected"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    Snapshot.VisibleUpperSpaces.Pop();
    Snapshot.Map.SpatialCells.Add({11, 11, 8}, {ESpatialTile::Floor, {}});
    TestFalse(TEXT("Unobserved spatial layout cannot be transmitted"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    Snapshot.Map.SpatialCells.Remove({11, 11, 8});
    Token.Travel = ETokenTravel::Grounded;
    TestFalse(TEXT("Grounded tokens require a supporting tile at their altitude"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    Token.Travel = ETokenTravel::Floating;
    Token.Level = -256;
    TestFalse(TEXT("Out-of-range altitudes are rejected before integer packing"), FTabletopSession::EncodeSnapshot(Snapshot, Reordered));
    return true;
}
#endif
