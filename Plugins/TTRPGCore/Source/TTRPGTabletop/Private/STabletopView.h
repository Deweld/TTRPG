#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "TabletopModel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Texture2D.h"

class SVerticalBox;
class ATabletopPlayerController;
namespace TTRPG::Tabletop { class FTabletopBoardProjection; }

DECLARE_DELEGATE_TwoParams(FOnTabletopMove, int32, FIntVector);

class STabletopMap : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(STabletopMap) {}
        SLATE_ARGUMENT(TSharedPtr<TTRPG::Tabletop::FBoardModel>, Model)
        SLATE_EVENT(FOnTabletopMove, OnMove)
        SLATE_EVENT(FOnTabletopMove, OnForcedMove)
        SLATE_EVENT(FSimpleDelegate, OnChanged)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args);
    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(640, 480); }
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32, const FWidgetStyle&, bool) const override;
    virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseMove(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override;
    virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override;
    virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent&) override;
    void ResetView();
    int32 ZoomPercent() const { return FMath::RoundToInt(Zoom * 100); }
    bool LoadBackground();
    bool ImportBackground(const FString& Path);
    bool IsSpatialMap() const;
    int32 FocusLevel() const { return IsSpatialMap() ? SpatialLevel : 0; }
    void SetFocusLevel(int32 Level);
    void OrbitBy(double YawDelta, double PitchDelta);
    bool bCutAbove = false;
    TTRPG::Tabletop::ESpatialTile SpatialBrush = TTRPG::Tabletop::ESpatialTile::Floor;
    float LightRange = 30;
    TTRPG::Tabletop::FTerrainBrush TerrainBrush;
private:
    FOnTabletopMove MoveRequested;
    FOnTabletopMove ForcedMoveRequested;
    TTRPG::Tabletop::FTabletopBoardProjection BoardProjection(const FGeometry&) const;
    FIntPoint CellAt(const FGeometry&, FVector2D Local) const;
    FIntPoint CellAtLevel(const FGeometry&, FVector2D Local, int32 Level) const;
    const TTRPG::Tabletop::FToken* PickToken(const FGeometry&, FVector2D Local, FIntPoint Cell) const;
    void ApplyTool(FIntPoint Cell);
    bool HasActiveLayoutGesture() const;
    bool IsSpatialGesture() const;
    void UpdateLayoutPreview(FIntPoint Cell);
    void ClearPointerGesture();
    void RequestTokenMove(int32 Id, FIntVector Destination);
    int32 PaintSpatialBoard(const FGeometry&, FSlateWindowElementList&, int32 Layer) const;
    TSharedPtr<TTRPG::Tabletop::FBoardModel> Model;
    FSimpleDelegate Changed;
    FVector2D Pan = FVector2D::ZeroVector;
    FVector2D LastPointer;
    FVector2D PressPointer;
    FIntPoint Hover{-1, -1};
    FIntPoint BrushAnchor{-1, -1};
    FIntPoint LastBrush{-1, -1};
    TSet<FIntPoint> LayoutPreview;
    TSet<FIntVector> SpatialPreview;
    TTRPG::Tabletop::FTerrainBrush LayoutTerrainBrush;
    TTRPG::Tabletop::ESpatialTile LayoutSpatialBrush = TTRPG::Tabletop::ESpatialTile::Floor;
    TTRPG::Tabletop::ETool LayoutGestureTool = TTRPG::Tabletop::ETool::Select;
    int32 LayoutGestureMapId = INDEX_NONE;
    int32 DragId = INDEX_NONE;
    int32 DragLevel = 0;
    int32 SpatialLevel = 0;
    int32 LayoutLevel = 0;
    double OrbitYaw = 25.;
    double OrbitPitch = 46.;
    bool bOrbiting = false;
    float Zoom = 1.f;
    FKey CaptureButton;
    TStrongObjectPtr<UTexture2D> BackgroundTexture;
    FSlateBrush BackgroundBrush;
};

class STabletopView : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(STabletopView) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ATabletopPlayerController>, Controller)
        SLATE_ARGUMENT(TSharedPtr<TTRPG::Tabletop::FBoardModel>, Board)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args);
    virtual bool SupportsKeyboardFocus() const override { return true; }
