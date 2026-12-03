#include "TabletopModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "TabletopFiles.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using namespace TTRPG::Tabletop;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopMapPackageRoundTripTest, "TTRPG.Tabletop.MapPackage.PortableRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopMapPackageRoundTripTest::RunTest(const FString&)
{
    FBoardModel Source;
    Source.Map().Name = TEXT("Caf\u00E9 Bridge");
    Source.Map().Grid = EGrid::Hex;
    Source.Map().Presentation = EMapPresentation::Diorama;
    Source.Map().UnitsPerCell = 10;
    Source.Map().ImageScale = 2;
    Source.Map().ImageY = 1.5f;
    Source.Map().bVision = true;
    Source.Map().bDarkness = true;
    Source.Map().Links.Add({TEXT("Private encounter reference"), TEXT("https://example.com/private"), false});
    Source.Tokens[2].Sheet.Notes = TEXT("Private encounter notes");
    Source.Tokens[2].Conditions.Add(TEXT("Campaign condition"));
    Source.Tokens[2].Facing = 90;
    FTabletopScript Script;
    Script.Source = TEXT("log('private script')");
    Script.Event = TEXT("move");
    Source.Scripts.Add(Script);
    Source.ToggleCombat();

    FImage Art(2, 2, ERawImageFormat::BGRA8);
    for (FColor& Pixel : Art.AsBGRA8()) Pixel = FColor::Purple;
    TArray64<uint8> Png;
    auto& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    if (!TestTrue(TEXT("Create test PNG"), Images.CompressImage(Png, EImageFormat::PNG, Art))) return false;
    TArray<uint8> Bytes(Png.GetData(), int32(Png.Num()));
    if (!TestTrue(TEXT("Store source PNG"), StoreTabletopBackground(Bytes, EImageFormat::PNG, Source.Map().ImagePath))) return false;

    const FString Package = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-package-test-"), TEXT(".json"));
    FString ImportedImage;
    ON_SCOPE_EXIT
    {
        IFileManager::Get().Delete(*Package, false);
        IFileManager::Get().Delete(*ManagedBackgroundPath(Source.Map().ImagePath), false);
        if (!ImportedImage.IsEmpty()) IFileManager::Get().Delete(*ManagedBackgroundPath(ImportedImage), false);
    };

    FString Error;
    if (!TestTrue(TEXT("Export the current map"), Source.SaveMapPackage(Source.ActiveMapId, Package, Error))) return false;
    TestTrue(TEXT("Successful export clears the error"), Error.IsEmpty());
    TestFalse(TEXT("Export does not overwrite an existing file"), Source.SaveMapPackage(Source.ActiveMapId, Package, Error));

    FString Json;
    if (!TestTrue(TEXT("Read exported package"), FFileHelper::LoadFileToString(Json, *Package))) return false;
    TSharedPtr<FJsonObject> PackageObject;
    if (!TestTrue(TEXT("Package is valid JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), PackageObject))) return false;
    for (const TCHAR* PrivateText : {TEXT("Mira"), TEXT("Rowan"), TEXT("Lookout"), TEXT("Private encounter notes"),
        TEXT("Campaign condition"), TEXT("private script"), TEXT("Private encounter reference"), TEXT("\"turnOrder\""),
        *Source.Map().ImagePath})
        TestFalse(FString::Printf(TEXT("Package excludes %s"), PrivateText), Json.Contains(PrivateText));
    TestEqual(TEXT("Only three unowned, non-hidden pieces exported"), PackageObject->GetArrayField(TEXT("pieces")).Num(), 3);

    FBoardModel Receiver;
    int32 EventCount = 0;
    Receiver.OnEvent = [&EventCount](const FString&, int32) { ++EventCount; };
    const int32 ExistingMapCount = Receiver.Maps.Num();
    const int32 ExistingTokenCount = Receiver.Tokens.Num();
    const int32 ImportedId = Receiver.LoadMapPackage(Package, Error);
    if (!TestTrue(TEXT("Import succeeds and selects a fresh map"), ImportedId > 2 && Receiver.ActiveMapId == ImportedId)) return false;
    ImportedImage = Receiver.Map().ImagePath;
    TestEqual(TEXT("One map appended"), Receiver.Maps.Num(), ExistingMapCount + 1);
    TestEqual(TEXT("Three pieces appended"), Receiver.Tokens.Num(), ExistingTokenCount + 3);
    TestEqual(TEXT("Existing player assignment preserved"), Receiver.Players[0].MapId, 1);
    TestEqual(TEXT("UTF-8 map name restored"), Receiver.Map().Name, Source.Map().Name);
    TestTrue(TEXT("Hex layout and distance scale restored"), Receiver.Map().Grid == EGrid::Hex && Receiver.Map().UnitsPerCell == 10);
    TestTrue(TEXT("Diorama presentation restored"), Receiver.Map().Presentation == EMapPresentation::Diorama);
    TestTrue(TEXT("Walls and lights retained"), Receiver.Map().Walls.Num() == Source.Map().Walls.Num()
        && Receiver.Map().Walls.Contains(FIntPoint(1, 1)) && Receiver.Map().Lights.Num() == Source.Map().Lights.Num());
    TestTrue(TEXT("Vision settings restored"), Receiver.Map().bVision && Receiver.Map().bDarkness);
    TestTrue(TEXT("Background transform restored"), Receiver.Map().ImageScale == 2 && Receiver.Map().ImageY == 1.5f);
    TestTrue(TEXT("Import gives the background an independent managed filename"), !ImportedImage.IsEmpty() && ImportedImage != Source.Map().ImagePath);
    TArray<uint8> ImportedBytes;
    TestTrue(TEXT("Imported PNG matches original bytes"), ReadTabletopFile(ManagedBackgroundPath(ImportedImage), MaxBackgroundBytes, ImportedBytes) && ImportedBytes == Bytes);
    TestTrue(TEXT("New map begins without combat or references"), !Receiver.Map().bCombat && Receiver.Map().TurnOrder.IsEmpty() && Receiver.Map().Links.IsEmpty());
    const FToken* ImportedSentinel = Receiver.TokenAt(Source.Tokens[2].Cell);
    TestTrue(TEXT("Piece retains name and facing and receives a fresh id"), ImportedSentinel && ImportedSentinel->Id > ExistingTokenCount
        && ImportedSentinel->Name == Source.Tokens[2].Name && ImportedSentinel->Facing == 90 && ImportedSentinel->OwnerId == 0);
    TestTrue(TEXT("No scripts loaded or dispatched"), Receiver.Scripts.IsEmpty() && EventCount == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopMapPackageRejectionTest, "TTRPG.Tabletop.MapPackage.RejectsInvalidPackages",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTabletopMapPackageRejectionTest::RunTest(const FString&)
{
    const FString GoodPath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-good-package-"), TEXT(".json"));
    const FString BadPath = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("tabletop-bad-package-"), TEXT(".json"));
    ON_SCOPE_EXIT
    {
        IFileManager::Get().Delete(*GoodPath, false);
        IFileManager::Get().Delete(*BadPath, false);
    };

    FBoardModel Receiver;
    FString Error;
    if (!TestTrue(TEXT("Create valid map fixture"), Receiver.SaveMapPackage(1, GoodPath, Error))) return false;
    FString ValidJson;
    if (!TestTrue(TEXT("Read fixture"), FFileHelper::LoadFileToString(ValidJson, *GoodPath))) return false;
    FBoardModel Player;
    Player.EnterSession(ERole::Player);
    TestFalse(TEXT("Player cannot export map"), Player.SaveMapPackage(1, BadPath, Error));
    TestEqual(TEXT("Player cannot import map"), Player.LoadMapPackage(GoodPath, Error), INDEX_NONE);
    Receiver.SetWorkspace(EWorkspace::Gameplay);
    TestEqual(TEXT("Locked gameplay cannot import map"), Receiver.LoadMapPackage(GoodPath, Error), INDEX_NONE);
    Receiver.SetWorkspace(EWorkspace::MapEditor);

    const FString Original = Receiver.ToJson();
    const uint64 OriginalRevision = Receiver.Revision;
    auto Reject = [&](const TCHAR* Description, const FString& InvalidJson)
    {
        if (!TestTrue(TEXT("Write invalid package fixture"), FFileHelper::SaveStringToFile(InvalidJson, *BadPath))) return;
        TestEqual(Description, Receiver.LoadMapPackage(BadPath, Error), INDEX_NONE);
        TestFalse(TEXT("Rejected import includes a reason"), Error.IsEmpty());
        TestEqual(TEXT("Rejected import preserves campaign data"), Receiver.ToJson(), Original);
        TestEqual(TEXT("Rejected import preserves current board revision"), Receiver.Revision, OriginalRevision);
    };
    Reject(TEXT("Session save cannot be imported as a map"), Original);
    Reject(TEXT("Unsupported version rejected"), ValidJson.Replace(TEXT("\"version\":1"), TEXT("\"version\":2")));
    Reject(TEXT("Repeated version rejected"), ValidJson.Replace(TEXT("\"version\":1"), TEXT("\"version\":1,\"VERSION\":1")));
    Reject(TEXT("Out-of-range presentation rejected"), ValidJson.Replace(TEXT("\"presentation\":0"), TEXT("\"presentation\":3")));
    Reject(TEXT("String presentation rejected"), ValidJson.Replace(TEXT("\"presentation\":0"), TEXT("\"presentation\":\"1\"")));
    Reject(TEXT("Malformed embedded image rejected"), ValidJson.LeftChop(1) + TEXT(",\"background\":\"AAAA\"}"));

    TSharedPtr<FJsonObject> Object;
    if (!TestTrue(TEXT("Parse valid package fixture"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ValidJson), Object))) return false;
    Object->GetObjectField(TEXT("layout"))->RemoveField(TEXT("presentation"));
    FString LegacyPackage;
    FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&LegacyPackage));
    auto Pieces = Object->GetArrayField(TEXT("pieces"));
    if (!TestFalse(TEXT("Package fixture contains pieces"), Pieces.IsEmpty())) return false;
    const TSharedPtr<FJsonValue> Duplicate = Pieces[0];
    Pieces.Add(Duplicate);
    Object->SetArrayField(TEXT("pieces"), MoveTemp(Pieces));
    FString DuplicatePiece;
    FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&DuplicatePiece));
    Reject(TEXT("Overlapping pieces rejected"), DuplicatePiece);
    TestTrue(TEXT("Valid package without art still imports"), Receiver.LoadMapPackage(GoodPath, Error) != INDEX_NONE);
    if (!TestTrue(TEXT("Write legacy package fixture"), FFileHelper::SaveStringToFile(LegacyPackage, *BadPath))) return false;
    TestTrue(TEXT("A legacy map package defaults to the tactical presentation"), Receiver.LoadMapPackage(BadPath, Error) != INDEX_NONE
        && Receiver.Map().Presentation == EMapPresentation::Tactical);
    return true;
}
#endif
