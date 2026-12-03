#include "TabletopSession.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace TTRPG::Tabletop
{
namespace
{
constexpr int32 SessionWireVersion = 2;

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
    bool bOwned = Token.OwnerId == PlayerId;
    Ar << Token.Id << Token.Name << Token.Cell << Kind << bOwned;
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
