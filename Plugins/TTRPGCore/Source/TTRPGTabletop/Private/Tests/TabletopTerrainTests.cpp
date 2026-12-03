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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopTerrainEditingTest, "TTRPG.Tabletop.Terrain.BrushAndUndo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopTerrainEditingTest::RunTest(const FString&)
{
    FBoardModel Board;
    if (!TestTrue(TEXT("Create a hex map"), Board.AddMap(TEXT("Terrain test"), 8, 8, EGrid::Hex) != INDEX_NONE)) return false;

    FTerrainBrush Grass;
    Grass.Surface = ETerrainSurface::Grass;
    Grass.Tint = ETerrainTint::Moss;
    TSet<FIntPoint> Rectangle;
    Board.CollectTerrainRectangle({3, 2}, {1, 1}, Grass, Rectangle);
    TestEqual(TEXT("Rectangle uses inclusive columns and rows"), Rectangle.Num(), 6);
    TestTrue(TEXT("Paint footprint in one edit"), Board.PaintTerrain(Rectangle, Grass));

    FTerrainBrush Tree;
    Tree.Layer = ETerrainLayer::Piece;
    Tree.Piece = ETerrainPiece::Tree;
    Tree.Tint = ETerrainTint::Gold;
    Tree.Rotation = 2;
    const FIntPoint Cell(2, 1);
    TSet<FIntPoint> Stroke;
    Board.CollectTerrainStroke(Cell, {4, 1}, Tree, Stroke);
    TestTrue(TEXT("Brush follows every crossed hex"), Stroke.Contains(Cell) && Stroke.Contains({3, 1}) && Stroke.Contains({4, 1}));
    TestTrue(TEXT("Stamp the piece layer"), Board.PaintTerrain(Stroke, Tree));
    const FTerrainCell Both{ETerrainSurface::Grass, ETerrainPiece::Tree, ETerrainTint::Moss, ETerrainTint::Gold, 2};
    TestTrue(TEXT("Stacked layers preserve distinct color and rotation"), Board.Map().Terrain.FindRef(Cell) == Both);
    TestTrue(TEXT("Decorative terrain keeps its cell available"), Board.IsAvailable(Cell));

    TestTrue(TEXT("Blocking wall remains an independent edit"), Board.PaintWall(Cell, true));
    TestFalse(TEXT("Wall still blocks occupancy"), Board.IsAvailable(Cell));
    TestTrue(TEXT("Undo wall"), Board.UndoLayout());
    TestTrue(TEXT("Undoing wall preserves both decorative layers"), Board.Map().Terrain.FindRef(Cell) == Both && Board.IsAvailable(Cell));
    TestTrue(TEXT("Undo piece stroke"), Board.UndoLayout());
    TestTrue(TEXT("Undoing the piece stroke retains the surface on all painted cells"), Board.Map().Terrain.Num() == 6
        && Board.Map().Terrain.FindRef(Cell).Piece == ETerrainPiece::None);
    TestTrue(TEXT("Redo piece stroke"), Board.RedoLayout());
    TestTrue(TEXT("Redo restores piece colors"), Board.Map().Terrain.FindRef(Cell) == Both);

    Tree.Piece = ETerrainPiece::None;
    TestTrue(TEXT("Erase only the piece"), Board.PaintTerrain({Cell}, Tree));
    TestTrue(TEXT("Erasing a piece keeps its floor and clears its variant"), Board.Map().Terrain.FindRef(Cell).Surface == ETerrainSurface::Grass
        && Board.Map().Terrain.FindRef(Cell).Piece == ETerrainPiece::None && Board.Map().Terrain.FindRef(Cell).Rotation == 0
        && Board.Map().Terrain.FindRef(Cell).PieceTint == ETerrainTint::Natural);
    TestFalse(TEXT("A new edit clears redo"), Board.CanRedoLayout());
    TestFalse(TEXT("Invalid bounds reject the entire batch"), Board.PaintTerrain({{0, 0}, {8, 8}}, Grass));
    TestFalse(TEXT("Invalid batch did not apply to its valid cell"), Board.Map().Terrain.Contains({0, 0}));
    TestTrue(TEXT("Paint terrain at edge"), Board.PaintTerrain({{7, 7}}, Grass));
    TestFalse(TEXT("Map resize cannot discard decorated cells"), Board.ResizeMap(7, 8));

    const int32 CopyId = Board.DuplicateMap(Board.ActiveMapId);
    TestTrue(TEXT("Duplicate includes terrain without history"), CopyId != INDEX_NONE && Board.Map().Terrain.Contains({7, 7}) && !Board.CanUndoLayout());
    Board.SetRole(ERole::Player);
    TestFalse(TEXT("Player cannot edit terrain"), Board.PaintTerrain({Cell}, Grass));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopTerrainPersistenceTest, "TTRPG.Tabletop.Terrain.SessionAndPackage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopTerrainPersistenceTest::RunTest(const FString&)
{
    FBoardModel Source;
    Source.Map().Terrain.Add({2, 3}, {ETerrainSurface::Water, ETerrainPiece::Arch, ETerrainTint::Azure, ETerrainTint::Violet, 3});
    const FString Json = Source.ToJson();
    FBoardModel Reloaded;
    if (!TestTrue(TEXT("Open save with terrain"), Reloaded.LoadJson(Json))) return false;
    TestTrue(TEXT("Save preserves both layers"), Reloaded.Map().Terrain.FindRef({2, 3}) == Source.Map().Terrain.FindRef({2, 3}));

    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("Read save fixture"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root))) return false;
    const auto& TerrainMap = Root->GetArrayField(TEXT("maps"))[0]->AsObject();
    const auto Row = TerrainMap->GetArrayField(TEXT("terrain"))[0];
    TerrainMap->SetArrayField(TEXT("terrain"), {Row, Row});
    FString DuplicateJson;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&DuplicateJson));
    TestFalse(TEXT("Reject duplicate terrain positions"), Reloaded.LoadJson(DuplicateJson));
    TestTrue(TEXT("Rejected save left live data intact"), Reloaded.Map().Terrain.Contains({2, 3}));

    FBoardModel Legacy;
    const FString LegacyJson = Legacy.ToJson();
    TestTrue(TEXT("Save without terrain is still readable"), Reloaded.LoadJson(LegacyJson));
    TestTrue(TEXT("Legacy layout defaults to no decorative overrides"), Reloaded.Map().Terrain.IsEmpty());

    const int32 DenseId = Source.AddMap(TEXT("Dense terrain"), 64, 64, EGrid::Square);
    if (!TestTrue(TEXT("Create the maximum grid"), DenseId != INDEX_NONE)) return false;
    FTerrainBrush Brush;
    Brush.Surface = ETerrainSurface::Wood;
    Brush.Tint = ETerrainTint::Ember;
    TSet<FIntPoint> DenseCells;
    Source.CollectTerrainRectangle({0, 0}, {63, 63}, Brush, DenseCells);
    TestTrue(TEXT("Paint every cell"), Source.PaintTerrain(DenseCells, Brush));
    TestTrue(TEXT("Paint walls across the dense fixture to exercise the package parser budget"), Source.PaintWalls(DenseCells, true));

    const FString Package = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-terrain-test-"), TEXT(".json"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*Package, false); };
    FString Error;
    if (!TestTrue(TEXT("Export dense terrain package"), Source.SaveMapPackage(DenseId, Package, Error))) return false;
    if (!TestTrue(TEXT("Import dense terrain package"), Reloaded.LoadMapPackage(Package, Error) != INDEX_NONE)) return false;
    TestEqual(TEXT("Every decorated cell survived exchange"), Reloaded.Map().Terrain.Num(), 4096);
    TestEqual(TEXT("Overlapping walls survived exchange"), Reloaded.Map().Walls.Num(), 4096);
    TestTrue(TEXT("Map package preserves terrain colors"), Reloaded.Map().Terrain.FindRef({63, 63}).SurfaceTint == ETerrainTint::Ember);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopTerrainStartersTest,"TTRPG.Tabletop.Terrain.StarterMaps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopTerrainStartersTest::RunTest(const FString&)
{
    FBoardModel Board;
    const int32 River=Board.AddTerrainStarter(ETerrainStarter::RiverCrossing);
    if(!TestTrue(TEXT("A new starter opens in the map editor"),River!=INDEX_NONE)) return false;
    const FTerrainCell Bridge=Board.Map().Terrain.FindRef({9,7});
    TestTrue(TEXT("The bridge layers planks over water"),Bridge.Surface==ETerrainSurface::Water && Bridge.Piece==ETerrainPiece::Platform);
    TestTrue(TEXT("The starter selects Diorama"),Board.Map().Presentation==EMapPresentation::Diorama);

    const int32 Hall=Board.AddTerrainStarter(ETerrainStarter::RuinedHall);
    if(!TestTrue(TEXT("The second starter is an independent map"),Hall!=INDEX_NONE && Hall!=River)) return false;
    TestTrue(TEXT("The hall combines terrain, arch and sight-blocking walls"),Board.Map().Terrain.FindRef({9,11}).Piece==ETerrainPiece::Arch
        && Board.Map().Terrain.FindRef({9,2}).Surface==ETerrainSurface::Lava && Board.Map().Walls.Contains({1,2}));

    const int32 Sky=Board.AddTerrainStarter(ETerrainStarter::Skybridge);
    if(!TestTrue(TEXT("Skybridge is an independent 3D map"),Sky!=INDEX_NONE && Sky!=River && Sky!=Hall)) return false;
    FToken Hiker;
    Hiker.MapId=Sky;
    Hiker.Cell={6,7};
    TestTrue(TEXT("Stairs reach the raised bridge"),Board.Map().Presentation==EMapPresentation::Spatial
        && Board.SpatialPathDistance(Hiker,{10,7,2})>0.f);
    FToken Flyer=Hiker;
    Flyer.Cell={9,6};
    Flyer.Level=1;
    Flyer.Travel=ETokenTravel::Flying;
    TestEqual(TEXT("A token can fly below the bridge"),Board.SpatialPathDistance(Flyer,{11,6,1}),2.f*Board.Map().UnitsPerCell);

    FBoardModel Reloaded;
    TestTrue(TEXT("Starter maps survive save and reload"),Reloaded.LoadJson(Board.ToJson()));
    TestNotNull(TEXT("The river map is retained"),Reloaded.FindMap(River));
    TestNotNull(TEXT("The hall map is retained"),Reloaded.FindMap(Hall));
    TestNotNull(TEXT("The spatial map is retained"),Reloaded.FindMap(Sky));
    TestTrue(TEXT("The original map has not been painted"),Reloaded.FindMap(1)->Terrain.IsEmpty());
    return true;
}
#endif
