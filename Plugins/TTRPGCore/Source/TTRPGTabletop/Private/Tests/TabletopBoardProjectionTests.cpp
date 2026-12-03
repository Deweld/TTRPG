#include "TabletopBoardProjection.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "TabletopModel.h"

using namespace TTRPG::Tabletop;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopBoardProjectionCellsTest, "TTRPG.Tabletop.Presentation.CellProjection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopBoardProjectionCellsTest::RunTest(const FString&)
{
    FMapData Map;
    Map.Width = 16;
    Map.Height = 12;
    const FVector2D ViewSize(934, 587);
    const FVector2D Pan(-42, 31);
    constexpr float Zoom = 1.75f;
    for (EMapPresentation Presentation : {EMapPresentation::Tactical, EMapPresentation::Diorama})
    {
        Map.Presentation = Presentation;
        for (EGrid Grid : {EGrid::Square, EGrid::Hex})
        {
            Map.Grid = Grid;
            const FTabletopBoardProjection Projection(Map, ViewSize, Pan, Zoom);
            TestTrue(TEXT("The board center stays centered with pan"), Projection.ToScreen(Map.Extent() * .5).Equals(ViewSize * .5 + Pan));
            for (int32 Y = 0; Y < Map.Height; ++Y)
            {
                for (int32 X = 0; X < Map.Width; ++X)
                {
                    const FIntPoint Cell(X, Y);
                    const FVector2D Point = Projection.ToScreen(Map.Center(Cell));
                    TestEqual(TEXT("A rendered cell center picks the same logical cell"), Map.CellFromPoint(Projection.FromScreen(Point)), Cell);
                }
            }

            const FVector2D Column = Projection.ToScreen(FVector2D(1, 0)) - Projection.ToScreen(FVector2D::ZeroVector);
            if (Presentation == EMapPresentation::Diorama)
                TestTrue(TEXT("Diorama columns are angled"), Column.Y > 0);
            else
                TestTrue(TEXT("Tactical columns retain the original horizontal scale"), Column.Equals(FVector2D(Projection.CellSize(), 0)));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopBoardProjectionZoomTest, "TTRPG.Tabletop.Presentation.ZoomAndBackgroundGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopBoardProjectionZoomTest::RunTest(const FString&)
{
    FMapData Map;
    const FVector2D ViewSize(945, 649);
    const FVector2D Pan(-120, 90);
    constexpr float CurrentZoom = 1.13f;
    const FVector2D Cursor(742, 162);
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(ViewSize), FSlateLayoutTransform(1.25f, FVector2f(32, 85)));
    for (EMapPresentation Presentation : {EMapPresentation::Tactical, EMapPresentation::Diorama})
    {
        Map.Presentation = Presentation;
        const FTabletopBoardProjection Initial(Map, ViewSize, Pan, CurrentZoom);
        const FVector2D Anchor = Initial.FromScreen(Cursor);
        for (float NewZoom : {.6f, CurrentZoom, 2.8f})
        {
            const FTabletopBoardProjection Zoomed(Map, ViewSize, Pan + Initial.ZoomPanDelta(Cursor, NewZoom), NewZoom);
            TestTrue(TEXT("Zoom preserves the board point under the cursor"), Zoomed.ToScreen(Anchor).Equals(Cursor, .001));
        }

        const FVector2D ImageOrigin(.7, -1.1);
        const FVector2D ImageSize(8., 5.3);
        const FVector2D ImageOffset(4, 7);
        const FPaintGeometry Image = Initial.PaintGeometry(Geometry, ImageOrigin, ImageSize, ImageOffset);
        for (const FVector2D Corner : {FVector2D::ZeroVector, FVector2D(ImageSize.X, 0), ImageSize, FVector2D(0, ImageSize.Y)})
        {
            const FVector2f Actual = Image.GetAccumulatedRenderTransform().TransformPoint(FVector2f(Corner * Initial.CellSize()));
            const FVector2f Expected = Geometry.LocalToAbsolute(FVector2f(Initial.ToScreen(ImageOrigin + Corner) + ImageOffset));
            TestTrue(TEXT("The background corner and board transforms align"), Actual.Equals(Expected, .001f));
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTabletopSpatialProjectionTest,"TTRPG.Tabletop.Presentation.OrbitAndLevelPicking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTabletopSpatialProjectionTest::RunTest(const FString&)
{
    FMapData Map;
    Map.Presentation=EMapPresentation::Spatial;
    const FVector2D View(1000,600),Pan(41,-32);
    for(EGrid Grid:{EGrid::Square,EGrid::Hex})
    {
        Map.Grid=Grid;
        const FIntPoint Cell(5,6);
        const FVector2D Anchor=Map.Center(Cell);
        for(double Yaw:{0.,110.,-85.})
        {
            const FTabletopBoardProjection Projection(Map,View,Pan,1.f,Yaw,55.,4);
            const FVector2D Ground=Projection.ToScreenAtLevel(Anchor,0.);
            const FVector2D Upper=Projection.ToScreenAtLevel(Anchor,4.);
            TestTrue(TEXT("Altitude lifts a cell in the orbit view"),Ground.X==Upper.X && Ground.Y>Upper.Y);
            TestEqual(TEXT("A hit on the selected plane keeps its actual cell"),Map.CellFromPoint(Projection.FromScreenAtLevel(Upper,4.)),Cell);
            TestTrue(TEXT("Higher surfaces can occlude lower ones"),Projection.Depth(Anchor,4.)>Projection.Depth(Anchor,0.));
            const FTabletopBoardProjection Zoomed(Map,View,Pan+Projection.ZoomPanDelta(Upper,1.6f),1.6f,Yaw,55.,4);
            TestTrue(TEXT("Cursor zoom anchors the active elevation"),Zoomed.ToScreenAtLevel(Anchor,4.).Equals(Upper,.001));
        }
    }
    return true;
}
#endif
