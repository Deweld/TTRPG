#include "STabletopView.h"
#include "TabletopBoardProjection.h"
#include "TabletopMeshProjection.h"
#include "TabletopFiles.h"
#include "InputCoreTypes.h"
#include "IImageWrapper.h"
#include "ImageUtils.h"

using namespace TTRPG::Tabletop;
void STabletopMap::Construct(const FArguments& Args)
{
    Model = Args._Model;
    Changed = Args._OnChanged;
    MoveRequested = Args._OnMove;
    ForcedMoveRequested = Args._OnForcedMove;
    SetClipping(EWidgetClipping::ClipToBounds);
    ForceVolatile(true);
}
bool STabletopMap::LoadBackground()
{
    BackgroundTexture.Reset(); BackgroundBrush=FSlateBrush();
    const FString File=Model->Map().ImagePath;
    if(File.IsEmpty()) return true;
    TArray<uint8> Bytes;
    FImage Image;
    EImageFormat Format = EImageFormat::Invalid;
    const bool bDecoded = ReadTabletopFile(ManagedBackgroundPath(File), MaxBackgroundBytes, Bytes)
        && DecodeTabletopBackground(Bytes, Image, Format);
    UTexture2D* Texture = bDecoded ? FImageUtils::CreateTexture2DFromImage(Image) : nullptr;
    if(!Texture) {Model->Status=TEXT("Background image unavailable; map data is intact."); return false;}
    BackgroundTexture.Reset(Texture); BackgroundBrush.SetResourceObject(Texture);
    BackgroundBrush.ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY()); BackgroundBrush.DrawAs=ESlateBrushDrawType::Image;
    return true;
}
bool STabletopMap::ImportBackground(const FString& Input)
{
    if(!Model->CanEditMap()) return false;
    const FString Path=Input.TrimStartAndEnd().TrimQuotes();
    TArray<uint8> Bytes;
    FImage Image;
    EImageFormat Format = EImageFormat::Invalid;
    const bool bDecoded = ReadTabletopFile(Path, MaxBackgroundBytes, Bytes) && DecodeTabletopBackground(Bytes, Image, Format);
    UTexture2D* Texture = bDecoded ? FImageUtils::CreateTexture2DFromImage(Image) : nullptr;
    if(!Texture) {Model->Status=TEXT("Import needs a PNG/JPEG up to 32 MB and 16 megapixels (max side 8192)."); return false;}
    TStrongObjectPtr<UTexture2D> Guard(Texture);
    FString File;
    if (!StoreTabletopBackground(Bytes, Format, File)) {Model->Status=TEXT("Could not copy the background into local map storage."); return false;}
    Model->Map().ImagePath=File; Model->Map().ImageScale=1; Model->Map().ImageX=0; Model->Map().ImageY=0;
    BackgroundTexture=MoveTemp(Guard); BackgroundBrush.SetResourceObject(Texture);
    BackgroundBrush.ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY()); BackgroundBrush.DrawAs=ESlateBrushDrawType::Image;
    Model->Log(TEXT("Background imported. Adjust image scale/offset and grid opacity in Settings.")); return true;
}
FTabletopBoardProjection STabletopMap::BoardProjection(const FGeometry& Geometry) const
{
    return FTabletopBoardProjection(Model->Map(), Geometry.GetLocalSize(), Pan, Zoom);
}

FIntPoint STabletopMap::CellAt(const FGeometry& Geometry, FVector2D LocalPoint) const
{
    return Model->Map().CellFromPoint(BoardProjection(Geometry).FromScreen(LocalPoint));
}

