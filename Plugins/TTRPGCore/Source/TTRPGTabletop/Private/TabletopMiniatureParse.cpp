#include "TabletopMiniature.h"

#include "Misc/DefaultValueHelper.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace TTRPG::Tabletop
{
namespace
{
constexpr int32 MaxSourceFaces = 250000;
constexpr int32 MaxSourceVertices = MaxSourceFaces * 3;
constexpr int32 MaxFaceCorners = 64;
constexpr double MaxSourceCoordinate = 1.e9;
constexpr int32 BinaryStlHeader = 84;
constexpr int32 BinaryStlFacet = 50;

struct FSourceMiniature
{
    TArray<FVector3d> Vertices;
    TArray<FIntVector> Triangles;
};

FStringView TakeLine(FStringView& Text)
{
    int32 End = 0;
    while (End < Text.Len() && Text[End] != TEXT('\n')) ++End;
    const FStringView Line = Text.Left(End);
    Text.RemovePrefix(FMath::Min(End + 1, Text.Len()));
    return Line;
}

FStringView TakeWord(FStringView& Line)
{
    int32 Start = 0;
    while (Start < Line.Len() && FChar::IsWhitespace(Line[Start])) ++Start;
    int32 End = Start;
    while (End < Line.Len() && !FChar::IsWhitespace(Line[End]) && Line[End] != TEXT('#')) ++End;
    const FStringView Word = Line.Mid(Start, End - Start);
    if (End < Line.Len() && Line[End] == TEXT('#')) Line = FStringView();
    else Line.RemovePrefix(End);
    return Word;
}

bool ParseCoordinate(FStringView Word, double& Out)
{
    if (Word.IsEmpty() || Word.Len() > 64) return false;
    return FDefaultValueHelper::ParseDouble(FString(Word), Out)
        && FMath::IsFinite(Out) && FMath::Abs(Out) <= MaxSourceCoordinate;
}

bool ReadCoordinates(FStringView& Words, FVector3d& Point)
{
    return ParseCoordinate(TakeWord(Words), Point.X) && ParseCoordinate(TakeWord(Words), Point.Y)
        && ParseCoordinate(TakeWord(Words), Point.Z);
}

bool ParseObjIndex(FStringView Corner, int32 VertexCount, int32& Out)
{
    int32 Length = 0;
    while (Length < Corner.Len() && Corner[Length] != TEXT('/')) ++Length;
    if (Length < 1 || Length > 9) return false;
    const FString Text(Corner.Left(Length));
    TCHAR* End = nullptr;
    const int32 Index = FCString::Strtoi(*Text, &End, 10);
    if (End != *Text + Text.Len() || Index == 0) return false;
    Out = Index > 0 ? Index - 1 : VertexCount + Index;
    return Out >= 0 && Out < VertexCount;
}

bool ParseObj(FStringView Text, FSourceMiniature& Mesh)
{
    while (!Text.IsEmpty())
    {
        FStringView Line = TakeLine(Text);
        const FStringView Keyword = TakeWord(Line);
        if (Keyword == TEXT("v"))
        {
            FVector3d Point;
            if (Mesh.Vertices.Num() >= MaxSourceVertices || !ReadCoordinates(Line, Point)) return false;
            Mesh.Vertices.Add(Point);
        }
        else if (Keyword == TEXT("f"))
        {
            TArray<int32, TInlineAllocator<MaxFaceCorners>> Corners;
            for (FStringView Word = TakeWord(Line); !Word.IsEmpty(); Word = TakeWord(Line))
            {
                int32 Index = 0;
                if (Corners.Num() == MaxFaceCorners || !ParseObjIndex(Word, Mesh.Vertices.Num(), Index)) return false;
                Corners.Add(Index);
            }
            if (Corners.Num() < 3 || Mesh.Triangles.Num() + Corners.Num() - 2 > MaxSourceFaces) return false;
            for (int32 I = 1; I + 1 < Corners.Num(); ++I)
                Mesh.Triangles.Emplace(Corners[0], Corners[I], Corners[I + 1]);
        }
        // Geometry imports never resolve external material libraries or textures.
    }
    return !Mesh.Triangles.IsEmpty();
}

uint32 ReadLittleEndian32(const uint8* Bytes)
{
    return uint32(Bytes[0]) | (uint32(Bytes[1]) << 8) | (uint32(Bytes[2]) << 16) | (uint32(Bytes[3]) << 24);
}

float ReadLittleEndianFloat(const uint8* Bytes)
{
    static_assert(sizeof(float) == sizeof(uint32));
    const uint32 Bits = ReadLittleEndian32(Bytes);
    float Value;
    FMemory::Memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

bool ReadBinaryStl(const TArray<uint8>& Bytes, uint32 Count, FSourceMiniature& Mesh)
{
    if (Count == 0 || Count > MaxSourceFaces) return false;
    Mesh.Vertices.Reserve(Count * 3);
    Mesh.Triangles.Reserve(Count);
    for (uint32 Facet = 0; Facet < Count; ++Facet)
    {
        // STL supplies three normal floats first. Use normals derived from geometry for rendering.
        const uint8* Data = Bytes.GetData() + BinaryStlHeader + Facet * BinaryStlFacet + 12;
        const int32 Base = Mesh.Vertices.Num();
        for (int32 Corner = 0; Corner < 3; ++Corner, Data += 12)
        {
            const FVector3d Point(ReadLittleEndianFloat(Data), ReadLittleEndianFloat(Data + 4), ReadLittleEndianFloat(Data + 8));
            if (!FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y) || !FMath::IsFinite(Point.Z)
                || Point.GetAbsMax() > MaxSourceCoordinate) return false;
            Mesh.Vertices.Add(Point);
        }
        Mesh.Triangles.Emplace(Base, Base + 1, Base + 2);
    }
    return true;
}

FStringView NextContentLine(FStringView& Text)
{
    while (!Text.IsEmpty())
    {
        const FStringView Line = TakeLine(Text);
        FStringView Content = Line;
        if (!TakeWord(Content).IsEmpty()) return Line;
    }
    return FStringView();
}

bool ReadAsciiStl(FStringView Text, FSourceMiniature& Mesh)
{
    FStringView Line = NextContentLine(Text);
    if (TakeWord(Line) != TEXT("solid")) return false;
    while (!Text.IsEmpty())
    {
        Line = NextContentLine(Text);
        const FStringView Keyword = TakeWord(Line);
        if (Keyword == TEXT("endsolid")) return NextContentLine(Text).IsEmpty() && !Mesh.Triangles.IsEmpty();
        FVector3d Normal;
        if (Keyword != TEXT("facet") || TakeWord(Line) != TEXT("normal") || !ReadCoordinates(Line, Normal)
            || !TakeWord(Line).IsEmpty() || Mesh.Triangles.Num() >= MaxSourceFaces) return false;
        Line = NextContentLine(Text);
        if (TakeWord(Line) != TEXT("outer") || TakeWord(Line) != TEXT("loop") || !TakeWord(Line).IsEmpty()) return false;
        const int32 Base = Mesh.Vertices.Num();
        for (int32 Corner = 0; Corner < 3; ++Corner)
        {
            Line = NextContentLine(Text);
            FVector3d Point;
            if (TakeWord(Line) != TEXT("vertex") || !ReadCoordinates(Line, Point) || !TakeWord(Line).IsEmpty()) return false;
            Mesh.Vertices.Add(Point);
        }
        Line = NextContentLine(Text);
        if (TakeWord(Line) != TEXT("endloop") || !TakeWord(Line).IsEmpty()) return false;
        Line = NextContentLine(Text);
        if (TakeWord(Line) != TEXT("endfacet") || !TakeWord(Line).IsEmpty()) return false;
        Mesh.Triangles.Emplace(Base, Base + 1, Base + 2);
    }
    return false;
}

bool ReadSource(const TArray<uint8>& Bytes, bool bObj, FSourceMiniature& Source)
{
    if (!bObj && Bytes.Num() >= BinaryStlHeader)
    {
        const uint32 Count = ReadLittleEndian32(Bytes.GetData() + 80);
        if (BinaryStlHeader + int64(Count) * BinaryStlFacet == Bytes.Num())
            return ReadBinaryStl(Bytes, Count, Source);
    }
    FString Text;
    FFileHelper::BufferToString(Text, Bytes.GetData(), Bytes.Num());
    return bObj ? ParseObj(FStringView(Text), Source) : ReadAsciiStl(FStringView(Text), Source);
}

bool BuildRenderMesh(const FSourceMiniature& Source, int32 VertexResolution, FTabletopMiniature& Mesh)
{
    constexpr int32 MaxVertices = FTabletopMiniature::MaxTriangles * 3;
    TMap<FIntVector, int32> Cells;
    TSet<FIntVector> Faces;
    TArray<int32> Remapped;
    Remapped.Init(INDEX_NONE, Source.Vertices.Num());
    Mesh.Vertices.Reset();
    Mesh.Triangles.Reset();
    auto MapIndex = [&](int32 Index)
    {
        int32& Cached = Remapped[Index];
        if (Cached != INDEX_NONE) return Cached;
        const FVector3d& V = Source.Vertices[Index];
        const FIntVector Key(FMath::RoundToInt(V.X * VertexResolution), FMath::RoundToInt(V.Y * VertexResolution),
            FMath::RoundToInt(V.Z * VertexResolution));
        if (const int32* Existing = Cells.Find(Key)) return Cached = *Existing;
        Cached = Mesh.Vertices.Add(FVector3f(V));
        Cells.Add(Key, Cached);
        return Cached;
    };
    for (const FIntVector& Face : Source.Triangles)
    {
        const FIntVector Triangle(MapIndex(Face.X), MapIndex(Face.Y), MapIndex(Face.Z));
        if (Mesh.Vertices.Num() > MaxVertices) return false;
        if (Triangle.X == Triangle.Y || Triangle.Y == Triangle.Z || Triangle.X == Triangle.Z) continue;
        const FVector3f AB = Mesh.Vertices[Triangle.Y] - Mesh.Vertices[Triangle.X];
        const FVector3f AC = Mesh.Vertices[Triangle.Z] - Mesh.Vertices[Triangle.X];
        if (FVector3f::CrossProduct(AB, AC).SquaredLength() <= 1.e-14f) continue;
        const int32 Low = FMath::Min3(Triangle.X, Triangle.Y, Triangle.Z);
        const int32 High = FMath::Max3(Triangle.X, Triangle.Y, Triangle.Z);
        const FIntVector Unique(Low, Triangle.X + Triangle.Y + Triangle.Z - Low - High, High);
        bool bDuplicate = false;
        Faces.Add(Unique, &bDuplicate);
        if (bDuplicate) continue;
        if (Mesh.Triangles.Num() >= FTabletopMiniature::MaxTriangles) return false;
        Mesh.Triangles.Add(Triangle);
    }
    return !Mesh.Triangles.IsEmpty();
}

void RemoveUnusedVertices(FTabletopMiniature& Mesh)
{
    TArray<int32> Remapped;
    Remapped.Init(INDEX_NONE, Mesh.Vertices.Num());
    TArray<FVector3f> Vertices;
    for (FIntVector& Triangle : Mesh.Triangles)
    {
        for (int32 Corner = 0; Corner < 3; ++Corner)
        {
            int32& Index = Triangle[Corner];
            int32& Cached = Remapped[Index];
            if (Cached == INDEX_NONE) Cached = Vertices.Add(Mesh.Vertices[Index]);
            Index = Cached;
        }
    }
    Mesh.Vertices = MoveTemp(Vertices);
}

bool FitMiniature(FSourceMiniature& Source, bool bYUp, FTabletopMiniature& Mesh)
{
    if (bYUp)
        for (FVector3d& Point : Source.Vertices) Point = FVector3d(Point.X, -Point.Z, Point.Y);
    FBox Bounds(ForceInit);
    for (const FIntVector& Face : Source.Triangles)
    {
        Bounds += Source.Vertices[Face.X];
        Bounds += Source.Vertices[Face.Y];
        Bounds += Source.Vertices[Face.Z];
    }
    const FVector3d Size = Bounds.GetSize();
    if (Size.GetMax() <= UE_DOUBLE_SMALL_NUMBER) return false;
    const FVector3d Origin(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Min.Z);
    const double Horizontal = FMath::Max(Size.X, Size.Y);
    const double Scale = FMath::Min(FTabletopMiniature::MaxFootprint / FMath::Max(Horizontal, UE_DOUBLE_SMALL_NUMBER),
        FTabletopMiniature::MaxHeight / FMath::Max(Size.Z, UE_DOUBLE_SMALL_NUMBER));
    for (FVector3d& Point : Source.Vertices) Point = (Point - Origin) * Scale;

    // Try a close weld first. Large printable meshes can use progressively larger vertex clusters.
    constexpr int32 Resolutions[] = {65536, 72, 48, 32, 24, 16, 12, 8};
    for (int32 Resolution : Resolutions)
    {
        if (!BuildRenderMesh(Source, Resolution, Mesh)) continue;
        RemoveUnusedVertices(Mesh);
        return true;
    }
    return false;
}
}

bool FTabletopMiniatureLibrary::Parse(const TArray<uint8>& Bytes, const FString& Filename, EMiniatureUp Up,
    FTabletopMiniature& OutMesh, FString& OutError)
{
    OutError.Reset();
    const FString Extension = FPaths::GetExtension(Filename).ToLower();
    const bool bObj = Extension == TEXT("obj");
    if (!bObj && Extension != TEXT("stl"))
    {
        OutError = TEXT("Choose an STL or OBJ miniature model.");
        return false;
    }
    if (Bytes.IsEmpty() || Bytes.Num() > MaxSourceBytes)
    {
        OutError = TEXT("Miniature source must be between 1 byte and 32 MB.");
        return false;
    }
    if (Up != EMiniatureUp::Auto && Up != EMiniatureUp::Z && Up != EMiniatureUp::Y)
    {
        OutError = TEXT("Select Automatic, Y-up, or Z-up orientation.");
        return false;
    }
    FSourceMiniature Source;
    if (!ReadSource(Bytes, bObj, Source))
    {
        OutError = TEXT("Could not read the miniature. Export a static mesh with no more than 250,000 faces.");
        return false;
    }

    const bool bYUp = Up == EMiniatureUp::Y || (Up == EMiniatureUp::Auto && bObj);
    FTabletopMiniature Mesh;
    if (!FitMiniature(Source, bYUp, Mesh))
    {
        OutError = TEXT("The miniature has no usable surface or is too detailed to fit on the board.");
        return false;
    }
    Mesh.Name = FPaths::GetBaseFilename(Filename).TrimStartAndEnd().Left(80);
    if (Mesh.Name.IsEmpty()) Mesh.Name = TEXT("Miniature");
    OutMesh = MoveTemp(Mesh);
    return true;
}
}
