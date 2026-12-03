#include "TabletopGameMode.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"

using namespace TTRPG::Tabletop;

namespace
{
// Stay inside the engine's default replicated array length, and avoid queuing
// a second snapshot until the current one is received.
constexpr int32 SnapshotChunkBytes = 1024;
constexpr double SnapshotInterval = 0.15;
constexpr int32 MaxCommandsPerSecond = 24;
}

void ATabletopPlayerController::ServerJoinFriend_Implementation(const FString& Invite)
{
    if (GetNetMode() != NM_ListenServer || IsLocalController() || bTriedFriendInvite) return;
    bTriedFriendInvite = true;
    if (const ATabletopGameMode* Mode = GetWorld()->GetAuthGameMode<ATabletopGameMode>())
        AuthenticatedPlayerId = Mode->AcceptInvite(Invite);
    ClientFriendJoinResult(AuthenticatedPlayerId != INDEX_NONE);
}

void ATabletopPlayerController::ClientFriendJoinResult_Implementation(bool bSuccess)
{
    bFriendAuthenticated = bSuccess;
    FriendStatusText = bSuccess ? TEXT("Invite accepted. Loading your map…")
        : TEXT("The invite is invalid or its player slot is already connected.");
}

void ATabletopPlayerController::ServerFriendCommand_Implementation(uint32 CommandId, int32 ExpectedMapId, uint8 Kind,
    int32 TokenId, int32 Value, FIntPoint Cell, int32 Level, const FString& Text)
{
    if (AuthenticatedPlayerId == INDEX_NONE) return;
    const double Now = FPlatformTime::Seconds();
    if (Now - CommandWindowStart >= 1.0)
    {
        CommandWindowStart = Now;
        CommandsInWindow = 0;
    }
    if (CommandsInWindow >= MaxCommandsPerSecond) return;
    ++CommandsInWindow;
    if (Kind > uint8(EPlayerCommand::Notes) || Text.Len() > 4096) return;

    ATabletopGameMode* Mode = GetWorld()->GetAuthGameMode<ATabletopGameMode>();
    if (!Mode || !Mode->HostedSession) return;
    const FPlayerCommand Command{EPlayerCommand(Kind), TokenId, Value, Cell, Text, Level};
    FString MacroMessage;
    if (!Mode->HostedSession->ApplyPlayerCommand(AuthenticatedPlayerId, ExpectedMapId, Command, &MacroMessage))
        ClientFriendCommandRejected(CommandId);
    else if (Command.Kind == EPlayerCommand::Macro)
        ClientFriendMacroResult(CommandId, MacroMessage);
}

void ATabletopPlayerController::ClientFriendCommandRejected_Implementation(uint32 CommandId)
{
    if (CommandId != LatestFriendCommand) return;
    FriendStatusText = TEXT("The host could not apply that action. Check the current map, turn, or token permissions.");
    if (Board) Board->Status = FriendStatusText;
}

void ATabletopPlayerController::ClientFriendMacroResult_Implementation(uint32 CommandId, const FString& Message)
{
    if (CommandId != LatestFriendCommand) return;
    FriendStatusText = Message;
    if (Board) Board->Status = FriendStatusText;
}

void ATabletopPlayerController::SendPlayerCommand(const FPlayerCommand& Command)
{
    if (!IsFriendClient() || !bFriendAuthenticated || !Board || !Board->HasEnteredSession()) return;
    FriendStatusText = TEXT("Connected to the DM’s table.");
    Board->Status = TEXT("Action sent to the host.");
    ServerFriendCommand(++LatestFriendCommand, Board->ActiveMapId, uint8(Command.Kind), Command.TokenId, Command.Value,
        Command.Cell, Command.Level, Command.Text);
}

void ATabletopPlayerController::SendFriendMove(int32 TokenId, FIntPoint Destination)
{
    SendPlayerCommand({EPlayerCommand::Move, TokenId, 0, Destination, {}});
}

void ATabletopPlayerController::SendFriendForcedMove(int32 TokenId, FIntPoint Destination)
{
    SendPlayerCommand({EPlayerCommand::ForcedMove, TokenId, 0, Destination, {}});
}

void ATabletopPlayerController::SendFriendMoveSpatial(int32 TokenId, FIntVector Destination)
{
    SendPlayerCommand({EPlayerCommand::Move, TokenId, 0, {Destination.X, Destination.Y}, {}, Destination.Z});
}

void ATabletopPlayerController::SendFriendForcedMoveSpatial(int32 TokenId, FIntVector Destination)
{
    SendPlayerCommand({EPlayerCommand::ForcedMove, TokenId, 0, {Destination.X, Destination.Y}, {}, Destination.Z});
}

