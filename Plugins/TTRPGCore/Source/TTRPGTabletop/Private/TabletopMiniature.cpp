#include "TabletopMiniature.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "TabletopFiles.h"
#include "TabletopModel.h"

namespace TTRPG::Tabletop
{
namespace
{
constexpr uint32 AssetSignature = 0x4E494D57; // WMIN
constexpr int32 AssetVersion = 1;
constexpr int32 MaxAssets = 128;
constexpr int32 MaxMissingAssets = 512;
constexpr int32 MaxNameBytes = 320;
constexpr int32 MaxVertices = 3 * FTabletopMiniature::MaxTriangles;
constexpr int32 HeaderBytes = 4 * 5;
constexpr int32 VertexBytes = 4 * 3;
constexpr int32 TriangleBytes = 4 * 3;
constexpr int32 MaxFileBytes = HeaderBytes + MaxNameBytes + MaxVertices * VertexBytes
    + FTabletopMiniature::MaxTriangles * TriangleBytes;

struct FAssetHeader
{
    uint32 Signature = AssetSignature;
    int32 Version = AssetVersion;
    int32 NameBytes = 0;
    int32 Vertices = 0;
    int32 Triangles = 0;

    bool Read(FArchive& Reader)
    {
        Serialize(Reader);
        return !Reader.IsError() && Signature == AssetSignature && Version == AssetVersion
            && NameBytes >= 1 && NameBytes <= MaxNameBytes && Vertices >= 3 && Vertices <= MaxVertices
            && Triangles >= 1 && Triangles <= FTabletopMiniature::MaxTriangles && Vertices <= Triangles * 3
            && Reader.TotalSize() == HeaderBytes + NameBytes + Vertices * VertexBytes + Triangles * TriangleBytes;
    }

