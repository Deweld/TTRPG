#include "TabletopScenePieces.h"

namespace TTRPG::Tabletop
{
namespace
{
const FLinearColor Rock(.19f,.22f,.255f), Trim(.35f,.39f,.43f), Wood(.24f,.105f,.038f), Bark(.18f,.075f,.026f);
const FLinearColor Iron(.26f,.32f,.39f), Brass(.55f,.32f,.064f), Leather(.22f,.10f,.073f), Skin(.58f,.37f,.24f);

class FPieceBuilder
{
public:
    FSceneMesh Take() { return MoveTemp(Triangles); }

    void Face(FVector3f A,FVector3f B,FVector3f C,FLinearColor Color) { Triangles.Add({A,B,C,Color.CopyWithNewOpacity(1.f)}); }

    void Quad(FVector3f A,FVector3f B,FVector3f C,FVector3f D,FLinearColor Color)
    {
        Face(A,B,C,Color);
        Face(A,C,D,Color);
    }

    void Box(FVector3f Min,FVector3f Max,FLinearColor Color)
    {
        const FVector3f A(Min.X,Min.Y,Min.Z),B(Max.X,Min.Y,Min.Z),C(Max.X,Max.Y,Min.Z),D(Min.X,Max.Y,Min.Z);
        const FVector3f E(Min.X,Min.Y,Max.Z),F(Max.X,Min.Y,Max.Z),G(Max.X,Max.Y,Max.Z),H(Min.X,Max.Y,Max.Z);
        Quad(A,B,F,E,Color); Quad(B,C,G,F,Color); Quad(C,D,H,G,Color); Quad(D,A,E,H,Color);
        Quad(E,F,G,H,Color);
    }

    void Rings(FVector3f Base,FVector3f Top,FVector2f Lower,FVector2f Upper,int32 Sides,FLinearColor Color)
    {
        for(int32 I=0; I<Sides; ++I)
        {
            const FVector2f A=Direction(I,Sides),B=Direction(I+1,Sides);
            const FVector3f L=Base+FVector3f(A.X*Lower.X,A.Y*Lower.Y,0),R=Base+FVector3f(B.X*Lower.X,B.Y*Lower.Y,0);
            const FVector3f U=Top+FVector3f(A.X*Upper.X,A.Y*Upper.Y,0),V=Top+FVector3f(B.X*Upper.X,B.Y*Upper.Y,0);
            Quad(L,R,V,U,Color);
            if(!Upper.IsNearlyZero()) Face(U,V,Top,Color);
        }
    }

