#pragma once

#include "CoreMinimal.h"

namespace TTRPG::Tabletop
{
enum class ETerrainSurface : uint8 { None, Grass, Stone, Wood, Sand, Water, Lava, Snow, Count };
enum class ETerrainPiece : uint8 { None, Pillar, Boulder, Tree, Arch, Stairs, Platform, Count };
enum class ETerrainTint : uint8 { Natural, Slate, Moss, Ember, Azure, Gold, Violet, Count };
enum class ETerrainLayer : uint8 { Surface, Piece };
enum class ETerrainStarter : uint8 { RiverCrossing, RuinedHall, Skybridge };

/** Two independent decorative layers on the board's existing square or hex cells. */
struct TTRPGTABLETOP_API FTerrainCell
{
    ETerrainSurface Surface = ETerrainSurface::None;
    ETerrainPiece Piece = ETerrainPiece::None;
    ETerrainTint SurfaceTint = ETerrainTint::Natural;
    ETerrainTint PieceTint = ETerrainTint::Natural;
    uint8 Rotation = 0; // Clockwise quarter turns for the piece on either grid.

    bool operator==(const FTerrainCell&) const = default;
    bool IsValid() const;
    bool IsEmpty() const { return Surface == ETerrainSurface::None && Piece == ETerrainPiece::None; }
};

struct TTRPGTABLETOP_API FTerrainBrush
{
    ETerrainLayer Layer = ETerrainLayer::Surface;
    ETerrainSurface Surface = ETerrainSurface::Stone;
    ETerrainPiece Piece = ETerrainPiece::Pillar;
    ETerrainTint Tint = ETerrainTint::Natural;
    uint8 Rotation = 0;

    bool IsValid() const;
    FTerrainCell Apply(FTerrainCell Cell) const;
    bool operator==(const FTerrainBrush&) const = default;
};
}
