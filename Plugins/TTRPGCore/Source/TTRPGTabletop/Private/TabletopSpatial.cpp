#include "TabletopSpatial.h"
#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
namespace
{
FIntPoint Horizontal(FIntVector Position)
{
    return {Position.X, Position.Y};
}

FVector3d CenterOf(const FMapData& Board, FIntVector Position)
{
    const FVector2D Center = Board.Center(Horizontal(Position));
    return FVector3d(Center.X, Center.Y, double(Position.Z) + .5);
}

bool HasStairs(const FMapData& Board, FIntVector Lower)
{
    return Board.SpatialCells.FindRef(Lower).Tile == ESpatialTile::Stairs;
}

bool BlocksLevelBoundary(const FMapData& Board, FIntPoint Column, int32 UpperLevel)
{
    return Board.SpatialCells.FindRef({Column.X, Column.Y, UpperLevel}).Tile == ESpatialTile::Floor
        && !HasStairs(Board, {Column.X, Column.Y, UpperLevel - 1});
}
}

bool FSpatialCell::IsValid() const
{
    return Tile <= ESpatialTile::Stairs && Terrain.IsValid();
}

bool FMapData::ContainsSpace(FIntVector Position) const
{
    return Contains(Horizontal(Position)) && (Position.Z == 0
        || (Presentation == EMapPresentation::Spatial && Position.Z > 0 && Position.Z <= MaxLevel));
}

bool FMapData::HasFloor(FIntVector Position) const
{
    if (!ContainsSpace(Position)) return false;
    if (Position.Z == 0) return true;
    const ESpatialTile Tile = SpatialCells.FindRef(Position).Tile;
    return Tile == ESpatialTile::Floor || Tile == ESpatialTile::Stairs;
}

bool FMapData::HasSpaceWall(FIntVector Position) const
{
    return Position.Z == 0 ? Walls.Contains(Horizontal(Position)) : SpatialCells.FindRef(Position).Tile == ESpatialTile::Wall;
}

const FToken* FBoardModel::TokenAtSpatial(FIntVector Position, bool bVisibleOnly) const
{
    return Tokens.FindByPredicate([&](const FToken& Token)
    {
        return Token.MapId == ActiveMapId && Token.Space() == Position && (!bVisibleOnly || IsVisible(Token));
    });
}

bool FBoardModel::IsAvailableSpatial(FIntVector Position, int32 IgnoreId) const
{
    if (!Map().ContainsSpace(Position) || Map().HasSpaceWall(Position)) return false;
    const FToken* Occupant = TokenAtSpatial(Position, false);
    return !Occupant || Occupant->Id == IgnoreId;
}

bool FBoardModel::SetMapPresentation(EMapPresentation Presentation)
{
    if (!CanEditMap() || Presentation > EMapPresentation::Spatial) return false;
    FMapData& Board = Map();
    if (Board.Presentation == Presentation) return true;
    if (Board.Presentation == EMapPresentation::Spatial)
    {
        if (!Board.SpatialCells.IsEmpty() || Tokens.ContainsByPredicate([this](const FToken& Token)
        {
            return Token.MapId == ActiveMapId && Token.Level > 0;
        }))
        {
            Status = TEXT("Bring tokens to level 0 and clear spatial tiles before switching to a flat map.");
            return false;
        }
        for (FToken& Token : Tokens)
            if (Token.MapId == ActiveMapId) Token.Travel = ETokenTravel::Grounded;
        LayoutHistory.Remove(ActiveMapId);
    }
    Board.Presentation = Presentation;
    Tool = ETool::Select;
    AdvanceTurnGeneration();
    Log(TEXT("Map presentation updated."));
    return true;
}

bool FBoardModel::SetTokenTravel(int32 TokenId, ETokenTravel Travel)
{
    if (!IsDM() || Map().Presentation != EMapPresentation::Spatial || Travel > ETokenTravel::Floating) return false;
    FToken* Token = Tokens.FindByPredicate([TokenId](const FToken& Candidate) { return Candidate.Id == TokenId; });
    if (!Token || Token->MapId != ActiveMapId) return false;
    if (Travel == ETokenTravel::Grounded && !Map().HasFloor(Token->Space()))
    {
        Status = TEXT("Move this token to a supported cell before grounding it.");
        return false;
    }
    if (Token->Travel == Travel) return true;
    Token->Travel = Travel;
    AdvanceTurnGeneration();
    Log(TEXT("Token traversal updated."));
    return true;
}

