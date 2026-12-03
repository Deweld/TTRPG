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
const FSlateBrush* White() {return FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));}

struct FBoardPaintBatch
{
    TArray<FSlateVertex> Vertices;
    TArray<SlateIndex> Indices;
};
}
int32 STabletopMap::OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const
{
    if(IsSpatialMap()) return PaintSpatialBoard(G,Out,Layer);
    const FMapData& M=Model->Map();
    const FTabletopBoardProjection Projection=BoardProjection(G);
    const double S=Projection.CellSize();
    const bool bDiorama=Projection.IsDiorama();
    auto Box=[&](FVector2D P,FVector2D Size,FLinearColor C,int32 L,const FSlateBrush* B=nullptr)
    {FSlateDrawElement::MakeBox(Out,Layer+L,G.ToPaintGeometry(Size,FSlateLayoutTransform(P)),B?B:White(),ESlateDrawEffect::None,C);};
    auto Text=[&](FVector2D P,const FString& Value,int32 Size,FLinearColor C,int32 L)
    {FSlateDrawElement::MakeText(Out,Layer+L,G.ToPaintGeometry(FVector2D(1,1),FSlateLayoutTransform(P)),Value,FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),Size),ESlateDrawEffect::None,C);};
    FBoardPaintBatch Batches[20];
    auto Flush=[&](int32 PaintLayer)
    {
        FBoardPaintBatch& Batch=Batches[PaintLayer];
        if(Batch.Indices.IsEmpty()) return;
        FSlateDrawElement::MakeCustomVerts(Out,Layer+PaintLayer,FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White()),Batch.Vertices,Batch.Indices,nullptr,0,0);
        Batch.Vertices.Reset();
        Batch.Indices.Reset();
    };
    auto Polygon=[&](const auto& Points,FLinearColor Color,int32 PaintLayer)
    {
        FBoardPaintBatch& Batch=Batches[PaintLayer];
        if(Batch.Vertices.Num()+Points.Num()>60000) Flush(PaintLayer);
        const int32 Start=Batch.Vertices.Num();
        const FColor Tint=Color.ToFColorSRGB();
        for(FVector2D Point:Points)
            Batch.Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(G.GetAccumulatedRenderTransform(),FVector2f(Point),FVector2f::ZeroVector,Tint));
        for(int32 Index=1; Index+1<Points.Num(); ++Index)
        {
            Batch.Indices.Add(Start);
            Batch.Indices.Add(Start+Index);
            Batch.Indices.Add(Start+Index+1);
        }
    };
    auto Outline=[&](FIntPoint Cell,double Inset=0.,FVector2D Offset=FVector2D::ZeroVector)
    {
        TArray<FVector2D,TInlineAllocator<6>> P;
        const FVector2D Center=M.Center(Cell);
        if(M.Grid==EGrid::Square)
        {
            const double R=.5-Inset;
            P={Center+FVector2D(-R,-R),Center+FVector2D(R,-R),Center+FVector2D(R,R),Center+FVector2D(-R,R)};
        }
        else for(int32 I=0; I<6; ++I)
        {double A=FMath::DegreesToRadians(-90.+I*60.); P.Add(Center+FVector2D(FMath::Cos(A),FMath::Sin(A))*(.5773502692-Inset));}
        for(FVector2D& Point:P) Point=Projection.ToScreen(Point)+Offset;
        return P;
    };
    const bool bBuild=Model->Workspace==EWorkspace::MapEditor;
    const bool bTerrainPreview=LayoutGestureTool==ETool::Terrain || LayoutGestureTool==ETool::TerrainRectangle;
    const bool bClearingTerrain=LayoutTerrainBrush.Layer==ETerrainLayer::Surface
        ?LayoutTerrainBrush.Surface==ETerrainSurface::None:LayoutTerrainBrush.Piece==ETerrainPiece::None;
    const bool bErasePreview=LayoutGestureTool==ETool::Erase || LayoutGestureTool==ETool::EraseRectangle || (bTerrainPreview && bClearingTerrain);
    const bool bLayoutPreview=HasActiveLayoutGesture();
    const FVector2D Extent=M.Extent();
    const FVector2D Canvas=G.GetLocalSize();
    Box(FVector2D::ZeroVector,Canvas,bDiorama?FLinearColor(.012f,.016f,.025f):FLinearColor(.014f,.020f,.027f),0);
    const TArray<FVector2D,TInlineAllocator<4>> BoardCorners={Projection.ToScreen(FVector2D::ZeroVector),Projection.ToScreen(FVector2D(Extent.X,0)),
        Projection.ToScreen(Extent),Projection.ToScreen(FVector2D(0,Extent.Y))};
    if(bDiorama)
    {
        auto Plinth=BoardCorners;
        for(FVector2D& Point:Plinth) Point.Y+=S*.24;
        const TArray<FVector2D,TInlineAllocator<4>> Front={BoardCorners[2],BoardCorners[3],Plinth[3],Plinth[2]};
        const TArray<FVector2D,TInlineAllocator<4>> Side={BoardCorners[1],BoardCorners[2],Plinth[2],Plinth[1]};
        Polygon(Front,FLinearColor(.037f,.029f,.025f),1);
        Polygon(Side,FLinearColor(.020f,.017f,.021f),1);
    }
    Polygon(BoardCorners,FLinearColor(.024f,.031f,.042f),1);
    if(BackgroundTexture.IsValid())
        FSlateDrawElement::MakeBox(Out,Layer+2,Projection.PaintGeometry(G,FVector2D(M.ImageX,M.ImageY),Extent*M.ImageScale),
            &BackgroundBrush,ESlateDrawEffect::None,FLinearColor::White);

    TArray<const FMapLight*,TInlineAllocator<32>> VisibleLights;
    for(const FMapLight& Light:M.Lights)
        if(Model->IsCellVisible(Light.Cell)) VisibleLights.Add(&Light);
    auto Torchlight=[&](FVector2D Point)
    {
        double Glow=0;
        for(const FMapLight* Light:VisibleLights)
        {
            const double Radius=FMath::Clamp(Light->Range/M.UnitsPerCell,1.f,6.f);
            const double Fade=FMath::Max(0.,1.-FVector2D::Distance(Point,M.Center(Light->Cell))/Radius);
            Glow=FMath::Max(Glow,Fade*Fade);
        }
        return static_cast<float>(Glow);
    };
    const FTabletopMeshProjection MeshProjection(Projection);
    const double SurfaceTime=bDiorama?FPlatformTime::Seconds()*1.2:0.;
    const FVector2D East=Projection.ToScreen(FVector2D(1,0))-Projection.ToScreen(FVector2D::ZeroVector);
    const FVector2D South=Projection.ToScreen(FVector2D(0,1))-Projection.ToScreen(FVector2D::ZeroVector);
    TMap<uint16,TArray<FProjectedSceneFace>> PieceFaces;
    auto Disc=[&](FVector2D Center,double Radius,FLinearColor Color,int32 PaintLayer)
    {
        TArray<FVector2D,TInlineAllocator<12>> Rim;
        for(int32 Index=0; Index<12; ++Index)
        {
            const double Angle=2.*UE_DOUBLE_PI*Index/12.;
            Rim.Add(Center+(East*FMath::Cos(Angle)+South*FMath::Sin(Angle))*Radius);
        }
        Polygon(Rim,Color,PaintLayer);
    };
    auto DrawFaces=[&](const TArray<FProjectedSceneFace>& Faces,FVector2D Center,int32 PaintLayer,ETerrainTint Tint,float Glow,float Opacity)
    {
        for(const FProjectedSceneFace& Face:Faces)
        {
            const FVector2D Corners[]={Center+FVector2D(Face.Corners[0])*S,Center+FVector2D(Face.Corners[1])*S,Center+FVector2D(Face.Corners[2])*S};
            const FLinearColor Material=ApplyTerrainTint(Face.Material,Tint);
            const FLinearColor Lit=FMath::Lerp(Material,FLinearColor(.71f,.36f,.12f),Glow*.43f);
            Polygon(MakeArrayView(Corners),Lit.CopyWithNewOpacity(Opacity),PaintLayer);
        }
    };
    auto IsOnCanvas=[&](FVector2D Center)
    {
        return Center.X>=-S && Center.Y>=-S && Center.X<=Canvas.X+S && Center.Y<=Canvas.Y+S*1.5;
    };
    struct FVisibleWall {FIntPoint Cell; double Depth; float Glow;};
    TArray<FVisibleWall> Walls;
    struct FVisiblePiece {FVector2D Center; FTerrainCell Terrain; float Glow; bool bPreview;};
    TArray<FVisiblePiece> TerrainPieces;
    for(int32 Y=0; Y<M.Height; ++Y) for(int32 X=0; X<M.Width; ++X)
    {
        const FIntPoint C(X,Y);
        const FVector2D BoardCenter=M.Center(C);
        const FVector2D Center=Projection.ToScreen(BoardCenter);
        if(!IsOnCanvas(Center)) continue;
        const auto Cell=Outline(C);
        if(!Model->IsCellVisible(C))
        {
            Polygon(Cell,FLinearColor(.012f,.017f,.025f),7);
            continue;
        }
        const float Glow=bDiorama?Torchlight(BoardCenter):0.f;
        const bool bCellPreview=bLayoutPreview && LayoutPreview.Contains(C);
        FTerrainCell Terrain=M.Terrain.FindRef(C);
        if(bTerrainPreview && bCellPreview) Terrain=LayoutTerrainBrush.Apply(Terrain);
        const bool bPaintedSurface=Terrain.Surface!=ETerrainSurface::None;
        if(!BackgroundTexture.IsValid() || bPaintedSurface)
        {
            const float Grain=((X*17+Y*13+X*Y*3)%9)*.0025f;
            const FLinearColor Stone=bPaintedSurface?ApplyTerrainTint(TerrainSurfaceColor(Terrain.Surface),Terrain.SurfaceTint):FLinearColor(.045f,.056f,.078f);
            const FLinearColor WarmStone(.31f,.14f,.056f);
            const FLinearColor Slab=bDiorama?FMath::Lerp(Stone+FLinearColor(Grain,Grain,Grain,0),WarmStone,Glow*.78f)
                :bPaintedSurface?Stone:FLinearColor(.057f,.077f,.098f);
            Polygon(Outline(C,bDiorama?.034:.015),Slab,4);
            if(S>=15 && (bPaintedSurface || (bDiorama && M.Grid==EGrid::Square)))
            {
                auto Mark=[&](FVector2D At,double Width,double Depth,double Skew,FLinearColor MarkColor)
                {
                    const FVector2D Quad[]={Projection.ToScreen(BoardCenter+At),Projection.ToScreen(BoardCenter+At+FVector2D(Width,Skew)),
                        Projection.ToScreen(BoardCenter+At+FVector2D(Width,Skew+Depth)),Projection.ToScreen(BoardCenter+At+FVector2D(0,Depth))};
                    Polygon(MakeArrayView(Quad),MarkColor,5);
                };
                const double Shift=((X*4+Y*7)%5-2)*.08;
                if(Terrain.Surface==ETerrainSurface::Water || Terrain.Surface==ETerrainSurface::Lava)
                {
                    const bool bLava=Terrain.Surface==ETerrainSurface::Lava;
                    const double Ripple=bDiorama?FMath::Sin(SurfaceTime+X*.72+Y*.59)*.038:0.;
                    const FLinearColor Shimmer=bLava?FLinearColor(1.f,.51f,.06f,.58f):FLinearColor(.38f,.78f,.91f,.46f);
                    Mark({-.31,Shift+Ripple},.46,.055,.055,Shimmer);
                    Mark({-.12,Ripple-.26},.37,.041,-.034,Shimmer.CopyWithNewOpacity(.29f));
                }
                else if(Terrain.Surface==ETerrainSurface::Wood)
                {
                    for(double Row:{-.25,0.,.25}) Mark({-.36,Row},.72,.036,0.,FLinearColor(.053f,.027f,.012f,.65f));
                }
                else if(Terrain.Surface==ETerrainSurface::Grass || Terrain.Surface==ETerrainSurface::Snow || Terrain.Surface==ETerrainSurface::Sand)
                {
                    const FLinearColor Fleck=(Slab*1.65f).CopyWithNewOpacity(.57f);
                    Mark({-.32,Shift},.14,.04,-.075,Fleck);
                    Mark({.115,-Shift},.13,.045,.055,Fleck);
                    Mark({-.067,.23},.11,.038,-.013,Fleck);
                }
                else if(bDiorama) Mark({-.38,Shift},.76,.035,-.016,FLinearColor(.025f,.025f,.03f,.62f));
            }
        }
        else if(Glow>.01f) Polygon(Cell,FLinearColor(1.f,.49f,.14f,Glow*.27f),5);
        if(M.bVision && M.bDarkness && Model->IsDM() && !Model->IsLit(M,C)) Polygon(Cell,FLinearColor(.015f,.022f,.055f,.47f),6);
        if(M.GridOpacity>0 && (bBuild || BackgroundTexture.IsValid()))
        {
            const FLinearColor Grid(.58f,.64f,.67f,M.GridOpacity*(bDiorama?.32f:.68f));
            const auto Inside=Outline(C,FMath::Min(.08,.7/S));
            for(int32 Index=0; Index<Cell.Num(); ++Index)
            {
                const int32 Next=(Index+1)%Cell.Num();
                const TArray<FVector2D,TInlineAllocator<4>> Edge={Cell[Index],Cell[Next],Inside[Next],Inside[Index]};
                Polygon(Edge,Grid,6);
            }
        }
        if(M.Walls.Contains(C)) Walls.Add({C,Center.Y,Glow});
        if(Terrain.Piece!=ETerrainPiece::None) TerrainPieces.Add({Center,Terrain,Glow,bTerrainPreview && bCellPreview});
        if(bCellPreview)
        {
            const FLinearColor Preview=bErasePreview?FLinearColor(.89f,.28f,.18f,.48f):FLinearColor(.99f,.62f,.23f,bTerrainPreview?.18f:.48f);
            Polygon(Outline(C,.075),Preview,12);
        }
    }
    Walls.Sort([](const FVisibleWall& A,const FVisibleWall& B){return A.Depth<B.Depth;});
    for(const FVisibleWall& Wall:Walls)
    {
        if(!bDiorama)
        {
            Polygon(Outline(Wall.Cell,.045),FLinearColor(.225f,.272f,.322f),9);
            continue;
        }
        const FVector2D Height(0,-S*.54);
        const auto Base=Outline(Wall.Cell,.055);
        const auto Crown=Outline(Wall.Cell,.055,Height);
        Polygon(Outline(Wall.Cell,.01,FVector2D(.15,.18)*S),FLinearColor(.004f,.004f,.009f,.56f),8);
        for(int32 Index=0; Index<Crown.Num(); ++Index)
        {
            const int32 Next=(Index+1)%Crown.Num();
            if(Crown[Index].X<Crown[Next].X) continue;
            const TArray<FVector2D,TInlineAllocator<4>> Face={Crown[Index],Crown[Next],Base[Next],Base[Index]};
            const FLinearColor Side=Index%2?FLinearColor(.080f,.105f,.146f):FLinearColor(.038f,.053f,.081f);
            Polygon(Face,FMath::Lerp(Side,FLinearColor(.36f,.14f,.045f),Wall.Glow),9);
            if(S<21) continue;
            const TArray<FVector2D,TInlineAllocator<4>> Course={FMath::Lerp(Crown[Index],Base[Index],.52),
                FMath::Lerp(Crown[Next],Base[Next],.52),FMath::Lerp(Crown[Next],Base[Next],.58),FMath::Lerp(Crown[Index],Base[Index],.58)};
            Polygon(Course,FLinearColor(.021f,.021f,.028f,.75f),9);
        }
        Polygon(Crown,FMath::Lerp(FLinearColor(.22f,.26f,.32f),FLinearColor(.61f,.35f,.14f),Wall.Glow),9);
        Polygon(Outline(Wall.Cell,.10,Height),FMath::Lerp(FLinearColor(.13f,.175f,.24f),FLinearColor(.49f,.25f,.085f),Wall.Glow),9);
    }
    TerrainPieces.Sort([](const FVisiblePiece& A,const FVisiblePiece& B){return A.Center.Y<B.Center.Y;});
    int32 DetailedTerrainBudget=140000;
    for(const FVisiblePiece& Piece:TerrainPieces)
    {
        const uint16 Key=uint16(Piece.Terrain.Piece)*4+Piece.Terrain.Rotation;
        auto* Faces=PieceFaces.Find(Key);
        if(!Faces) Faces=&PieceFaces.Add(Key,MeshProjection.Project(TerrainPieceMesh(Piece.Terrain.Piece),Piece.Terrain.Rotation*90.f));
        const float Alpha=Piece.bPreview?.68f:1.f;
        if(DetailedTerrainBudget>=Faces->Num() && S>=9.)
        {
            if(bDiorama) Disc(Piece.Center+FVector2D(.11,.15)*S,.30,FLinearColor(.009f,.015f,.022f,Alpha*.59f),8);
            DrawFaces(*Faces,Piece.Center,10,Piece.Terrain.PieceTint,Piece.Glow,Alpha);
            DetailedTerrainBudget-=Faces->Num();
        }
        else if(!Faces->IsEmpty())
        {
            const FVector2D P=Piece.Center;
            const FVector2D Corners[]={P+FVector2D(0,-S*.29),P+FVector2D(S*.29,0),P+FVector2D(0,S*.29),P+FVector2D(-S*.29,0)};
            Polygon(MakeArrayView(Corners),ApplyTerrainTint((*Faces)[0].Material,Piece.Terrain.PieceTint).CopyWithNewOpacity(Alpha),10);
        }
    }
    const FSlateRoundedBoxBrush Circle(FLinearColor::White), Square(FLinearColor::White,4.f);
    for(const FMapLight* Light:VisibleLights)
    {
        const FVector2D Ground=Projection.ToScreen(M.Center(Light->Cell));
        const FVector2D P=Ground+FVector2D(0,bDiorama?-S*.28:0);
        Polygon(Outline(Light->Cell,.15),FLinearColor(1.f,.43f,.08f,.24f),11);
        if(bDiorama) Box(P-FVector2D(S*.034,0),FVector2D(S*.068,S*.31),FLinearColor(.26f,.11f,.042f),12,&Square);
        Box(P-FVector2D(S*.15,S*.15),FVector2D(S*.3,S*.3),FLinearColor(.94f,.51f,.14f),12,&Circle);
        Box(P-FVector2D(S*.07,S*.095),FVector2D(S*.14,S*.14),FLinearColor(1.f,.90f,.52f),13,&Circle);
    }
    if(!bLayoutPreview && Model->IsInside(Hover) && Model->IsCellVisible(Hover))
        Polygon(Outline(Hover,.04),Model->IsAvailable(Hover,DragId)?FLinearColor(.18f,.74f,.68f,.30f):FLinearColor(.87f,.58f,.22f,.26f),12);
    int32 ImportedTriangleBudget=60000;
    for(const FToken& T:Model->Tokens)
    {
        if(!Model->IsVisible(T)) continue;
        const FVector2D BoardCenter=M.Center(T.Cell);
        const FVector2D Ground=Projection.ToScreen(BoardCenter);
        if(!IsOnCanvas(Ground)) continue;
        const FVector2D P=Ground-FVector2D(S*.5,S*.5);
        FLinearColor Color=T.Kind==ETokenKind::Prop?FLinearColor(.87f,.58f,.22f):T.Kind==ETokenKind::NPC?FLinearColor(.77f,.29f,.25f):T.OwnerId==Model->ViewingPlayerId?FLinearColor(.12f,.7f,.59f):FLinearColor(.36f,.49f,.83f);
        const FSlateBrush* Shape=T.Kind==ETokenKind::Prop?&Square:&Circle;
        const FLinearColor Face=T.bHidden?Color*.43f:Color;
        const bool bModel=bDiorama && S>=FTabletopMeshProjection::MinimumDetailedScale;
        double StatusBarY=P.Y-3;
        if(bModel)
        {
            Disc(Ground+FVector2D(.08,.095)*S,.40,FLinearColor(.004f,.004f,.009f,.81f),12);
            Disc(Ground,.38,T.Id==Model->SelectedId?FLinearColor(.95f,.67f,.27f):Color,13);
            Disc(Ground,.32,FLinearColor(.030f,.044f,.060f),14);
            const auto Miniature=ImportedTriangleBudget>0?Model->ResolveMiniature(T.MiniatureId):nullptr;
            const bool bImported=Miniature && Miniature->Triangles.Num()<=ImportedTriangleBudget;
            if(bImported) ImportedTriangleBudget-=Miniature->Triangles.Num();
            const TArray<FProjectedSceneFace> Faces=bImported?MeshProjection.Project(*Miniature,T.Facing-90.f,Face)
                :MeshProjection.Project(BuiltInTokenMesh(T.Kind,T.Name.Contains(TEXT("chest"),ESearchCase::IgnoreCase)),T.Facing-90.f);
            for(const FProjectedSceneFace& Triangle:Faces)
                for(FVector2f Corner:Triangle.Corners) StatusBarY=FMath::Min(StatusBarY,Ground.Y+Corner.Y*S-6);
            const auto Tint=T.Kind==ETokenKind::Hero && T.OwnerId!=Model->ViewingPlayerId?ETerrainTint::Azure:ETerrainTint::Natural;
            DrawFaces(Faces,Ground,15,bImported?ETerrainTint::Natural:Tint,Torchlight(BoardCenter),T.bHidden?.47f:1.f);
        }
        else
        {
            Box(P+FVector2D(S*.10,S*.21),FVector2D(S*.86,S*.77),FLinearColor(.007f,.009f,.015f,.74f),12,Shape);
            Box(P+FVector2D(S*.07,S*.08),FVector2D(S*.86,S*.86),T.Id==Model->SelectedId?FLinearColor(.92f,.77f,.43f):FLinearColor(.32f,.33f,.37f),13,Shape);
            Box(P+FVector2D(S*.12,S*.12),FVector2D(S*.76,S*.76),FLinearColor(.027f,.033f,.046f),14,Shape);
            Box(P+FVector2D(S*.19,S*.14),FVector2D(S*.62,S*.62),Face,15,Shape);
            Box(P+FVector2D(S*.27,S*.20),FVector2D(S*.20,S*.16),FLinearColor(1.f,1.f,1.f,.18f),16,&Circle);
            if(S>=18) Text(P+FVector2D(S*.35,S*.25),T.Kind==ETokenKind::Prop?TEXT("+"):T.Name.Left(1),FMath::Clamp(int32(S*.28f),8,22),FLinearColor(.02f,.03f,.04f),17);
        }
        if(S>=25)
        {
            FString Name=T.Name.Left(14)+(T.bHidden?TEXT(" [DM]"):TEXT("")); float W=Name.Len()*5.7f+10;
            Box(P+FVector2D((S-W)*.5,S-3),FVector2D(W,16),FLinearColor(.02f,.03f,.04f,.94f),18,&Square);
            Text(P+FVector2D((S-W)*.5+5,S-3),Name,8,FLinearColor(.85f,.88f,.87f),19);
        }
        if(S>=24)
        {
            int32 BarIndex=0;
            for(const auto& B:T.Bars)
            {
                float Value=0,Maximum=0;
                if(!Model->GetAttribute(T.Id,B.ValueAttribute,Value) || !Model->GetAttribute(T.Id,B.MaxAttribute,Maximum))continue;
                const FVector2D Start(P.X+S*.06,StatusBarY-BarIndex*5);
                Box(Start,FVector2D(S*.88,4),FLinearColor(.01f,.02f,.03f),18);
                Box(Start,FVector2D(S*.88*(Maximum>0?FMath::Clamp(Value/Maximum,0.f,1.f):0),3),BarIndex?FLinearColor(.3f,.5f,.9f):FLinearColor(.2f,.8f,.4f),19);
                ++BarIndex;
            }
            if(T.Conditions.Num())Text(P+FVector2D(S*.76,S*.02),FString::Printf(TEXT("!%d"),T.Conditions.Num()),9,FLinearColor(1,.8f,.2f),19);
        }
        if(T.Id==Model->SelectedId && T.Kind!=ETokenKind::Prop)
        {
            const double A=FMath::DegreesToRadians(T.Facing);
            TArray<FVector2D> Line={Projection.ToScreen(BoardCenter),Projection.ToScreen(BoardCenter+FVector2D(FMath::Cos(A),FMath::Sin(A))*.6)};
            FSlateDrawElement::MakeLines(Out,Layer+16,G.ToPaintGeometry(),Line,ESlateDrawEffect::None,FLinearColor(1,.83f,.3f),true,2.f);
        }
    }
    if(DragId!=INDEX_NONE && Model->IsInside(Hover) && Model->IsCellVisible(Hover)) Polygon(Outline(Hover,.10),FLinearColor(.2f,.8f,.65f,.4f),17);
    for(int32 Index=0; Index<UE_ARRAY_COUNT(Batches); ++Index) Flush(Index);
    return Layer+20;
}
