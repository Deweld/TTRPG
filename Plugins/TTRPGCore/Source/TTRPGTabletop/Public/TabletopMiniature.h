#pragma once

#include "CoreMinimal.h"

namespace TTRPG::Tabletop
{
enum class EMiniatureUp : uint8 { Auto, Z, Y };

struct TTRPGTABLETOP_API FTabletopMiniature
{
    static constexpr float MaxFootprint = .78f;
    static constexpr float MaxHeight = 1.45f;
    static constexpr int32 MaxTriangles = 24000;

    FString Name;
    TArray<FVector3f> Vertices;
    TArray<FIntVector> Triangles;
};

struct TTRPGTABLETOP_API FMiniatureEntry
{
    FGuid Id;
    FString Name;
};

// Geometry-only tabletop assets, shared by tokens through a managed local ID.
class TTRPGTABLETOP_API FTabletopMiniatureLibrary
{
public:
    static constexpr int32 MaxSourceBytes = 32 * 1024 * 1024;

    static bool Parse(const TArray<uint8>& Bytes, const FString& Filename, EMiniatureUp Up,
        FTabletopMiniature& OutMesh, FString& OutError);
    static bool Import(const FString& Path, EMiniatureUp Up, FGuid& OutId, FString& OutError);
    static TSharedPtr<const FTabletopMiniature> Load(const FGuid& Id);
    static TArray<FMiniatureEntry> List();
};
}
