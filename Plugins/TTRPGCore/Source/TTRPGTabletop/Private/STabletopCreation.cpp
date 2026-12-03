#include "STabletopView.h"
#include "TabletopScenePieces.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

using namespace TTRPG::Tabletop;

namespace
{
const FLinearColor Selected(.42f,.27f,.11f);
const FLinearColor Unselected(.034f,.048f,.062f);

TSharedRef<SWidget> PaletteButton(const TCHAR* Name, TFunction<bool()> IsActive, TFunction<void()> Choose,
    TOptional<FLinearColor> Swatch = {})
{
    auto Content=SNew(SHorizontalBox);
    if(Swatch.IsSet())
        Content->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,4,0)
        [SNew(SBox).WidthOverride(11).HeightOverride(11)[SNew(SColorBlock).Color(Swatch.GetValue())]];
    Content->AddSlot().FillWidth(1)[SNew(STextBlock).Text(FText::FromString(Name))
        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),10)).ColorAndOpacity(FSlateColor(FLinearColor::White))];
    return SNew(SButton).ContentPadding(FMargin(4,7)).ButtonColorAndOpacity_Lambda([IsActive](){return IsActive()?Selected:Unselected;})
        .OnClicked_Lambda([Choose](){Choose();return FReply::Handled();})[Content];
}
}

void STabletopView::ChooseTerrainBrush()
{
    if(Model->CanEditMap() && Model->Tool!=ETool::TerrainRectangle) Model->Tool=ETool::Terrain;
}

TSharedRef<SWidget> STabletopView::TerrainPanel()
{
    auto Surfaces=SNew(SVerticalBox);
    auto Pieces=SNew(SVerticalBox);
    auto Colors=SNew(SVerticalBox);
    auto AddRowButton=[](const TSharedRef<SVerticalBox>& Box,TSharedPtr<SHorizontalBox>& Row,int32 Index,TSharedRef<SWidget> Button)
    {
        if(Index%2==0)
        {
            Row=SNew(SHorizontalBox);
            Box->AddSlot().AutoHeight()[Row.ToSharedRef()];
        }
        Row->AddSlot().FillWidth(1).Padding(2)[Button];
    };

    const TCHAR* SurfaceNames[]={TEXT("Clear floor"),TEXT("Grass"),TEXT("Stone"),TEXT("Wood"),TEXT("Sand"),TEXT("Water"),TEXT("Lava"),TEXT("Snow")};
    const TCHAR* PieceNames[]={TEXT("Clear prop"),TEXT("Pillar"),TEXT("Boulder"),TEXT("Tree"),TEXT("Arch"),TEXT("Stairs"),TEXT("Platform")};
    const TCHAR* TintNames[]={TEXT("Natural"),TEXT("Slate"),TEXT("Moss"),TEXT("Ember"),TEXT("Azure"),TEXT("Gold"),TEXT("Violet")};
    TSharedPtr<SHorizontalBox> Row;
    for(int32 Index=0; Index<UE_ARRAY_COUNT(SurfaceNames); ++Index)
    {
        const auto Surface=ETerrainSurface(Index);
        AddRowButton(Surfaces,Row,Index,PaletteButton(SurfaceNames[Index],
            [this,Surface](){return Map->TerrainBrush.Layer==ETerrainLayer::Surface && Map->TerrainBrush.Surface==Surface;},
            [this,Surface](){Map->TerrainBrush.Layer=ETerrainLayer::Surface; Map->TerrainBrush.Surface=Surface; ChooseTerrainBrush();},
            Surface==ETerrainSurface::None?TOptional<FLinearColor>():TerrainSurfaceColor(Surface)));
    }
    for(int32 Index=0; Index<UE_ARRAY_COUNT(PieceNames); ++Index)
    {
        const auto Piece=ETerrainPiece(Index);
        AddRowButton(Pieces,Row,Index,PaletteButton(PieceNames[Index],
            [this,Piece](){return Map->TerrainBrush.Layer==ETerrainLayer::Piece && Map->TerrainBrush.Piece==Piece;},
            [this,Piece](){Map->TerrainBrush.Layer=ETerrainLayer::Piece; Map->TerrainBrush.Piece=Piece; ChooseTerrainBrush();}));
    }
    for(int32 Index=0; Index<UE_ARRAY_COUNT(TintNames); ++Index)
    {
        const auto Tint=ETerrainTint(Index);
        AddRowButton(Colors,Row,Index,PaletteButton(TintNames[Index],
            [this,Tint](){return Map->TerrainBrush.Tint==Tint;},
            [this,Tint](){Map->TerrainBrush.Tint=Tint; ChooseTerrainBrush();},TerrainTintColor(Tint)));
    }
    return Guard(SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(TEXT("TERRAIN"),15)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,7)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Tool(TEXT("Brush"),ETool::Terrain)]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Tool(TEXT("Rectangle"),ETool::TerrainRectangle)]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4)[Label(TEXT("SURFACES"))]
        +SVerticalBox::Slot().AutoHeight()[Surfaces]
        +SVerticalBox::Slot().AutoHeight().Padding(0,10,0,4)[Label(TEXT("PIECES"))]
        +SVerticalBox::Slot().AutoHeight()[Pieces]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1)[Action(TEXT("Rotate 90°"),[this]()
            {
                Map->TerrainBrush.Layer=ETerrainLayer::Piece;
                Map->TerrainBrush.Rotation=(Map->TerrainBrush.Rotation+1)%4;
                ChooseTerrainBrush();
            },true)]
            +SHorizontalBox::Slot().AutoWidth().Padding(8,0).VAlign(VAlign_Center)
            [LiveText([this](){return FString::Printf(TEXT("%d°"),Map->TerrainBrush.Rotation*90);})]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,10,0,4)[Label(TEXT("COLORS"))]
        +SVerticalBox::Slot().AutoHeight()[Colors]
        +SVerticalBox::Slot().AutoHeight().Padding(0,9)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Guard(Action(TEXT("Undo"),[this](){Model->UndoLayout();},true),[this](){return Model->CanUndoLayout();})]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[Guard(Action(TEXT("Redo"),[this](){Model->RedoLayout();},true),[this](){return Model->CanRedoLayout();})]],
        [this](){return Model->CanEditMap();});
}

