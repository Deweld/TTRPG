#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "TabletopSession.h"
#include "TabletopGameMode.generated.h"

class SWidget;
class UNetDriver;

UCLASS()
class TTRPGTABLETOP_API ATabletopPlayerController : public APlayerController
{
    GENERATED_BODY()
public:
    bool IsFriendHost() const;
    bool IsFriendClient() const;
    bool HostFriendSession();
    bool JoinFriendSession(const FString& Address, const FString& Invite);
    void LeaveFriendSession();
    FString FriendInvite(int32 PlayerId) const;
    FString FriendStatus() const { return FriendStatusText; }
    void SendFriendMove(int32 TokenId, FIntPoint Destination);
    void SendFriendForcedMove(int32 TokenId, FIntPoint Destination);
    void SendFriendMoveSpatial(int32 TokenId, FIntVector Destination);
    void SendFriendForcedMoveSpatial(int32 TokenId, FIntVector Destination);
    void SendFriendRoll(int32 TokenId, int32 Sides);
    void SendFriendMacro(int32 MacroId, int32 TokenId);
    void SendFriendRename(int32 TokenId, const FString& Name);
    void SendFriendSetHP(int32 TokenId, int32 HP);
    void SendFriendNotes(int32 TokenId, const FString& Notes);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
    friend class ATabletopGameMode;

    UFUNCTION(Server, Reliable)
    void ServerJoinFriend(const FString& Invite);
    UFUNCTION(Client, Reliable)
    void ClientFriendJoinResult(bool bSuccess);
    UFUNCTION(Server, Reliable)
    void ServerFriendCommand(uint32 CommandId, int32 ExpectedMapId, uint8 Kind, int32 TokenId, int32 Value, FIntPoint Cell, int32 Level, const FString& Text);
    UFUNCTION(Client, Reliable)
    void ClientFriendCommandRejected(uint32 CommandId);
    UFUNCTION(Client, Reliable)
    void ClientFriendMacroResult(uint32 CommandId, const FString& Message);
    UFUNCTION(Client, Reliable)
    void ClientFriendSnapshotPart(uint32 Sequence, int32 Total, const TArray<uint8>& Bytes);
    UFUNCTION(Server, Reliable)
    void ServerFriendSnapshotReceived(uint32 Sequence);

    void SendPlayerCommand(const TTRPG::Tabletop::FPlayerCommand& Command);
    void SubmitPendingFriendInvite();
    void SendSnapshotPart(TTRPG::Tabletop::FTabletopSession& Session, uint64 Revision, double Now);
    void HandleNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Message);

    TSharedPtr<TTRPG::Tabletop::FBoardModel> Board;
    TSharedPtr<SWidget> TabletopView;
    FString FriendStatusText;
    bool bFriendAuthenticated = false;
    bool bTriedFriendInvite = false;
    int32 AuthenticatedPlayerId = INDEX_NONE;
    uint32 LatestFriendCommand = 0;
    double CommandWindowStart = 0;
    int32 CommandsInWindow = 0;
    double NextSnapshotCheck = 0;
    uint64 LastSnapshotRevision = MAX_uint64;
    TArray<uint8> LastSnapshot;
    TArray<uint8> OutgoingSnapshot;
    TArray<uint8> IncomingSnapshot;
    uint32 SnapshotSequence = 0;
    int32 SnapshotOffset = 0;
    int32 ExpectedSnapshotBytes = 0;
    bool bAwaitingSnapshotAcknowledgment = false;
};

UCLASS()
class TTRPGTABLETOP_API ATabletopGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ATabletopGameMode();
    virtual void Tick(float DeltaSeconds) override;

private:
    friend class ATabletopPlayerController;

    FString InviteForPlayer(int32 PlayerId);
    int32 AcceptInvite(const FString& Invite) const;

    TSharedPtr<TTRPG::Tabletop::FBoardModel> HostedBoard;
    TUniquePtr<TTRPG::Tabletop::FTabletopSession> HostedSession;
    TMap<int32, FString> Invites;
};