    void Serialize(FArchive& Ar)
    {
        Ar << Signature << Version << NameBytes << Vertices << Triangles;
    }
};

struct FAssetCache
{
    FCriticalSection Lock;
    TMap<FGuid, TSharedPtr<const FTabletopMiniature>> Models;
    TMap<FGuid, double> Missing;
};

FAssetCache& Cache()
{
    static FAssetCache Cache;
    return Cache;
}

FString AssetDirectory()
{
    return FPaths::ProjectSavedDir() / TEXT("TabletopPrototype/Miniatures");
}

FString AssetPath(const FGuid& Id)
{
    return AssetDirectory() / (Id.ToString(EGuidFormats::Digits) + TEXT(".wfmini"));
}

void FindAssetFiles(TArray<FString>& Names)
{
    IFileManager::Get().FindFiles(Names, *(AssetDirectory() / TEXT("*.wfmini")), true, false);
}

bool ReadAssetName(FArchive& Reader, int32 Length, FString& OutName)
{
    TArray<UTF8CHAR, TInlineAllocator<MaxNameBytes>> NameBytes;
    NameBytes.SetNumUninitialized(Length);
    Reader.Serialize(NameBytes.GetData(), Length);
    if (Reader.IsError() || NameBytes.Contains(UTF8CHAR(0))) return false;
    const FUTF8ToTCHAR Name(NameBytes.GetData(), Length);
    OutName = FString(Name.Length(), Name.Get());
    return OutName.Len() <= 80 && !OutName.TrimStartAndEnd().IsEmpty();
}

bool ReadAsset(const TArray<uint8>& Bytes, FTabletopMiniature& Mesh)
{
    FMemoryReader Reader(Bytes, true);
    FAssetHeader Header;
    if (!Header.Read(Reader) || !ReadAssetName(Reader, Header.NameBytes, Mesh.Name)) return false;
    Mesh.Vertices.SetNumUninitialized(Header.Vertices);
    for (FVector3f& V : Mesh.Vertices)
    {
        Reader << V.X << V.Y << V.Z;
        if (Reader.IsError() || !FMath::IsFinite(V.X) || !FMath::IsFinite(V.Y) || !FMath::IsFinite(V.Z)
            || FMath::Abs(V.X) > .40f || FMath::Abs(V.Y) > .40f || V.Z < -.001f
            || V.Z > FTabletopMiniature::MaxHeight + .001f) return false;
    }
    Mesh.Triangles.SetNumUninitialized(Header.Triangles);
    for (FIntVector& Triangle : Mesh.Triangles)
    {
        Reader << Triangle.X << Triangle.Y << Triangle.Z;
        if (Reader.IsError() || !Mesh.Vertices.IsValidIndex(Triangle.X) || !Mesh.Vertices.IsValidIndex(Triangle.Y)
            || !Mesh.Vertices.IsValidIndex(Triangle.Z) || Triangle.X == Triangle.Y || Triangle.Y == Triangle.Z
            || Triangle.X == Triangle.Z) return false;
    }
    return !Reader.IsError() && Reader.AtEnd();
}

TArray<uint8> EncodeAsset(const FTabletopMiniature& Mesh)
{
    TArray<uint8> Bytes;
    FMemoryWriter Writer(Bytes, true);
    const FTCHARToUTF8 Name(*Mesh.Name);
    FAssetHeader Header;
    Header.NameBytes = Name.Length();
    Header.Vertices = Mesh.Vertices.Num();
    Header.Triangles = Mesh.Triangles.Num();
    Header.Serialize(Writer);
    Writer.Serialize(const_cast<ANSICHAR*>(Name.Get()), Name.Length());
    for (FVector3f V : Mesh.Vertices) Writer << V.X << V.Y << V.Z;
    for (FIntVector Triangle : Mesh.Triangles) Writer << Triangle.X << Triangle.Y << Triangle.Z;
    return Bytes;
}
}

bool FTabletopMiniatureLibrary::Import(const FString& Path, EMiniatureUp Up, FGuid& OutId, FString& OutError)
{
    OutId.Invalidate();
    const FString FilePath = Path.TrimStartAndEnd().TrimQuotes();
    TArray<uint8> Source;
    if (!ReadTabletopFile(FilePath, MaxSourceBytes, Source))
    {
        OutError = TEXT("Select a readable STL or OBJ file under 32 MB.");
        return false;
    }
    auto Mesh = MakeShared<FTabletopMiniature>();
    if (!Parse(Source, FilePath, Up, *Mesh, OutError)) return false;

    FAssetCache& State = Cache();
    const FScopeLock Guard(&State.Lock);
    TArray<FString> Existing;
    FindAssetFiles(Existing);
    if (Existing.Num() >= MaxAssets)
    {
        OutError = FString::Printf(TEXT("The miniature library holds up to %d models. Choose an existing miniature."), MaxAssets);
        return false;
    }

    const FGuid Id = FGuid::NewGuid();
    IFileManager& Files = IFileManager::Get();
    const FString Directory = AssetDirectory();
    const TArray<uint8> Encoded = EncodeAsset(*Mesh);
    if ((!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
        || !WriteNewTabletopFile(AssetPath(Id), TArrayView64<const uint8>(Encoded.GetData(), Encoded.Num())))
    {
        OutError = TEXT("Could not save the miniature to the local library.");
        return false;
    }
    if (State.Models.Num() < MaxAssets) State.Models.Add(Id, Mesh);
    OutId = Id;
    return true;
}

TSharedPtr<const FTabletopMiniature> FTabletopMiniatureLibrary::Load(const FGuid& Id)
{
    if (!Id.IsValid()) return nullptr;
    FAssetCache& State = Cache();
    const FScopeLock Guard(&State.Lock);
    if (const auto* Cached = State.Models.Find(Id)) return *Cached;
    const double Now = FPlatformTime::Seconds();
    if (const double* RetryAt = State.Missing.Find(Id); RetryAt && Now < *RetryAt) return nullptr;

    TArray<uint8> Bytes;
    if (ReadTabletopFile(AssetPath(Id), MaxFileBytes, Bytes))
    {
        auto Mesh = MakeShared<FTabletopMiniature>();
        if (ReadAsset(Bytes, *Mesh))
        {
            State.Missing.Remove(Id);
            if (State.Models.Num() >= MaxAssets) State.Models.Remove(State.Models.CreateConstIterator().Key());
            State.Models.Add(Id, Mesh);
            return Mesh;
        }
    }

    if (State.Missing.Num() >= MaxMissingAssets)
        State.Missing.Remove(State.Missing.CreateConstIterator().Key());
    State.Missing.Add(Id, Now + 10.0);
    return nullptr;
}

TArray<FMiniatureEntry> FTabletopMiniatureLibrary::List()
{
    TArray<FString> Names;
    FindAssetFiles(Names);
    TArray<FMiniatureEntry> Entries;
    for (const FString& Name : Names)
    {
        FGuid Id;
        if (!FGuid::ParseExact(FPaths::GetBaseFilename(Name), EGuidFormats::Digits, Id) || !Id.IsValid()) continue;
        TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*AssetPath(Id), FILEREAD_Silent));
        FAssetHeader Header;
        FString Title;
        if (!Reader || !Header.Read(*Reader) || !ReadAssetName(*Reader, Header.NameBytes, Title)) continue;
        Entries.Add({Id, MoveTemp(Title)});
        if (Entries.Num() >= MaxAssets) break;
    }
    Entries.Sort([](const FMiniatureEntry& A, const FMiniatureEntry& B)
    {
        const int32 Compare = A.Name.Compare(B.Name, ESearchCase::IgnoreCase);
        return Compare ? Compare < 0 : A.Id < B.Id;
    });
    return Entries;
}

FToken* FBoardModel::EditableMiniatureToken(int32 TokenId)
{
    if (!IsDM() || bSessionMiniaturesOnly) return nullptr;
    return Tokens.FindByPredicate([this, TokenId](const FToken& Token)
    {
        return Token.Id == TokenId && Token.MapId == ActiveMapId && Token.Kind != ETokenKind::Prop;
    });
}

bool FBoardModel::ImportMiniature(int32 TokenId, const FString& Path, EMiniatureUp Up, FString& OutError)
{
    FToken* Token = EditableMiniatureToken(TokenId);
    if (!Token)
    {
        OutError = TEXT("Choose a character on this map as DM to assign a miniature.");
        return false;
    }
    FGuid Id;
    if (!FTabletopMiniatureLibrary::Import(Path, Up, Id, OutError)) return false;
    Token->MiniatureId = Id;
    Log(FString::Printf(TEXT("Imported a miniature for %s."), *Token->Name));
    return true;
}

bool FBoardModel::SetMiniature(int32 TokenId, const FGuid& Id)
{
    FToken* Token = EditableMiniatureToken(TokenId);
    if (!Token) return false;
    if (Id.IsValid() && !ResolveMiniature(Id))
    {
        Status = TEXT("This miniature is missing from the local library.");
        return false;
    }
    Token->MiniatureId = Id;
    Log(FString::Printf(TEXT("Changed the miniature for %s."), *Token->Name));
    return true;
}

TSharedPtr<const FTabletopMiniature> FBoardModel::ResolveMiniature(const FGuid& Id) const
{
    if (bSessionMiniaturesOnly) return SessionMiniatures.FindRef(Id);
    return FTabletopMiniatureLibrary::Load(Id);
}
}