    void Facet(FVector3f Center,FVector3f Radius,FLinearColor Color)
    {
        for(int32 I=0; I<7; ++I)
        {
            const FVector2f A=Direction(I,7),B=Direction(I+1,7);
            const FVector3f L=Center+FVector3f(A.X*Radius.X,A.Y*Radius.Y,0),R=Center+FVector3f(B.X*Radius.X,B.Y*Radius.Y,0);
            Face(Center+FVector3f(.12f*Radius.X,0,Radius.Z),L,R,Color);
            Face(Center-FVector3f(.22f*Radius.X,0,Radius.Z),R,L,Color*.83f);
        }
    }

private:
    static FVector2f Direction(int32 Index,int32 Sides)
    {
        const float Angle=UE_TWO_PI*float(Index)/float(Sides);
        return FVector2f(FMath::Cos(Angle),FMath::Sin(Angle));
    }
    FSceneMesh Triangles;
};

FSceneMesh MakeTree()
{
    FPieceBuilder B;
    B.Rings({0,0,0},{.02f,0,.8f},{.11f,.10f},{.055f,.053f},6,Bark);
    B.Rings({0,0,.35f},{.02f,0,.89f},{.38f,.36f},{.07f,.09f},8,FLinearColor(.035f,.105f,.040f));
    B.Rings({.03f,0,.65f},{-.03f,.01f,1.10f},{.30f,.28f},{.06f,.06f},8,FLinearColor(.040f,.18f,.052f));
    B.Rings({-.02f,0,.92f},{.025f,-.02f,1.34f},{.23f,.24f},{0,0},8,FLinearColor(.067f,.28f,.085f));
    return B.Take();
}

FSceneMesh MakeBoulder()
{
    FPieceBuilder B;
    B.Rings({-.05f,0,0},{-.01f,.02f,.19f},{.27f,.22f},{.36f,.30f},7,Rock);
    B.Rings({-.01f,.02f,.19f},{-.11f,.045f,.48f},{.36f,.30f},{.16f,.13f},7,Rock);
    B.Facet({.24f,.13f,.155f},{.16f,.17f,.15f},Rock*.75f);
    return B.Take();
}

FSceneMesh MakePillar()
{
    FPieceBuilder B;
    B.Box({-.27f,-.27f,0},{.27f,.27f,.11f},Rock);
    B.Box({-.21f,-.21f,.11f},{.21f,.21f,.17f},Trim);
    B.Rings({0,0,.17f},{0,0,.84f},{.169f,.169f},{.149f,.149f},10,Rock);
    B.Rings({0,0,.34f},{0,0,.365f},{.179f,.179f},{.179f,.179f},10,Trim);
    B.Box({-.21f,-.21f,.84f},{.21f,.21f,.91f},Trim);
    B.Box({-.26f,-.26f,.91f},{.26f,.26f,1.02f},Rock);
    return B.Take();
}

FSceneMesh MakeArch()
{
    FPieceBuilder B;
    for(float Side : {-1.f,1.f})
    {
        const float X=Side*.32f;
        B.Box({X-.105f,-.176f,0},{X+.105f,.176f,.10f},Trim);
        for(int32 Level=0; Level<4; ++Level)
        {
            const float Base=.10f+Level*.15f;
            B.Box({X-.088f,-.148f,Base},{X+.088f,.148f,Base+.14f},Rock);
        }
    }
    auto Edge=[](float A,float Radius,float Y){return FVector3f(FMath::Cos(A)*Radius,Y,.697f+FMath::Sin(A)*Radius);};
    for(int32 I=0; I<7; ++I)
    {
        const float A=UE_PI*float(I)/7.f+.018f,Beta=UE_PI*float(I+1)/7.f-.018f;
        const FLinearColor C=I==3?Trim:Rock;
        const auto L=Edge(A,.237f,-.15f),R=Edge(Beta,.237f,-.15f),O=Edge(A,.41f,-.15f),P=Edge(Beta,.41f,-.15f);
        const FVector3f Span(0,.3f,0);
        B.Quad(L,R,P,O,C); B.Quad(L+Span,O+Span,P+Span,R+Span,C);
        B.Quad(O,P,P+Span,O+Span,C); B.Quad(R,L,L+Span,R+Span,C);
    }
    return B.Take();
}

FSceneMesh MakeStairs()
{
    FPieceBuilder B;
    for(int32 Step=0; Step<4; ++Step)
    {
        const float Y=.38f-Step*.19f,Top=.12f+Step*.12f;
        B.Box({-.37f,Y-.19f,0},{.37f,Y,Top},Rock);
        B.Box({-.385f,Y-.20f,Top},{.385f,Y+.005f,Top+.035f},Trim);
    }
    return B.Take();
}

FSceneMesh MakePlatform()
{
    FPieceBuilder B;
    for(float X : {-.30f,.30f})
        for(float Y : {-.30f,.30f})
            B.Box({X-.067f,Y-.067f,0},{X+.067f,Y+.067f,.29f},Bark);
    B.Box({-.40f,-.39f,.23f},{.40f,.39f,.29f},Wood*.75f);
    for(int32 I=0; I<5; ++I)
    {
        const float X=-.40f+I*.16f;
        B.Box({X,-.40f,.29f},{X+.149f,.40f,.35f},Wood*(1.f+(I%3)*.12f));
    }
    return B.Take();
}

FSceneMesh MakeAdventurer(bool bGuard)
{
    const FLinearColor Cloth=bGuard?FLinearColor(.52f,.09f,.066f):FLinearColor(.045f,.33f,.38f);
    FPieceBuilder B;
    B.Box({-.15f,-.105f,0},{-.031f,.12f,.14f},Leather);
    B.Box({.035f,-.105f,0},{.154f,.12f,.14f},Leather);
    B.Rings({0,0,.115f},{0,-.015f,.60f},{.215f,.14f},{.153f,.10f},8,Cloth*.77f);
    B.Rings({0,0,.49f},{0,0,.805f},{.173f,.116f},{.209f,.118f},8,bGuard?Iron:Cloth);
    B.Rings({0,.015f,.80f},{0,.011f,1.04f},{.122f,.115f},{.072f,.075f},8,bGuard?Iron:Cloth);
    B.Facet({0,.078f,.894f},{.077f,.065f,.092f},Skin);
    B.Box({-.172f,-.124f,.48f},{.172f,.124f,.54f},Leather);
    B.Box({-.042f,.125f,.477f},{.042f,.142f,.546f},Brass);
    B.Facet({-.205f,.025f,.715f},{.086f,.086f,.107f},bGuard?Iron:Cloth);
    B.Facet({.207f,.025f,.715f},{.086f,.086f,.107f},bGuard?Iron:Cloth);
    if(bGuard)
    {
        B.Rings({-.275f,.158f,.32f},{-.265f,.23f,.70f},{.08f,.09f},{.16f,.055f},6,Leather);
        B.Facet({-.27f,.246f,.58f},{.145f,.029f,.15f},Iron);
        B.Box({.236f,.049f,.20f},{.270f,.086f,1.20f},Wood);
        B.Facet({.253f,.067f,1.23f},{.057f,.047f,.12f},Iron);
    }
    else
    {
        B.Quad({-.193f,-.106f,.81f},{.192f,-.106f,.81f},{.24f,-.209f,.15f},{-.25f,-.211f,.15f},Cloth*.58f);
        B.Box({.237f,.01f,.12f},{.272f,.052f,1.16f},Bark);
        B.Facet({.256f,.03f,1.19f},{.066f,.063f,.081f},FLinearColor(.11f,.58f,.69f));
    }
    return B.Take();
}

FSceneMesh MakeCrate(bool bChest)
{
    FPieceBuilder B;
    B.Box({-.29f,-.23f,0},{.29f,.23f,.30f},Wood);
    if(bChest)
    {
        B.Box({-.29f,-.215f,.30f},{.29f,.215f,.35f},Wood*1.35f);
        B.Box({-.28f,-.152f,.35f},{.28f,.152f,.405f},Wood*1.4f);
        for(float X : {-.205f,.205f})
        {
            B.Box({X-.032f,-.238f,0},{X+.032f,-.231f,.34f},Iron);
            B.Box({X-.032f,.231f,0},{X+.032f,.239f,.34f},Iron);
            B.Box({X-.032f,-.153f,.404f},{X+.032f,.153f,.415f},Iron);
        }
        B.Box({-.055f,.23f,.18f},{.055f,.25f,.306f},Brass);
    }
    else
    {
        for(float X : {-.24f,.24f})
            B.Box({X-.037f,-.238f,0},{X+.037f,.238f,.319f},Wood*1.5f);
        B.Box({-.27f,-.028f,.296f},{.27f,.028f,.327f},Wood*1.55f);
        B.Quad({-.24f,.24f,.03f},{-.24f,.24f,.085f},{.24f,.24f,.29f},{.24f,.24f,.232f},Wood*1.42f);
    }
    return B.Take();
}
}

FLinearColor TerrainSurfaceColor(ETerrainSurface Surface)
{
    switch(Surface)
    {
    case ETerrainSurface::Grass: return FLinearColor(.097f,.155f,.053f);
    case ETerrainSurface::Stone: return FLinearColor(.086f,.12f,.16f);
    case ETerrainSurface::Wood: return FLinearColor(.25f,.111f,.047f);
    case ETerrainSurface::Sand: return FLinearColor(.48f,.31f,.127f);
    case ETerrainSurface::Water: return FLinearColor(.025f,.20f,.32f);
    case ETerrainSurface::Lava: return FLinearColor(.56f,.096f,.016f);
    case ETerrainSurface::Snow: return FLinearColor(.55f,.69f,.76f);
    default: return FLinearColor(.057f,.077f,.098f);
    }
}

FLinearColor TerrainTintColor(ETerrainTint Tint)
{
    switch(Tint)
    {
    case ETerrainTint::Slate: return FLinearColor(.29f,.36f,.45f);
    case ETerrainTint::Moss: return FLinearColor(.19f,.46f,.12f);
    case ETerrainTint::Ember: return FLinearColor(.62f,.155f,.072f);
    case ETerrainTint::Azure: return FLinearColor(.10f,.43f,.61f);
    case ETerrainTint::Gold: return FLinearColor(.65f,.42f,.10f);
    case ETerrainTint::Violet: return FLinearColor(.42f,.18f,.63f);
    default: return FLinearColor(.52f,.53f,.49f);
    }
}

FLinearColor ApplyTerrainTint(FLinearColor Color,ETerrainTint Tint)
{
    if(Tint==ETerrainTint::Natural) return Color;
    const float Brightness=FMath::Max(.24f,Color.GetLuminance());
    return FMath::Lerp(Color,TerrainTintColor(Tint)*Brightness*2.3f,.65f).CopyWithNewOpacity(Color.A);
}

const FSceneMesh& TerrainPieceMesh(ETerrainPiece Piece)
{
    static const FSceneMesh Empty,Tree=MakeTree(),Boulder=MakeBoulder(),Pillar=MakePillar(),Arch=MakeArch(),Stairs=MakeStairs(),Platform=MakePlatform();
    switch(Piece)
    {
    case ETerrainPiece::Pillar: return Pillar;
    case ETerrainPiece::Boulder: return Boulder;
    case ETerrainPiece::Tree: return Tree;
    case ETerrainPiece::Arch: return Arch;
    case ETerrainPiece::Stairs: return Stairs;
    case ETerrainPiece::Platform: return Platform;
    default: return Empty;
    }
}

const FSceneMesh& BuiltInTokenMesh(ETokenKind Kind,bool bChest)
{
    static const FSceneMesh Adventurer=MakeAdventurer(false),Guard=MakeAdventurer(true),Crate=MakeCrate(false),Chest=MakeCrate(true);
    if(Kind==ETokenKind::Prop) return bChest?Chest:Crate;
    return Kind==ETokenKind::NPC?Guard:Adventurer;
}
}
