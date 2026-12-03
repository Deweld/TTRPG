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
    return FTabletopBoardProjection(Model->Map(), Geometry.GetLocalSize(), Pan, Zoom, OrbitYaw, OrbitPitch, FocusLevel());
}

FIntPoint STabletopMap::CellAt(const FGeometry& Geometry, FVector2D LocalPoint) const
{
    return CellAtLevel(Geometry,LocalPoint,FocusLevel());
}

FIntPoint STabletopMap::CellAtLevel(const FGeometry& Geometry,FVector2D LocalPoint,int32 Level) const
{
    return Model->Map().CellFromPoint(BoardProjection(Geometry).FromScreenAtLevel(LocalPoint,Level));
}

bool STabletopMap::IsSpatialMap() const { return Model->Map().Presentation==EMapPresentation::Spatial; }

void STabletopMap::SetFocusLevel(int32 Level)
{
    SpatialLevel=FMath::Clamp(Level,0,FMapData::MaxLevel);
    Hover={-1,-1};
    ClearPointerGesture();
}

void STabletopMap::OrbitBy(double YawDelta,double PitchDelta)
{
    OrbitYaw=FMath::UnwindDegrees(OrbitYaw+YawDelta);
    OrbitPitch=FMath::Clamp(OrbitPitch+PitchDelta,18.,80.);
}

const FToken* STabletopMap::PickToken(const FGeometry& Geometry,FVector2D Local,FIntPoint Cell) const
{
    const FToken* Piece=IsSpatialMap()?Model->TokenAtSpatial(FIntVector(Cell.X,Cell.Y,FocusLevel())):Model->TokenAt(Cell);
    if(Piece) return Piece;

    const auto Projection=BoardProjection(Geometry);
    const float Scale=Projection.CellSize();
    if(!Projection.IsDiorama() || Scale<FTabletopMeshProjection::MinimumDetailedScale) return nullptr;

    double Closest=MAX_dbl;
    for(const FToken& Token:Model->Tokens)
    {
        if(!Model->IsVisible(Token)) continue;
        if(IsSpatialMap() && bCutAbove && Token.Level>FocusLevel()) continue;
        const FVector2D Offset=(Local-Projection.ToScreenAtLevel(Model->Map().Center(Token.Cell),Token.Level))/Scale;
        if(FMath::Abs(Offset.X)>.39 || Offset.Y>.20 || Offset.Y<-1.40) continue;
        const float DefaultHeight=Token.Kind==ETokenKind::Prop?.42f:1.28f;
        float Height=DefaultHeight;
        if(const auto Mesh=Model->ResolveMiniature(Token.MiniatureId))
        {
            Height=0.f;
            for(const FVector3f Vertex:Mesh->Vertices) Height=FMath::Max(Height,Vertex.Z);
        }
        if(Offset.Y<-(Height*Projection.VerticalLift()+.12)) continue;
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
    return Tool == ETool::WallRectangle || Tool == ETool::EraseRectangle || Tool == ETool::TerrainRectangle || Tool == ETool::SpatialRectangle;
}

bool IsWallTool(ETool Tool)
{
    return Tool == ETool::Wall || Tool == ETool::Erase || Tool == ETool::WallRectangle || Tool == ETool::EraseRectangle;
}

bool IsTerrainTool(ETool Tool) { return Tool == ETool::Terrain || Tool == ETool::TerrainRectangle; }
bool IsSpatialTool(ETool Tool) { return Tool == ETool::Spatial || Tool == ETool::SpatialRectangle; }
bool IsLayoutTool(ETool Tool) { return IsWallTool(Tool) || IsTerrainTool(Tool) || IsSpatialTool(Tool); }

bool IsAddingWalls(ETool Tool)
{
    return Tool == ETool::Wall || Tool == ETool::WallRectangle;
}
}

void STabletopMap::ApplyTool(FIntPoint Cell)
{
    if (!Model->IsInside(Cell)) return;
    const int32 Level=FocusLevel();
    if(Level>0 && (Model->Tool==ETool::Light || Model->Tool==ETool::EraseLight))
    {
        Model->Status=TEXT("Choose ground level to edit lights.");
        return;
    }
    auto Place=[this,Cell,Level](ETokenKind Kind)
    {
        if(IsSpatialMap()) Model->PlaceSpatial(Kind,FIntVector(Cell.X,Cell.Y,Level));
        else Model->Place(Kind,Cell);
    };
    switch (Model->Tool)
    {
    case ETool::Light: Model->PlaceLight(Cell, LightRange); break;
    case ETool::EraseLight: Model->PlaceLight(Cell, LightRange, true); break;
    case ETool::Hero: Place(ETokenKind::Hero); break;
    case ETool::NPC: Place(ETokenKind::NPC); break;
    case ETool::Prop: Place(ETokenKind::Prop); break;
    default: break;
    }
}

bool STabletopMap::HasActiveLayoutGesture() const
{
    return IsLayoutTool(LayoutGestureTool) && LayoutGestureMapId == Model->ActiveMapId
        && LayoutGestureTool == Model->Tool && Model->CanEditMap();
}

bool STabletopMap::IsSpatialGesture() const
{
    return IsSpatialMap() && (IsSpatialTool(LayoutGestureTool) || LayoutLevel>0);
}

