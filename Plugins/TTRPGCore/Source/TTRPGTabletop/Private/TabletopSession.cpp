#include "TabletopSession.h"
#include "TabletopSessionMiniatures.h"

namespace TTRPG::Tabletop
{
namespace
{
const FLocalPlayer* FindPlayer(const FBoardModel& Board, int32 PlayerId)
{
    if (!Board.IsDMEntry() || PlayerId <= 0) return nullptr;
    const FLocalPlayer* Player = Board.Players.FindByPredicate([PlayerId](const FLocalPlayer& Entry)
    {
        return Entry.Id == PlayerId;
    });
    return Player && Board.FindMap(Player->MapId) ? Player : nullptr;
}

// Network commands borrow the board's existing player rule context. Preserve
// the host's current workspace, browsing map and selection across requests.
class FScopedGuestView
{
public:
    FScopedGuestView(FBoardModel& Board, const FLocalPlayer& Player, int32 SelectedId = INDEX_NONE)
        : Role(Board.Role, ERole::Player), Workspace(Board.Workspace, EWorkspace::Gameplay),
          Map(Board.ActiveMapId, Player.MapId), Identity(Board.ViewingPlayerId, Player.Id),
          Selection(Board.SelectedId, SelectedId)
    {
    }

private:
    TGuardValue<ERole> Role;
    TGuardValue<EWorkspace> Workspace;
    TGuardValue<int32> Map;
    TGuardValue<int32> Identity;
    TGuardValue<int32> Selection;
};
}

bool FTabletopSession::ApplyPlayerCommand(int32 AuthenticatedPlayerId, int32 ExpectedMapId, const FPlayerCommand& Command,
    FString* OutMacroMessage)
{
    if (OutMacroMessage) OutMacroMessage->Reset();
    const FLocalPlayer* Player = FindPlayer(Board, AuthenticatedPlayerId);
    if (!Player || Player->MapId != ExpectedMapId) return false;

    const FScopedGuestView Guest(Board, *Player, Command.TokenId);
    const bool bSpatialDestination = Command.Level != INDEX_NONE;
    if (bSpatialDestination
        && ((Command.Kind != EPlayerCommand::Move && Command.Kind != EPlayerCommand::ForcedMove)
            || Board.Map().Presentation != EMapPresentation::Spatial
            || !Board.Map().ContainsSpace({Command.Cell.X, Command.Cell.Y, Command.Level})))
    {
        return false;
    }
    const FIntVector Destination(Command.Cell.X, Command.Cell.Y, Command.Level);
    const FToken* Token = Board.Selected();
    if (Command.Kind == EPlayerCommand::ForcedMove)
    {
        if (!Token) return false;
        const int32 Proposal = bSpatialDestination ? Board.RequestForcedMoveSpatial(Command.TokenId, Destination)
            : Board.RequestForcedMove(Command.TokenId, Command.Cell);
        return Proposal != INDEX_NONE;
    }
    if (Command.Kind == EPlayerCommand::Macro)
    {
        // A map-scoped macro can run without a selection. Explicit selections
        // must belong to the caller; a token-bound macro still rechecks scope.
        if (Command.TokenId != INDEX_NONE && (!Token || !Board.CanControl(*Token))) return false;
        if (!Board.RunScript(Command.Value, Command.TokenId)) return false;
        if (OutMacroMessage) *OutMacroMessage = Board.Status;
        return true;
    }
    if (!Token || !Board.CanControl(*Token)) return false;

    switch (Command.Kind)
    {
    case EPlayerCommand::Move:
        return bSpatialDestination ? Board.MoveSpatial(Command.TokenId, Destination) : Board.Move(Command.TokenId, Command.Cell);
    case EPlayerCommand::Roll:
    {
        const int32 Result = Board.RollDice(Command.Value);
        if (!Result) return false;
        RecordRoll(Command.TokenId, Command.Value, Result);
        return true;
    }
    case EPlayerCommand::Rename:
        return Board.UpdateSheet(Token->Sheet, Command.Text, Token->HP);
    case EPlayerCommand::SetHP:
        return Board.UpdateSheet(Token->Sheet, Token->Name, Command.Value);
    case EPlayerCommand::Notes:
    {
        FCharacterSheet Sheet = Token->Sheet;
        Sheet.Notes = Command.Text;
        return Board.UpdateSheet(Sheet, Token->Name, Token->HP);
    }
    default:
        return false;
    }
}

bool FTabletopSession::RollForHost(int32 TokenId, int32 Sides)
{
    if (!Board.IsDMEntry()) return false;
    const TGuardValue<int32> Selection(Board.SelectedId, TokenId);
    const int32 Result = Board.RollDice(Sides);
    if (!Result) return false;
    RecordRoll(TokenId, Sides, Result);
    return true;
}

void FTabletopSession::RecordRoll(int32 TokenId, int32 Sides, int32 Result)
{
    Rolls.Insert({Board.ActiveMapId, TokenId, Sides, Result}, 0);
    if (Rolls.Num() > 32) Rolls.SetNum(32);
}

void FTabletopSession::AddVisibleMiniature(const FGuid& Id, FTabletopPlayerSnapshot& Snapshot, FToken& Token, int32& WireBytes)
{
    if (!Id.IsValid()) return;
    if (Snapshot.Miniatures.Contains(Id))
    {
        Token.MiniatureId = Id;
        return;
    }
    if (Snapshot.Miniatures.Num() >= MaxSessionMiniatures) return;

    const TSharedPtr<const FTabletopMiniature>* Projected = ProjectedMiniatures.Find(Id);
    if (!Projected)
    {
        const TSharedPtr<const FTabletopMiniature> Original = Board.ResolveMiniature(Id);
        if (!Original) return;
        if (ProjectedMiniatures.Num() >= 64) ProjectedMiniatures.Reset();
        Projected = &ProjectedMiniatures.Add(Id, BuildSessionMiniature(*Original));
    }
    if (!*Projected) return;

    const int32 Cost = SessionMiniatureWireBytes(**Projected);
    if (WireBytes + Cost > MaxSessionMiniatureBytes) return;

    WireBytes += Cost;
    Snapshot.Miniatures.Add(Id, *Projected);
    Token.MiniatureId = Id;
}

bool FTabletopSession::BuildSnapshot(int32 AuthenticatedPlayerId, FTabletopPlayerSnapshot& Out)
{
    const FLocalPlayer* Player = FindPlayer(Board, AuthenticatedPlayerId);
    if (!Player) return false;

    const FScopedGuestView Guest(Board, *Player);
    const FMapData& Source = Board.Map();
    FTabletopPlayerSnapshot Snapshot;
    Snapshot.Player = *Player;
    FMapData& Map = Snapshot.Map;
    Map.Id = Source.Id;
    Map.Name = Source.Name;
    Map.Width = Source.Width;
    Map.Height = Source.Height;
    Map.Grid = Source.Grid;
    Map.Presentation = Source.Presentation;
    Map.UnitsPerCell = Source.UnitsPerCell;
    Map.GridOpacity = Source.GridOpacity;
    Map.bVision = Source.bVision;
    Map.bDarkness = Source.bDarkness;
    Map.bLimitMovement = Source.bLimitMovement;
    Map.MovementLimit = Source.MovementLimit;
    Map.bCombat = Source.bCombat;
    Map.Round = Source.Round;

    for (int32 Y = 0; Y < Map.Height; ++Y)
    {
        for (int32 X = 0; X < Map.Width; ++X)
        {
            const FIntPoint Cell(X, Y);
            if (!Board.IsCellVisible(Cell)) continue;
            if (Map.bVision) Snapshot.VisibleCells.Add(Cell);
            if (Source.Walls.Contains(Cell)) Map.Walls.Add(Cell);
            if (const FTerrainCell* Terrain = Source.Terrain.Find(Cell)) Map.Terrain.Add(Cell, *Terrain);
        }
    }
    for (const FMapLight& Light : Source.Lights)
        if (Board.IsCellVisible(Light.Cell)) Map.Lights.Add(Light);
    if (Map.Presentation == EMapPresentation::Spatial)
    {
        for (const auto& Entry : Source.SpatialCells)
            if (Board.IsSpaceVisible(Entry.Key)) Map.SpatialCells.Add(Entry.Key, Entry.Value);

        if (Map.bVision)
        {
            for (int32 Level = 1; Level <= FMapData::MaxLevel; ++Level)
            {
                for (int32 Y = 0; Y < Map.Height; ++Y)
                {
                    for (int32 X = 0; X < Map.Width; ++X)
                    {
                        const FIntVector Space(X, Y, Level);
                        if (Board.IsSpaceVisible(Space)) Snapshot.VisibleUpperSpaces.Add(Space);
                    }
                }
            }
        }
    }
    for (const FMapLink& Link : Source.Links)
        if (Link.bPlayerVisible) Map.Links.Add(Link);

    TSet<int32> VisibleTokens;
    int32 MiniatureBytes = 0;
    for (const FToken& Token : Board.Tokens)
    {
        if (!Board.IsVisible(Token)) continue;
        VisibleTokens.Add(Token.Id);
        FToken& Visible = Snapshot.Tokens.AddDefaulted_GetRef();
        Visible.Id = Token.Id;
        Visible.MapId = Token.MapId;
        Visible.Name = Token.Name;
        Visible.Cell = Token.Cell;
        if (Map.Presentation == EMapPresentation::Spatial)
        {
            Visible.Level = Token.Level;
            Visible.Travel = Token.Travel;
        }
        Visible.Kind = Token.Kind;
        Visible.HP = Token.HP;
        Visible.Sheet.MaxHP = Token.Sheet.MaxHP;
        Visible.Sheet.Defense = Token.Sheet.Defense;
        Visible.Sheet.Speed = Token.Sheet.Speed;
        Visible.Initiative = Token.Initiative;
        Visible.Conditions = Token.Conditions;
        AddVisibleMiniature(Token.MiniatureId, Snapshot, Visible, MiniatureBytes);
        if (Token.Kind == ETokenKind::Prop) Visible.Bars.Reset();
        if (Token.OwnerId == AuthenticatedPlayerId)
        {
            Visible.OwnerId = Token.OwnerId;
            Visible.Sheet.Notes = Token.Sheet.Notes;
            Visible.MovementSpent = Token.MovementSpent;
            Visible.bOutOfTurn = Token.bOutOfTurn;
            Visible.Attributes = Token.Attributes;
            Visible.Bars = Token.Bars;
        }
    }

    const int32 ActiveTurn = Board.ActiveTurnId();
    for (int32 Turn : Source.TurnOrder)
        if (VisibleTokens.Contains(Turn)) Map.TurnOrder.Add(Turn);
    Map.TurnIndex = Map.TurnOrder.IndexOfByKey(ActiveTurn);

    for (const FTabletopScript& Script : Board.Scripts)
    {
        if (!Board.CanReadScript(Script)) continue;
        FTabletopScript& Macro = Snapshot.Macros.AddDefaulted_GetRef();
        Macro.Id = Script.Id;
        Macro.MapId = Source.Id;
        Macro.TokenId = Script.TokenId;
        Macro.Name = Script.Name;
        Macro.bEnabled = Script.bEnabled;
        Macro.bPlayerCallable = true;
    }
    for (const FRoll& Roll : Rolls)
    {
        if (Snapshot.Activity.Num() >= 6) break;
        if (Roll.MapId != Source.Id || !VisibleTokens.Contains(Roll.TokenId)) continue;
        const FToken* Token = Board.Find(Roll.TokenId);
        Snapshot.Activity.Add(FString::Printf(TEXT("%s rolled d%d: %d"), *Token->Name, Roll.Sides, Roll.Result));
    }

    Out = MoveTemp(Snapshot);
    return true;
}

bool FTabletopSession::ApplySnapshot(FBoardModel& GuestBoard, FTabletopPlayerSnapshot&& Snapshot)
{
    if (Snapshot.Player.Id <= 0 || Snapshot.Player.MapId != Snapshot.Map.Id
        || (GuestBoard.HasEnteredSession() && (GuestBoard.IsDMEntry() || GuestBoard.ViewingPlayerId != Snapshot.Player.Id))) return false;

    const bool bNewMap = !GuestBoard.HasEnteredSession() || GuestBoard.ActiveMapId != Snapshot.Map.Id;
    GuestBoard.ActiveMapId = Snapshot.Map.Id;
    GuestBoard.Maps = {MoveTemp(Snapshot.Map)};
    GuestBoard.Players = {MoveTemp(Snapshot.Player)};
    GuestBoard.Tokens = MoveTemp(Snapshot.Tokens);
    GuestBoard.bSessionMiniaturesOnly = true;
    GuestBoard.SessionMiniatures = MoveTemp(Snapshot.Miniatures);
    GuestBoard.Scripts = MoveTemp(Snapshot.Macros);
    if (GuestBoard.Map().bVision)
    {
        auto& Cells = GuestBoard.SessionVisibleCells.Emplace();
        for (FIntPoint Cell : Snapshot.VisibleCells) Cells.Add(Cell);
        if (GuestBoard.Map().Presentation == EMapPresentation::Spatial)
        {
            auto& Spaces = GuestBoard.SessionVisibleSpaces.Emplace();
            for (FIntPoint Cell : Snapshot.VisibleCells) Spaces.Add({Cell.X, Cell.Y, 0});
            for (FIntVector Space : Snapshot.VisibleUpperSpaces) Spaces.Add(Space);
        }
        else GuestBoard.SessionVisibleSpaces.Reset();
    }
    else
    {
        GuestBoard.SessionVisibleCells.Reset();
        GuestBoard.SessionVisibleSpaces.Reset();
    }

    if (!GuestBoard.HasEnteredSession()) GuestBoard.EnterSession(ERole::Player, GuestBoard.Players[0].Id);
    else if (bNewMap || (GuestBoard.SelectedId != INDEX_NONE && !GuestBoard.Selected()))
    {
        GuestBoard.SelectedId = INDEX_NONE;
        for (const FToken& Token : GuestBoard.Tokens)
        {
            if (!GuestBoard.CanControl(Token)) continue;
            GuestBoard.SelectedId = Token.Id;
            break;
        }
    }
    GuestBoard.Activity = MoveTemp(Snapshot.Activity);
    GuestBoard.Touch();
    return true;
}
}
