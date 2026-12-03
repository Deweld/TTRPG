#include "TabletopGameMode.h"
#include "STabletopView.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

using namespace TTRPG::Tabletop;

namespace
{
const FName TabletopLevel(TEXT("/TTRPGCore/Maps/TabletopPrototype"));

// World travel destroys the controller. Keep only pending travel state, keyed
// by game instance so isolated editor sessions do not share boards or invites.
struct FPendingTabletopTravel
{
    TSharedPtr<FBoardModel> Board;
    FString Invite;
    FString Status;
};
TMap<TWeakObjectPtr<UGameInstance>, FPendingTabletopTravel> PendingTravel;

TWeakObjectPtr<UGameInstance> GameInstanceKey(const ATabletopPlayerController& Controller)
{
    return TWeakObjectPtr<UGameInstance>(Controller.GetGameInstance());
}

FPendingTabletopTravel& TravelFor(const ATabletopPlayerController& Controller)
{
    for (auto It = PendingTravel.CreateIterator(); It; ++It)
        if (!It.Key().IsValid()) It.RemoveCurrent();
    return PendingTravel.FindOrAdd(GameInstanceKey(Controller));
}

bool IsDirectAddress(const FString& Address)
{
    if (Address.IsEmpty() || Address.Len() > 255) return false;
    FString Host = Address;
    FString Port;
    if (Address.Split(TEXT(":"), &Host, &Port))
    {
        int32 Number = 0;
        if (Port.IsEmpty()) return false;
        for (TCHAR C : Port) if (C < '0' || C > '9') return false;
        if (!LexTryParseString(Number, *Port) || Number < 1 || Number > 65535) return false;
    }
    if (Host.IsEmpty() || Host.StartsWith(TEXT(".")) || Host.EndsWith(TEXT("."))) return false;
    for (TCHAR C : Host)
        if (!((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') || C == '.' || C == '-')) return false;
    return true;
}
}

ATabletopGameMode::ATabletopGameMode()
{
    PlayerControllerClass = ATabletopPlayerController::StaticClass();
    DefaultPawnClass = nullptr;
    HUDClass = nullptr;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
}

bool ATabletopPlayerController::IsFriendHost() const
{
    return IsLocalController() && GetNetMode() == NM_ListenServer;
}

bool ATabletopPlayerController::IsFriendClient() const
{
    return GetNetMode() == NM_Client;
}

bool ATabletopPlayerController::HostFriendSession()
{
    if (!IsLocalController() || GetNetMode() != NM_Standalone || !Board || !Board->IsDMEntry()) return false;
    FPendingTabletopTravel& Travel = TravelFor(*this);
    Travel.Board = Board;
    Travel.Invite.Reset();
    Travel.Status.Reset();
    FriendStatusText = TEXT("Starting direct host…");
    UGameplayStatics::OpenLevel(this, TabletopLevel, true, TEXT("listen"));
    return true;
}

bool ATabletopPlayerController::JoinFriendSession(const FString& Address, const FString& Invite)
{
    if (!IsLocalController() || GetNetMode() != NM_Standalone) return false;
    const FString Host = Address.TrimStartAndEnd();
    if (!IsDirectAddress(Host))
    {
        FriendStatusText = TEXT("Enter the host's IPv4 address or hostname, optionally followed by its port.");
        return false;
    }
    FGuid InvitationId;
    const FString Code = Invite.TrimStartAndEnd();
    if (Code.Len() != 32 || !FGuid::ParseExact(Code, EGuidFormats::Digits, InvitationId))
    {
        FriendStatusText = TEXT("Enter the 32-character invite from the DM.");
        return false;
    }
    FPendingTabletopTravel& Travel = TravelFor(*this);
    Travel.Board.Reset();
    Travel.Invite = InvitationId.ToString(EGuidFormats::Digits);
    Travel.Status.Reset();
    FriendStatusText = TEXT("Connecting to the host…");
    ClientTravel(Host, TRAVEL_Absolute);
    return true;
}

void ATabletopPlayerController::LeaveFriendSession()
{
    if (!IsFriendHost() && !IsFriendClient()) return;
    FPendingTabletopTravel& Travel = TravelFor(*this);
    Travel.Board = IsFriendHost() ? Board : nullptr;
    Travel.Invite.Reset();
    Travel.Status.Reset();
    UGameplayStatics::OpenLevel(this, TabletopLevel, true);
}

FString ATabletopPlayerController::FriendInvite(int32 PlayerId) const
{
    if (IsFriendHost())
        if (ATabletopGameMode* Mode = GetWorld()->GetAuthGameMode<ATabletopGameMode>()) return Mode->InviteForPlayer(PlayerId);
    return FString();
}

void ATabletopPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (!IsLocalController() || !GetWorld()->GetGameViewport()) return;
    Board = MakeShared<FBoardModel>();
    const auto Key = GameInstanceKey(*this);
    if (IsFriendHost())
    {
        FPendingTabletopTravel Travel;
        PendingTravel.RemoveAndCopyValue(Key, Travel);
        if (Travel.Board) Board = MoveTemp(Travel.Board);
        if (!Board->HasEnteredSession()) Board->EnterSession(ERole::DM, Board->ViewingPlayerId);
        else if (!Board->IsDM()) Board->SetRole(ERole::DM);
        if (ATabletopGameMode* Mode = GetWorld()->GetAuthGameMode<ATabletopGameMode>())
        {
            Mode->HostedBoard = Board;
            Mode->HostedSession = MakeUnique<FTabletopSession>(*Board);
        }
        FriendStatusText = TEXT("Direct host is running.");
    }
    else if (IsFriendClient())
    {
        FriendStatusText = TEXT("Waiting for the host to accept the invite…");
        GetWorldTimerManager().SetTimerForNextTick(this, &ATabletopPlayerController::SubmitPendingFriendInvite);
    }
    else
    {
        FPendingTabletopTravel Travel;
        if (PendingTravel.RemoveAndCopyValue(Key, Travel))
        {
            if (Travel.Board) Board = MoveTemp(Travel.Board);
            FriendStatusText = MoveTemp(Travel.Status);
        }
    }

    if (GEngine) GEngine->OnNetworkFailure().AddUObject(this, &ATabletopPlayerController::HandleNetworkFailure);
    bShowMouseCursor = true;
    TabletopView = SNew(STabletopView).Controller(TWeakObjectPtr<ATabletopPlayerController>(this)).Board(Board);
    GetWorld()->GetGameViewport()->AddViewportWidgetContent(TabletopView.ToSharedRef(), 10);
    FInputModeUIOnly InputMode;
    InputMode.SetWidgetToFocus(TabletopView);
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
}
void ATabletopPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (GEngine) GEngine->OnNetworkFailure().RemoveAll(this);
    if (TabletopView && GetWorld() && GetWorld()->GetGameViewport())
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(TabletopView.ToSharedRef());
    TabletopView.Reset();
    Super::EndPlay(EndPlayReason);
}

void ATabletopPlayerController::HandleNetworkFailure(UWorld* World, UNetDriver*, ENetworkFailure::Type, const FString&)
{
    const auto Key = GameInstanceKey(*this);
    if (World && World != GetWorld() && World->GetGameInstance() != Key.Get()) return;
    if (!IsFriendClient() && !IsFriendHost() && !PendingTravel.Contains(Key)) return;

    FriendStatusText = IsFriendHost() ? TEXT("The direct host could not start or was interrupted.")
        : TEXT("Connection closed. Check the host address and LAN firewall, then try again.");
    if (Board) Board->Status = FriendStatusText;
    FPendingTabletopTravel& Travel = TravelFor(*this);
    Travel.Invite.Reset();
    Travel.Status = FriendStatusText;
}

FString ATabletopGameMode::InviteForPlayer(int32 PlayerId)
{
    if (!HostedBoard || !HostedBoard->Players.ContainsByPredicate([PlayerId](const FLocalPlayer& Player) { return Player.Id == PlayerId; }))
        return FString();
    FString& Invite = Invites.FindOrAdd(PlayerId);
    if (Invite.IsEmpty()) Invite = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    return Invite;
}

int32 ATabletopGameMode::AcceptInvite(const FString& Invite) const
{
    if (!HostedBoard || Invite.Len() != 32) return INDEX_NONE;
    for (const auto& Entry : Invites)
    {
        if (!Entry.Value.Equals(Invite, ESearchCase::IgnoreCase)) continue;
        if (!HostedBoard->Players.ContainsByPredicate([&](const FLocalPlayer& Player) { return Player.Id == Entry.Key; })) return INDEX_NONE;
        for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
            if (const ATabletopPlayerController* Peer = Cast<ATabletopPlayerController>(It->Get()); Peer && Peer->AuthenticatedPlayerId == Entry.Key)
                return INDEX_NONE;
        return Entry.Key;
    }
    return INDEX_NONE;
}

void ATabletopPlayerController::SubmitPendingFriendInvite()
{
    if (!IsFriendClient() || !IsLocalController()) return;
    FPendingTabletopTravel Travel;
    PendingTravel.RemoveAndCopyValue(GameInstanceKey(*this), Travel);
    if (Travel.Invite.IsEmpty())
    {
        FriendStatusText = TEXT("Return to the local table and join with a player invite.");
        return;
    }
    ServerJoinFriend(Travel.Invite);
}

void ATabletopGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HostedSession) return;
    const double Now = FPlatformTime::Seconds();
    for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        if (ATabletopPlayerController* Peer = Cast<ATabletopPlayerController>(It->Get()); Peer && Peer->AuthenticatedPlayerId != INDEX_NONE)
            Peer->SendSnapshotPart(*HostedSession, HostedBoard->Revision, Now);
}
