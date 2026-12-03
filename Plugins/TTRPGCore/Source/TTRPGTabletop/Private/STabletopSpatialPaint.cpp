#include "STabletopView.h"
#include "TabletopBoardProjection.h"
#include "TabletopMeshProjection.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

using namespace TTRPG::Tabletop;

namespace
{
struct FSpatialFace
{
    TArray<FVector2D,TInlineAllocator<8>> Outline;
    FLinearColor Color;
    double Depth = 0.;
};

FLinearColor WithLight(FLinearColor Color, double Intensity)
{
    return (Color*float(Intensity)).CopyWithNewOpacity(Color.A);
}

TArray<FVector2D,TInlineAllocator<8>> TileOutline(const FMapData& Map,FIntPoint Cell,double Inset)
{
    TArray<FVector2D,TInlineAllocator<8>> Outline;
    const FVector2D Center=Map.Center(Cell);
    if(Map.Grid==EGrid::Square)
    {
        const double R=.5-Inset;
        Outline={Center+FVector2D(-R,-R),Center+FVector2D(R,-R),Center+FVector2D(R,R),Center+FVector2D(-R,R)};
    }
    else
    {
        for(int32 Index=0;Index<6;++Index)
        {
            const double Angle=FMath::DegreesToRadians(-90.+60.*Index);
            Outline.Add(Center+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*(.577350269-Inset));
        }
    }
    return Outline;
}
}