TSharedRef<SWidget> STabletopView::MiniaturePanel()
{
    auto CanEdit=[this](){const FToken* Token=Model->Selected();return Model->IsDM() && Token && Token->Kind!=ETokenKind::Prop;};
    auto SourceAxis=SNew(SHorizontalBox);
    const TPair<EMiniatureUp,const TCHAR*> Axes[]={{EMiniatureUp::Auto,TEXT("Auto")},{EMiniatureUp::Z,TEXT("Z up")},{EMiniatureUp::Y,TEXT("Y up")}};
    for(const auto& [Axis,Name]:Axes)
    {
        SourceAxis->AddSlot().FillWidth(1).Padding(2)[PaletteButton(Name,[this,Axis](){return MiniatureUp==Axis;},[this,Axis](){MiniatureUp=Axis;})];
    }
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[Label(TEXT("MINIATURE"),12)]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4)[LiveText([this]()
        {
            const FToken* Token=Model->Selected();
            if(!Token || Token->Kind==ETokenKind::Prop) return FString(TEXT("Select a character or NPC."));
            const auto Mesh=Model->ResolveMiniature(Token->MiniatureId);
            if(Mesh) return Mesh->Name;
            return Token->MiniatureId.IsValid()?FString(TEXT("Using built-in miniature. Imported file is unavailable.")):FString(TEXT("Built-in miniature"));
        })]
        +SVerticalBox::Slot().AutoHeight()[Guard(SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()[Field(TEXT("Model file path (.stl or .obj)"),[this](){return MiniaturePath;},
                [this](FString Value){MiniaturePath=Value.TrimStartAndEnd().TrimQuotes();})]
            +SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)[Label(TEXT("Source up axis"),10)]
            +SVerticalBox::Slot().AutoHeight()[SourceAxis]
            +SVerticalBox::Slot().AutoHeight().Padding(0,4)[Action(TEXT("Import to selected token"),[this]()
            {
                FString Error;
                if(!Model->ImportMiniature(Model->SelectedId,MiniaturePath,MiniatureUp,Error)) Model->Status=MoveTemp(Error);
            })]
            +SVerticalBox::Slot().AutoHeight()[SNew(SComboButton).ContentPadding(FMargin(8,7))
                .ButtonContent()[Label(TEXT("Choose from miniature library"))]
                .OnGetMenuContent_Lambda([this]()
                {
                    const TArray<FMiniatureEntry> Entries=FTabletopMiniatureLibrary::List();
                    FMenuBuilder Menu(true,nullptr);
                    if(Entries.IsEmpty()) Menu.AddWidget(Label(TEXT("No imported miniatures yet.")),FText::GetEmpty(),true);
                    for(const auto& [Id,Name]:Entries)
                    {
                        Menu.AddMenuEntry(FText::FromString(Name),FText::GetEmpty(),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([this,Id]()
                        {
                            Model->SetMiniature(Model->SelectedId,Id);
                        })));
                    }
                    return Menu.MakeWidget();
                })]
            +SVerticalBox::Slot().AutoHeight().Padding(0,4)[Action(TEXT("Use built-in miniature"),[this](){Model->SetMiniature(Model->SelectedId,FGuid());})],CanEdit)];
}
