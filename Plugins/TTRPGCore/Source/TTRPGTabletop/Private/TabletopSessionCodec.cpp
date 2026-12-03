#include "TabletopSession.h"
#include "TabletopSessionMiniatures.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace TTRPG::Tabletop
{
namespace
{
constexpr int32 SessionWireVersion = 3;

template<typename Element, typename SerializeElement>
void SerializeArray(FArchive& Ar, TArray<Element>& Values, int32 Limit, SerializeElement Serialize)
{
    int32 Count = Values.Num();
    Ar << Count;
    if (Ar.IsError() || Count < 0 || Count > Limit)
    {
        Ar.SetError();
        return;
    }
    if (Ar.IsLoading()) Values.SetNum(Count);
    for (Element& Value : Values)
    {
        if (Ar.IsError()) break;
        Serialize(Value);
    }
}

void SerializeToken(FArchive& Ar, FToken& Token, int32 PlayerId, int32 MapId)
{
    uint8 Kind = uint8(Token.Kind);
    uint8 HasMiniature = Token.MiniatureId.IsValid() ? 1 : 0;
    bool bOwned = Token.OwnerId == PlayerId;
    Ar << Token.Id << Token.Name << Token.Cell << Kind << bOwned << HasMiniature;
    if (HasMiniature == 1)
    {
        Ar << Token.MiniatureId;
        if (!Token.MiniatureId.IsValid()) Ar.SetError();
    }
    else if (HasMiniature == 0) Token.MiniatureId.Invalidate();
    else Ar.SetError();
    Ar << Token.HP << Token.Sheet.MaxHP << Token.Sheet.Defense << Token.Sheet.Speed << Token.Initiative;
    SerializeArray(Ar, Token.Conditions, 16, [&](FString& Condition) { Ar << Condition; });
    if (Ar.IsLoading())
    {
        if (Kind > uint8(ETokenKind::Prop)) Ar.SetError();
        Token.Kind = ETokenKind(Kind);
        Token.MapId = MapId;
        Token.OwnerId = bOwned ? PlayerId : 0;
        if (Token.Kind == ETokenKind::Prop) Token.Bars.Reset();
    }
    if (!bOwned) return;

    Ar << Token.Sheet.Notes << Token.MovementSpent << Token.bOutOfTurn;
    TArray<FString> Keys;
    if (Ar.IsSaving())
    {
        Token.Attributes.GenerateKeyArray(Keys);
        Keys.Sort();
    }
    SerializeArray(Ar, Keys, 32, [&](FString& Key)
    {
        float Value = Ar.IsSaving() ? Token.Attributes.FindRef(Key) : 0;
        Ar << Key << Value;
        if (Ar.IsLoading()) Token.Attributes.Add(Key, Value);
    });
    SerializeArray(Ar, Token.Bars, 4, [&](FStatusBar& Bar)
    {
        Ar << Bar.Label << Bar.ValueAttribute << Bar.MaxAttribute;
    });
}

void SerializeTerrain(FArchive& Ar, FMapData& Map, const TArray<FIntPoint>& VisibleCells)
{
    TSet<FIntPoint> Visible;
    if (Map.bVision)
        for (FIntPoint Cell : VisibleCells) Visible.Add(Cell);

    TArray<uint16> CellIndices;
    if (Ar.IsSaving())
    {
        CellIndices.Reserve(Map.Terrain.Num());
        for (const auto& Entry : Map.Terrain)
        {
            if (!Map.Contains(Entry.Key))
            {
                Ar.SetError();
                return;
            }
            CellIndices.Add(uint16(Entry.Key.Y * Map.Width + Entry.Key.X));
        }
        CellIndices.Sort();
    }

    int32 Count = CellIndices.Num();
    Ar << Count;
    if (Ar.IsError() || Count < 0 || Count > Map.Width * Map.Height)
    {
        Ar.SetError();
        return;
    }

    int32 PreviousIndex = INDEX_NONE;
    for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
    {
        uint16 CellIndex = Ar.IsSaving() ? CellIndices[Index] : 0;
        Ar << CellIndex;
        if (Ar.IsError() || CellIndex >= Map.Width * Map.Height || int32(CellIndex) <= PreviousIndex)
        {
            Ar.SetError();
            return;
        }
        PreviousIndex = CellIndex;

        const FIntPoint Cell(CellIndex % Map.Width, CellIndex / Map.Width);
        FTerrainCell Terrain = Ar.IsSaving() ? Map.Terrain.FindChecked(Cell) : FTerrainCell();
        uint8 Surface = uint8(Terrain.Surface);
        uint8 Piece = uint8(Terrain.Piece);
        uint8 SurfaceTint = uint8(Terrain.SurfaceTint);
        uint8 PieceTint = uint8(Terrain.PieceTint);
        Ar << Surface << Piece << SurfaceTint << PieceTint << Terrain.Rotation;
        Terrain.Surface = ETerrainSurface(Surface);
        Terrain.Piece = ETerrainPiece(Piece);
        Terrain.SurfaceTint = ETerrainTint(SurfaceTint);
        Terrain.PieceTint = ETerrainTint(PieceTint);
        if (Ar.IsError() || !Terrain.IsValid() || Terrain.IsEmpty() || (Map.bVision && !Visible.Contains(Cell)))
        {
            Ar.SetError();
            return;
        }
        if (Ar.IsLoading()) Map.Terrain.Add(Cell, Terrain);
    }
}

void SerializeMiniature(FArchive& Ar, FTabletopMiniature& Mesh)
{
    constexpr float Quantization = 4096.f;
    SerializeArray(Ar, Mesh.Vertices, MaxSessionMiniatureVertices, [&](FVector3f& Vertex)
    {
        int16 X = 0, Y = 0, Z = 0;
        if (Ar.IsSaving())
        {
            if (!IsSessionMiniatureVertex(Vertex))
            {
                Ar.SetError();
                return;
            }
            X = int16(FMath::RoundToInt(Vertex.X * Quantization));
            Y = int16(FMath::RoundToInt(Vertex.Y * Quantization));
            Z = int16(FMath::RoundToInt(Vertex.Z * Quantization));
        }
        Ar << X << Y << Z;
        if (Ar.IsLoading())
        {
            Vertex = FVector3f(X / Quantization, Y / Quantization, Z / Quantization);
            if (!IsSessionMiniatureVertex(Vertex)) Ar.SetError();
        }
    });
    SerializeArray(Ar, Mesh.Triangles, MaxSessionMiniatureTriangles, [&](FIntVector& Triangle)
    {
        if (Ar.IsSaving() && (!Mesh.Vertices.IsValidIndex(Triangle.X)
            || !Mesh.Vertices.IsValidIndex(Triangle.Y) || !Mesh.Vertices.IsValidIndex(Triangle.Z)))
        {
            Ar.SetError();
            return;
        }
        uint16 A = Ar.IsSaving() ? uint16(Triangle.X) : 0;
        uint16 B = Ar.IsSaving() ? uint16(Triangle.Y) : 0;
        uint16 C = Ar.IsSaving() ? uint16(Triangle.Z) : 0;
        Ar << A << B << C;
        if (A == B || B == C || A == C || A >= Mesh.Vertices.Num() || B >= Mesh.Vertices.Num() || C >= Mesh.Vertices.Num())
            Ar.SetError();
        if (Ar.IsLoading()) Triangle = FIntVector(A, B, C);
    });
    if (Mesh.Vertices.IsEmpty() || Mesh.Triangles.IsEmpty()) Ar.SetError();
}

void SerializeMiniatures(FArchive& Ar, FTabletopPlayerSnapshot& Snapshot)
{
    TSet<FGuid> Required;
    for (const FToken& Token : Snapshot.Tokens)
        if (Token.MiniatureId.IsValid()) Required.Add(Token.MiniatureId);

    int32 Count = Snapshot.Miniatures.Num();
    Ar << Count;
    if (Ar.IsError() || Count != Required.Num() || Count > MaxSessionMiniatures)
    {
        Ar.SetError();
        return;
    }
    TArray<FGuid> Ids;
    if (Ar.IsSaving())
    {
        Snapshot.Miniatures.GenerateKeyArray(Ids);
        Ids.Sort();
    }

    int32 Bytes = 0;
    for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
    {
        FGuid Id = Ar.IsSaving() ? Ids[Index] : FGuid();
        Ar << Id;
        if (Required.Remove(Id) != 1)
        {
            Ar.SetError();
            return;
        }

        if (Ar.IsSaving())
        {
            const auto& Stored = Snapshot.Miniatures.FindChecked(Id);
            if (!Stored)
            {
                Ar.SetError();
                return;
            }
            FTabletopMiniature Wire = *Stored;
            Bytes += SessionMiniatureWireBytes(Wire);
            SerializeMiniature(Ar, Wire);
        }
        else
        {
            auto Wire = MakeShared<FTabletopMiniature>();
            SerializeMiniature(Ar, *Wire);
            Bytes += SessionMiniatureWireBytes(*Wire);
            if (!Ar.IsError()) Snapshot.Miniatures.Add(Id, MoveTemp(Wire));
        }
        if (Bytes > MaxSessionMiniatureBytes) Ar.SetError();
    }
}

void SerializeSnapshot(FArchive& Ar, FTabletopPlayerSnapshot& Snapshot)
{
    int32 Version = SessionWireVersion;
    Ar << Version;
    if (Version != SessionWireVersion)
    {
        Ar.SetError();
        return;
    }

    FMapData& Map = Snapshot.Map;
    uint8 Grid = uint8(Map.Grid);
    uint8 Presentation = uint8(Map.Presentation);
    Ar << Snapshot.Player.Id << Snapshot.Player.Name;
    Ar << Map.Id << Map.Name << Map.Width << Map.Height << Grid << Presentation << Map.UnitsPerCell << Map.GridOpacity;
    Ar << Map.bVision << Map.bDarkness << Map.bLimitMovement << Map.MovementLimit << Map.bCombat << Map.Round << Map.TurnIndex;
    if (Ar.IsError() || Map.Id < 1 || Snapshot.Player.Id < 1 || Grid > uint8(EGrid::Hex)
        || Presentation > uint8(EMapPresentation::Diorama) || Map.Width < 4 || Map.Width > 64 || Map.Height < 4 || Map.Height > 64)
    {
        Ar.SetError();
        return;
    }
    if (Ar.IsLoading())
    {
        Map.Grid = EGrid(Grid);
        Map.Presentation = EMapPresentation(Presentation);
        Snapshot.Player.MapId = Map.Id;
    }

    TArray<FIntPoint> Walls;
    if (Ar.IsSaving())
    {
        Walls = Map.Walls.Array();
        Walls.Sort([](FIntPoint A, FIntPoint B) { return A.Y == B.Y ? A.X < B.X : A.Y < B.Y; });
    }
    auto SerializeCell = [&](FIntPoint& Cell)
    {
        Ar << Cell;
        if (!Map.Contains(Cell)) Ar.SetError();
    };
    SerializeArray(Ar, Walls, Map.Width * Map.Height, SerializeCell);
    if (Ar.IsLoading()) for (FIntPoint Cell : Walls) Map.Walls.Add(Cell);
    SerializeArray(Ar, Snapshot.VisibleCells, Map.Width * Map.Height, SerializeCell);
    SerializeTerrain(Ar, Map, Snapshot.VisibleCells);
    SerializeArray(Ar, Map.Lights, 32, [&](FMapLight& Light)
    {
        SerializeCell(Light.Cell);
        Ar << Light.Range;
        if (!FMath::IsFinite(Light.Range) || Light.Range < 1 || Light.Range > 500) Ar.SetError();
    });
    SerializeArray(Ar, Map.TurnOrder, 512, [&](int32& Id) { Ar << Id; });
    SerializeArray(Ar, Map.Links, 32, [&](FMapLink& Link)
    {
        Ar << Link.Name << Link.Url;
        if (Link.Url.Len() > 2048 || !(Link.Url.StartsWith(TEXT("https://")) || Link.Url.StartsWith(TEXT("http://")))) Ar.SetError();
        Link.bPlayerVisible = true;
    });
    SerializeArray(Ar, Snapshot.Tokens, 512, [&](FToken& Token) { SerializeToken(Ar, Token, Snapshot.Player.Id, Map.Id); });
    SerializeMiniatures(Ar, Snapshot);
    SerializeArray(Ar, Snapshot.Macros, 64, [&](FTabletopScript& Macro)
    {
        Ar << Macro.Id << Macro.TokenId << Macro.Name << Macro.bEnabled;
        if (Ar.IsLoading())
        {
            Macro.MapId = Map.Id;
            Macro.bPlayerCallable = true;
        }
    });
    SerializeArray(Ar, Snapshot.Activity, 6, [&](FString& Entry) { Ar << Entry; });
}

class FSnapshotReader : public FMemoryReader
{
public:
    explicit FSnapshotReader(const TArray<uint8>& Bytes) : FMemoryReader(Bytes, true)
    {
        ArMaxSerializeSize = Bytes.Num();
    }
};
}

bool FTabletopSession::EncodeSnapshot(const FTabletopPlayerSnapshot& Snapshot, TArray<uint8>& Out)
{
    FTabletopPlayerSnapshot Wire = Snapshot;
    Out.Reset();
    FMemoryWriter Writer(Out, true);
    SerializeSnapshot(Writer, Wire);
    return !Writer.IsError() && Out.Num() <= MaxSnapshotBytes;
}

bool FTabletopSession::DecodeSnapshot(const TArray<uint8>& Bytes, FTabletopPlayerSnapshot& Out)
{
    if (Bytes.IsEmpty() || Bytes.Num() > MaxSnapshotBytes) return false;
    FSnapshotReader Reader(Bytes);
    FTabletopPlayerSnapshot Snapshot;
    SerializeSnapshot(Reader, Snapshot);
    if (Reader.IsError() || !Reader.AtEnd()) return false;
    Out = MoveTemp(Snapshot);
    return true;
}
}