const FToken* STabletopMap::PickToken(const FGeometry& Geometry,FVector2D Local,FIntPoint Cell) const
{
    const FToken* Piece=Model->TokenAt(Cell);
    if(Piece) return Piece;

    const auto Projection=BoardProjection(Geometry);
    const float Scale=Projection.CellSize();
    if(!Projection.IsDiorama() || Scale<FTabletopMeshProjection::MinimumDetailedScale) return nullptr;

    double Closest=MAX_dbl;
    for(const FToken& Token:Model->Tokens)
    {
        if(!Model->IsVisible(Token)) continue;
        const FVector2D Offset=(Local-Projection.ToScreen(Model->Map().Center(Token.Cell)))/Scale;
        if(FMath::Abs(Offset.X)>.33 || Offset.Y>=0. || Offset.Y<-1.25) continue;
        const float DefaultHeight=Token.Kind==ETokenKind::Prop?.42f:1.28f;
        float Height=DefaultHeight;
        if(const auto Mesh=Model->ResolveMiniature(Token.MiniatureId))
        {
            Height=0.f;
            for(const FVector3f Vertex:Mesh->Vertices) Height=FMath::Max(Height,Vertex.Z);
        }
        if(Offset.Y<-(Height*FTabletopMeshProjection::HeightScale+.12)) continue;
        const double Distance=FMath::Abs(Offset.X)+FMath::Abs(Offset.Y)*.38;
        if(Distance<Closest)
        {
            Closest=Distance;
            Piece=&Token;
        }
    }
    return Piece;
}
namespace
{
bool IsRectangleTool(ETool Tool)
{
    return Tool == ETool::WallRectangle || Tool == ETool::EraseRectangle || Tool == ETool::TerrainRectangle;
}

bool IsWallTool(ETool Tool)
{
    return Tool == ETool::Wall || Tool == ETool::Erase || Tool == ETool::WallRectangle || Tool == ETool::EraseRectangle;
}

bool IsTerrainTool(ETool Tool) { return Tool == ETool::Terrain || Tool == ETool::TerrainRectangle; }
bool IsLayoutTool(ETool Tool) { return IsWallTool(Tool) || IsTerrainTool(Tool); }

bool IsAddingWalls(ETool Tool)
{
    return Tool == ETool::Wall || Tool == ETool::WallRectangle;
}
}

void STabletopMap::ApplyTool(FIntPoint Cell)
{
    if (!Model->IsInside(Cell)) return;
    switch (Model->Tool)
    {
    case ETool::Light: Model->PlaceLight(Cell, LightRange); break;
    case ETool::EraseLight: Model->PlaceLight(Cell, LightRange, true); break;
    case ETool::Hero: Model->Place(ETokenKind::Hero, Cell); break;
    case ETool::NPC: Model->Place(ETokenKind::NPC, Cell); break;
    case ETool::Prop: Model->Place(ETokenKind::Prop, Cell); break;
    default: break;
    }
}

bool STabletopMap::HasActiveLayoutGesture() const
{
    return IsLayoutTool(LayoutGestureTool) && LayoutGestureMapId == Model->ActiveMapId
        && LayoutGestureTool == Model->Tool && Model->CanEditMap();
}

void STabletopMap::UpdateLayoutPreview(FIntPoint Cell)
{
    if (!HasActiveLayoutGesture()) return;

    const bool bAdd = IsAddingWalls(LayoutGestureTool);
    const bool bTerrain = IsTerrainTool(LayoutGestureTool);
    if (IsRectangleTool(LayoutGestureTool))
    {
        const FMapData& Board = Model->Map();
        Cell.X = FMath::Clamp(Cell.X, 0, Board.Width - 1);
        Cell.Y = FMath::Clamp(Cell.Y, 0, Board.Height - 1);
        if (Cell != LastBrush)
        {
            LayoutPreview.Reset();
            if (bTerrain) Model->CollectTerrainRectangle(BrushAnchor, Cell, LayoutTerrainBrush, LayoutPreview);
            else Model->CollectWallRectangle(BrushAnchor, Cell, bAdd, LayoutPreview);
        }
    }
    else if (Cell != LastBrush && Model->IsInside(Cell))
    {
        const FIntPoint Start = Model->IsInside(LastBrush) ? LastBrush : Cell;
        if (bTerrain) Model->CollectTerrainStroke(Start, Cell, LayoutTerrainBrush, LayoutPreview);
        else Model->CollectWallStroke(Start, Cell, bAdd, LayoutPreview);
    }
    LastBrush = Cell;
}

void STabletopMap::ClearPointerGesture()
{
    CaptureButton = FKey();
    DragId = INDEX_NONE;
    LastBrush = {-1, -1};
    LayoutGestureMapId = INDEX_NONE;
    LayoutGestureTool = ETool::Select;
    LayoutPreview.Reset();
}

void STabletopMap::ResetView()
{
    Zoom = 1.f;
    Pan = FVector2D::ZeroVector;
    Hover = {-1, -1};
    ClearPointerGesture();
}