void STabletopMap::UpdateLayoutPreview(FIntPoint Cell)
{
    if (!HasActiveLayoutGesture()) return;

    const bool bAdd = IsAddingWalls(LayoutGestureTool);
    const bool bTerrain = IsTerrainTool(LayoutGestureTool);
    const bool bSpatial=IsSpatialGesture();
    auto Position=[this](FIntPoint P){return FIntVector(P.X,P.Y,LayoutLevel);};
    if (IsRectangleTool(LayoutGestureTool))
    {
        const FMapData& Board = Model->Map();
        Cell.X = FMath::Clamp(Cell.X, 0, Board.Width - 1);
        Cell.Y = FMath::Clamp(Cell.Y, 0, Board.Height - 1);
        if (Cell != LastBrush)
        {
            LayoutPreview.Reset();
            SpatialPreview.Reset();
            if(bSpatial) Model->CollectSpatialRectangle(Position(BrushAnchor),Position(Cell),SpatialPreview);
            else if (bTerrain) Model->CollectTerrainRectangle(BrushAnchor, Cell, LayoutTerrainBrush, LayoutPreview);
            else Model->CollectWallRectangle(BrushAnchor, Cell, bAdd, LayoutPreview);
        }
    }
    else if (Cell != LastBrush && Model->IsInside(Cell))
    {
        const FIntPoint Start = Model->IsInside(LastBrush) ? LastBrush : Cell;
        if(bSpatial) Model->CollectSpatialStroke(Position(Start),Position(Cell),SpatialPreview);
        else if (bTerrain) Model->CollectTerrainStroke(Start, Cell, LayoutTerrainBrush, LayoutPreview);
        else Model->CollectWallStroke(Start, Cell, bAdd, LayoutPreview);
    }
    LastBrush = Cell;
}

void STabletopMap::ClearPointerGesture()
{
    CaptureButton = FKey();
    bOrbiting = false;
    DragId = INDEX_NONE;
    LastBrush = {-1, -1};
    LayoutGestureMapId = INDEX_NONE;
    LayoutGestureTool = ETool::Select;
    LayoutPreview.Reset();
    SpatialPreview.Reset();
}

void STabletopMap::ResetView()
{
    Zoom = 1.f;
    Pan = FVector2D::ZeroVector;
    Hover = {-1, -1};
    SpatialLevel = 0;
    bCutAbove = false;
    OrbitYaw = 25.;
    OrbitPitch = 46.;
    ClearPointerGesture();
}

void STabletopMap::RequestTokenMove(int32 Id, FIntVector Destination)
{
    const FToken* Token = Model->Find(Id);
    if (!Token) return;

    if (Model->CanControl(*Token))
    {
        if (MoveRequested.IsBound()) MoveRequested.Execute(Id, Destination);
        else if(IsSpatialMap()) Model->MoveSpatial(Id,Destination);
        else Model->Move(Id,{Destination.X,Destination.Y});
    }
    else if (Model->CanRequestForcedMove(*Token))
    {
        if (ForcedMoveRequested.IsBound()) ForcedMoveRequested.Execute(Id, Destination);
        else if(IsSpatialMap()) Model->RequestForcedMoveSpatial(Id,Destination);
        else Model->RequestForcedMove(Id,{Destination.X,Destination.Y});
    }
}
FReply STabletopMap::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
    if (HasMouseCapture()) return FReply::Handled();

    const FKey Button = E.GetEffectingButton();
    if (Button != EKeys::LeftMouseButton && Button != EKeys::RightMouseButton && Button != EKeys::MiddleMouseButton)
        return FReply::Unhandled();

    CaptureButton = Button;
    bOrbiting=IsSpatialMap() && E.IsAltDown() && Button==EKeys::RightMouseButton;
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
            LayoutLevel=FocusLevel();
            LayoutTerrainBrush = TerrainBrush;
            LayoutSpatialBrush=IsWallTool(Model->Tool)?(IsAddingWalls(Model->Tool)?ESpatialTile::Wall:ESpatialTile::Empty):SpatialBrush;
            UpdateLayoutPreview(Hover);
        }
        else ApplyTool(Hover);
    }
    else if (const FToken* T = PickToken(G,LastPointer,Hover))
    {
        const int32 Id = T->Id;
        DragId = (Model->CanControl(*T) || Model->CanRequestForcedMove(*T)) ? Id : INDEX_NONE;
        DragLevel=T->Level;
        Model->Select(Id);
    }
    else if (const FToken* SelectedToken = Model->Selected())
    {
        RequestTokenMove(SelectedToken->Id,FIntVector(Hover.X,Hover.Y,FocusLevel()));
    }
    Changed.ExecuteIfBound();
    return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));
}
FReply STabletopMap::OnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
    const FVector2D P = G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if(bOrbiting) OrbitBy((P.X-LastPointer.X)*.5,(P.Y-LastPointer.Y)*.4);
    else if (CaptureButton == EKeys::RightMouseButton || CaptureButton == EKeys::MiddleMouseButton) Pan += P - LastPointer;
    LastPointer = P;
    Hover = CellAtLevel(G,P,DragId!=INDEX_NONE?DragLevel:FocusLevel());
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
        if(IsSpatialGesture())
        {
            if(IsTerrainTool(LayoutGestureTool)) Model->PaintSpatialTerrain(SpatialPreview,LayoutTerrainBrush);
            else Model->PaintSpatial(SpatialPreview,LayoutSpatialBrush);
        }
        else if (IsTerrainTool(LayoutGestureTool)) Model->PaintTerrain(LayoutPreview, LayoutTerrainBrush);
        else Model->PaintWalls(LayoutPreview, IsAddingWalls(LayoutGestureTool));
    }
    else if (DragId != INDEX_NONE && (P - PressPointer).Size() > 4)
    {
        const FIntPoint Cell=CellAtLevel(G,P,DragLevel);
        RequestTokenMove(DragId,FIntVector(Cell.X,Cell.Y,DragLevel));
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
    else if(IsSpatialMap() && !E.IsAltDown() && (E.GetKey()==EKeys::PageUp || E.GetKey()==EKeys::PageDown))
        SetFocusLevel(FocusLevel()+(E.GetKey()==EKeys::PageUp?1:-1));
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



