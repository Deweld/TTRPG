#pragma once

#include "TabletopMiniature.h"

namespace TTRPG::Tabletop
{
constexpr int32 MaxSessionMiniatures = 12;
constexpr int32 MaxSessionMiniatureVertices = 512;
constexpr int32 MaxSessionMiniatureTriangles = 512;
constexpr int32 MaxSessionMiniatureBytes = 24 * 1024;

int32 SessionMiniatureWireBytes(const FTabletopMiniature& Miniature);
bool IsSessionMiniatureVertex(const FVector3f& Vertex);
TSharedPtr<const FTabletopMiniature> BuildSessionMiniature(const FTabletopMiniature& Miniature);
}