void ATabletopPlayerController::SendFriendRoll(int32 TokenId, int32 Sides)
{
    if (IsFriendHost())
    {
        if (ATabletopGameMode* Mode = GetWorld()->GetAuthGameMode<ATabletopGameMode>(); Mode && Mode->HostedSession)
            Mode->HostedSession->RollForHost(TokenId, Sides);
        return;
    }
    SendPlayerCommand({EPlayerCommand::Roll, TokenId, Sides, {}, {}});
}

void ATabletopPlayerController::SendFriendMacro(int32 MacroId, int32 TokenId)
{
    SendPlayerCommand({EPlayerCommand::Macro, TokenId, MacroId, {}, {}});
}

void ATabletopPlayerController::SendFriendRename(int32 TokenId, const FString& Name)
{
    SendPlayerCommand({EPlayerCommand::Rename, TokenId, 0, {}, Name.Left(80)});
}

void ATabletopPlayerController::SendFriendSetHP(int32 TokenId, int32 HP)
{
    SendPlayerCommand({EPlayerCommand::SetHP, TokenId, HP, {}, {}});
}

void ATabletopPlayerController::SendFriendNotes(int32 TokenId, const FString& Notes)
{
    SendPlayerCommand({EPlayerCommand::Notes, TokenId, 0, {}, Notes.Left(4096)});
}

void ATabletopPlayerController::SendSnapshotPart(FTabletopSession& Session, uint64 Revision, double Now)
{
    if (bAwaitingSnapshotAcknowledgment) return;
    UNetConnection* Connection = GetNetConnection();
    if (!Connection || !Connection->IsNetReady()) return;

    if (OutgoingSnapshot.IsEmpty())
    {
        if (LastSnapshotRevision == Revision || Now < NextSnapshotCheck) return;
        NextSnapshotCheck = Now + SnapshotInterval;
        LastSnapshotRevision = Revision;

        FTabletopPlayerSnapshot Snapshot;
        if (!Session.BuildSnapshot(AuthenticatedPlayerId, Snapshot) || !FTabletopSession::EncodeSnapshot(Snapshot, OutgoingSnapshot)
            || OutgoingSnapshot == LastSnapshot)
        {
            OutgoingSnapshot.Reset();
            return;
        }
        SnapshotOffset = 0;
        ++SnapshotSequence;
    }

    TArray<uint8> Part;
    Part.Append(OutgoingSnapshot.GetData() + SnapshotOffset, FMath::Min(SnapshotChunkBytes, OutgoingSnapshot.Num() - SnapshotOffset));
    ClientFriendSnapshotPart(SnapshotSequence, OutgoingSnapshot.Num(), Part);
    SnapshotOffset += Part.Num();
    if (SnapshotOffset == OutgoingSnapshot.Num())
    {
        LastSnapshot = MoveTemp(OutgoingSnapshot);
        bAwaitingSnapshotAcknowledgment = true;
    }
}

void ATabletopPlayerController::ClientFriendSnapshotPart_Implementation(uint32 Sequence, int32 Total, const TArray<uint8>& Bytes)
{
    if (!IsFriendClient() || !bFriendAuthenticated || !Board || Total < 1 || Total > FTabletopSession::MaxSnapshotBytes
        || Bytes.IsEmpty() || Bytes.Num() > SnapshotChunkBytes) return;
    if (Sequence != SnapshotSequence)
    {
        SnapshotSequence = Sequence;
        ExpectedSnapshotBytes = Total;
        IncomingSnapshot.Reset(Total);
    }
    if (Total != ExpectedSnapshotBytes || IncomingSnapshot.Num() + Bytes.Num() > Total) return;
    IncomingSnapshot.Append(Bytes);
    if (IncomingSnapshot.Num() != Total) return;

    const bool bFirstSnapshot = !Board->HasEnteredSession();
    FTabletopPlayerSnapshot Snapshot;
    if (FTabletopSession::DecodeSnapshot(IncomingSnapshot, Snapshot) && FTabletopSession::ApplySnapshot(*Board, MoveTemp(Snapshot)))
    {
        if (bFirstSnapshot) FriendStatusText = TEXT("Connected to the DM’s table.");
        Board->Status = FriendStatusText;
    }
    else FriendStatusText = TEXT("The host sent an incompatible map snapshot.");

    ExpectedSnapshotBytes = 0;
    IncomingSnapshot.Reset();
    ServerFriendSnapshotReceived(Sequence);
}

void ATabletopPlayerController::ServerFriendSnapshotReceived_Implementation(uint32 Sequence)
{
    if (AuthenticatedPlayerId != INDEX_NONE && bAwaitingSnapshotAcknowledgment && Sequence == SnapshotSequence)
        bAwaitingSnapshotAcknowledgment = false;
}
