#include "STabletopView.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

using namespace TTRPG::Tabletop;

namespace
{
const TCHAR* TravelName(ETokenTravel Travel)
{
    switch(Travel)
    {
    case ETokenTravel::Flying: return TEXT("Flying");
    case ETokenTravel::Floating: return TEXT("Floating");
    default: return TEXT("Grounded");
    }
}
}

void STabletopView::MoveSelectedAltitude(int32 Delta,bool bLand)
{
    const FToken* Token=Model->Selected();
    if(!Map->IsSpatialMap() || !Token || !Model->CanControl(*Token)) return;
    FIntVector Destination=Token->Space();
    if(bLand)
    {
        if(Model->Map().HasFloor(Destination))
        {
            Model->Status=TEXT("This token is already on a floor.");
            return;
        }
        do { --Destination.Z; } while(Destination.Z>=0 && !Model->Map().HasFloor(Destination));
        if(Destination.Z<0)
        {
            Model->Status=TEXT("There is no visible floor below this token.");
            return;
        }
    }
    else Destination.Z+=Delta;
    if(!Model->Map().ContainsSpace(Destination)) return;

    const int32 Id=Token->Id;
    MoveToken(Id,Destination);
    const FToken* Moved=Model->Find(Id);
    if(IsFriendClient() || (Moved && Moved->Level==Destination.Z)) Map->SetFocusLevel(Destination.Z);
}

TSharedRef<SWidget> STabletopView::SpatialControlBar()
{
    auto CanMove=[this]() {const FToken* T=Model->Selected();return T && Model->CanControl(*T);};
    auto CanRise=[this,CanMove]() {return CanMove() && Model->Selected()->Level<FMapData::MaxLevel;};
    auto CanDescend=[this,CanMove]() {return CanMove() && Model->Selected()->Level>0;};
    return SNew(SVerticalBox).Visibility_Lambda([this](){return Map->IsSpatialMap()?EVisibility::Visible:EVisibility::Collapsed;})
        +SVerticalBox::Slot().AutoHeight().Padding(4,0,4,3)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Action(TEXT("Level −"),[this](){Map->SetFocusLevel(Map->FocusLevel()-1);},true)]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0)[LiveText([this]()
            {
                return Map->FocusLevel()==0?FString(TEXT("Ground · 0")):FString::Printf(TEXT("Level %d"),Map->FocusLevel());
            })]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Action(TEXT("Level +"),[this](){Map->SetFocusLevel(Map->FocusLevel()+1);},true)]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8,0)[Check(TEXT("Hide above"),[this](){return Map->bCutAbove;},[this](bool Value){Map->bCutAbove=Value;})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Action(TEXT("Orbit ↶"),[this](){Map->OrbitBy(-45.,0.);},true)]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Action(TEXT("Orbit ↷"),[this](){Map->OrbitBy(45.,0.);},true)]]
        +SVerticalBox::Slot().AutoHeight().Padding(4,0,4,4)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Guard(Action(TEXT("Rise"),[this](){MoveSelectedAltitude(1);},true),CanRise)]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Guard(Action(TEXT("Descend"),[this](){MoveSelectedAltitude(-1);},true),CanDescend)]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[Guard(Action(TEXT("Land"),[this](){MoveSelectedAltitude(-1,true);},true),CanDescend)]
            +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8,0)[LiveText([this]()
            {
                const FToken* T=Model->Selected();
                if(!T) return FString(TEXT("Select a token to change altitude"));
                return FString::Printf(TEXT("%s · %s · Level %d (%g units)"),*T->Name,TravelName(T->Travel),T->Level,T->Level*Model->Map().UnitsPerCell);
            })]];
}

TSharedRef<SWidget> STabletopView::SpatialToolsPanel()
{
    auto Brushes=SNew(SVerticalBox);
    const TPair<ESpatialTile,const TCHAR*> Choices[]={{ESpatialTile::Floor,TEXT("Floor")},{ESpatialTile::Wall,TEXT("Wall")},
        {ESpatialTile::Stairs,TEXT("Stairs up")},{ESpatialTile::Empty,TEXT("Erase tile")}};
    for(const auto& [Tile,Name]:Choices)
    {
        Brushes->AddSlot().AutoHeight().Padding(0,2)[Guard(Action(Name,[this,Tile]()
        {
            Map->SpatialBrush=Tile;
            if(Model->Tool!=ETool::SpatialRectangle) Model->Tool=ETool::Spatial;
        }),[this,Tile](){return Tile!=ESpatialTile::Floor || Map->FocusLevel()>0;})];
    }
    return Guard(SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(TEXT("3D CONSTRUCTION"),15)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,8)[LiveText([this]()
        {
            return Map->FocusLevel()==0?FString(TEXT("Ground level · add stairs to reach an upper floor"))
                :FString::Printf(TEXT("Building on level %d"),Map->FocusLevel());
        })]
        +SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Tool(TEXT("Brush"),ETool::Spatial)]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Tool(TEXT("Rectangle"),ETool::SpatialRectangle)]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[Brushes]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4)[LiveText([this]()
        {
            switch(Map->SpatialBrush)
            {
            case ESpatialTile::Wall: return FString(TEXT("Wall blocks movement and sight at this level."));
            case ESpatialTile::Stairs: return FString(TEXT("Place a floor directly above the stairs to connect the two levels."));
            case ESpatialTile::Empty: return FString(TEXT("Erase the tile on the selected level."));
            default: return FString(TEXT("Paint a floor to support tokens and terrain props."));
            }
        })]
        +SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Guard(Action(TEXT("Undo"),[this](){Model->UndoLayout();},true),[this](){return Model->CanUndoLayout();})]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Guard(Action(TEXT("Redo"),[this](){Model->RedoLayout();},true),[this](){return Model->CanRedoLayout();})]],
        [this](){return Model->CanEditMap() && Map->IsSpatialMap();});
}

TSharedRef<SWidget> STabletopView::TokenTravelPanel()
{
    auto CanEdit=[this](){return Model->IsDM() && Model->Selected();};
    auto Modes=SNew(SHorizontalBox);
    for(ETokenTravel Mode:{ETokenTravel::Grounded,ETokenTravel::Flying,ETokenTravel::Floating})
    {
        Modes->AddSlot().FillWidth(1).Padding(1)[Action(TravelName(Mode),[this,Mode](){Model->SetTokenTravel(Model->SelectedId,Mode);},true)];
    }
    return SNew(SBox).Visibility_Lambda([this](){return Map->IsSpatialMap()?EVisibility::Visible:EVisibility::Collapsed;})
    [SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(TEXT("3D MOVEMENT"),12)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4)[LiveText([this]()
        {
            const FToken* T=Model->Selected();
            return T?FString::Printf(TEXT("%s · Level %d"),TravelName(T->Travel),T->Level):FString(TEXT("Select a token."));
        })]
        +SVerticalBox::Slot().AutoHeight()[Guard(Modes,CanEdit)]];
}