float FBoardModel::SpatialPathDistance(const FToken& Token, FIntVector Goal) const
{
    const FMapData& Board = Map();
    if (Board.Presentation != EMapPresentation::Spatial)
        return Goal.Z == 0 ? PathDistance(Token, Horizontal(Goal)) : -1.f;

    TSet<FIntVector> Occupied;
    for (const FToken& Other : Tokens)
        if (Other.MapId == ActiveMapId && Other.Id != Token.Id) Occupied.Add(Other.Space());

    const bool bGrounded = Token.Travel == ETokenTravel::Grounded;
    const auto CanOccupy = [&](FIntVector Position)
    {
        return Board.ContainsSpace(Position) && !Board.HasSpaceWall(Position) && !Occupied.Contains(Position)
            && (!bGrounded || Board.HasFloor(Position));
    };
    if (Token.MapId != ActiveMapId || !CanOccupy(Token.Space()) || !CanOccupy(Goal)) return -1.f;

    const auto CanChangeLevel = [&](FIntPoint Column, int32 FirstLevel, int32 SecondLevel)
    {
        const int32 Upper = FMath::Max(FirstLevel, SecondLevel);
        return bGrounded ? HasStairs(Board, {Column.X, Column.Y, Upper - 1}) : !BlocksLevelBoundary(Board, Column, Upper);
    };
    const auto CanStepAcross = [&](FIntPoint Start, FIntPoint End, int32 Level)
    {
        if (!CanOccupy({End.X, End.Y, Level})) return false;
        const FIntPoint Delta = End - Start;
        return Board.Grid != EGrid::Square || Delta.X == 0 || Delta.Y == 0
            || (CanOccupy({Start.X + Delta.X, Start.Y, Level}) && CanOccupy({Start.X, Start.Y + Delta.Y, Level}));
    };

    struct FNode
    {
        FIntVector Position;
        float Score;
        bool operator<(const FNode& Other) const { return Score < Other.Score; }
    };
    TArray<FNode> Open;
    TMap<FIntVector, float> Cost;
    TSet<FIntVector> Closed;
    const FVector3d GoalCenter = CenterOf(Board, Goal);
    const auto Estimate = [&](FIntVector Position) { return float((GoalCenter - CenterOf(Board, Position)).Size()); };
    Cost.Add(Token.Space(), 0.f);
    Open.HeapPush({Token.Space(), Estimate(Token.Space())});
    while (!Open.IsEmpty())
    {
        FNode Node;
        Open.HeapPop(Node);
        if (Closed.Contains(Node.Position)) continue;
        const float Distance = Cost.FindChecked(Node.Position);
        if (Node.Position == Goal) return Distance * Board.UnitsPerCell;
        Closed.Add(Node.Position);
        const auto Consider = [&](FIntVector Destination, float StepCost)
        {
            if (Closed.Contains(Destination)) return;
            const float NewCost = Distance + StepCost;
            const float* OldCost = Cost.Find(Destination);
            if (OldCost && *OldCost <= NewCost) return;
            Cost.Add(Destination, NewCost);
            Open.HeapPush({Destination, NewCost + Estimate(Destination)});
        };

        const FIntPoint Column = Horizontal(Node.Position);
        const int32 Level = Node.Position.Z;
        const TArray<FIntPoint> Neighbors = Board.Neighbors(Column);
        for (FIntPoint Neighbor : Neighbors)
        {
            if (!CanStepAcross(Column, Neighbor, Level)) continue;
            const FVector2D HorizontalStep = Board.Center(Neighbor) - Board.Center(Column);
            Consider({Neighbor.X, Neighbor.Y, Level}, float(HorizontalStep.Size()));
        }
        for (int32 NextLevel : {Level - 1, Level + 1})
        {
            const FIntVector AboveOrBelow(Column.X, Column.Y, NextLevel);
            if (!CanOccupy(AboveOrBelow) || !CanChangeLevel(Column, Level, NextLevel)) continue;
            Consider(AboveOrBelow, 1.f);
            if (bGrounded) continue;
            for (FIntPoint Neighbor : Neighbors)
            {
                if (!CanStepAcross(Column, Neighbor, Level) || !CanStepAcross(Column, Neighbor, NextLevel)
                    || !CanChangeLevel(Neighbor, Level, NextLevel)) continue;
                const double DistanceSquared = (Board.Center(Neighbor) - Board.Center(Column)).SizeSquared();
                Consider({Neighbor.X, Neighbor.Y, NextLevel}, float(FMath::Sqrt(DistanceSquared + 1.)));
            }
        }
    }
    return -1.f;
}

