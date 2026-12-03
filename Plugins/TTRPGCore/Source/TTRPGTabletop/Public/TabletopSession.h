#pragma once

#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
enum class EPlayerCommand : uint8 { Move, ForcedMove, Roll, Macro, Rename, SetHP, Notes };

struct FPlayerCommand
{
    EPlayerCommand Kind = EPlayerCommand::Move;
    int32 TokenId = INDEX_NONE;
    int32 Value = 0;
    FIntPoint Cell = FIntPoint::ZeroValue;
    FString Text;
    int32 Level = INDEX_NONE;
};

// A projection of the assigned map for one guest. Only the fields written by
// the live session codec travel across the connection.
struct TTRPGTABLETOP_API FTabletopPlayerSnapshot
{
    FLocalPlayer Player;
    FMapData Map;
    TArray<FIntPoint> VisibleCells;
    TArray<FIntVector> VisibleUpperSpaces;
    TArray<FToken> Tokens;
    TMap<FGuid, TSharedPtr<const FTabletopMiniature>> Miniatures;
    TArray<FTabletopScript> Macros;
    TArray<FString> Activity;
};

class TTRPGTABLETOP_API FTabletopSession
{
public:
    explicit FTabletopSession(FBoardModel& InBoard) : Board(InBoard) {}

    // AuthenticatedPlayerId is selected by the host transport, never by the
    // command payload. Call on the host game thread.
    bool ApplyPlayerCommand(int32 AuthenticatedPlayerId, int32 ExpectedMapId, const FPlayerCommand& Command,
        FString* OutMacroMessage = nullptr);
    bool RollForHost(int32 TokenId, int32 Sides);
    bool BuildSnapshot(int32 AuthenticatedPlayerId, FTabletopPlayerSnapshot& Out);

    static constexpr int32 MaxSnapshotBytes = 4 * 1024 * 1024;
    static bool EncodeSnapshot(const FTabletopPlayerSnapshot& Snapshot, TArray<uint8>& Out);
    static bool DecodeSnapshot(const TArray<uint8>& Bytes, FTabletopPlayerSnapshot& Out);
    static bool ApplySnapshot(FBoardModel& GuestBoard, FTabletopPlayerSnapshot&& Snapshot);

private:
    struct FRoll
    {
        int32 MapId;
        int32 TokenId;
        int32 Sides;
        int32 Result;
    };

    void RecordRoll(int32 TokenId, int32 Sides, int32 Result);
    void AddVisibleMiniature(const FGuid& Id, FTabletopPlayerSnapshot& Snapshot, FToken& Token, int32& WireBytes);

    FBoardModel& Board;
    TArray<FRoll> Rolls;
    TMap<FGuid, TSharedPtr<const FTabletopMiniature>> ProjectedMiniatures;
};
}
