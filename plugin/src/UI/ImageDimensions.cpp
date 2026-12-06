#include "PCH.h"
#include "UI/ImageDimensions.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>

namespace MAP76::UI
{
    namespace
    {
        constexpr std::uint32_t kMaxSaneDimension = 65536;

        bool IsValidDimensions(std::uint32_t width, std::uint32_t height) noexcept
        {
            return width > 0 && height > 0 && width <= kMaxSaneDimension && height <= kMaxSaneDimension;
        }

        std::uint32_t ReadBE32(const std::uint8_t* p) noexcept
        {
            return (static_cast<std::uint32_t>(p[0]) << 24) |
                   (static_cast<std::uint32_t>(p[1]) << 16) |
                   (static_cast<std::uint32_t>(p[2]) << 8) |
                   static_cast<std::uint32_t>(p[3]);
        }

        std::uint32_t ReadLE32(const std::uint8_t* p) noexcept
        {
            return static_cast<std::uint32_t>(p[0]) |
                   (static_cast<std::uint32_t>(p[1]) << 8) |
                   (static_cast<std::uint32_t>(p[2]) << 16) |
                   (static_cast<std::uint32_t>(p[3]) << 24);
        }

        std::uint16_t ReadBE16(const std::uint8_t* p) noexcept
        {
            return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) |
                                              static_cast<std::uint16_t>(p[1]));
        }

        std::uint16_t ReadLE16(const std::uint8_t* p) noexcept
        {
            return static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[0]) |
                                              (static_cast<std::uint16_t>(p[1]) << 8));
        }

        bool IsJpegSofMarker(std::uint8_t marker) noexcept
        {
            switch (marker)
            {
            case 0xC0:
            case 0xC1:
            case 0xC2:
            case 0xC3:
            case 0xC5:
            case 0xC6:
            case 0xC7:
            case 0xC9:
            case 0xCA:
            case 0xCB:
            case 0xCD:
            case 0xCE:
            case 0xCF:
                return true;
            default:
                return false;
            }
        }

        std::optional<ImageDimensions> ProbePng(const std::array<std::uint8_t, 32>& header, std::size_t bytesRead) noexcept
        {
            static constexpr std::array<std::uint8_t, 8> kPngSig = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
            if (bytesRead < 24 || !std::equal(kPngSig.begin(), kPngSig.end(), header.begin()))
            {
                return std::nullopt;
            }
            if (header[12] != 'I' || header[13] != 'H' || header[14] != 'D' || header[15] != 'R')
            {
                return std::nullopt;
            }

            const std::uint32_t width = ReadBE32(&header[16]);
            const std::uint32_t height = ReadBE32(&header[20]);
            if (!IsValidDimensions(width, height))
            {
                return std::nullopt;
            }
            return ImageDimensions{ width, height };
        }

        std::optional<ImageDimensions> ProbeWebp(const std::array<std::uint8_t, 32>& header, std::size_t bytesRead) noexcept
        {
            if (bytesRead < 16 ||
                header[0] != 'R' || header[1] != 'I' || header[2] != 'F' || header[3] != 'F' ||
                header[8] != 'W' || header[9] != 'E' || header[10] != 'B' || header[11] != 'P')
            {
                return std::nullopt;
            }

            std::uint32_t width = 0;
            std::uint32_t height = 0;

            if (header[12] == 'V' && header[13] == 'P' && header[14] == '8' && header[15] == 'X')
            {
                if (bytesRead < 30) return std::nullopt;
                width = 1u + (static_cast<std::uint32_t>(header[24]) |
                              (static_cast<std::uint32_t>(header[25]) << 8) |
                              (static_cast<std::uint32_t>(header[26]) << 16));
                height = 1u + (static_cast<std::uint32_t>(header[27]) |
                               (static_cast<std::uint32_t>(header[28]) << 8) |
                               (static_cast<std::uint32_t>(header[29]) << 16));
            }
            else if (header[12] == 'V' && header[13] == 'P' && header[14] == '8' && header[15] == ' ')
            {
                if (bytesRead < 30) return std::nullopt;
                if (header[23] != 0x9D || header[24] != 0x01 || header[25] != 0x2A)
                {
                    return std::nullopt;
                }
                width = static_cast<std::uint32_t>(ReadLE16(&header[26]) & 0x3FFFu);
                height = static_cast<std::uint32_t>(ReadLE16(&header[28]) & 0x3FFFu);
            }
            else if (header[12] == 'V' && header[13] == 'P' && header[14] == '8' && header[15] == 'L')
            {
                if (bytesRead < 25 || header[20] != 0x2F)
                {
                    return std::nullopt;
                }
                const std::uint32_t bits = ReadLE32(&header[21]);
                width = 1u + (bits & 0x3FFFu);
                height = 1u + ((bits >> 14) & 0x3FFFu);
            }
            else
            {
                return std::nullopt;
            }

            if (!IsValidDimensions(width, height))
            {
                return std::nullopt;
            }
            return ImageDimensions{ width, height };
        }

        std::optional<ImageDimensions> ProbeJpeg(std::ifstream& file)
        {
            file.clear();
            file.seekg(2, std::ios::beg);
            if (!file) return std::nullopt;

            while (file)
            {
                int ch = file.get();
                if (ch == EOF) break;
                if (ch != 0xFF) continue;

                do
                {
                    ch = file.get();
                } while (ch == 0xFF);

                if (ch == EOF) break;
                const auto marker = static_cast<std::uint8_t>(ch);

                if (marker == 0x00 || marker == 0xD9 || marker == 0xDA)
                {
                    break;
                }
                if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
                {
                    continue;
                }

                std::array<std::uint8_t, 2> lenBuf{};
                if (!file.read(reinterpret_cast<char*>(lenBuf.data()), static_cast<std::streamsize>(lenBuf.size())))
                {
                    break;
                }
                const std::uint16_t segmentLen = ReadBE16(lenBuf.data());
                if (segmentLen < 2)
                {
                    break;
                }

                if (IsJpegSofMarker(marker))
                {
                    if (segmentLen < 7) break;
                    std::array<std::uint8_t, 5> sofBuf{};
                    if (!file.read(reinterpret_cast<char*>(sofBuf.data()), static_cast<std::streamsize>(sofBuf.size())))
                    {
                        break;
                    }
                    const std::uint32_t height = ReadBE16(&sofBuf[1]);
                    const std::uint32_t width = ReadBE16(&sofBuf[3]);
                    if (!IsValidDimensions(width, height))
                    {
                        return std::nullopt;
                    }
                    return ImageDimensions{ width, height };
                }

                file.seekg(static_cast<std::streamoff>(segmentLen - 2), std::ios::cur);
            }

            return std::nullopt;
        }
    }

    std::optional<std::filesystem::path> ResolveSafeViewAssetPath(
        const std::filesystem::path& viewRoot,
        std::string_view relativePath)
    {
        if (relativePath.empty())
        {
            return std::nullopt;
        }

        std::string normalized(relativePath);
        std::replace(normalized.begin(), normalized.end(), '\\', '/');

        std::filesystem::path rel(normalized);
        if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory())
        {
            return std::nullopt;
        }

        for (const auto& part : rel)
        {
            if (part == "..")
            {
                return std::nullopt;
            }
        }

        std::string ext = rel.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (ext == ".svg")
        {
            return std::nullopt;
        }

        std::filesystem::path fullPath = viewRoot / rel;
        std::error_code ec;
        if (!std::filesystem::exists(fullPath, ec) || !std::filesystem::is_regular_file(fullPath, ec))
        {
            return std::nullopt;
        }

        return fullPath;
    }

    std::optional<ImageDimensions> ProbeImageDimensions(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            return std::nullopt;
        }

        std::array<std::uint8_t, 32> header{};
        file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
        const auto bytesRead = static_cast<std::size_t>(file.gcount());
        if (bytesRead < 2)
        {
            return std::nullopt;
        }

        if (header[0] == 0x89 && header[1] == 'P')
        {
            return ProbePng(header, bytesRead);
        }
        if (header[0] == 'R' && header[1] == 'I')
        {
            return ProbeWebp(header, bytesRead);
        }
        if (header[0] == 0xFF && header[1] == 0xD8)
        {
            return ProbeJpeg(file);
        }

        return std::nullopt;
    }
}
