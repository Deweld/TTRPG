#pragma once

#include "CoreMinimal.h"

enum class EImageFormat : int8;
struct FImage;

namespace TTRPG::Tabletop
{
constexpr int32 MaxBackgroundBytes = 32 * 1024 * 1024;

bool ReadTabletopFile(const FString& Path, int32 MaxBytes, TArray<uint8>& OutBytes);
bool WriteNewTabletopFile(const FString& Path, TArrayView64<const uint8> Bytes);
FString ManagedBackgroundPath(const FString& Filename);
bool DecodeTabletopBackground(const TArray<uint8>& Bytes, FImage& OutImage, EImageFormat& OutFormat);
bool StoreTabletopBackground(const TArray<uint8>& Bytes, EImageFormat Format, FString& OutFilename);
}
