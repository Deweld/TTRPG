#include "TabletopSession.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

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

    TArray<uint8> Bytes;
    TestTrue(TEXT("Projection encodes successfully"), FTabletopSession::EncodeSnapshot(Snapshot, Bytes));
    FTabletopPlayerSnapshot Decoded;
    TestTrue(TEXT("Projection decodes successfully"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));
    TestTrue(TEXT("Macro name is present without source"), Decoded.Macros.Num() == 1 && Decoded.Macros[0].Name == Shared.Name && Decoded.Macros[0].Source.IsEmpty());
    if (Bytes.IsEmpty()) return false;
    const uint8 WireVersion = Bytes[0];
    Bytes[0] = 1;
    TestFalse(TEXT("Older snapshots need a matching build"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));
    Bytes[0] = WireVersion;
    Bytes.Pop();
    TestFalse(TEXT("Incomplete snapshot is rejected"), FTabletopSession::DecodeSnapshot(Bytes, Decoded));

    FBoardModel Guest;
    TestTrue(TEXT("First projection enters a guest as their player"), FTabletopSession::ApplySnapshot(Guest, MoveTemp(Decoded)));
    TestEqual(TEXT("Guest only has one assigned map"), Guest.Maps.Num(), 1);
    TestTrue(TEXT("Guest sees the assigned map presentation"), Guest.Map().Presentation == EMapPresentation::Diorama);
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
#endif
