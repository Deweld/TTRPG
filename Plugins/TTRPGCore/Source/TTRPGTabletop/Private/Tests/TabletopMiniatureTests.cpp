#include "TabletopMiniature.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "TabletopModel.h"
#include "TabletopSession.h"

using namespace TTRPG::Tabletop;

namespace
{
constexpr const TCHAR* ObjFixture = TEXT("# four corners and an unused vertex\nmtllib external-material.mtl\n")
    TEXT("v 10 2 -1\nv 14 2 -1\nv 14 8 -1\nv 10 8 -1\nv 1e7 1e7 1e7\n")
    TEXT("usemtl Painted\nf -5/1/4 -4/2/4 -3/3/4 -2/4/4 # convex quad\n");
constexpr const TCHAR* StlFixture = TEXT("solid tabletop\nfacet normal 0 1 0\n outer loop\n")
    TEXT("vertex 0 0 0\nvertex 1 0 0\nvertex 0 0 2\nendloop\nendfacet\nendsolid tabletop\n");

TArray<uint8> Utf8(const TCHAR* Text)
{
    const FTCHARToUTF8 Encoded(Text);
    return TArray<uint8>(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
}

void WriteLE32(TArray<uint8>& Bytes, int32 Offset, uint32 Value)
{
    for (int32 Byte = 0; Byte < 4; ++Byte) Bytes[Offset + Byte] = uint8(Value >> (Byte * 8));
}

void WriteLEFloat(TArray<uint8>& Bytes, int32 Offset, float Value)
{
    uint32 Bits = 0;
    FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
    WriteLE32(Bytes, Offset, Bits);
}

TArray<uint8> BinaryStl()
{
    TArray<uint8> Bytes;
    Bytes.Init(0, 134);
    // Some binary exporters include the ASCII sentinel in their arbitrary header.
    FMemory::Memcpy(Bytes.GetData(), "solid", 5);
    WriteLE32(Bytes, 80, 1);
    WriteLEFloat(Bytes, 108, 1.f);
    WriteLEFloat(Bytes, 128, 2.f);
    return Bytes;
}

FBox MeshBounds(const FTabletopMiniature& Mesh)
{
    FBox Bounds(ForceInit);
    for (const FVector3f& Vertex : Mesh.Vertices) Bounds += FVector3d(Vertex);
    return Bounds;
}

FString LocalMeshPath(const FGuid& Id)
{
    return FPaths::ProjectSavedDir() / TEXT("TabletopPrototype/Miniatures")
        / (Id.ToString(EGuidFormats::Digits) + TEXT(".wfmini"));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopMiniatureFormatTest, "TTRPG.Tabletop.Miniatures.StaticFormatsAndValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopMiniatureFormatTest::RunTest(const FString&)
{
    FTabletopMiniature Mesh;
    FString Error;
    const TArray<uint8> Obj = Utf8(ObjFixture);
    if (!TestTrue(TEXT("OBJ imports indexed face corners without a material file"),
        FTabletopMiniatureLibrary::Parse(Obj, TEXT("Bronze Hero.OBJ"), EMiniatureUp::Auto, Mesh, Error))) return false;
    TestEqual(TEXT("User-facing miniature title comes from the file"), Mesh.Name, FString(TEXT("Bronze Hero")));
    TestEqual(TEXT("Quad triangulates"), Mesh.Triangles.Num(), 2);
    TestEqual(TEXT("Unused source vertex is excluded"), Mesh.Vertices.Num(), 4);
    const FBox ObjBounds = MeshBounds(Mesh);
    TestTrue(TEXT("OBJ defaults to Y-up and fits its original proportions"),
        FMath::IsNearlyEqual(ObjBounds.Min.Z, 0.0) && FMath::IsNearlyEqual(ObjBounds.GetSize().X, .78, .001)
        && FMath::IsNearlyEqual(ObjBounds.GetSize().Z, 1.17, .001));
    if (!TestTrue(TEXT("OBJ offers explicit Z-up for exporters such as Blender"),
        FTabletopMiniatureLibrary::Parse(Obj, TEXT("test.obj"), EMiniatureUp::Z, Mesh, Error))) return false;
    TestTrue(TEXT("Z-up keeps the original flat vertical dimension"), FMath::IsNearlyZero(MeshBounds(Mesh).GetSize().Z));

    const TArray<uint8> Ascii = Utf8(StlFixture);
    if (!TestTrue(TEXT("ASCII STL imports"),
        FTabletopMiniatureLibrary::Parse(Ascii, TEXT("test.stl"), EMiniatureUp::Auto, Mesh, Error))) return false;
    const TArray<uint8> Binary = BinaryStl();
    FTabletopMiniature BinaryMesh;
    if (!TestTrue(TEXT("Binary STL with a solid header imports"),
        FTabletopMiniatureLibrary::Parse(Binary, TEXT("test.stl"), EMiniatureUp::Auto, BinaryMesh, Error))) return false;
    TestTrue(TEXT("ASCII and binary STL yield equal geometry"), Mesh.Triangles == BinaryMesh.Triangles && Mesh.Vertices == BinaryMesh.Vertices);
    TestTrue(TEXT("STL defaults to Z-up and is grounded"), FMath::IsNearlyEqual(MeshBounds(Mesh).GetSize().Z, 1.45, .001));

    TArray<uint8> Corrupt = Binary;
    WriteLE32(Corrupt, 128, 0x7F800000); // Positive infinity.
    TestFalse(TEXT("Non-finite binary coordinates are rejected"),
        FTabletopMiniatureLibrary::Parse(Corrupt, TEXT("test.stl"), EMiniatureUp::Auto, Mesh, Error));
    Corrupt = Binary;
    Corrupt.Pop();
    TestFalse(TEXT("Truncated binary facets are rejected"),
        FTabletopMiniatureLibrary::Parse(Corrupt, TEXT("test.stl"), EMiniatureUp::Auto, Mesh, Error));
    TestFalse(TEXT("Invalid OBJ indices are rejected"), FTabletopMiniatureLibrary::Parse(
        Utf8(TEXT("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 -4\n")), TEXT("test.obj"), EMiniatureUp::Auto, Mesh, Error));
    TestFalse(TEXT("Unsupported formats are rejected"),
        FTabletopMiniatureLibrary::Parse(Binary, TEXT("test.fbx"), EMiniatureUp::Auto, Mesh, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopMiniatureStorageTest, "TTRPG.Tabletop.Miniatures.ManagedLibraryAndSession",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopMiniatureStorageTest::RunTest(const FString&)
{
    const FString SourcePath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("test-miniature-"), TEXT(".obj"));
    FGuid Id;
    FGuid DiskReadId;
    ON_SCOPE_EXIT
    {
        IFileManager::Get().Delete(*SourcePath, false);
        if (Id.IsValid()) IFileManager::Get().Delete(*LocalMeshPath(Id), false);
        if (DiskReadId.IsValid()) IFileManager::Get().Delete(*LocalMeshPath(DiskReadId), false);
    };
    if (!TestTrue(TEXT("Create an isolated OBJ fixture"), FFileHelper::SaveStringToFile(ObjFixture, *SourcePath))) return false;

    FBoardModel Board;
    FBoardModel Player;
    TestTrue(TEXT("Enter standalone player"), Player.EnterSession(ERole::Player));
    FString Error;
    TestFalse(TEXT("Player cannot import and assign mesh"), Player.ImportMiniature(1, SourcePath, EMiniatureUp::Auto, Error));
    if (!TestTrue(TEXT("DM imports a character miniature"), Board.ImportMiniature(1, SourcePath, EMiniatureUp::Auto, Error))) return false;
    Id = Board.Tokens[0].MiniatureId;
    TestTrue(TEXT("Token attaches a new local asset ID"), Id.IsValid());
    TestTrue(TEXT("Asset appears in library picker"), FTabletopMiniatureLibrary::List().ContainsByPredicate(
        [Id](const FMiniatureEntry& Entry) { return Entry.Id == Id && Entry.Name.StartsWith(TEXT("test-miniature-")); }));

    const FGuid ColdId = FGuid::NewGuid();
    if (!TestEqual(TEXT("Create an uncached copy for archive round trip"), IFileManager::Get().Copy(*LocalMeshPath(ColdId),
        *LocalMeshPath(Id)), uint32(COPY_OK))) return false;
    DiskReadId = ColdId;
    const auto Loaded = Board.ResolveMiniature(DiskReadId);
    TestTrue(TEXT("Managed geometry decodes from disk under a fresh ID"), Loaded && Loaded->Triangles.Num() == 2);
    TestTrue(TEXT("DM can choose the same asset for a second character"), Board.SetMiniature(2, Id));
    TestFalse(TEXT("Player cannot attach an existing miniature"), Player.SetMiniature(1, Id));
    TestFalse(TEXT("Unrelated mesh must exist before assignment"), Board.SetMiniature(1, FGuid::NewGuid()));
    TestEqual(TEXT("Rejected assignment leaves the original asset"), Board.Tokens[0].MiniatureId, Id);
    TestTrue(TEXT("DM can restore the built-in miniature"), Board.SetMiniature(2, FGuid()));

    const FString Save = Board.ToJson();
    TestFalse(TEXT("Session JSON excludes source file path"), Save.Contains(SourcePath));
    FBoardModel Restored;
    if (!TestTrue(TEXT("Session restores a miniature reference"), Restored.LoadJson(Save))) return false;
    TestEqual(TEXT("Restored token links to the same local mesh"), Restored.Tokens[0].MiniatureId, Id);
    TestTrue(TEXT("Restored mesh resolves"), Restored.ResolveMiniature(Id).IsValid());
    FString Invalid = Save.Replace(*Id.ToString(EGuidFormats::Digits), TEXT("../external.obj"));
    TestFalse(TEXT("Session rejects a path masquerading as an asset ID"), Restored.LoadJson(Invalid));
    TestEqual(TEXT("Rejected session leaves the miniature attached"), Restored.Tokens[0].MiniatureId, Id);

    FTabletopSession Session(Restored);
    FTabletopPlayerSnapshot Visible;
    if (!TestTrue(TEXT("Guest projection builds while the source token is visible"), Session.BuildSnapshot(1, Visible))) return false;
    TestTrue(TEXT("Visible token includes its miniature geometry"), Visible.Miniatures.Contains(Id));
    Restored.Tokens[0].bHidden = true;
    Restored.Touch();
    FTabletopPlayerSnapshot Hidden;
    if (!TestTrue(TEXT("Guest projection builds when the source token is hidden"), Session.BuildSnapshot(1, Hidden))) return false;
    TestFalse(TEXT("Invisible token geometry is excluded from the snapshot"), Hidden.Miniatures.Contains(Id));
    return true;
}
#endif
