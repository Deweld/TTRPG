#include "STabletopView.h"
#include "TabletopGameMode.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

using namespace TTRPG::Tabletop;
namespace
{
const FLinearColor Panel(.039f,.049f,.058f), Ink(.86f,.88f,.89f), Muted(.50f,.57f,.62f), Teal(.16f,.69f,.66f);
const FSlateBrush* White(){return FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));}
FSlateFontInfo Font(int32 Size,bool Bold=false){return FCoreStyle::GetDefaultFontStyle(Bold?TEXT("Bold"):TEXT("Regular"),Size);}
FString SavePath(){return FPaths::ProjectSavedDir()/TEXT("TabletopPrototype/Session.json");}
}
TSharedRef<SWidget> STabletopView::Label(const FString& Text,int32 Size) const
{
    return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size,Size>=14)).ColorAndOpacity(Size>=14?Ink:Muted).AutoWrapText(true);
}
TSharedRef<SWidget> STabletopView::Action(const FString& Text,TFunction<void()> Callback,bool Compact)
{
    return SNew(SButton).ContentPadding(FMargin(Compact?2:10,8)).ButtonColorAndOpacity(FLinearColor(.09f,.15f,.17f))
        .OnClicked_Lambda([Callback](){Callback(); return FReply::Handled();})
        [SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Compact?10:11,true)).ColorAndOpacity(Ink)];
}
TSharedRef<SWidget> STabletopView::Tool(const FString& Text,ETool Id)
{
    return SNew(SButton).ContentPadding(FMargin(10,9))
        .ButtonColorAndOpacity_Lambda([this,Id](){return Model->Tool==Id?FLinearColor(.42f,.27f,.11f):Panel;})
        .OnClicked_Lambda([this,Id](){if(Model->CanEditMap() || Id==ETool::Select) Model->Tool=Id; return FReply::Handled();})
        [SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(11)).ColorAndOpacity(Ink)];
}
TSharedRef<SWidget> STabletopView::Number(const FString& Name,TFunction<float()> Get,TFunction<void(float)> Set,float Min,float Max,TFunction<bool()> Enabled,bool CommitOnly)
{
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,3)[Label(Name,10)]
        +SVerticalBox::Slot().AutoHeight()[SNew(SSpinBox<float>).Value_Lambda([Get](){return Get();})
            .MinValue(Min).MaxValue(Max).MinSliderValue(Min).MaxSliderValue(Max).Delta(Max<=5?.1f:1.f).Font(Font(12))
            .IsEnabled_Lambda([Enabled](){return !Enabled || Enabled();})
            .OnValueChanged_Lambda([Set,Min,Max,Enabled,CommitOnly](float V){if(!CommitOnly && (!Enabled || Enabled()) && FMath::IsFinite(V)) Set(FMath::Clamp(V,Min,Max));})
            .OnValueCommitted_Lambda([Set,Min,Max,Enabled](float V,ETextCommit::Type){if((!Enabled || Enabled()) && FMath::IsFinite(V)) Set(FMath::Clamp(V,Min,Max));})];
}
TSharedRef<SWidget> STabletopView::Check(const FString& Name,TFunction<bool()> Get,TFunction<void(bool)> Set,TFunction<bool()> Enabled)
{
    return SNew(SCheckBox).IsChecked_Lambda([Get](){return Get()?ECheckBoxState::Checked:ECheckBoxState::Unchecked;})
        .IsEnabled_Lambda([Enabled](){return !Enabled || Enabled();})
        .OnCheckStateChanged_Lambda([Set,Enabled](ECheckBoxState S){if(!Enabled || Enabled())Set(S==ECheckBoxState::Checked);})
        [SNew(STextBlock).Text(FText::FromString(Name)).Font(Font(11)).ColorAndOpacity(Ink).AutoWrapText(true)];
}
TSharedRef<SWidget> STabletopView::Field(const FString& Name,TFunction<FString()> Get,TFunction<void(FString)> Set,TFunction<bool()> Enabled)
{
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,3)[Label(Name,10)]
        +SVerticalBox::Slot().AutoHeight()[SNew(SEditableTextBox).Text_Lambda([Get](){return FText::FromString(Get());})
            .Font(Font(11)).IsEnabled_Lambda([Enabled](){return !Enabled || Enabled();})
            .OnTextCommitted_Lambda([Set,Enabled](const FText& T,ETextCommit::Type){if(!Enabled || Enabled())Set(T.ToString());})];
}
TSharedRef<SWidget> STabletopView::PresentationPicker(TFunction<EMapPresentation()> Get, TFunction<void(EMapPresentation)> Set)
{
    auto Choices = SNew(SVerticalBox);
    for (EMapPresentation Choice : {EMapPresentation::Tactical,EMapPresentation::Diorama,EMapPresentation::Spatial})
    {
        const TCHAR* Name=Choice==EMapPresentation::Spatial?TEXT("3D Space"):Choice==EMapPresentation::Diorama?TEXT("Diorama"):TEXT("Tactical");
        const TCHAR* Hint=Choice==EMapPresentation::Spatial?TEXT("Stack floors and fly through an orbitable 3D board"):
            Choice==EMapPresentation::Diorama?TEXT("Angled tabletop with raised stonework and torchlight"):TEXT("Top-down drafting view with a clear grid");
        Choices->AddSlot().AutoHeight().Padding(0, 1)
        [SNew(SButton).ContentPadding(FMargin(7, 5))
            .ButtonColorAndOpacity_Lambda([Get, Choice]() { return Get() == Choice ? FLinearColor(.42f, .27f, .11f) : Panel; })
            .ToolTipText(FText::FromString(Hint))
            .OnClicked_Lambda([Set, Choice]() { Set(Choice); return FReply::Handled(); })
            [SNew(STextBlock).Text(FText::FromString(Name)).Font(Font(10, true)).ColorAndOpacity(Ink)]];
    }
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 4)[Label(TEXT("Map mode"))]
        + SVerticalBox::Slot().AutoHeight()[Choices];
}
void STabletopView::RefreshRoster()
{
    if(!Roster) return; Roster->ClearChildren();
    for(const FToken& T:Model->Tokens)
    {
        if(!Model->IsVisible(T)) continue; const int32 Id=T.Id;
        const FString Elevation=Map->IsSpatialMap()?FString::Printf(TEXT(" / L%d"),T.Level):FString();
        Roster->AddSlot().AutoHeight().Padding(0,3)
        [SNew(SButton).ContentPadding(FMargin(8,7)).ButtonColorAndOpacity_Lambda([this,Id](){return Model->SelectedId==Id?FLinearColor(.12f,.29f,.26f):Panel;})
        .OnClicked_Lambda([this,Id](){Model->Select(Id); return FReply::Handled();})
        [SNew(STextBlock).Text(FText::FromString(T.Name+Elevation+(T.bHidden?TEXT(" [DM]"):T.OwnerId==Model->ViewingPlayerId?TEXT(" / you"):TEXT(""))))
            .Font(Font(11)).ColorAndOpacity(T.OwnerId==Model->ViewingPlayerId?Teal:Ink)]];
    }
}
void STabletopView::Refresh()
{
    RefreshRoster(); RefreshActions(); if(!MapList) return; MapList->ClearChildren();
    for(const FMapData& M:Model->Maps)
    {
        if(Model->Role!=ERole::DM && (!Model->Player() || M.Id!=Model->Player()->MapId)) continue;
        const int32 Id=M.Id;
        MapList->AddSlot().AutoHeight().Padding(0,4)
        [SNew(SButton).ContentPadding(FMargin(10,9)).ButtonColorAndOpacity_Lambda([this,Id](){return Model->ActiveMapId==Id?FLinearColor(.12f,.30f,.26f):Panel;})
        .OnClicked_Lambda([this,Id](){ChangeMap(Id); return FReply::Handled();})
        [SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%s\n%d x %d / %s"),*M.Name,M.Width,M.Height,M.Grid==EGrid::Hex?TEXT("HEX"):TEXT("SQUARE"))))
            .Font(Font(11)).ColorAndOpacity(Ink).AutoWrapText(true)]];
    }
}
void STabletopView::ChangeMap(int32 Id)
{
    if(Model->SwitchMap(Id))
    {
        Map->LoadBackground();
        Map->ResetView();
        if(LeftPage==8 && !Map->IsSpatialMap()) LeftPage=1;
        NewScript();
        Refresh();
    }
}
void STabletopView::SwitchRole(ERole Role)
{
    Model->SetRole(Role); LeftPage=Model->Role==ERole::Player?3:0; RightPage=0; DeleteMapId=INDEX_NONE; NewScript(); Map->LoadBackground(); Map->ResetView(); Refresh();
}
void STabletopView::SaveMap()
{
    if(Model->Role!=ERole::DM) return;
    FString Json=Model->ToJson(); if(FTCHARToUTF8(*Json).Length()>4*1024*1024){Model->Status=TEXT("Session exceeds the 4 MB save limit; existing save preserved.");return;} FString Path=SavePath(), Temp=Path+TEXT(".tmp"); IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true);
    if(FFileHelper::SaveStringToFile(Json,*Temp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && IFileManager::Get().Move(*Path,*Temp,true,true)) Model->Log(TEXT("Session saved: maps, player assignments, sheets, lights, and turns."));
    else Model->Status=TEXT("Session save failed. Existing save has been preserved where possible.");
}
void STabletopView::LoadMap()
{
    if(Model->Role!=ERole::DM || IsFriendHost()) return;
    FString Json;
    FString Path=SavePath(); if(!FPaths::FileExists(Path)) Path=FPaths::ProjectSavedDir()/TEXT("TabletopPrototype/Map.json");
    if(IFileManager::Get().FileSize(*Path)>4*1024*1024 || !FFileHelper::LoadFileToString(Json,*Path)) Model->Status=TEXT("No readable session save. Save a session first.");
    else if(Model->LoadJson(Json)){Map->LoadBackground(); Map->ResetView(); Refresh();}
}
TSharedRef<SWidget> STabletopView::MapsPanel()
{
    auto Editing=[this](){return Model->CanEditMap()?EVisibility::Visible:EVisibility::Collapsed;};
    auto DM=[this](){return Model->IsDM()?EVisibility::Visible:EVisibility::Collapsed;};
    auto CreateStarter=[this](ETerrainStarter Starter)
    {
        if(Model->AddTerrainStarter(Starter)==INDEX_NONE) return;
        Map->LoadBackground();
        Map->ResetView();
        NewScript();
        LeftPage=Map->IsSpatialMap()?8:7;
        if(!Map->IsSpatialMap()) ChooseTerrainBrush();
        Refresh();
    };
    return SNew(SVerticalBox)
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("MAP LIBRARY"),15)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,7)[SAssignNew(MapList,SVerticalBox)]
    +SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda(DM)
        +SVerticalBox::Slot().AutoHeight().Padding(0,10)[Label(TEXT("PLAYER ASSIGNMENT"),12)]
        +SVerticalBox::Slot().AutoHeight()[LiveText([this](){const auto* P=Model->Player(); const auto* M=P?Model->FindMap(P->MapId):nullptr; return P&&M?P->Name+TEXT("\nOn: ")+M->Name:TEXT("No player");})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,6)[Action(TEXT("Bring this player here"),[this](){Model->AssignPlayer(Model->ViewingPlayerId,Model->ActiveMapId); Refresh();})]]
    +SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda(Editing)
        +SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0)[Label(TEXT("NEW MAP"),12)]
        +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Name"),[this](){return NewMapName;},[this](FString V){NewMapName=V.Left(80);})]
        +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Columns"),[this](){return float(NewWidth);},[this](float V){NewWidth=FMath::RoundToInt(V);},4,64)]
        +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Rows"),[this](){return float(NewHeight);},[this](float V){NewHeight=FMath::RoundToInt(V);},4,64)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,8)[Check(TEXT("Hex grid"),[this](){return bNewHex;},[this](bool V){bNewHex=V;})]
        +SVerticalBox::Slot().AutoHeight()[PresentationPicker([this](){return NewMapPresentation;},[this](EMapPresentation Value){NewMapPresentation=Value;})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[Action(TEXT("Create map"),[this]()
        {
            if(Model->AddMap(NewMapName,NewWidth,NewHeight,bNewHex?EGrid::Hex:EGrid::Square)==INDEX_NONE) return;
            Model->Map().Presentation=NewMapPresentation;
            Map->ResetView();
            Map->LoadBackground();
            NewScript();
            if(NewMapPresentation==EMapPresentation::Spatial) LeftPage=8;
            Refresh();
        })]
        +SVerticalBox::Slot().AutoHeight().Padding(0,10,0,4)[Label(TEXT("STARTER MAPS"))]
        +SVerticalBox::Slot().AutoHeight().Padding(0,2)[Action(TEXT("River Crossing"),[CreateStarter](){CreateStarter(ETerrainStarter::RiverCrossing);})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,2)[Action(TEXT("Ruined Hall"),[CreateStarter](){CreateStarter(ETerrainStarter::RuinedHall);})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,2)[Action(TEXT("Skybridge (3D)"),[CreateStarter](){CreateStarter(ETerrainStarter::Skybridge);})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,5)[Action(TEXT("Duplicate current map"),[this](){if(Model->DuplicateMap(Model->ActiveMapId)!=INDEX_NONE){Map->LoadBackground(); Map->ResetView(); Refresh();}})]
        +SVerticalBox::Slot().AutoHeight()[Action(TEXT("Delete current map..."),[this](){DeleteMapId=Model->ActiveMapId;})]
        +SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda([this](){return DeleteMapId!=INDEX_NONE?EVisibility::Visible:EVisibility::Collapsed;})
            +SVerticalBox::Slot().AutoHeight().Padding(0,6)[LiveText([this](){const auto* M=Model->FindMap(DeleteMapId);return M?TEXT("Delete ")+M->Name+TEXT("? Move assigned players away first."):TEXT("");})]
            +SVerticalBox::Slot().AutoHeight()[Action(TEXT("Confirm delete"),[this](){if(Model->DeleteMap(DeleteMapId)){Map->LoadBackground();Map->ResetView();}DeleteMapId=INDEX_NONE;Refresh();})]
            +SVerticalBox::Slot().AutoHeight()[Action(TEXT("Cancel"),[this](){DeleteMapId=INDEX_NONE;})]]]
    +SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda(DM)
        +SVerticalBox::Slot().AutoHeight().Padding(0,16,0,2)[Label(TEXT("MAP EXCHANGE"),12)]
        +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Map package file (.json)"),[this](){return MapPackagePath;},[this](FString Value){MapPackagePath=Value.TrimStartAndEnd().TrimQuotes();})]
        +SVerticalBox::Slot().AutoHeight().Padding(0,6)[Action(TEXT("Export current map"),[this]()
        {
            FString Error;
            if(Model->SaveMapPackage(Model->ActiveMapId,MapPackagePath,Error))
                Model->Log(TEXT("Map package exported to ")+MapPackagePath);
            else Model->Status=Error;
        })]
        +SVerticalBox::Slot().AutoHeight()[Guard(Action(TEXT("Import as new map"),[this]()
        {
            FString Error;
            if(Model->LoadMapPackage(MapPackagePath,Error)==INDEX_NONE)
            {
                Model->Status=Error;
                return;
            }
            Map->LoadBackground();
            Map->ResetView();
            NewScript();
            Refresh();
        }),[this](){return Model->CanEditMap();})]]
    +SVerticalBox::Slot().AutoHeight()[SNew(SVerticalBox).Visibility_Lambda(DM)
        +SVerticalBox::Slot().AutoHeight().Padding(0,16,0,4)[Action(TEXT("Save session"),[this](){SaveMap();})]
        +SVerticalBox::Slot().AutoHeight()[Guard(Action(TEXT("Load saved session"),[this](){LoadMap();NewScript();}),[this](){return !IsFriendHost();})]];
}
TSharedRef<SWidget> STabletopView::ToolsPanel()
{
    TSharedRef<SVerticalBox> Box=SNew(SVerticalBox);
    Box->AddSlot().AutoHeight()[LiveText([this](){return Model->CanEditMap()?TEXT("LAYOUT & TOKENS"):TEXT("TOKEN ROSTER");},15)];
    Box->AddSlot().AutoHeight().Padding(0,6)[Tool(TEXT("Select / move"),ETool::Select)];
    const TArray<TPair<FString,ETool>> Items={{TEXT("+ Player character"),ETool::Hero},{TEXT("+ NPC"),ETool::NPC},{TEXT("+ Crate"),ETool::Prop},
        {TEXT("Wall brush"),ETool::Wall},{TEXT("Erase brush"),ETool::Erase},
        {TEXT("Wall rectangle"),ETool::WallRectangle},{TEXT("Erase rectangle"),ETool::EraseRectangle}};
    for(const auto& Item:Items) Box->AddSlot().AutoHeight().Padding(0,3)
        [SNew(SBox).Visibility_Lambda([this](){return Model->CanEditMap()?EVisibility::Visible:EVisibility::Collapsed;})[Tool(Item.Key,Item.Value)]];
    Box->AddSlot().AutoHeight().Padding(0,8)[SNew(SBox)
        .Visibility_Lambda([this](){return Model->CanEditMap()?EVisibility::Visible:EVisibility::Collapsed;})
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,3,0)[Guard(Action(TEXT("Undo"),[this](){Model->UndoLayout();}),[this](){return Model->CanUndoLayout();})]
            +SHorizontalBox::Slot().FillWidth(1).Padding(3,0,0,0)[Guard(Action(TEXT("Redo"),[this](){Model->RedoLayout();}),[this](){return Model->CanRedoLayout();})]]];
    Box->AddSlot().AutoHeight().Padding(0,16,0,4)[Label(TEXT("VISIBLE TOKENS"),12)];
    Box->AddSlot().AutoHeight()[SAssignNew(Roster,SVerticalBox)];
    return Box;
}
TSharedRef<SWidget> STabletopView::SettingsPanel()
{
    return SNew(SVerticalBox).IsEnabled_Lambda([this](){return Model->CanEditMap();})
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("MAP SETTINGS"),15)]
    +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Map name"),[this](){return Model->Map().Name;},[this](FString V){if(Model->CanEditMap() && !V.TrimStartAndEnd().IsEmpty()){Model->Map().Name=V.Left(80); Model->Touch(); Refresh();}})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,8,0,4)[PresentationPicker([this](){return Model->Map().Presentation;},[this](EMapPresentation Value)
    {
        if(Model->Map().Presentation==Value || !Model->SetMapPresentation(Value)) return;
        Map->ResetView();
        if(Value==EMapPresentation::Spatial) LeftPage=8;
    })]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Columns (safe resize)"),[this](){return float(Model->Map().Width);},[this](float V){Model->ResizeMap(FMath::RoundToInt(V),Model->Map().Height); Map->ResetView(); Refresh();},4,64)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Rows (safe resize)"),[this](){return float(Model->Map().Height);},[this](float V){Model->ResizeMap(Model->Map().Width,FMath::RoundToInt(V)); Map->ResetView(); Refresh();},4,64)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,10)[Check(TEXT("Hex grid (off = square)"),[this](){return Model->Map().Grid==EGrid::Hex;},[this](bool V){Model->Map().Grid=V?EGrid::Hex:EGrid::Square; Model->Touch(); Map->ResetView(); Refresh();})]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Distance units per cell"),[this](){return Model->Map().UnitsPerCell;},[this](float V){Model->Map().UnitsPerCell=V; Model->Touch();},.1f,100)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,14,0,5)[Check(TEXT("Dynamic token vision"),[this](){return Model->Map().bVision;},[this](bool V){Model->Map().bVision=V; Model->Touch(); RefreshRoster();})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,5)[Check(TEXT("Darkness / require light"),[this](){return Model->Map().bDarkness;},[this](bool V){Model->Map().bDarkness=V; Model->Touch();})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,12,0,5)[Check(TEXT("Limit player movement"),[this](){return Model->Map().bLimitMovement;},[this](bool V){Model->Map().bLimitMovement=V; Model->Touch();})]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Distance allowance (units)"),[this](){return Model->Map().MovementLimit;},[this](float V){Model->Map().MovementLimit=V; Model->Touch();},0,1000)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,7)[Action(TEXT("Refresh movement allowances"),[this](){Model->ResetMovement();})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,14,0,0)[Label(TEXT("BACKGROUND IMAGE"),12)]
    +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Local PNG / JPEG file path"),[this](){return ImportPath;},[this](FString V){ImportPath=V;})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,6)[Action(TEXT("Import image"),[this](){Map->ImportBackground(ImportPath);})]
    +SVerticalBox::Slot().AutoHeight()[Action(TEXT("Use block background"),[this](){Model->Map().ImagePath.Empty(); Model->Touch(); Map->LoadBackground();})]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Image scale"),[this](){return Model->Map().ImageScale;},[this](float V){Model->Map().ImageScale=V; Model->Touch();},.1f,5)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Image offset X (cells)"),[this](){return Model->Map().ImageX;},[this](float V){Model->Map().ImageX=V; Model->Touch();},-64,64)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Image offset Y (cells)"),[this](){return Model->Map().ImageY;},[this](float V){Model->Map().ImageY=V; Model->Touch();},-64,64)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Grid opacity (0 to 1)"),[this](){return Model->Map().GridOpacity;},[this](float V){Model->Map().GridOpacity=V; Model->Touch();},0,1)];
}
TSharedRef<SWidget> STabletopView::SheetPanel()
{
    auto Can=[this](){const FToken* T=Model->Selected(); return T && Model->CanControl(*T) && T->Kind!=ETokenKind::Prop;};
    auto DM=[this,Can](){return Can() && Model->Role==ERole::DM;};
    return SNew(SVerticalBox)
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("CHARACTER SHEET"),15)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,7)[SNew(STextBlock).Text_Lambda([this](){const auto* T=Model->Selected(); return FText::FromString(T?FString::Printf(TEXT("%s / cell %d, %d"),Model->CanControl(*T)?TEXT("You control this character"):TEXT("View only"),T->Cell.X+1,T->Cell.Y+1):TEXT("Select a visible token."));}).Font(Font(10)).ColorAndOpacity(Muted).AutoWrapText(true)]
    +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Name"),[this](){auto* T=Model->Selected(); return T?T->Name:TEXT("");},[this](FString V){RenameSelected(V);},Can)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Current HP"),[this](){auto* T=Model->Selected(); return T?float(T->HP):0;},[this](float V){SetSelectedHP(FMath::RoundToInt(V));},0,9999,Can,true)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Maximum HP / DM"),[this](){auto* T=Model->Selected(); return T?float(T->Sheet.MaxHP):1;},[this](float V){if(auto* T=Model->Selected()){auto Sheet=T->Sheet; Sheet.MaxHP=FMath::RoundToInt(V); Model->UpdateSheet(Sheet,T->Name,FMath::Min(T->HP,Sheet.MaxHP));}},1,9999,DM)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Defense / DM"),[this](){auto* T=Model->Selected(); return T?float(T->Sheet.Defense):0;},[this](float V){if(auto* T=Model->Selected()){auto Sheet=T->Sheet; Sheet.Defense=FMath::RoundToInt(V); Model->UpdateSheet(Sheet,T->Name,T->HP);}},0,999,DM)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Movement speed (units / turn) / DM"),[this](){auto* T=Model->Selected(); return T?T->Sheet.Speed:0;},[this](float V){if(auto* T=Model->Selected()){auto Sheet=T->Sheet; Sheet.Speed=V; Model->UpdateSheet(Sheet,T->Name,T->HP);}},0,1000,DM)]
    +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Notes"),[this](){auto* T=Model->Selected(); return T?T->Sheet.Notes:TEXT("");},[this](FString V){SetSelectedNotes(V);},Can)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,12)[SNew(SBox).IsEnabled_Lambda(Can)[Action(TEXT("Roll d20"),[this](){RollDice(20);})]]
    +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text_Lambda([this](){const auto* T=Model->Selected(); float R=T?Model->RemainingMovement(*T):-1; return FText::FromString(R<0?TEXT("Movement: unrestricted outside combat"):FString::Printf(TEXT("Movement remaining: %.1f units"),R));}).Font(Font(11,true)).ColorAndOpacity(Teal).AutoWrapText(true)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,16)[Label(TEXT("Edits commit on Enter or focus change.\nMechanical fields are DM-controlled."),10)];
}
TSharedRef<SWidget> STabletopView::VisionPanel()
{
    auto DM=[this](){return Model->Role==ERole::DM && Model->Selected();};
    auto Own=[this](){const auto* T=Model->Selected(); return T && Model->CanControl(*T);};
    return SNew(SVerticalBox)
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("TOKEN VISION"),15)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,8)[Label(TEXT("Enable dynamic vision in map Settings.\nFacing: 0 east, 90 south, 180 west."),10)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("View range (units)"),[this](){auto* T=Model->Selected(); return T?T->VisionRange:0;},[this](float V){if(auto* T=Model->Selected()){T->VisionRange=V; Model->Touch();}},0,500,DM)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("View cone (degrees; 360 = all)"),[this](){auto* T=Model->Selected(); return T?T->VisionAngle:360;},[this](float V){if(auto* T=Model->Selected()){T->VisionAngle=V; Model->Touch();}},1,360,DM)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Facing (degrees)"),[this](){auto* T=Model->Selected(); return T?T->Facing:0;},[this](float V){if(auto* T=Model->Selected()){T->Facing=V; Model->Touch(); RefreshRoster();}},0,360,Own)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,12)[Check(TEXT("Darkvision / ignores darkness"),[this](){auto* T=Model->Selected(); return T && T->bDarkvision;},[this](bool V){if(auto* T=Model->Selected()){T->bDarkvision=V; Model->Touch();}},DM)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,6)[Check(TEXT("Hidden from players"),[this](){auto* T=Model->Selected(); return T && T->bHidden;},[this](bool V){if(auto* T=Model->Selected()){T->bHidden=V; Model->Touch(); RefreshRoster();}},DM)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,16)[Label(TEXT("Player view combines sight from that player's characters on their assigned map. Walls block sight and lights. No explored fog is retained yet."),11)];
}
TSharedRef<SWidget> STabletopView::CombatPanel()
{
    auto DM=[this](){return Model->IsDM();};
    return SNew(SVerticalBox)
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("PLAY & COMBAT"),15)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,10)[LiveText([this](){if(!Model->Map().bCombat)return FString(TEXT("PLAY / exploration"));const auto* T=Model->Find(Model->ActiveTurnId());return FString::Printf(TEXT("Round %d\nActive: %s"),Model->Map().Round,T && Model->IsVisible(*T)?*T->Name:TEXT("DM turn"));},15)]
    +SVerticalBox::Slot().AutoHeight()[Guard(Action(TEXT("Switch Play / Combat"),[this](){Model->ToggleCombat();}),DM)]
    +SVerticalBox::Slot().AutoHeight().Padding(0,5)[Guard(Action(TEXT("Next turn"),[this](){Model->NextTurn();}),DM)]
    +SVerticalBox::Slot().AutoHeight()[Guard(Action(TEXT("Refresh movement"),[this](){Model->ResetMovement();}),DM)]
    +SVerticalBox::Slot().AutoHeight()[Number(TEXT("Selected token initiative / before combat"),[this](){auto* T=Model->Selected();return T?T->Initiative:0;},[this](float V){Model->SetInitiative(Model->SelectedId,V);},-1000,1000,[this](){return Model->IsDM() && Model->Selected() && !Model->Map().bCombat;})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,12)[Check(TEXT("Out-of-turn movement exception"),[this](){auto* T=Model->Selected();return T && T->bOutOfTurn;},[this](bool V){if(Model->IsDM())if(auto* T=Model->Selected()){T->bOutOfTurn=V;Model->Touch();}},[this](){return Model->IsDM() && Model->Selected();})]
    +SVerticalBox::Slot().AutoHeight()[LiveText([this](){FString S;for(int32 Id:Model->Map().TurnOrder){const auto* T=Model->Find(Id);if(T && Model->IsVisible(*T))S+=FString::Printf(TEXT("%s %.0f  %s\n"),Id==Model->ActiveTurnId()?TEXT(">"):TEXT(" "),T->Initiative,*T->Name);}return S;})]
    +SVerticalBox::Slot().AutoHeight().Padding(0,12)[Label(TEXT("FORCED MOVEMENT REQUESTS"),12)]
    +SVerticalBox::Slot().AutoHeight()[Label(TEXT("On your turn, drag another visible token to propose a push or forced movement. The DM approves the destination."),11)]
    +SVerticalBox::Slot().AutoHeight()[SAssignNew(ApprovalList,SVerticalBox)];
}