private:
    virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent&) override;
    bool IsFriendClient() const;
    bool IsFriendHost() const;
    void MoveToken(int32 TokenId, FIntVector Position);
    void RequestForcedMove(int32 TokenId, FIntVector Position);
    void MoveSelectedAltitude(int32 Delta, bool bLand = false);
    TSharedRef<SWidget> SpatialControlBar();
    TSharedRef<SWidget> SpatialToolsPanel();
    TSharedRef<SWidget> TokenTravelPanel();
    void RunMacro(int32 ScriptId);
    void RollDice(int32 Sides);
    void RenameSelected(const FString& Name);
    void SetSelectedHP(int32 HP);
    void SetSelectedNotes(const FString& Notes);
    TSharedRef<SWidget> FriendsPanel();
    TSharedRef<SWidget> PlayBar();
    TSharedRef<SWidget> Label(const FString& Text, int32 Size = 11) const;
    TSharedRef<SWidget> Action(const FString& Text, TFunction<void()> Callback, bool Compact = false);
    TSharedRef<SWidget> Tool(const FString& Text, TTRPG::Tabletop::ETool ToolId);
    void RefreshRoster();
    void SwitchRole(TTRPG::Tabletop::ERole Role);
    void SaveMap();
    void LoadMap();
    void Refresh();
    void ChangeMap(int32 Id);
    TSharedRef<SWidget> Number(const FString& Name, TFunction<float()> Get, TFunction<void(float)> Set, float Min, float Max, TFunction<bool()> Enabled = {}, bool CommitOnly = false);
    TSharedRef<SWidget> Check(const FString& Name, TFunction<bool()> Get, TFunction<void(bool)> Set, TFunction<bool()> Enabled = {});
    TSharedRef<SWidget> Field(const FString& Name, TFunction<FString()> Get, TFunction<void(FString)> Set, TFunction<bool()> Enabled = {});
    TSharedRef<SWidget> PresentationPicker(TFunction<TTRPG::Tabletop::EMapPresentation()> Get, TFunction<void(TTRPG::Tabletop::EMapPresentation)> Set);
    TSharedRef<SWidget> MapsPanel();
    TSharedRef<SWidget> ToolsPanel();
    TSharedRef<SWidget> TerrainPanel();
    TSharedRef<SWidget> MiniaturePanel();
    void ChooseTerrainBrush();
    TSharedRef<SWidget> SettingsPanel();
    TSharedRef<SWidget> SheetPanel();
    TSharedRef<SWidget> VisionPanel();
    TSharedRef<SWidget> CombatPanel();
    TSharedRef<SWidget> EntryPanel();
    TSharedRef<SWidget> GameplayPanel();
    TSharedRef<SWidget> TokenPanel();
    TSharedRef<SWidget> StatusPanel();
    TSharedRef<SWidget> LightingPanel();
    TSharedRef<SWidget> ScriptPanel();
    TSharedRef<SWidget> ScriptLibrary();
    TSharedRef<SWidget> ScriptHelp();
    TSharedRef<SWidget> LiveText(TFunction<FString()> Get, int32 Size = 11);
    TSharedRef<SWidget> Guard(TSharedRef<SWidget> Content, TFunction<bool()> Enabled);
    void Enter(TTRPG::Tabletop::ERole Role, int32 PlayerId = 1);
    void Workspace(TTRPG::Tabletop::EWorkspace Value);
    void RefreshActions();
    void NewScript();
    void SaveScriptDraft(bool Run);
    virtual void Tick(const FGeometry&, double, float) override;
    TSharedPtr<SVerticalBox> MacroList;
    TSharedPtr<SVerticalBox> ScriptList;
    TSharedPtr<SVerticalBox> ApprovalList;
    TSharedPtr<SVerticalBox> LinkList;
    TSharedPtr<class SHorizontalBox> QuickMacros;
    TArray<int32> QuickMacroIds;
    uint64 SeenRevision = MAX_uint64;
    int32 DeleteMapId = INDEX_NONE;
    bool bDeleteScript = false;
    FString AttributeName = TEXT("mana");
    float AttributeValue = 10;
    FString ConditionName = TEXT("Prone");
    FString BarName = TEXT("Mana");
    FString BarValue = TEXT("mana");
    FString BarMaximum = TEXT("maxMana");
    FString LinkName;
    FString LinkUrl = TEXT("https://");
    bool bLinkPlayerVisible = true;
    TTRPG::Tabletop::FTabletopScript ScriptDraft;
    TSharedPtr<SVerticalBox> MapList;
    int32 LeftPage = 0;
    int32 RightPage = 0;
    int32 BuildInspectorPage = 0;
    bool bPlayActionsOpen = false;
    bool bPlayInspectorOpen = true;
    FString NewMapName = TEXT("New map");
    int32 NewWidth = 20;
    int32 NewHeight = 16;
    bool bNewHex = false;
    TTRPG::Tabletop::EMapPresentation NewMapPresentation = TTRPG::Tabletop::EMapPresentation::Tactical;
    FString ImportPath;
    FString MiniaturePath;
    TTRPG::Tabletop::EMiniatureUp MiniatureUp = TTRPG::Tabletop::EMiniatureUp::Auto;
    FString MapPackagePath;
    FString FriendAddress = TEXT("127.0.0.1");
    FString FriendInvite;
    TWeakObjectPtr<ATabletopPlayerController> Controller;
    TSharedPtr<TTRPG::Tabletop::FBoardModel> Model;
    TSharedPtr<STabletopMap> Map;
    TSharedPtr<SVerticalBox> Roster;
};
