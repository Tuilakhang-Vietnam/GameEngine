#include "EmbeddedAssets.h"

#include "EmbeddedAssetsManifest.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace ge
{
bool PrepareEmbeddedAssets(std::string &error)
{
    const std::filesystem::path outputDirectory =
        std::filesystem::temp_directory_path() / "GameEngine" / "assets";
    std::error_code filesystemError;
    std::filesystem::create_directories(outputDirectory, filesystemError);
    if (filesystemError)
    {
        error = "could not create the embedded asset directory: " +
            filesystemError.message();
        return false;
    }

    const HMODULE executable = GetModuleHandleW(nullptr);
    for (const EmbeddedAsset &asset : embeddedAssets)
    {
        const HRSRC resource = FindResourceA(
            executable,
            MAKEINTRESOURCEA(asset.resourceId),
            RT_RCDATA
        );
        if (resource == nullptr)
        {
            error = "embedded resource is missing: " + std::string(asset.path);
            return false;
        }
        const HGLOBAL loadedResource = LoadResource(executable, resource);
        const void *data = LockResource(loadedResource);
        const DWORD size = SizeofResource(executable, resource);
        if (data == nullptr || size == 0)
        {
            error = "embedded resource is invalid: " + std::string(asset.path);
            return false;
        }

        const std::filesystem::path outputPath = outputDirectory / asset.path;
        std::filesystem::create_directories(outputPath.parent_path(), filesystemError);
        if (filesystemError)
        {
            error = "could not create an embedded asset path: " +
                filesystemError.message();
            return false;
        }

        const bool isCurrent = std::filesystem::is_regular_file(outputPath, filesystemError) &&
            !filesystemError && std::filesystem::file_size(outputPath, filesystemError) == size &&
            !filesystemError;
        if (!isCurrent)
        {
            std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
            if (!output)
            {
                error = "could not extract embedded resource: " + std::string(asset.path);
                return false;
            }
            output.write(static_cast<const char *>(data), size);
            if (!output)
            {
                error = "could not write embedded resource: " + std::string(asset.path);
                return false;
            }
        }
    }

    std::filesystem::current_path(outputDirectory, filesystemError);
    if (filesystemError)
    {
        error = "could not open the embedded asset directory: " +
            filesystemError.message();
        return false;
    }
    error.clear();
    return true;
}
}
