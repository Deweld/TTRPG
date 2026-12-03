#include "TabletopModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using namespace TTRPG::Tabletop;

namespace
{
FBoardModel SpatialBoard()
{
    FBoardModel Board;
    Board.Map().Presentation = EMapPresentation::Spatial;
    const FIntPoint Landing = Board.Tokens[1].Cell;
    Board.Map().SpatialCells.Add(FIntVector(Landing.X, Landing.Y, 0), FSpatialCell{ESpatialTile::Stairs});
    Board.Map().SpatialCells.Add(FIntVector(Landing.X, Landing.Y, 1), FSpatialCell{ESpatialTile::Floor,
        {ETerrainSurface::Wood, ETerrainPiece::Arch, ETerrainTint::Natural, ETerrainTint::Gold, 1}});
    Board.Map().SpatialCells.Add(FIntVector(8, 12, 2), FSpatialCell{ESpatialTile::Wall});
    Board.Map().SpatialCells.Add(FIntVector(10, 12, 2), FSpatialCell{ESpatialTile::Empty,
        {ETerrainSurface::None, ETerrainPiece::Boulder}});

    Board.Tokens[0].Level = 2;
    Board.Tokens[0].Travel = ETokenTravel::Flying;
    Board.Tokens[1].Level = 1;
    Board.Tokens[2].Cell = Board.Tokens[4].Cell;
    Board.Tokens[2].Level = 3;
    Board.Tokens[2].Travel = ETokenTravel::Floating;
    return Board;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialSaveTest, "TTRPG.Tabletop.Spatial.SessionPersistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSpatialSaveTest::RunTest(const FString&)
{
    const FBoardModel Source = SpatialBoard();
    const FString Json = Source.ToJson();
    FBoardModel Loaded;
    if (!TestTrue(TEXT("Load a spatial session"), Loaded.LoadJson(Json))) return false;
    TestTrue(TEXT("3D setting and elevated layout restored"), Loaded.Map().Presentation == EMapPresentation::Spatial
        && Loaded.Map().SpatialCells.OrderIndependentCompareEqual(Source.Map().SpatialCells));
    TestTrue(TEXT("Second map remains tactical"), Loaded.FindMap(2)->Presentation == EMapPresentation::Tactical);
    TestTrue(TEXT("Flying token altitude restored"), Loaded.Tokens[0].Travel == ETokenTravel::Flying
        && Loaded.Tokens[0].Space() == Source.Tokens[0].Space());
    TestTrue(TEXT("Grounded token on an elevated floor restored"), Loaded.Tokens[1].Travel == ETokenTravel::Grounded
        && Loaded.Tokens[1].Space() == Source.Tokens[1].Space());
    TestTrue(TEXT("Floating token can share horizontal coordinates with a ground piece"), Loaded.Tokens[2].Travel == ETokenTravel::Floating
        && Loaded.Tokens[2].Level == 3 && Loaded.Tokens[2].Cell == Loaded.Tokens[4].Cell && Loaded.Tokens[4].Level == 0);

    const FString Before = Loaded.ToJson();
    const uint64 Revision = Loaded.Revision;
    auto Reject = [&](const TCHAR* Description, const FString& Invalid)
    {
        TestFalse(Description, Loaded.LoadJson(Invalid));
        TestEqual(TEXT("Invalid spatial save preserves the session"), Loaded.ToJson(), Before);
        TestEqual(TEXT("Invalid spatial save preserves board revision"), Loaded.Revision, Revision);
    };

    FBoardModel Invalid = Source;
    Invalid.Tokens[2].Level = 0;
    Reject(TEXT("Tokens cannot occupy identical 3D coordinates"), Invalid.ToJson());
    Invalid = Source;
    Invalid.Tokens[0].Travel = ETokenTravel::Grounded;
    Reject(TEXT("Grounded tokens need a floor"), Invalid.ToJson());
    Invalid = Source;
    Invalid.Tokens[0].Cell = FIntPoint(8, 12);
    Reject(TEXT("Flying tokens cannot occupy walls"), Invalid.ToJson());
    Invalid = Source;
    Invalid.Tokens[0].Level = FMapData::MaxLevel + 1;
    Reject(TEXT("Token altitude must fit the map limits"), Invalid.ToJson());
    Invalid = Source;
    Invalid.Map().Presentation = EMapPresentation::Diorama;
    Reject(TEXT("Spatial layout requires the 3D setting"), Invalid.ToJson());
    Invalid = Source;
    Invalid.Map().SpatialCells.Add(FIntVector(0, 0, 0), FSpatialCell{ESpatialTile::Wall});
    Reject(TEXT("Ground blocking continues to use the legacy wall layer"), Invalid.ToJson());

    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("Read spatial fixture JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root))) return false;
    Root->GetArrayField(TEXT("tokens"))[0]->AsObject()->SetStringField(TEXT("travel"), TEXT("1"));
    FString StringTravel;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&StringTravel));
    Reject(TEXT("Travel requires a numeric enum"), StringTravel);

    Root->GetArrayField(TEXT("tokens"))[0]->AsObject()->SetNumberField(TEXT("travel"), int32(ETokenTravel::Flying));
    const auto& Map = Root->GetArrayField(TEXT("maps"))[0]->AsObject();
    auto Spatial = Map->GetArrayField(TEXT("spatial"));
    const auto Duplicate = Spatial[0];
    Spatial.Add(Duplicate);
    Map->SetArrayField(TEXT("spatial"), MoveTemp(Spatial));
    FString DuplicateCell;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&DuplicateCell));
    Reject(TEXT("A spatial layout cannot contain the same cell twice"), DuplicateCell);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialPackageTest, "TTRPG.Tabletop.Spatial.PortableMap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSpatialPackageTest::RunTest(const FString&)
{
    const FBoardModel Source = SpatialBoard();
    const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-spatial-"), TEXT(".json"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*Path, false); };
    FString Error;
    if (!TestTrue(TEXT("Export a spatial map"), Source.SaveMapPackage(Source.ActiveMapId, Path, Error))) return false;
    FBoardModel Loaded;
    const int32 ImportedId = Loaded.LoadMapPackage(Path, Error);
    if (!TestTrue(TEXT("Import the package as a new map"), ImportedId != INDEX_NONE && Loaded.ActiveMapId == ImportedId)) return false;
    TestTrue(TEXT("Package preserves the 3D setting and every level"), Loaded.Map().Presentation == EMapPresentation::Spatial
        && Loaded.Map().SpatialCells.OrderIndependentCompareEqual(Source.Map().SpatialCells));
    const FToken* Sentinel = Loaded.Tokens.FindByPredicate([ImportedId](const FToken& Token)
        { return Token.MapId == ImportedId && Token.Name == TEXT("Sentinel"); });
    const FToken* Crate = Loaded.Tokens.FindByPredicate([ImportedId](const FToken& Token)
        { return Token.MapId == ImportedId && Token.Name == TEXT("Supply crate"); });
    TestTrue(TEXT("Floating and grounded unowned pieces retain their distinct elevations"), Sentinel && Crate
        && Sentinel->OwnerId == 0 && Sentinel->Space() == Source.Tokens[2].Space()
        && Sentinel->Travel == ETokenTravel::Floating && Crate->Space() == Source.Tokens[4].Space());
    TestFalse(TEXT("Player flying token is excluded from a map package"), Loaded.Tokens.ContainsByPredicate([ImportedId](const FToken& Token)
        { return Token.MapId == ImportedId && Token.Name == TEXT("Mira"); }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialPackageLimitTest, "TTRPG.Tabletop.Spatial.PortableMapAtTileLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopSpatialPackageLimitTest::RunTest(const FString&)
{
    FBoardModel Source;
    Source.Map().Presentation = EMapPresentation::Spatial;
    Source.Map().Width = 64;
    Source.Map().Height = 64;
    for (int32 Index = 0; Index < FMapData::MaxSpatialTiles; ++Index)
    {
        const int32 Level = Index / (64 * 64) + 1;
        Source.Map().SpatialCells.Add(FIntVector(Index % 64, Index / 64 % 64, Level), FSpatialCell{ESpatialTile::Floor});
    }

    const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-spatial-limit-"), TEXT(".json"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*Path, false); };
    FString Error;
    if (!TestTrue(TEXT("Export the full spatial tile budget"), Source.SaveMapPackage(Source.ActiveMapId, Path, Error))) return false;
    FBoardModel Loaded;
    if (!TestTrue(TEXT("Import a package with the full spatial tile budget"), Loaded.LoadMapPackage(Path, Error) != INDEX_NONE)) return false;
    TestEqual(TEXT("Every cell is imported"), Loaded.Map().SpatialCells.Num(), FMapData::MaxSpatialTiles);
    return true;
}
#endif