bool FBoardModel::HasSpaceSight(const FMapData& Board, FIntVector From, FIntVector To) const
{
    if (!Board.ContainsSpace(From) || !Board.ContainsSpace(To)) return false;
    if (From.Z == 0 && To.Z == 0) return HasSight(Board, Horizontal(From), Horizontal(To));
    if (From == To) return true;

    const FVector3d Start = CenterOf(Board, From);
    const FVector3d End = CenterOf(Board, To);
    const FVector3d Direction = End - Start;
    const int32 Steps = FMath::Max(1, FMath::CeilToInt(Direction.Size() * 4.));
    FIntVector Previous = From;
    for (int32 Index = 1; Index <= Steps; ++Index)
    {
        const FVector3d Point = Start + Direction * (double(Index) / Steps);
        const FIntPoint Column = Board.CellFromPoint(FVector2D(Point.X, Point.Y));
        const FIntVector Here(Column.X, Column.Y, FMath::FloorToInt32(Point.Z));
        if (Here == Previous) continue;
        if (!Board.ContainsSpace(Here)) return false;
        if (Here.Z != Previous.Z)
        {
            const int32 Upper = FMath::Max(Here.Z, Previous.Z);
            const FVector3d Boundary = Start + Direction * ((Upper - Start.Z) / Direction.Z);
            const FIntPoint Crossing = Board.CellFromPoint({Boundary.X, Boundary.Y});
            if (BlocksLevelBoundary(Board, Crossing, Upper)) return false;
        }
        if (Board.Grid == EGrid::Square && Here.X != Previous.X && Here.Y != Previous.Y
            && (Board.HasSpaceWall({Here.X, Previous.Y, Here.Z}) || Board.HasSpaceWall({Previous.X, Here.Y, Here.Z}))) return false;
        if (Here == To) return true;
        if (Board.HasSpaceWall(Here)) return false;
        Previous = Here;
    }
    return true;
}

void FBoardModel::RefreshSpatialCache() const
{
    if (SpatialVisionRevision == Revision && SpatialVisionMap == ActiveMapId && SpatialVisionPlayer == ViewingPlayerId) return;
    SpatialVisionRevision = Revision;
    SpatialVisionMap = ActiveMapId;
    SpatialVisionPlayer = ViewingPlayerId;
    SpaceVisibility.Reset();
    SpaceLighting.Reset();
    SpatialViewers.Reset();
    for (int32 Index = 0; Index < Tokens.Num(); ++Index)
    {
        const FToken& Token = Tokens[Index];
        if (Token.MapId == ActiveMapId && Token.OwnerId == ViewingPlayerId && !Token.bHidden && Token.Kind != ETokenKind::Prop)
            SpatialViewers.Add(Index);
    }
}

bool FBoardModel::IsSpaceLit(FIntVector Position) const
{
    const FMapData& Board = Map();
    if (!Board.ContainsSpace(Position)) return false;
    if (!Board.bDarkness) return true;
    if (Position.Z == 0) return IsLit(Board, Horizontal(Position));

    RefreshSpatialCache();
    if (const bool* Cached = SpaceLighting.Find(Position)) return *Cached;
    const FVector3d Center = CenterOf(Board, Position);
    const bool bLit = Board.Lights.ContainsByPredicate([&](const FMapLight& Light)
    {
        const FIntVector Source(Light.Cell.X, Light.Cell.Y, 0);
        return (Center - CenterOf(Board, Source)).Size() * Board.UnitsPerCell <= Light.Range + .001
            && HasSpaceSight(Board, Source, Position);
    });
    SpaceLighting.Add(Position, bLit);
    return bLit;
}

bool FBoardModel::IsSpaceVisible(FIntVector Position) const
{
    const FMapData& Board = Map();
    if (!Board.ContainsSpace(Position)) return false;
    if (Board.Presentation != EMapPresentation::Spatial) return IsCellVisible(Horizontal(Position));
    if (IsDM()) return true;
    if (!Player() || Player()->MapId != ActiveMapId) return false;
    if (SessionVisibleSpaces.IsSet()) return SessionVisibleSpaces->Contains(Position);
    if (!Board.bVision) return true;

    RefreshSpatialCache();
    if (const bool* Cached = SpaceVisibility.Find(Position)) return *Cached;
    const FVector3d Center = CenterOf(Board, Position);
    bool bVisible = false;
    for (int32 Index : SpatialViewers)
    {
        const FToken& Viewer = Tokens[Index];
        if (Viewer.Space() == Position) { bVisible = true; break; }
        const FVector3d Direction = Center - CenterOf(Board, Viewer.Space());
        if (Direction.SizeSquared() * FMath::Square(Board.UnitsPerCell) > FMath::Square(double(Viewer.VisionRange) + .001)) continue;
        if (Viewer.VisionAngle < 360.f && !FVector2D(Direction.X, Direction.Y).IsNearlyZero())
        {
            const float Angle = float(FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X)));
            if (FMath::Abs(FMath::FindDeltaAngleDegrees(Viewer.Facing, Angle)) > Viewer.VisionAngle * .5f + .001f) continue;
        }
        if (HasSpaceSight(Board, Viewer.Space(), Position) && (Viewer.bDarkvision || IsSpaceLit(Position)))
        { bVisible = true; break; }
    }
    SpaceVisibility.Add(Position, bVisible);
    return bVisible;
}