int32 STabletopMap::PaintSpatialBoard(const FGeometry& Geometry,FSlateWindowElementList& Out,int32 Layer) const
{
    const FMapData& Board=Model->Map();
    const auto Projection=BoardProjection(Geometry);
    const FTabletopMeshProjection MeshProjection(Projection);
    const double Scale=Projection.CellSize();
    const int32 Focus=FocusLevel();
    const bool bBuilding=Model->CanEditMap();
    const FVector2D View=Geometry.GetLocalSize();
    const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const auto Font=FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),9);
    const FSlateRoundedBoxBrush NamePlate(FLinearColor::White,3.f);

    auto Box=[&](FVector2D Position,FVector2D Size,FLinearColor Color,int32 Offset,const FSlateBrush* Brush=nullptr)
    {
        FSlateDrawElement::MakeBox(Out,Layer+Offset,Geometry.ToPaintGeometry(Size,FSlateLayoutTransform(Position)),
            Brush?Brush:White,ESlateDrawEffect::None,Color);
    };
    auto Line=[&](TArray<FVector2D> Points,FLinearColor Color,int32 Offset=2,float Width=1.f)
    {
        FSlateDrawElement::MakeLines(Out,Layer+Offset,Geometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,Color,true,Width);
    };
    auto Text=[&](FVector2D Position,const FString& Label,FLinearColor Color)
    {
        FSlateDrawElement::MakeText(Out,Layer+5,Geometry.ToPaintGeometry(FVector2D(1,1),FSlateLayoutTransform(Position)),
            Label,Font,ESlateDrawEffect::None,Color);
    };

    Box(FVector2D::ZeroVector,View,FLinearColor(.012f,.018f,.032f),0);
    if(BackgroundTexture.IsValid())
    {
        FSlateDrawElement::MakeBox(Out,Layer+1,Projection.PaintGeometry(Geometry,FVector2D(Board.ImageX,Board.ImageY),
            Board.Extent()*Board.ImageScale),&BackgroundBrush,ESlateDrawEffect::None,FLinearColor::White);
    }

    TArray<FSpatialFace> Scene;
    Scene.Reserve(Board.Width*Board.Height+Board.SpatialCells.Num()*3);
    auto Plane=[&](TConstArrayView<FVector2D> Points,double Height,FLinearColor Color)
    {
        FSpatialFace& Face=Scene.AddDefaulted_GetRef();
        Face.Color=Color;
        for(FVector2D Point:Points)
        {
            Face.Outline.Add(Projection.ToScreenAtLevel(Point,Height));
            Face.Depth+=Projection.Depth(Point,Height);
        }
        Face.Depth/=Points.Num();
    };
    auto Slab=[&](TConstArrayView<FVector2D> Rim,double Bottom,double Top,FLinearColor Color)
    {
        for(int32 Index=0; Index<Rim.Num(); ++Index)
        {
            const FVector2D P=Rim[Index],Q=Rim[(Index+1)%Rim.Num()];
            const FVector2D PTop=Projection.ToScreenAtLevel(P,Top),QTop=Projection.ToScreenAtLevel(Q,Top);
            if(QTop.X>PTop.X) continue;
            FSpatialFace& Face=Scene.AddDefaulted_GetRef();
            Face.Outline={PTop,QTop,Projection.ToScreenAtLevel(Q,Bottom),Projection.ToScreenAtLevel(P,Bottom)};
            Face.Depth=Projection.Depth((P+Q)*.5,(Top+Bottom)*.5);
            Face.Color=WithLight(Color,Index%2?.47:.62);
        }
        Plane(Rim,Top,Color);
    };
    auto IsOnScreen=[&](FVector2D Center)
    {
        return Center.X>=-Scale && Center.Y>=-Scale && Center.X<=View.X+Scale && Center.Y<=View.Y+Scale*2.;
    };
    auto MeshAt=[&](const TArray<FProjectedSceneFace>& Faces,FVector2D Point,double Height,ETerrainTint Tint,float Shade)
    {
        const FVector2D Center=Projection.ToScreenAtLevel(Point,Height);
        const double Depth=Projection.Depth(Point,Height);
        for(const FProjectedSceneFace& Projected:Faces)
        {
            FSpatialFace& Face=Scene.AddDefaulted_GetRef();
            Face.Color=WithLight(ApplyTerrainTint(Projected.Material,Tint),Shade);
            for(FVector2f Corner:Projected.Corners) Face.Outline.Add(Center+FVector2D(Corner)*Scale);
            Face.Depth=Depth+Projected.Depth;
        }
    };
    TMap<uint16,TArray<FProjectedSceneFace>> PieceMeshes;
    int32 FaceBudget=120000;
    auto DrawTile=[&](FIntVector Position,const FSpatialCell& Tile)
    {
        const FIntPoint XY(Position.X,Position.Y);
        const FVector2D Center=Board.Center(XY);
        const double Z=Position.Z;
        if(!IsOnScreen(Projection.ToScreenAtLevel(Center,Z))) return;

        const bool bGround=Position.Z==0;
        if(!Model->IsSpaceVisible(Position))
        {
            if(bGround) Plane(TileOutline(Board,XY,0.),0.,FLinearColor(.012f,.018f,.032f));
            return;
        }
        const double Light=Board.bDarkness && Board.bVision && !Model->IsSpaceLit(Position)?.55:1.;
        const float Grain=((XY.X*7+XY.Y*11+Position.Z*17)%9)*.003f;
        const ETerrainSurface Surface=Tile.Terrain.Surface;
        FLinearColor Floor=Surface==ETerrainSurface::None
            ? bGround?FLinearColor(.065f+Grain,.083f+Grain,.102f+Grain):FLinearColor(.17f+Grain,.22f+Grain,.26f+Grain)
            : ApplyTerrainTint(TerrainSurfaceColor(Surface),Tile.Terrain.SurfaceTint);
        Floor=WithLight(Floor,Light);
        if(BackgroundTexture.IsValid() && bGround && Surface==ETerrainSurface::None) Floor.A=.20f;

        if(bGround) Plane(TileOutline(Board,XY,.025),Z,Floor);
        else if(Tile.Tile!=ESpatialTile::Empty) Slab(TileOutline(Board,XY,.036),Z-.15,Z,Floor);

        if(Tile.Tile==ESpatialTile::Wall)
        {
            const FLinearColor Stone=WithLight(FLinearColor(.22f+Grain,.26f+Grain,.31f+Grain),Light);
            Slab(TileOutline(Board,XY,.065),Z,Z+.86,Stone);
            Plane(TileOutline(Board,XY,.12),Z+.865,WithLight(Stone,.81));
        }
        else if(Tile.Tile==ESpatialTile::Stairs)
        {
            if(Board.Grid==EGrid::Square)
            {
                for(int32 Step=0;Step<4;++Step)
                {
                    const double A=.405-.21*Step,B=A-.21;
                    const FVector2D StepRim[]={Center+FVector2D(-.36,B),Center+FVector2D(.36,B),
                        Center+FVector2D(.36,A),Center+FVector2D(-.36,A)};
                    Slab(MakeArrayView(StepRim),Z,Z+(Step+1)*.22,WithLight(FLinearColor(.35f,.27f,.15f),Light));
                }
            }
            else
            {
                for(int32 Step=0;Step<4;++Step)
                    Slab(TileOutline(Board,XY,.07+.085*Step),Z+Step*.22,Z+(Step+1)*.22,WithLight(FLinearColor(.35f,.27f,.15f),Light));
            }
        }
        if(Tile.Terrain.Piece!=ETerrainPiece::None && Scale>=10.)
        {
            const uint16 Key=uint16(Tile.Terrain.Piece)*4+Tile.Terrain.Rotation;
            const auto* Mesh=PieceMeshes.Find(Key);
            if(!Mesh) Mesh=&PieceMeshes.Add(Key,MeshProjection.Project(TerrainPieceMesh(Tile.Terrain.Piece),Tile.Terrain.Rotation*90.f));
            if(FaceBudget>=Mesh->Num())
            {
                MeshAt(*Mesh,Center,Z,Tile.Terrain.PieceTint,float(Light));
                FaceBudget-=Mesh->Num();
            }
        }
    };

    for(int32 Y=0;Y<Board.Height;++Y)
    {
        for(int32 X=0;X<Board.Width;++X)
        {
            const FIntPoint XY(X,Y);
            FSpatialCell Tile=Board.SpatialCells.FindRef(FIntVector(X,Y,0));
            Tile.Terrain=Board.Terrain.FindRef(XY);
            if(Board.Walls.Contains(XY)) Tile.Tile=ESpatialTile::Wall;
            DrawTile(FIntVector(X,Y,0),Tile);
        }
    }
    for(const auto& Entry:Board.SpatialCells)
    {
        if(Entry.Key.Z==0 || (bCutAbove && Entry.Key.Z>Focus)) continue;
        DrawTile(Entry.Key,Entry.Value);
    }

    if(bBuilding && Focus>0)
    {
        const FVector2D Extent=Board.Extent();
        const FLinearColor Guide(.32f,.51f,.67f,.23f);
        if(Board.Grid==EGrid::Square)
        {
            for(int32 X=0;X<=Board.Width;++X)
                Line({Projection.ToScreenAtLevel({double(X),0.},Focus),Projection.ToScreenAtLevel({double(X),Extent.Y},Focus)},Guide);
            for(int32 Y=0;Y<=Board.Height;++Y)
                Line({Projection.ToScreenAtLevel({0.,double(Y)},Focus),Projection.ToScreenAtLevel({Extent.X,double(Y)},Focus)},Guide);
        }
        else Line({Projection.ToScreenAtLevel({},Focus),Projection.ToScreenAtLevel({Extent.X,0.},Focus),
            Projection.ToScreenAtLevel(Extent,Focus),Projection.ToScreenAtLevel({0.,Extent.Y},Focus),Projection.ToScreenAtLevel({},Focus)},Guide);
    }

    auto Marker=[&](FVector2D Center,double Level,double Radius,FLinearColor Color)
    {
        TArray<FVector2D,TInlineAllocator<8>> Rim;
        for(int32 Index=0;Index<8;++Index)
        {
            const double Angle=UE_DOUBLE_PI*Index/4.;
            Rim.Add(Center+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);
        }
        Plane(Rim,Level,Color);
    };
    int32 ImportBudget=48000;
    for(const FToken& Token:Model->Tokens)
    {
        if(!Model->IsVisible(Token) || (bCutAbove && Token.Level>Focus)) continue;
        const FVector2D Center=Board.Center(Token.Cell);
        const FVector2D OnScreen=Projection.ToScreenAtLevel(Center,Token.Level);
        if(!IsOnScreen(OnScreen)) continue;

        const bool bSelected=Token.Id==Model->SelectedId;
        const FLinearColor Team=Token.Kind==ETokenKind::NPC?FLinearColor(.78f,.22f,.16f):Token.Kind==ETokenKind::Prop?
            FLinearColor(.61f,.36f,.12f):Token.OwnerId==Model->ViewingPlayerId?FLinearColor(.09f,.61f,.54f):FLinearColor(.19f,.34f,.63f);
        const FLinearColor Ring=bSelected?FLinearColor(.91f,.70f,.28f):Team;
        Marker(Center,Token.Level+.015,.37,Ring);
        Marker(Center,Token.Level+.018,.28,FLinearColor(.033f,.043f,.06f));

        if(Scale>=FTabletopMeshProjection::MinimumDetailedScale)
        {
            const auto Imported=ImportBudget>0?Model->ResolveMiniature(Token.MiniatureId):nullptr;
            const bool bCustom=Imported && Imported->Triangles.Num()<=ImportBudget;
            if(bCustom) ImportBudget-=Imported->Triangles.Num();
            const auto Faces=bCustom?MeshProjection.Project(*Imported,Token.Facing-90.f,Team):
                MeshProjection.Project(BuiltInTokenMesh(Token.Kind,Token.Name.Contains(TEXT("chest"),ESearchCase::IgnoreCase)),Token.Facing-90.f);
            MeshAt(Faces,Center,Token.Level+.028,ETerrainTint::Natural,Token.bHidden?.48f:1.f);
        }
        else Marker(Center,Token.Level+.05,.22,Team);

        if(Token.Level==Focus || bSelected)
        {
            const FString Name=Token.Name.Left(14)+FString::Printf(TEXT(" · L%d"),Token.Level);
            const double Width=Name.Len()*6.+8.;
            const FVector2D Place=OnScreen+FVector2D(-Width*.5,Scale*.23);
            Box(Place,FVector2D(Width,17),FLinearColor(.023f,.033f,.054f,.92f),4,&NamePlate);
            Text(Place+FVector2D(4,1),Name,FLinearColor(.85f,.9f,.96f));
        }
        if(bSelected && Token.Level>0 && !Board.HasFloor(Token.Space()))
        {
            FIntVector Below=Token.Space();
            do { --Below.Z; } while(Below.Z>0 && !Board.HasFloor(Below));
            if(Model->IsSpaceVisible(Below)) Line({Projection.ToScreenAtLevel(Center,Below.Z),OnScreen},Ring.CopyWithNewOpacity(.48f),2,2.f);
        }
    }

    for(const FMapLight& Light:Board.Lights)
    {
        if(!Model->IsSpaceVisible(FIntVector(Light.Cell.X,Light.Cell.Y,0))) continue;
        const FVector2D Center=Board.Center(Light.Cell);
        Marker(Center,.025,.25,FLinearColor(.82f,.38f,.12f,.45f));
        Marker(Center,.19,.092,FLinearColor(1.f,.71f,.26f));
    }

    auto OutlinePosition=[&](FIntVector Position,FLinearColor Color)
    {
        auto Rim=TileOutline(Board,{Position.X,Position.Y},.06);
        TArray<FVector2D> Projected;
        Projected.Reserve(Rim.Num()+1);
        for(FVector2D V:Rim) Projected.Add(Projection.ToScreenAtLevel(V,Position.Z+.035));
        Projected.Add(Projection.ToScreenAtLevel(Rim[0],Position.Z+.035));
        Line(MoveTemp(Projected),Color,4,1.4f);
    };
    if(HasActiveLayoutGesture())
    {
        const FLinearColor Preview=LayoutSpatialBrush==ESpatialTile::Empty?FLinearColor(.91f,.30f,.19f):FLinearColor(.97f,.70f,.32f);
        for(FIntVector Position:SpatialPreview) OutlinePosition(Position,Preview);
        for(FIntPoint Point:LayoutPreview) OutlinePosition(FIntVector(Point.X,Point.Y,0),Preview);
    }
    else if(Board.Contains(Hover))
    {
        const int32 Level=DragId!=INDEX_NONE?DragLevel:Focus;
        const FIntVector Position(Hover.X,Hover.Y,Level);
        if(bBuilding || Model->IsSpaceVisible(Position)) OutlinePosition(Position,FLinearColor(.32f,.74f,.72f,.9f));
    }

    Scene.Sort([](const FSpatialFace& A,const FSpatialFace& B){return A.Depth<B.Depth;});
    const auto Resource=FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
    TArray<FSlateVertex> Vertices;
    TArray<SlateIndex> Indices;
    auto Flush=[&]()
    {
        if(Indices.IsEmpty()) return;
        FSlateDrawElement::MakeCustomVerts(Out,Layer+3,Resource,Vertices,Indices,nullptr,0,0);
        Vertices.Reset();
        Indices.Reset();
    };
    for(const FSpatialFace& Face:Scene)
    {
        if(Vertices.Num()+Face.Outline.Num()>60000) Flush();
        const int32 Index=Vertices.Num();
        const FColor Color=Face.Color.ToFColorSRGB();
        for(FVector2D Point:Face.Outline)
            Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),FVector2f(Point),FVector2f::ZeroVector,Color));
        for(int32 I=1;I+1<Face.Outline.Num();++I)
        {
            Indices.Add(Index);
            Indices.Add(Index+I);
            Indices.Add(Index+I+1);
        }
    }
    Flush();
    return Layer+6;
}
