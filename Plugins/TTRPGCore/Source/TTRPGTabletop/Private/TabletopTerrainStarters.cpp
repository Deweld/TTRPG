#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
namespace
{
void PutPiece(FMapData& Map,FIntPoint Cell,ETerrainPiece Piece,ETerrainTint Tint=ETerrainTint::Natural,uint8 Rotation=0)
{
    FTerrainCell& Terrain=Map.Terrain.FindOrAdd(Cell);
    Terrain.Piece=Piece;
    Terrain.PieceTint=Tint;
    Terrain.Rotation=Rotation;
}

void BuildRiverCrossing(FMapData& Map)
{
    for(int32 Y=0; Y<Map.Height; ++Y)
    {
        const int32 Bank=8+Y/6;
        for(int32 X=0; X<Map.Width; ++X)
        {
            const bool bWater=X>=Bank && X<Bank+3;
            const bool bBank=X==Bank-1 || X==Bank+3;
            const bool bPath=Y==7 || Y==8;
            FTerrainCell& Cell=Map.Terrain.Add({X,Y});
            Cell.Surface=bWater?ETerrainSurface::Water:bBank || bPath?ETerrainSurface::Sand:ETerrainSurface::Grass;
            if(bPath && bWater) PutPiece(Map,{X,Y},ETerrainPiece::Platform,ETerrainTint::Natural,1);
        }
    }

    for(FIntPoint Cell : {FIntPoint(2,2),FIntPoint(4,2),FIntPoint(3,4),FIntPoint(6,3),FIntPoint(14,2),FIntPoint(16,3),
        FIntPoint(2,10),FIntPoint(4,12),FIntPoint(6,11),FIntPoint(15,11),FIntPoint(17,12),FIntPoint(17,5)})
        PutPiece(Map,Cell,ETerrainPiece::Tree,Cell.X%2==0?ETerrainTint::Moss:ETerrainTint::Natural,uint8(Cell.X%4));
    for(FIntPoint Cell : {FIntPoint(7,3),FIntPoint(6,10),FIntPoint(13,9),FIntPoint(16,10)})
        PutPiece(Map,Cell,ETerrainPiece::Boulder,ETerrainTint::Slate,uint8(Cell.Y%4));
    Map.Lights={{FIntPoint(7,7),21.f},{FIntPoint(13,8),21.f}};
}

void BuildRuinedHall(FMapData& Map)
{
    for(int32 Y=0; Y<Map.Height; ++Y)
    {
        for(int32 X=0; X<Map.Width; ++X)
        {
            FTerrainCell& Cell=Map.Terrain.Add({X,Y});
            Cell.Surface=(X==9 || X==10) && Y>5?ETerrainSurface::Wood:ETerrainSurface::Stone;
            if(Y<4 && X>6 && X<13)
            {
                Cell.Surface=ETerrainSurface::Lava;
                Cell.SurfaceTint=ETerrainTint::Ember;
            }
        }
    }
    for(int32 Y=2; Y<12; ++Y)
    {
        Map.Walls.Add({1,Y});
        if(Y!=5 && Y!=6) Map.Walls.Add({18,Y});
    }
    for(int32 X=2; X<=17; ++X)
    {
        if(X<7 || X>12) Map.Walls.Add({X,1});
        if(X<9 || X>10) Map.Walls.Add({X,12});
    }
    for(FIntPoint Cell : {FIntPoint(6,4),FIntPoint(13,4),FIntPoint(6,8),FIntPoint(13,8),FIntPoint(6,11),FIntPoint(13,11)})
        PutPiece(Map,Cell,ETerrainPiece::Pillar,ETerrainTint::Slate);
    PutPiece(Map,{9,11},ETerrainPiece::Arch,ETerrainTint::Gold);
    PutPiece(Map,{9,4},ETerrainPiece::Stairs,ETerrainTint::Slate);
    PutPiece(Map,{10,4},ETerrainPiece::Stairs,ETerrainTint::Slate);
    PutPiece(Map,{9,3},ETerrainPiece::Platform,ETerrainTint::Gold);
    PutPiece(Map,{10,3},ETerrainPiece::Platform,ETerrainTint::Gold);
    PutPiece(Map,{3,9},ETerrainPiece::Boulder,ETerrainTint::Slate);
    PutPiece(Map,{16,7},ETerrainPiece::Boulder,ETerrainTint::Slate);
    Map.Lights={{FIntPoint(8,5),25.f},{FIntPoint(11,5),25.f},{FIntPoint(4,10),23.f},{FIntPoint(15,10),23.f}};
}

void BuildSkybridge(FMapData& Map)
{
    BuildRiverCrossing(Map);
    auto Tile=[&Map](FIntVector Space,ESpatialTile Type,ETerrainSurface Material=ETerrainSurface::None)
    {
        FSpatialCell& Cell=Map.SpatialCells.FindOrAdd(Space);
        Cell.Tile=Type;
        Cell.Terrain.Surface=Material;
    };
    for(FIntPoint Base:{FIntPoint(5,5),FIntPoint(13,5)})
    {
        for(int32 Y=Base.Y;Y<=Base.Y+3;++Y)
        {
            for(int32 X=Base.X;X<Base.X+3;++X)
            {
                Tile({X,Y,1},ESpatialTile::Floor,ETerrainSurface::Stone);
                Tile({X,Y,2},ESpatialTile::Floor,ETerrainSurface::Stone);
            }
        }
        Tile({Base.X+1,Base.Y+2,0},ESpatialTile::Stairs);
        Tile({Base.X+1,Base.Y+1,1},ESpatialTile::Stairs,ETerrainSurface::Stone);
        Tile({Base.X,Base.Y,2},ESpatialTile::Wall);
        Tile({Base.X+2,Base.Y,2},ESpatialTile::Wall);
    }
    for(int32 X=8;X<13;++X)
    {
        Tile({X,6,2},ESpatialTile::Floor,ETerrainSurface::Wood);
        Tile({X,7,2},ESpatialTile::Floor,ETerrainSurface::Wood);
    }
    Map.SpatialCells.FindChecked({6,5,2}).Terrain.Piece=ETerrainPiece::Pillar;
    Map.SpatialCells.FindChecked({14,5,2}).Terrain.Piece=ETerrainPiece::Pillar;
}
}

int32 FBoardModel::AddTerrainStarter(ETerrainStarter Starter)
{
    const bool bRiver=Starter==ETerrainStarter::RiverCrossing;
    const bool bSky=Starter==ETerrainStarter::Skybridge;
    if(!bRiver && !bSky && Starter!=ETerrainStarter::RuinedHall) return INDEX_NONE;
    const int32 Id=AddMap(bSky?TEXT("Skybridge"):bRiver?TEXT("River Crossing"):TEXT("Ruined Hall"),20,14,EGrid::Square);
    if(Id==INDEX_NONE) return INDEX_NONE;

    FMapData& Board=Map();
    Board.Presentation=bSky?EMapPresentation::Spatial:EMapPresentation::Diorama;
    if(bSky) BuildSkybridge(Board);
    else if(bRiver) BuildRiverCrossing(Board);
    else BuildRuinedHall(Board);
    Log(TEXT("Terrain starter added as a new map."));
    return Id;
}
}