void STabletopMap::RequestTokenMove(int32 Id, FIntPoint Destination)
{
    const FToken* Token = Model->Find(Id);
    if (!Token) return;

    if (Model->CanControl(*Token))
    {
        if (MoveRequested.IsBound()) MoveRequested.Execute(Id, Destination);
        else Model->Move(Id, Destination);
    }
    else if (Model->CanRequestForcedMove(*Token))
    {
        if (ForcedMoveRequested.IsBound()) ForcedMoveRequested.Execute(Id, Destination);
        else Model->RequestForcedMove(Id, Destination);
    }
}
FReply STabletopMap::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
    if (HasMouseCapture()) return FReply::Handled();

    const FKey Button = E.GetEffectingButton();
    if (Button != EKeys::LeftMouseButton && Button != EKeys::RightMouseButton && Button != EKeys::MiddleMouseButton)
        return FReply::Unhandled();

    CaptureButton = Button;
    LastPointer = PressPointer = G.AbsoluteToLocal(E.GetScreenSpacePosition());
    Hover = CellAt(G, LastPointer);
    if (Button != EKeys::LeftMouseButton) return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));

    if (Model->Tool != ETool::Select)
    {
        if (IsLayoutTool(Model->Tool) && Model->CanEditMap() && Model->IsInside(Hover))
        {
            BrushAnchor = Hover;
            LayoutGestureTool = Model->Tool;
            LayoutGestureMapId = Model->ActiveMapId;
            LayoutTerrainBrush = TerrainBrush;
            UpdateLayoutPreview(Hover);
        }
        else ApplyTool(Hover);
    }
    else if (const FToken* T = PickToken(G,LastPointer,Hover))
    {
        const int32 Id = T->Id;
        DragId = (Model->CanControl(*T) || Model->CanRequestForcedMove(*T)) ? Id : INDEX_NONE;
        Model->Select(Id);
    }
    else if (const FToken* SelectedToken = Model->Selected())
    {
        RequestTokenMove(SelectedToken->Id, Hover);
    }
    Changed.ExecuteIfBound();
    return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));
}
FReply STabletopMap::OnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
    const FVector2D P = G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if (CaptureButton == EKeys::RightMouseButton || CaptureButton == EKeys::MiddleMouseButton) Pan += P - LastPointer;
    LastPointer = P;
    Hover = CellAt(G, P);
    UpdateLayoutPreview(Hover);
    return FReply::Handled();
}
FReply STabletopMap::OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E)
{
    if (!HasMouseCapture()) return FReply::Unhandled();
    if (CaptureButton.IsValid() && E.GetEffectingButton() != CaptureButton) return FReply::Handled();

    const FVector2D P = G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if (HasActiveLayoutGesture())
    {
        UpdateLayoutPreview(CellAt(G, P));
        if (IsTerrainTool(LayoutGestureTool)) Model->PaintTerrain(LayoutPreview, LayoutTerrainBrush);
        else Model->PaintWalls(LayoutPreview, IsAddingWalls(LayoutGestureTool));
    }
    else if (DragId != INDEX_NONE && (P - PressPointer).Size() > 4)
    {
        RequestTokenMove(DragId, CellAt(G, P));
    }
    ClearPointerGesture();
    Changed.ExecuteIfBound();
    return FReply::Handled().ReleaseMouseCapture();
}
void STabletopMap::OnMouseCaptureLost(const FCaptureLostEvent&)
{
    ClearPointerGesture();
}
FReply STabletopMap::OnMouseWheel(const FGeometry& G, const FPointerEvent& E)
{
    const FVector2D P = G.AbsoluteToLocal(E.GetScreenSpacePosition());
    const float NewZoom = FMath::Clamp(Zoom * FMath::Pow(1.15f, E.GetWheelDelta()), .6f, 2.8f);
    Pan += BoardProjection(G).ZoomPanDelta(P, NewZoom);
    Zoom = NewZoom;
    Hover = CellAt(G, P);
    UpdateLayoutPreview(Hover);
    return FReply::Handled();
}
FReply STabletopMap::OnKeyDown(const FGeometry&, const FKeyEvent& E)
{
    if (E.GetKey() == EKeys::Home) ResetView();
    else if (E.GetKey() == EKeys::Escape)
    {
        Model->Tool = ETool::Select;
        Model->SelectedId = INDEX_NONE;
        ClearPointerGesture();
    }
    else if (Model->CanEditMap() && E.IsControlDown() && (E.GetKey() == EKeys::Z || E.GetKey() == EKeys::Y))
    {
        ClearPointerGesture();
        if (E.GetKey() == EKeys::Y || E.IsShiftDown()) Model->RedoLayout();
        else Model->UndoLayout();
    }
    else return FReply::Unhandled();

    Changed.ExecuteIfBound();
    if (HasMouseCapture()) return FReply::Handled().ReleaseMouseCapture();
    return FReply::Handled();
}



