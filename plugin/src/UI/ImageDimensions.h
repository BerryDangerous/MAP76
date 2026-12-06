#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace MAP76::UI
{
    struct ImageDimensions
    {
        std::uint32_t width{ 0 };
        std::uint32_t height{ 0 };
    };

    std::optional<std::filesystem::path> ResolveSafeViewAssetPath(
        const std::filesystem::path& viewRoot,
        std::string_view relativePath);

    std::optional<ImageDimensions> ProbeImageDimensions(const std::filesystem::path& path);
}
