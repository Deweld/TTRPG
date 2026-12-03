#pragma once

#include "TabletopTerrain.h"

namespace TTRPG::Tabletop
{
enum class ESpatialTile : uint8 { Empty, Floor, Wall, Stairs };
enum class ETokenTravel : uint8 { Grounded, Flying, Floating };

struct TTRPGTABLETOP_API FSpatialCell
{
    ESpatialTile Tile = ESpatialTile::Empty;
    FTerrainCell Terrain;

    bool operator==(const FSpatialCell&) const = default;
    bool IsValid() const;
    bool IsEmpty() const { return Tile == ESpatialTile::Empty && Terrain.IsEmpty(); }
};
}
