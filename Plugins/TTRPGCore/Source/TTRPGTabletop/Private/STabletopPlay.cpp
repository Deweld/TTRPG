#include "STabletopView.h"
#include "TabletopGameMode.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

using namespace TTRPG::Tabletop;

bool STabletopView::IsFriendClient() const
{
    return Controller.IsValid() && Controller->IsFriendClient();
}

bool STabletopView::IsFriendHost() const
{
    return Controller.IsValid() && Controller->IsFriendHost();
}

void STabletopView::MoveToken(int32 TokenId, FIntVector Position)
{
    if(Map->IsSpatialMap())
    {
        if(IsFriendClient()) Controller->SendFriendMoveSpatial(TokenId,Position);
        else Model->MoveSpatial(TokenId,Position);
    }
    else if(IsFriendClient()) Controller->SendFriendMove(TokenId,{Position.X,Position.Y});
    else Model->Move(TokenId,{Position.X,Position.Y});
}

void STabletopView::RequestForcedMove(int32 TokenId, FIntVector Position)
{
    if(Map->IsSpatialMap())
    {
        if(IsFriendClient()) Controller->SendFriendForcedMoveSpatial(TokenId,Position);
        else Model->RequestForcedMoveSpatial(TokenId,Position);
    }
    else if(IsFriendClient()) Controller->SendFriendForcedMove(TokenId,{Position.X,Position.Y});
    else Model->RequestForcedMove(TokenId,{Position.X,Position.Y});
}

void STabletopView::RunMacro(int32 ScriptId)
{
    if (IsFriendClient()) Controller->SendFriendMacro(ScriptId, Model->SelectedId);
    else Model->RunScript(ScriptId);
}

void STabletopView::RollDice(int32 Sides)
{
    if (IsFriendHost() || IsFriendClient()) Controller->SendFriendRoll(Model->SelectedId, Sides);
    else Model->RollDice(Sides);
}

void STabletopView::RenameSelected(const FString& Name)
{
    const FToken* Token = Model->Selected();
    if (!Token || !Model->CanControl(*Token) || Token->Name == Name) return;

    if (IsFriendClient()) Controller->SendFriendRename(Token->Id, Name);
    else Model->UpdateSheet(Token->Sheet, Name, Token->HP);
}

void STabletopView::SetSelectedHP(int32 HP)
{
    const FToken* Token = Model->Selected();
    if (!Token || !Model->CanControl(*Token)) return;
    HP = FMath::Clamp(HP, 0, Token->Sheet.MaxHP);
    if (Token->HP == HP) return;

    if (IsFriendClient()) Controller->SendFriendSetHP(Token->Id, HP);
    else Model->UpdateSheet(Token->Sheet, Token->Name, HP);
}

void STabletopView::SetSelectedNotes(const FString& Notes)
{
    const FToken* Token = Model->Selected();
    if (!Token || !Model->CanControl(*Token) || Token->Sheet.Notes == Notes) return;

    FCharacterSheet Sheet = Token->Sheet;
    Sheet.Notes = Notes.Left(4096);
    if (IsFriendClient()) Controller->SendFriendNotes(Token->Id, Sheet.Notes);
    else Model->UpdateSheet(Sheet, Token->Name, Token->HP);
}

TSharedRef<SWidget> STabletopView::FriendsPanel()
{
    auto CanHost = [this]() { return Controller.IsValid() && Model->IsDM() && !IsFriendHost(); };
    auto Invites = SNew(SVerticalBox);
    if (IsFriendHost())
    {
        for (const FLocalPlayer& Player : Model->Players)
        {
            Invites->AddSlot().AutoHeight().Padding(0, 4)
            [Action(TEXT("Copy invite · ") + Player.Name.Left(22), [this, PlayerId = Player.Id]()
            {
                const FString Invite = Controller->FriendInvite(PlayerId);
                if (Invite.IsEmpty()) return;
                FPlatformApplicationMisc::ClipboardCopy(*Invite);
                Model->Status = TEXT("Player invite copied.");
            })];
        }
    }
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[Label(TEXT("PLAY WITH FRIENDS"), 15)]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 8)[LiveText([this]()
        {
            return Controller.IsValid() ? Controller->FriendStatus() : FString(TEXT("Open the tabletop in a standalone game window to connect."));
        })]
        + SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda([this]()
        {
            return IsFriendHost() && Model->IsDM() ? EVisibility::Visible : EVisibility::Collapsed;
        })
            + SVerticalBox::Slot().AutoHeight()[Label(TEXT("Share your LAN address (IP:7777) and one invite per friend."))]
            + SVerticalBox::Slot().AutoHeight()[Invites]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 8)[Action(TEXT("Stop hosting"), [this]() { Controller->LeaveFriendSession(); })]]
        + SVerticalBox::Slot().AutoHeight()[SNew(SBox).Visibility_Lambda([CanHost]()
        {
            return CanHost() ? EVisibility::Visible : EVisibility::Collapsed;
        })[Action(TEXT("Host on this computer"), [this]() { Controller->HostFriendSession(); })]];
}

TSharedRef<SWidget> STabletopView::PlayBar()
{
    auto Dice = SNew(SHorizontalBox);
    auto CanRoll = [this]()
    {
        const FToken* Token = Model->Selected();
        return Token && Token->Kind != ETokenKind::Prop && Model->CanControl(*Token);
    };
    for (int32 Sides : {4, 6, 8, 10, 12, 20, 100})
    {
        Dice->AddSlot().AutoWidth().Padding(2, 0)
        [Guard(Action(FString::Printf(TEXT("d%d"), Sides), [this, Sides]() { RollDice(Sides); }, true), CanRoll)];
    }

    return SNew(SBorder)
        .BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(FLinearColor(.035f, .062f, .087f))
        .Padding(FMargin(10, 4))
        .Visibility_Lambda([this]() { return Model->Workspace == EWorkspace::Gameplay ? EVisibility::Visible : EVisibility::Collapsed; })
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[Label(TEXT("DICE"))]
                + SHorizontalBox::Slot().AutoWidth()[Dice]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(15, 0, 0, 0)[LiveText([this]()
                {
                    if (IsFriendClient() && !Model->Activity.IsEmpty()) return Model->Activity[0];
                    const FToken* Token = Model->Selected();
                    return Token ? Token->Name : FString(TEXT("Select a character to roll"));
                })]]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 4)[SAssignNew(QuickMacros, SHorizontalBox)]];
}

FReply STabletopView::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if(Map->IsSpatialMap() && Model->HasEnteredSession() && Event.IsAltDown()
        && (Event.GetKey()==EKeys::PageUp || Event.GetKey()==EKeys::PageDown))
    {
        if(!Event.IsRepeat()) MoveSelectedAltitude(Event.GetKey()==EKeys::PageUp?1:-1);
        return FReply::Handled();
    }
    if (!Model->HasEnteredSession() || Model->Workspace != EWorkspace::Gameplay || !Event.IsControlDown()
        || Event.IsAltDown() || Event.IsShiftDown()) return FReply::Unhandled();

    const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
    for (int32 Index = 0; Index < QuickMacroIds.Num(); ++Index)
    {
        if (Event.GetKey() == Keys[Index])
        {
            if (!Event.IsRepeat()) RunMacro(QuickMacroIds[Index]);
            return FReply::Handled();
        }
    }
    return FReply::Unhandled();
}