bool FBoardModel::CollectSpatialStroke(FIntVector From, FIntVector To, TSet<FIntVector>& Cells) const
{
    if (Map().Presentation != EMapPresentation::Spatial || From.Z != To.Z || !Map().ContainsSpace(From) || !Map().ContainsSpace(To)) return false;
    return VisitLayoutStroke(Horizontal(From), Horizontal(To), [&Cells, Level = From.Z](FIntPoint Cell)
    {
        Cells.Add({Cell.X, Cell.Y, Level});
        return true;
    });
}

void FBoardModel::CollectSpatialRectangle(FIntVector From, FIntVector To, TSet<FIntVector>& Cells) const
{
    if (Map().Presentation != EMapPresentation::Spatial || From.Z != To.Z || !Map().ContainsSpace(From) || !Map().ContainsSpace(To)) return;
    VisitLayoutRectangle(Horizontal(From), Horizontal(To), [&Cells, Level = From.Z](FIntPoint Cell)
    {
        Cells.Add({Cell.X, Cell.Y, Level});
    });
}

bool FBoardModel::PaintSpatial(const TSet<FIntVector>& Cells, ESpatialTile Tile)
{
    const FMapData& Board = Map();
    if (!CanEditMap() || Board.Presentation != EMapPresentation::Spatial || Tile > ESpatialTile::Stairs
        || Cells.Num() > FMapData::MaxSpatialTiles) return false;

    TArray<FSpatialCellChange> Edit;
    Edit.Reserve(Cells.Num());
    for (FIntVector Position : Cells)
    {
        if (!Board.ContainsSpace(Position)) return false;
        if (Position.Z == 0 && Tile != ESpatialTile::Empty && Tile != ESpatialTile::Stairs)
        {
            Status = TEXT("Level 0 uses the base ground and wall tools. Paint elevated floors or walls on level 1 and above.");
            return false;
        }
        const FSpatialCell Before = Board.SpatialCells.FindRef(Position);
        FSpatialCell After = Before;
        After.Tile = Tile;
        if (Before != After) Edit.Add({Position, Before, After});
    }
    if (Edit.IsEmpty()) return false;
    if (!CommitSpatialEdit(MoveTemp(Edit)))
    {
        Status = TEXT("These tiles conflict with a token, ground wall, or this map's tile limit.");
        return false;
    }
    Log(TEXT("Spatial tiles updated."));
    return true;
}

bool FBoardModel::PaintSpatialTerrain(const TSet<FIntVector>& Cells, const FTerrainBrush& Brush)
{
    const FMapData& Board = Map();
    if (!CanEditMap() || Board.Presentation != EMapPresentation::Spatial || !Brush.IsValid()
        || Cells.Num() > FMapData::MaxSpatialTiles) return false;

    TArray<FSpatialCellChange> Edit;
    Edit.Reserve(Cells.Num());
    for (FIntVector Position : Cells)
    {
        if (Position.Z == 0 || !Board.ContainsSpace(Position)) return false;
        const FSpatialCell Before = Board.SpatialCells.FindRef(Position);
        FSpatialCell After = Before;
        After.Terrain = Brush.Apply(Before.Terrain);
        const bool bClearing = (Brush.Layer == ETerrainLayer::Piece && Brush.Piece == ETerrainPiece::None)
            || (Brush.Layer == ETerrainLayer::Surface && Brush.Surface == ETerrainSurface::None);
        if (Before != After && (bClearing || Board.HasFloor(Position))) Edit.Add({Position, Before, After});
    }
    if (!CommitSpatialEdit(MoveTemp(Edit))) return false;
    Log(TEXT("Elevated terrain updated."));
    return true;
}
}
