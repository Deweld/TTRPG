#include "TabletopFiles.h"

#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/Archive.h"

namespace TTRPG::Tabletop
{
bool ReadTabletopFile(const FString& Path, int32 MaxBytes, TArray<uint8>& OutBytes)
{
    OutBytes.Reset();
    if (Path.IsEmpty()) return false;

    TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
    if (!Reader) return false;
    const int64 Size = Reader->TotalSize();
    if (Size < 1 || Size > MaxBytes) return false;

    OutBytes.SetNumUninitialized(int32(Size));
    Reader->Serialize(OutBytes.GetData(), Size);
    if (Reader->Close() && !Reader->IsError()) return true;
    OutBytes.Reset();
    return false;
}

bool WriteNewTabletopFile(const FString& Path, TArrayView64<const uint8> Bytes)
{
    if (Path.IsEmpty()) return false;

    IFileManager& Files = IFileManager::Get();
    const FString Destination = FPaths::ConvertRelativePathToFull(Path);
    if (Files.FileExists(*Destination) || Files.DirectoryExists(*Destination)) return false;
    const FString Directory = FPaths::GetPath(Destination);
    if (!Files.DirectoryExists(*Directory)) return false;

    const FString Temporary = FPaths::CreateTempFilename(*Directory, TEXT("tabletop-"));
    if (FFileHelper::SaveArrayToFile(Bytes, *Temporary, &Files, FILEWRITE_NoReplaceExisting | FILEWRITE_Silent)
        && Files.Move(*Destination, *Temporary, false, false, false, true)) return true;

    Files.Delete(*Temporary, false);
    return false;
}

FString ManagedBackgroundPath(const FString& Filename)
{
    if (Filename.IsEmpty() || Filename == TEXT(".") || Filename == TEXT("..") || Filename.Contains(TEXT(":"))
        || Filename.Contains(TEXT("\\")) || FPaths::GetCleanFilename(Filename) != Filename) return FString();
    return FPaths::ProjectSavedDir() / TEXT("TabletopPrototype/Images") / Filename;
}

bool DecodeTabletopBackground(const TArray<uint8>& Bytes, FImage& OutImage, EImageFormat& OutFormat)
{
    if (Bytes.IsEmpty() || Bytes.Num() > MaxBackgroundBytes) return false;

    auto& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    OutFormat = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num());
    if (OutFormat != EImageFormat::PNG && OutFormat != EImageFormat::JPEG) return false;
    const auto Wrapper = Module.CreateImageWrapper(OutFormat);
    if (!Wrapper || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num())) return false;

    const int64 Width = Wrapper->GetWidth();
    const int64 Height = Wrapper->GetHeight();
    if (Width < 1 || Height < 1 || Width > 8192 || Height > 8192 || Width * Height > 16 * 1024 * 1024) return false;

    return Module.DecompressImage(Bytes.GetData(), Bytes.Num(), OutImage);
}

bool StoreTabletopBackground(const TArray<uint8>& Bytes, EImageFormat Format, FString& OutFilename)
{
    const FString Extension = Format == EImageFormat::PNG ? TEXT(".png") : TEXT(".jpg");
    const FString Filename = FGuid::NewGuid().ToString(EGuidFormats::Digits) + Extension;
    const FString Path = ManagedBackgroundPath(Filename);
    IFileManager& Files = IFileManager::Get();
    const FString Directory = FPaths::GetPath(Path);
    if ((!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
        || !WriteNewTabletopFile(Path, TArrayView64<const uint8>(Bytes.GetData(), Bytes.Num()))) return false;

    OutFilename = Filename;
    return true;
}
}
