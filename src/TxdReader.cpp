#include "TxdReader.h"
#include "AtomicFile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>

#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include <stb_image.h>
#include <stb_image_write.h>
#ifdef _MSC_VER
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace
{
    constexpr std::uint32_t ChunkStruct = 0x00000001;
    constexpr std::uint32_t ChunkTextureDictionary = 0x00000016;
    constexpr std::uint32_t ChunkTextureNative = 0x00000015;

    constexpr std::uint32_t RasterFormatMask = 0x00000F00;
    constexpr std::uint32_t RasterFormat1555 = 0x00000100;
    constexpr std::uint32_t RasterFormat565 = 0x00000200;
    constexpr std::uint32_t RasterFormat4444 = 0x00000300;
    constexpr std::uint32_t RasterFormatLuminance8 = 0x00000400;
    constexpr std::uint32_t RasterFormat8888 = 0x00000500;
    constexpr std::uint32_t RasterFormat888 = 0x00000600;
    constexpr std::uint32_t RasterFormatPal8 = 0x00002000;
    constexpr std::uint32_t RasterFormatPal4 = 0x00004000;

    constexpr std::uint32_t D3dFormatR8G8B8 = 20;
    constexpr std::uint32_t D3dFormatA8R8G8B8 = 21;
    constexpr std::uint32_t D3dFormatX8R8G8B8 = 22;
    constexpr std::uint32_t D3dFormatR5G6B5 = 23;
    constexpr std::uint32_t D3dFormatX1R5G5B5 = 24;
    constexpr std::uint32_t D3dFormatA1R5G5B5 = 25;
    constexpr std::uint32_t D3dFormatA4R4G4B4 = 26;
    constexpr std::uint32_t D3dFormatL8 = 50;
    constexpr std::uint32_t D3dFormatA8L8 = 51;

    constexpr std::uint32_t MakeFourCc(char a, char b, char c, char d)
    {
        return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16) |
               (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24);
    }

    constexpr std::uint32_t D3dFormatDxt1 = MakeFourCc('D', 'X', 'T', '1');
    constexpr std::uint32_t D3dFormatDxt3 = MakeFourCc('D', 'X', 'T', '3');
    constexpr std::uint32_t D3dFormatDxt5 = MakeFourCc('D', 'X', 'T', '5');

    struct Rgba
    {
        std::uint8_t r = 0;
        std::uint8_t g = 0;
        std::uint8_t b = 0;
        std::uint8_t a = 255;
    };

    std::uint16_t ReadU16(const std::vector<std::uint8_t>& bytes, std::size_t& offset)
    {
        if (offset + 2 > bytes.size())
        {
            throw std::runtime_error("TXD is truncated.");
        }

        const std::uint16_t value =
            static_cast<std::uint16_t>(bytes[offset]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);

        offset += 2;
        return value;
    }

    std::uint32_t ReadU32(const std::vector<std::uint8_t>& bytes, std::size_t& offset)
    {
        if (offset + 4 > bytes.size())
        {
            throw std::runtime_error("TXD is truncated.");
        }

        const std::uint32_t value = static_cast<std::uint32_t>(bytes[offset]) |
                                    (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
                                    (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);

        offset += 4;
        return value;
    }

    std::uint16_t ReadU16At(const std::vector<std::uint8_t>& bytes, std::size_t offset)
    {
        if (offset + 2 > bytes.size())
        {
            throw std::runtime_error("TXD mip data is truncated.");
        }

        return static_cast<std::uint16_t>(bytes[offset]) |
               static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
    }

    std::uint32_t ReadU32At(const std::vector<std::uint8_t>& bytes, std::size_t offset)
    {
        if (offset + 4 > bytes.size())
        {
            throw std::runtime_error("TXD mip data is truncated.");
        }

        return static_cast<std::uint32_t>(bytes[offset]) |
               (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
               (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
               (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    }

    std::string ReadName(const std::vector<std::uint8_t>& bytes, std::size_t offset, std::size_t length)
    {
        if (offset + length > bytes.size())
        {
            throw std::runtime_error("TXD name is truncated.");
        }

        std::size_t visibleLength = 0;
        while (visibleLength < length && bytes[offset + visibleLength] != 0)
        {
            ++visibleLength;
        }

        return std::string(reinterpret_cast<const char*>(bytes.data() + offset), visibleLength);
    }

    std::uint8_t Expand5(std::uint16_t value)
    {
        return static_cast<std::uint8_t>((value << 3) | (value >> 2));
    }

    std::uint8_t Expand6(std::uint16_t value)
    {
        return static_cast<std::uint8_t>((value << 2) | (value >> 4));
    }

    Rgba Decode565(std::uint16_t value)
    {
        return {Expand5(static_cast<std::uint16_t>((value >> 11) & 31)),
                Expand6(static_cast<std::uint16_t>((value >> 5) & 63)),
                Expand5(static_cast<std::uint16_t>(value & 31)), 255};
    }

    Rgba Interpolate(const Rgba& first, const Rgba& second, int firstWeight, int divisor)
    {
        const int secondWeight = divisor - firstWeight;
        return {static_cast<std::uint8_t>((first.r * firstWeight + second.r * secondWeight) / divisor),
                static_cast<std::uint8_t>((first.g * firstWeight + second.g * secondWeight) / divisor),
                static_cast<std::uint8_t>((first.b * firstWeight + second.b * secondWeight) / divisor),
                static_cast<std::uint8_t>((first.a * firstWeight + second.a * secondWeight) / divisor)};
    }

    void WritePixel(TxdMipLevel& mip, std::uint32_t x, std::uint32_t y, const Rgba& color)
    {
        if (x >= mip.width || y >= mip.height)
        {
            return;
        }

        const std::size_t pixelOffset = (static_cast<std::size_t>(y) * mip.width + x) * 4;

        mip.rgbaPixels[pixelOffset + 0] = color.r;
        mip.rgbaPixels[pixelOffset + 1] = color.g;
        mip.rgbaPixels[pixelOffset + 2] = color.b;
        mip.rgbaPixels[pixelOffset + 3] = color.a;
    }

    std::array<Rgba, 4> DecodeColorPalette(std::uint16_t endpoint0, std::uint16_t endpoint1,
                                           bool allowDxt1Transparency)
    {
        std::array<Rgba, 4> palette{};
        palette[0] = Decode565(endpoint0);
        palette[1] = Decode565(endpoint1);

        if (allowDxt1Transparency && endpoint0 <= endpoint1)
        {
            palette[2] = Interpolate(palette[0], palette[1], 1, 2);
            palette[3] = {0, 0, 0, 0};
        }
        else
        {
            palette[2] = Interpolate(palette[0], palette[1], 2, 3);
            palette[3] = Interpolate(palette[0], palette[1], 1, 3);
        }

        return palette;
    }

    bool DecodeDxt(const std::vector<std::uint8_t>& data, std::uint32_t format, TxdMipLevel& mip,
                   std::string& error)
    {
        const std::size_t blockSize = format == D3dFormatDxt1 ? 8 : 16;
        const std::size_t blocksWide = (mip.width + 3) / 4;
        const std::size_t blocksHigh = (mip.height + 3) / 4;
        const std::size_t requiredSize = blocksWide * blocksHigh * blockSize;

        if (data.size() < requiredSize)
        {
            error = "Compressed mip data is shorter than its declared dimensions.";
            return false;
        }

        std::size_t offset = 0;

        for (std::size_t blockY = 0; blockY < blocksHigh; ++blockY)
        {
            for (std::size_t blockX = 0; blockX < blocksWide; ++blockX)
            {
                std::array<std::uint8_t, 16> alpha{};
                alpha.fill(255);

                if (format == D3dFormatDxt3)
                {
                    const std::uint32_t alphaLow = ReadU32At(data, offset);
                    const std::uint32_t alphaHigh = ReadU32At(data, offset + 4);
                    const std::uint64_t alphaBits =
                        static_cast<std::uint64_t>(alphaLow) | (static_cast<std::uint64_t>(alphaHigh) << 32);

                    for (std::size_t pixel = 0; pixel < 16; ++pixel)
                    {
                        alpha[pixel] = static_cast<std::uint8_t>(((alphaBits >> (pixel * 4)) & 0x0F) * 17);
                    }

                    offset += 8;
                }
                else if (format == D3dFormatDxt5)
                {
                    const std::uint8_t alpha0 = data[offset + 0];
                    const std::uint8_t alpha1 = data[offset + 1];
                    std::array<std::uint8_t, 8> alphaPalette{};
                    alphaPalette[0] = alpha0;
                    alphaPalette[1] = alpha1;

                    if (alpha0 > alpha1)
                    {
                        for (int index = 1; index <= 6; ++index)
                        {
                            alphaPalette[index + 1] =
                                static_cast<std::uint8_t>(((7 - index) * alpha0 + index * alpha1) / 7);
                        }
                    }
                    else
                    {
                        for (int index = 1; index <= 4; ++index)
                        {
                            alphaPalette[index + 1] =
                                static_cast<std::uint8_t>(((5 - index) * alpha0 + index * alpha1) / 5);
                        }
                        alphaPalette[6] = 0;
                        alphaPalette[7] = 255;
                    }

                    std::uint64_t alphaBits = 0;
                    for (int byteIndex = 0; byteIndex < 6; ++byteIndex)
                    {
                        alphaBits |= static_cast<std::uint64_t>(data[offset + 2 + byteIndex])
                                     << (byteIndex * 8);
                    }

                    for (std::size_t pixel = 0; pixel < 16; ++pixel)
                    {
                        alpha[pixel] =
                            alphaPalette[static_cast<std::size_t>((alphaBits >> (pixel * 3)) & 0x07)];
                    }

                    offset += 8;
                }

                const std::uint16_t endpoint0 = ReadU16At(data, offset + 0);
                const std::uint16_t endpoint1 = ReadU16At(data, offset + 2);
                const std::uint32_t colorBits = ReadU32At(data, offset + 4);
                offset += 8;

                const std::array<Rgba, 4> palette =
                    DecodeColorPalette(endpoint0, endpoint1, format == D3dFormatDxt1);

                for (std::size_t localY = 0; localY < 4; ++localY)
                {
                    for (std::size_t localX = 0; localX < 4; ++localX)
                    {
                        const std::size_t pixel = localY * 4 + localX;
                        Rgba color = palette[static_cast<std::size_t>((colorBits >> (pixel * 2)) & 0x03)];

                        if (format != D3dFormatDxt1 || color.a != 0)
                        {
                            color.a = alpha[pixel];
                        }

                        WritePixel(mip, static_cast<std::uint32_t>(blockX * 4 + localX),
                                   static_cast<std::uint32_t>(blockY * 4 + localY), color);
                    }
                }
            }
        }

        return true;
    }

    Rgba Decode16BitColor(std::uint16_t value, std::uint32_t format)
    {
        if (format == D3dFormatR5G6B5 || format == RasterFormat565)
        {
            return Decode565(value);
        }

        if (format == D3dFormatA4R4G4B4 || format == RasterFormat4444)
        {
            return {static_cast<std::uint8_t>(((value >> 8) & 15) * 17),
                    static_cast<std::uint8_t>(((value >> 4) & 15) * 17),
                    static_cast<std::uint8_t>((value & 15) * 17),
                    static_cast<std::uint8_t>(((value >> 12) & 15) * 17)};
        }

        const bool hasAlpha = format == D3dFormatA1R5G5B5 || format == RasterFormat1555;

        return {Expand5(static_cast<std::uint16_t>((value >> 10) & 31)),
                Expand5(static_cast<std::uint16_t>((value >> 5) & 31)),
                Expand5(static_cast<std::uint16_t>(value & 31)),
                static_cast<std::uint8_t>(!hasAlpha || (value & 0x8000) != 0 ? 255 : 0)};
    }

    bool DecodePaletted(const std::vector<std::uint8_t>& data, const std::vector<Rgba>& palette, bool pal4,
                        TxdMipLevel& mip, std::string& error)
    {
        const std::size_t pixelCount = static_cast<std::size_t>(mip.width) * mip.height;
        const std::size_t requiredSize = pal4 ? (pixelCount + 1) / 2 : pixelCount;

        if (data.size() < requiredSize || palette.empty())
        {
            error = "Paletted mip data or palette is truncated.";
            return false;
        }

        for (std::size_t pixel = 0; pixel < pixelCount; ++pixel)
        {
            std::size_t paletteIndex = 0;
            if (pal4)
            {
                const std::uint8_t packed = data[pixel / 2];
                paletteIndex = (pixel & 1) == 0 ? packed & 0x0F : packed >> 4;
            }
            else
            {
                paletteIndex = data[pixel];
            }

            if (paletteIndex >= palette.size())
            {
                error = "Mip references a palette entry that does not exist.";
                return false;
            }

            WritePixel(mip, static_cast<std::uint32_t>(pixel % mip.width),
                       static_cast<std::uint32_t>(pixel / mip.width), palette[paletteIndex]);
        }

        return true;
    }

    bool DecodeUncompressed(const std::vector<std::uint8_t>& data, std::uint32_t d3dFormat,
                            std::uint32_t rasterFormat, TxdMipLevel& mip, std::string& error)
    {
        std::uint32_t format = d3dFormat;
        if (format == 0)
        {
            format = rasterFormat & RasterFormatMask;
        }

        std::size_t bytesPerPixel = 0;
        switch (format)
        {
        case D3dFormatA8R8G8B8:
        case D3dFormatX8R8G8B8:
        case RasterFormat8888:
            bytesPerPixel = 4;
            break;

        case D3dFormatR8G8B8:
        case RasterFormat888:
            bytesPerPixel = 3;
            break;

        case D3dFormatR5G6B5:
        case D3dFormatX1R5G5B5:
        case D3dFormatA1R5G5B5:
        case D3dFormatA4R4G4B4:
        case RasterFormat1555:
        case RasterFormat565:
        case RasterFormat4444:
        case D3dFormatA8L8:
            bytesPerPixel = 2;
            break;

        case D3dFormatL8:
        case RasterFormatLuminance8:
            bytesPerPixel = 1;
            break;

        default:
            error = "Unsupported uncompressed D3D9 raster format " + std::to_string(d3dFormat) + ".";
            return false;
        }

        const std::size_t minimumStride = static_cast<std::size_t>(mip.width) * bytesPerPixel;
        const std::size_t alignedStride = (minimumStride + 3) & ~std::size_t(3);
        const std::size_t stride = data.size() >= alignedStride * mip.height ? alignedStride : minimumStride;

        if (data.size() < stride * mip.height)
        {
            error = "Uncompressed mip data is truncated.";
            return false;
        }

        for (std::uint32_t y = 0; y < mip.height; ++y)
        {
            for (std::uint32_t x = 0; x < mip.width; ++x)
            {
                const std::size_t source =
                    static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * bytesPerPixel;

                Rgba color{};
                if (bytesPerPixel == 4)
                {
                    color = {data[source + 2], data[source + 1], data[source + 0],
                             static_cast<std::uint8_t>(format == D3dFormatX8R8G8B8 ? 255 : data[source + 3])};
                }
                else if (bytesPerPixel == 3)
                {
                    color = {data[source + 2], data[source + 1], data[source + 0], 255};
                }
                else if (format == D3dFormatA8L8)
                {
                    color = {data[source], data[source], data[source], data[source + 1]};
                }
                else if (bytesPerPixel == 2)
                {
                    color = Decode16BitColor(ReadU16At(data, source), format);
                }
                else
                {
                    color = {data[source], data[source], data[source], 255};
                }

                WritePixel(mip, x, y, color);
            }
        }

        return true;
    }

    bool DecodeMip(const std::vector<std::uint8_t>& data, const TxdTextureInfo& texture,
                   const std::vector<Rgba>& palette, TxdMipLevel& mip, std::string& error)
    {
        if (texture.d3dFormat == D3dFormatDxt1 || texture.d3dFormat == D3dFormatDxt3 ||
            texture.d3dFormat == D3dFormatDxt5)
        {
            return DecodeDxt(data, texture.d3dFormat, mip, error);
        }

        if ((texture.rasterFormat & RasterFormatPal8) != 0)
        {
            return DecodePaletted(data, palette, false, mip, error);
        }

        if ((texture.rasterFormat & RasterFormatPal4) != 0)
        {
            return DecodePaletted(data, palette, texture.depth == 4, mip, error);
        }

        return DecodeUncompressed(data, texture.d3dFormat, texture.rasterFormat, mip, error);
    }

    bool ContainsAlpha(const TxdMipLevel& mip)
    {
        for (std::size_t offset = 3; offset < mip.rgbaPixels.size(); offset += 4)
        {
            if (mip.rgbaPixels[offset] < 255)
            {
                return true;
            }
        }
        return false;
    }
}

namespace
{
    constexpr std::uint32_t ChunkExtension = 0x00000003;
    constexpr std::uint32_t DefaultRenderWareVersion = 0x1803FFFF;
    constexpr std::uint16_t MaximumEditedDimension = 2048;
    constexpr std::uint16_t MaximumDecodedDimension = 8192;

    struct TxdChunk
    {
        std::uint32_t type = 0;
        std::uint32_t version = 0;
        std::size_t header = 0;
        std::size_t data = 0;
        std::size_t end = 0;
    };

    TxdChunk ReadTxdChunk(const std::vector<std::uint8_t>& bytes, std::size_t offset, std::size_t limit)
    {
        if (limit > bytes.size() || offset > limit || limit - offset < 12)
        {
            throw std::runtime_error("A TXD chunk header is incomplete.");
        }
        TxdChunk chunk{};
        chunk.header = offset;
        chunk.type = ReadU32(bytes, offset);
        const std::uint32_t length = ReadU32(bytes, offset);
        chunk.version = ReadU32(bytes, offset);
        chunk.data = offset;
        if (length > limit - offset)
        {
            throw std::runtime_error("A TXD chunk extends past its parent.");
        }
        chunk.end = offset + length;
        return chunk;
    }

    void AppendWord(std::vector<std::uint8_t>& bytes, std::uint16_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    void AppendDword(std::vector<std::uint8_t>& bytes, std::uint32_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
        bytes.push_back(static_cast<std::uint8_t>(value >> 16));
        bytes.push_back(static_cast<std::uint8_t>(value >> 24));
    }

    void AppendRange(std::vector<std::uint8_t>& destination, const std::vector<std::uint8_t>& source,
                     std::size_t begin, std::size_t end)
    {
        destination.insert(destination.end(), source.begin() + static_cast<std::ptrdiff_t>(begin),
                           source.begin() + static_cast<std::ptrdiff_t>(end));
    }

    std::vector<std::uint8_t> MakeTxdChunk(std::uint32_t type, std::uint32_t version,
                                           const std::vector<std::uint8_t>& payload)
    {
        if (payload.size() > std::numeric_limits<std::uint32_t>::max())
        {
            throw std::runtime_error("The texture dictionary is too large to save.");
        }
        std::vector<std::uint8_t> bytes;
        bytes.reserve(12 + payload.size());
        AppendDword(bytes, type);
        AppendDword(bytes, static_cast<std::uint32_t>(payload.size()));
        AppendDword(bytes, version);
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        return bytes;
    }

    std::string LowerTextureName(std::string name)
    {
        for (char& character : name)
        {
            if (character >= 'A' && character <= 'Z')
            {
                character = static_cast<char>(character - 'A' + 'a');
            }
        }
        return name;
    }

    bool ValidTextureName(const std::string& name, bool allowEmpty, std::string& error)
    {
        if ((!allowEmpty && name.empty()) || name.size() > 31)
        {
            error = "Texture names must contain 1 to 31 bytes; mask names may be empty.";
            return false;
        }
        for (unsigned char character : name)
        {
            if (character < 32 || character == 127 || character == '/' || character == '\\')
            {
                error = "Texture names cannot contain control characters or slashes.";
                return false;
            }
        }
        return true;
    }

    void SetFixedName(std::vector<std::uint8_t>& bytes, std::size_t offset, const std::string& name)
    {
        if (offset > bytes.size() || bytes.size() - offset < 32 || name.size() > 31)
        {
            throw std::runtime_error("The native texture name field is invalid.");
        }
        std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                  bytes.begin() + static_cast<std::ptrdiff_t>(offset + 32), 0);
        std::copy(name.begin(), name.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset));
    }

    std::size_t MaximumMipCount(std::uint16_t width, std::uint16_t height)
    {
        std::size_t count = 1;
        while (width > 1 || height > 1)
        {
            width = std::max<std::uint16_t>(1, width / 2);
            height = std::max<std::uint16_t>(1, height / 2);
            ++count;
        }
        return count;
    }

    bool ValidImage(const TxdMipLevel& image, std::string& error)
    {
        if (image.width == 0 || image.height == 0 || image.width > MaximumEditedDimension ||
            image.height > MaximumEditedDimension)
        {
            error = "Texture dimensions must be between 1 and 2048 pixels.";
            return false;
        }
        const std::size_t expected = static_cast<std::size_t>(image.width) * image.height * 4;
        if (image.rgbaPixels.size() != expected)
        {
            error = "The texture pixel count does not match its dimensions.";
            return false;
        }
        return true;
    }

    bool ValidMipChain(const TxdTextureInfo& texture, std::string& error)
    {
        if (texture.mipLevels.empty())
        {
            error = "This texture has no readable image to edit.";
            return false;
        }
        if (texture.mipLevels.size() >
            MaximumMipCount(texture.mipLevels.front().width, texture.mipLevels.front().height))
        {
            error = "The texture contains too many mipmap levels.";
            return false;
        }
        std::uint16_t width = texture.mipLevels.front().width;
        std::uint16_t height = texture.mipLevels.front().height;
        for (const TxdMipLevel& mip : texture.mipLevels)
        {
            if (!ValidImage(mip, error))
            {
                return false;
            }
            if (mip.width != width || mip.height != height)
            {
                error = "Mipmap dimensions must halve at each level.";
                return false;
            }
            width = std::max<std::uint16_t>(1, width / 2);
            height = std::max<std::uint16_t>(1, height / 2);
        }
        return true;
    }

    void UpdateCompatibility(TxdTextureInfo& texture)
    {
        const bool pc = texture.platformId == 8 || texture.platformId == 9;
        const bool paletted = (texture.rasterFormat & (RasterFormatPal8 | RasterFormatPal4)) != 0;
        const bool dxt3 = pc && !paletted && texture.d3dFormat == D3dFormatDxt3;
        const bool dxt5 = pc && !paletted && texture.d3dFormat == D3dFormatDxt5;
        const bool uncompressed =
            texture.platformId == 9 ? (texture.compression & 8u) == 0 : texture.compression == 0;
        const bool rgba =
            pc && !paletted && texture.d3dFormat == D3dFormatA8R8G8B8 && texture.depth == 32 && uncompressed;
        texture.sampAlphaPreferred = texture.hasAlpha && dxt3;
        texture.sampAlphaExperimental = texture.hasAlpha && dxt5;
        texture.sampAlphaCompatible = !texture.hasAlpha || dxt3 || rgba;
        texture.sampPreviewUsesAlpha = texture.hasAlpha && texture.sampAlphaCompatible;
        if (!texture.decodeError.empty())
        {
            texture.sampCompatibility = "Could not read this texture.";
        }
        else if (!texture.hasAlpha)
        {
            texture.sampCompatibility = "No alpha.";
        }
        else if (dxt3)
        {
            texture.sampCompatibility = "DXT3 alpha. Works well in SA-MP/open.mp.";
        }
        else if (dxt5)
        {
            texture.sampCompatibility =
                "DXT5 alpha is disabled. It has not worked reliably in SA-MP/open.mp.";
        }
        else if (rgba)
        {
            texture.sampCompatibility = "32-bit alpha. Works in SA-MP/open.mp, but uses more space.";
        }
        else
        {
            texture.sampCompatibility =
                "Alpha is disabled because this format has not been confirmed to work.";
        }
    }

    void MarkPixelsEdited(TxdTextureInfo& texture)
    {
        texture.modified = true;
        texture.pixelsModified = true;
        texture.platformId = 9;
        texture.width = texture.mipLevels.front().width;
        texture.height = texture.mipLevels.front().height;
        texture.depth = 32;
        texture.mipmapCount = static_cast<std::uint8_t>(texture.mipLevels.size());
        texture.rasterType = 4;
        texture.rasterFormat = RasterFormat8888 | (texture.mipmapCount > 1 ? 0x8000u : 0u);
        texture.d3dFormat = D3dFormatA8R8G8B8;
        texture.hasAlpha = std::any_of(texture.mipLevels.begin(), texture.mipLevels.end(), ContainsAlpha);
        texture.compression = texture.hasAlpha ? 1 : 0;
        texture.filterAddressing =
            ((texture.filterAddressing != 0 ? texture.filterAddressing : 0x1102u) & 0xFFFFFF00u) |
            (texture.mipmapCount > 1 ? 6u : 2u);
        texture.decodeError.clear();
        UpdateCompatibility(texture);
    }

    TxdTextureInfo ParseNativeTexture(const std::vector<std::uint8_t>& bytes, const TxdChunk& chunk)
    {
        const TxdChunk native = ReadTxdChunk(bytes, chunk.data, chunk.end);
        if (native.type != ChunkStruct || native.end - native.data < 88)
        {
            throw std::runtime_error("A native texture header is missing or incomplete.");
        }
        TxdTextureInfo info{};
        AppendRange(info.nativeChunk, bytes, chunk.header, chunk.end);
        std::size_t offset = native.data;
        info.platformId = ReadU32(bytes, offset);
        info.filterAddressing = ReadU32(bytes, offset);
        info.name = ReadName(bytes, offset, 32);
        offset += 32;
        info.maskName = ReadName(bytes, offset, 32);
        offset += 32;
        info.rasterFormat = ReadU32(bytes, offset);
        info.d3dFormat = ReadU32(bytes, offset);
        info.width = ReadU16(bytes, offset);
        info.height = ReadU16(bytes, offset);
        info.depth = bytes[offset++];
        info.mipmapCount = bytes[offset++];
        info.rasterType = bytes[offset++];
        info.compression = bytes[offset++];

        if (info.platformId == 8)
        {
            if (info.compression == 1)
            {
                info.d3dFormat = D3dFormatDxt1;
            }
            else if (info.compression == 3)
            {
                info.d3dFormat = D3dFormatDxt3;
            }
            else if (info.compression == 5)
            {
                info.d3dFormat = D3dFormatDxt5;
            }
            else
            {
                info.d3dFormat = 0;
            }
        }
        if (info.platformId != 8 && info.platformId != 9)
        {
            info.decodeError = "Only D3D8 and D3D9 native textures are currently decoded.";
            UpdateCompatibility(info);
            return info;
        }
        if (info.width == 0 || info.height == 0 || info.width > MaximumDecodedDimension ||
            info.height > MaximumDecodedDimension)
        {
            throw std::runtime_error("A texture has invalid or excessive dimensions.");
        }
        if (info.mipmapCount == 0 || info.mipmapCount > MaximumMipCount(info.width, info.height))
        {
            throw std::runtime_error("A texture has an invalid mipmap count.");
        }
        std::vector<Rgba> palette;
        const std::size_t paletteEntries =
            (info.rasterFormat & RasterFormatPal8) != 0
                ? 256
                : ((info.rasterFormat & RasterFormatPal4) != 0 ? (info.depth == 4 ? 16 : 32) : 0);
        if (paletteEntries * 4 > native.end - offset)
        {
            throw std::runtime_error("A texture palette is incomplete.");
        }
        for (std::size_t index = 0; index < paletteEntries; ++index)
        {
            palette.push_back({bytes[offset], bytes[offset + 1], bytes[offset + 2], bytes[offset + 3]});
            offset += 4;
        }
        std::uint16_t width = info.width;
        std::uint16_t height = info.height;
        for (std::size_t index = 0; index < info.mipmapCount; ++index)
        {
            if (offset > native.end || native.end - offset < 4)
            {
                throw std::runtime_error("A texture mipmap size is missing.");
            }
            const std::uint32_t length = ReadU32(bytes, offset);
            if (length > native.end - offset)
            {
                throw std::runtime_error("A texture mipmap extends past its native chunk.");
            }
            if (info.decodeError.empty())
            {
                TxdMipLevel mip{};
                mip.width = width;
                mip.height = height;
                mip.rgbaPixels.resize(static_cast<std::size_t>(width) * height * 4);
                const std::vector<std::uint8_t> data(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                                                     bytes.begin() +
                                                         static_cast<std::ptrdiff_t>(offset + length));
                std::string decodeError;
                if (DecodeMip(data, info, palette, mip, decodeError))
                {
                    info.hasAlpha = info.hasAlpha || ContainsAlpha(mip);
                    info.mipLevels.push_back(std::move(mip));
                }
                else
                {
                    info.decodeError = decodeError;
                }
            }
            offset += length;
            width = std::max<std::uint16_t>(1, width / 2);
            height = std::max<std::uint16_t>(1, height / 2);
        }
        for (offset = native.end; offset < chunk.end;)
        {
            offset = ReadTxdChunk(bytes, offset, chunk.end).end;
        }
        UpdateCompatibility(info);
        return info;
    }

    std::vector<std::uint8_t> EncodeNativeTexture(const TxdTextureInfo& texture, std::uint32_t version,
                                                  std::string& error)
    {
        TxdChunk original{};
        TxdChunk originalStruct{};
        if (!texture.nativeChunk.empty())
        {
            original = ReadTxdChunk(texture.nativeChunk, 0, texture.nativeChunk.size());
            if (original.type != ChunkTextureNative || original.end != texture.nativeChunk.size())
            {
                throw std::runtime_error("The original native texture chunk is invalid.");
            }
            originalStruct = ReadTxdChunk(texture.nativeChunk, original.data, original.end);
            if (originalStruct.type != ChunkStruct || originalStruct.end - originalStruct.data < 88)
            {
                throw std::runtime_error("The original native texture header is invalid.");
            }
            if (!texture.pixelsModified)
            {
                std::vector<std::uint8_t> native = texture.nativeChunk;
                const std::string oldName = ReadName(native, originalStruct.data + 8, 32);
                const std::string oldMask = ReadName(native, originalStruct.data + 40, 32);
                if (texture.name != oldName)
                {
                    SetFixedName(native, originalStruct.data + 8, texture.name);
                }
                if (texture.maskName != oldMask)
                {
                    SetFixedName(native, originalStruct.data + 40, texture.maskName);
                }
                return native;
            }
        }
        if (!ValidMipChain(texture, error))
        {
            return {};
        }
        const bool alpha = std::any_of(texture.mipLevels.begin(), texture.mipLevels.end(), ContainsAlpha);
        const TxdMipLevel& base = texture.mipLevels.front();
        std::vector<std::uint8_t> values;
        AppendDword(values, 9);
        const std::uint32_t addressing =
            ((texture.filterAddressing != 0 ? texture.filterAddressing : 0x1102u) & 0xFFFFFF00u) |
            (texture.mipLevels.size() > 1 ? 6u : 2u);
        AppendDword(values, addressing);
        values.resize(72, 0);
        SetFixedName(values, 8, texture.name);
        SetFixedName(values, 40, texture.maskName);
        AppendDword(values, RasterFormat8888 | (texture.mipLevels.size() > 1 ? 0x8000u : 0u));
        AppendDword(values, D3dFormatA8R8G8B8);
        AppendWord(values, base.width);
        AppendWord(values, base.height);
        values.push_back(32);
        values.push_back(static_cast<std::uint8_t>(texture.mipLevels.size()));
        values.push_back(4);
        values.push_back(alpha ? 1 : 0);
        for (const TxdMipLevel& mip : texture.mipLevels)
        {
            AppendDword(values, static_cast<std::uint32_t>(mip.rgbaPixels.size()));
            for (std::size_t offset = 0; offset < mip.rgbaPixels.size(); offset += 4)
            {
                values.push_back(mip.rgbaPixels[offset + 2]);
                values.push_back(mip.rgbaPixels[offset + 1]);
                values.push_back(mip.rgbaPixels[offset]);
                values.push_back(mip.rgbaPixels[offset + 3]);
            }
        }
        const std::uint32_t nativeVersion = original.version != 0 ? original.version : version;
        const std::uint32_t structVersion =
            originalStruct.version != 0 ? originalStruct.version : nativeVersion;
        std::vector<std::uint8_t> payload = MakeTxdChunk(ChunkStruct, structVersion, values);
        if (!texture.nativeChunk.empty())
        {
            AppendRange(payload, texture.nativeChunk, originalStruct.end, original.end);
        }
        else
        {
            const std::vector<std::uint8_t> extension = MakeTxdChunk(ChunkExtension, nativeVersion, {});
            payload.insert(payload.end(), extension.begin(), extension.end());
        }
        return MakeTxdChunk(ChunkTextureNative, nativeVersion, payload);
    }

    TxdMipLevel ResizeImage(const TxdMipLevel& source, std::uint16_t width, std::uint16_t height)
    {
        TxdMipLevel result{};
        result.width = width;
        result.height = height;
        result.rgbaPixels.resize(static_cast<std::size_t>(width) * height * 4);
        for (std::size_t y = 0; y < height; ++y)
        {
            const float sampleY =
                std::max(0.0f, (static_cast<float>(y) + 0.5f) * source.height / height - 0.5f);
            const std::size_t y0 =
                std::min<std::size_t>(static_cast<std::size_t>(sampleY), source.height - 1);
            const std::size_t y1 = std::min<std::size_t>(y0 + 1, source.height - 1);
            const float fy = sampleY - static_cast<float>(y0);
            for (std::size_t x = 0; x < width; ++x)
            {
                const float sampleX =
                    std::max(0.0f, (static_cast<float>(x) + 0.5f) * source.width / width - 0.5f);
                const std::size_t x0 =
                    std::min<std::size_t>(static_cast<std::size_t>(sampleX), source.width - 1);
                const std::size_t x1 = std::min<std::size_t>(x0 + 1, source.width - 1);
                const float fx = sampleX - static_cast<float>(x0);
                const std::array<std::size_t, 4> samples{
                    (y0 * source.width + x0) * 4, (y0 * source.width + x1) * 4, (y1 * source.width + x0) * 4,
                    (y1 * source.width + x1) * 4};
                const std::array<float, 4> weights{(1.0f - fx) * (1.0f - fy), fx * (1.0f - fy),
                                                   (1.0f - fx) * fy, fx * fy};
                float alpha = 0.0f;
                std::array<float, 3> rgb{};
                for (std::size_t sample = 0; sample < 4; ++sample)
                {
                    const float weightedAlpha = source.rgbaPixels[samples[sample] + 3] * weights[sample];
                    alpha += weightedAlpha;
                    for (std::size_t channel = 0; channel < 3; ++channel)
                    {
                        rgb[channel] += source.rgbaPixels[samples[sample] + channel] * weightedAlpha;
                    }
                }
                const std::size_t destination = (y * width + x) * 4;
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    result.rgbaPixels[destination + channel] = static_cast<std::uint8_t>(
                        std::clamp(std::lround(alpha > 0.0f ? rgb[channel] / alpha : 0.0f), 0l, 255l));
                }
                result.rgbaPixels[destination + 3] =
                    static_cast<std::uint8_t>(std::clamp(std::lround(alpha), 0l, 255l));
            }
        }
        return result;
    }

    void AppendImageBytes(void* context, void* data, int size)
    {
        auto& bytes = *static_cast<std::vector<std::uint8_t>*>(context);
        const auto* begin = static_cast<const std::uint8_t*>(data);
        bytes.insert(bytes.end(), begin, begin + size);
    }
}

bool TxdReader::Load(const std::filesystem::path& path, TxdData& txd, std::string& error)
{
    try
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            error = "Could not open TXD file.";
            return false;
        }
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)), {});
        if (stream.bad())
        {
            error = "Could not read the complete TXD file.";
            return false;
        }
        TxdData loaded{};
        if (!LoadBytes(bytes, loaded, error))
        {
            return false;
        }
        loaded.sourcePath = path;
        txd = std::move(loaded);
        return true;
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        return false;
    }
}

bool TxdReader::LoadBytes(const std::vector<std::uint8_t>& bytes, TxdData& txd, std::string& error)
{
    error.clear();
    try
    {
        const TxdChunk root = ReadTxdChunk(bytes, 0, bytes.size());
        if (root.type != ChunkTextureDictionary)
        {
            error = "The file does not begin with a RenderWare texture dictionary.";
            return false;
        }
        const TxdChunk dictionary = ReadTxdChunk(bytes, root.data, root.end);
        if (dictionary.type != ChunkStruct || dictionary.end - dictionary.data < 4)
        {
            error = "TXD dictionary struct is missing or incomplete.";
            return false;
        }
        const std::uint16_t expectedCount = ReadU16At(bytes, dictionary.data);
        TxdData loaded{};
        loaded.renderWareVersion = root.version;
        loaded.sourceBytes = bytes;
        loaded.textures.reserve(expectedCount);
        for (std::size_t offset = dictionary.end; offset < root.end;)
        {
            const TxdChunk child = ReadTxdChunk(bytes, offset, root.end);
            if (child.type == ChunkTextureNative)
            {
                loaded.textures.push_back(ParseNativeTexture(bytes, child));
            }
            offset = child.end;
        }
        if (loaded.textures.size() != expectedCount)
        {
            error = "TXD texture count does not match its native texture chunks.";
            return false;
        }
        txd = std::move(loaded);
        return true;
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        return false;
    }
}

bool TxdReader::Encode(const TxdData& txd, std::vector<std::uint8_t>& bytes, std::string& error)
{
    error.clear();
    try
    {
        if (txd.textures.size() > std::numeric_limits<std::uint16_t>::max())
        {
            error = "The texture dictionary contains too many textures.";
            return false;
        }
        std::unordered_set<std::string> names;
        const std::uint32_t version =
            txd.renderWareVersion != 0 ? txd.renderWareVersion : DefaultRenderWareVersion;
        std::vector<std::vector<std::uint8_t>> textures;
        textures.reserve(txd.textures.size());
        for (const TxdTextureInfo& texture : txd.textures)
        {
            if (!ValidTextureName(texture.name, false, error) ||
                !ValidTextureName(texture.maskName, true, error))
            {
                return false;
            }
            if (!names.insert(LowerTextureName(texture.name)).second)
            {
                error = "Duplicate texture name: " + texture.name;
                return false;
            }
            std::vector<std::uint8_t> native = EncodeNativeTexture(texture, version, error);
            if (native.empty())
            {
                return false;
            }
            textures.push_back(std::move(native));
        }
        std::vector<std::uint8_t> payload;
        std::size_t textureIndex = 0;
        std::size_t sourceEnd = 0;
        if (!txd.sourceBytes.empty())
        {
            const TxdChunk root = ReadTxdChunk(txd.sourceBytes, 0, txd.sourceBytes.size());
            if (root.type != ChunkTextureDictionary)
            {
                error = "The original texture dictionary is invalid.";
                return false;
            }
            const TxdChunk dictionary = ReadTxdChunk(txd.sourceBytes, root.data, root.end);
            if (dictionary.type != ChunkStruct || dictionary.end - dictionary.data < 4)
            {
                error = "The original dictionary header is incomplete.";
                return false;
            }
            AppendRange(payload, txd.sourceBytes, dictionary.header, dictionary.end);
            payload[12] = static_cast<std::uint8_t>(textures.size());
            payload[13] = static_cast<std::uint8_t>(textures.size() >> 8);
            for (std::size_t offset = dictionary.end; offset < root.end;)
            {
                const TxdChunk child = ReadTxdChunk(txd.sourceBytes, offset, root.end);
                if (child.type == ChunkTextureNative)
                {
                    if (textureIndex < textures.size())
                    {
                        const auto& native = textures[textureIndex++];
                        payload.insert(payload.end(), native.begin(), native.end());
                    }
                }
                else
                {
                    if (child.type == ChunkExtension)
                    {
                        while (textureIndex < textures.size())
                        {
                            const auto& native = textures[textureIndex++];
                            payload.insert(payload.end(), native.begin(), native.end());
                        }
                    }
                    AppendRange(payload, txd.sourceBytes, child.header, child.end);
                }
                offset = child.end;
            }
            sourceEnd = root.end;
        }
        else
        {
            std::vector<std::uint8_t> dictionary;
            AppendWord(dictionary, static_cast<std::uint16_t>(textures.size()));
            AppendWord(dictionary, 2);
            payload = MakeTxdChunk(ChunkStruct, version, dictionary);
        }
        while (textureIndex < textures.size())
        {
            const auto& native = textures[textureIndex++];
            payload.insert(payload.end(), native.begin(), native.end());
        }
        if (txd.sourceBytes.empty())
        {
            const auto extension = MakeTxdChunk(ChunkExtension, version, {});
            payload.insert(payload.end(), extension.begin(), extension.end());
        }
        std::vector<std::uint8_t> output = MakeTxdChunk(ChunkTextureDictionary, version, payload);
        if (!txd.sourceBytes.empty())
        {
            AppendRange(output, txd.sourceBytes, sourceEnd, txd.sourceBytes.size());
        }
        TxdData verified{};
        if (!LoadBytes(output, verified, error))
        {
            return false;
        }
        for (std::size_t index = 0; index < txd.textures.size(); ++index)
        {
            if ((txd.textures[index].pixelsModified || txd.textures[index].nativeChunk.empty()) &&
                !verified.textures[index].decodeError.empty())
            {
                error = "The edited texture could not be read back: " + verified.textures[index].decodeError;
                return false;
            }
        }
        bytes = std::move(output);
        return true;
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        return false;
    }
}

bool TxdReader::Save(TxdData& txd, const std::filesystem::path& path, std::string& error)
{
    std::vector<std::uint8_t> bytes;
    if (!Encode(txd, bytes, error))
    {
        return false;
    }
    TxdData saved{};
    if (!LoadBytes(bytes, saved, error))
    {
        return false;
    }
    saved.sourcePath = path;
    if (!OdffFile::WriteAtomically(path, bytes, error))
    {
        return false;
    }
    txd = std::move(saved);
    return true;
}

bool TxdReader::RenameTexture(TxdData& txd, std::size_t index, const std::string& name, std::string& error)
{
    error.clear();
    if (index >= txd.textures.size())
    {
        error = "Select a texture before renaming it.";
        return false;
    }
    if (!ValidTextureName(name, false, error))
    {
        return false;
    }
    const std::string normalized = LowerTextureName(name);
    for (std::size_t other = 0; other < txd.textures.size(); ++other)
    {
        if (other != index && LowerTextureName(txd.textures[other].name) == normalized)
        {
            error = "Another texture already has that name.";
            return false;
        }
    }
    if (txd.textures[index].name != name)
    {
        txd.textures[index].name = name;
        txd.textures[index].modified = true;
    }
    return true;
}

bool TxdReader::ReplaceImage(TxdTextureInfo& texture, const TxdMipLevel& image, std::string& error)
{
    error.clear();
    if (!ValidImage(image, error))
    {
        return false;
    }
    std::vector<TxdMipLevel> mips{image};
    texture.mipLevels = std::move(mips);
    MarkPixelsEdited(texture);
    return true;
}

bool TxdReader::GenerateMipmaps(TxdTextureInfo& texture, std::string& error)
{
    error.clear();
    if (texture.mipLevels.empty() || !ValidImage(texture.mipLevels.front(), error))
    {
        if (error.empty())
        {
            error = "This texture has no readable image to edit.";
        }
        return false;
    }
    std::vector<TxdMipLevel> mips{texture.mipLevels.front()};
    while (mips.back().width > 1 || mips.back().height > 1)
    {
        const TxdMipLevel& source = mips.back();
        mips.push_back(ResizeImage(source, std::max<std::uint16_t>(1, source.width / 2),
                                   std::max<std::uint16_t>(1, source.height / 2)));
    }
    texture.mipLevels = std::move(mips);
    MarkPixelsEdited(texture);
    return true;
}

bool TxdReader::Resize(TxdTextureInfo& texture, std::uint16_t width, std::uint16_t height, std::string& error)
{
    error.clear();
    if (texture.mipLevels.empty() || !ValidImage(texture.mipLevels.front(), error))
    {
        if (error.empty())
        {
            error = "This texture has no readable image to edit.";
        }
        return false;
    }
    if (width == 0 || height == 0 || width > MaximumEditedDimension || height > MaximumEditedDimension)
    {
        error = "Texture dimensions must be between 1 and 2048 pixels.";
        return false;
    }
    const bool regenerate = texture.mipLevels.size() > 1;
    const TxdMipLevel image = ResizeImage(texture.mipLevels.front(), width, height);
    if (!ReplaceImage(texture, image, error))
    {
        return false;
    }
    return !regenerate || GenerateMipmaps(texture, error);
}

bool TxdReader::Flip(TxdTextureInfo& texture, bool horizontal, std::string& error)
{
    error.clear();
    if (!ValidMipChain(texture, error))
    {
        return false;
    }
    for (TxdMipLevel& mip : texture.mipLevels)
    {
        for (std::size_t y = 0; y < (horizontal ? mip.height : mip.height / 2); ++y)
        {
            for (std::size_t x = 0; x < (horizontal ? mip.width / 2 : mip.width); ++x)
            {
                const std::size_t otherX = horizontal ? mip.width - 1 - x : x;
                const std::size_t otherY = horizontal ? y : mip.height - 1 - y;
                const std::size_t first = (y * mip.width + x) * 4;
                const std::size_t second = (otherY * mip.width + otherX) * 4;
                for (std::size_t channel = 0; channel < 4; ++channel)
                {
                    std::swap(mip.rgbaPixels[first + channel], mip.rgbaPixels[second + channel]);
                }
            }
        }
    }
    MarkPixelsEdited(texture);
    return true;
}

bool TxdReader::Tint(TxdTextureInfo& texture, const std::array<float, 4>& color, std::string& error)
{
    error.clear();
    if (!ValidMipChain(texture, error))
    {
        return false;
    }
    for (float value : color)
    {
        if (!std::isfinite(value) || value < 0.0f || value > 1.0f)
        {
            error = "Tint channels must be between 0 and 1.";
            return false;
        }
    }
    for (TxdMipLevel& mip : texture.mipLevels)
    {
        for (std::size_t offset = 0; offset < mip.rgbaPixels.size(); ++offset)
        {
            mip.rgbaPixels[offset] = static_cast<std::uint8_t>(
                std::clamp(std::lround(mip.rgbaPixels[offset] * color[offset % 4]), 0l, 255l));
        }
    }
    MarkPixelsEdited(texture);
    return true;
}

bool TxdReader::SetOpaque(TxdTextureInfo& texture, std::string& error)
{
    error.clear();
    if (!ValidMipChain(texture, error))
    {
        return false;
    }
    for (TxdMipLevel& mip : texture.mipLevels)
    {
        for (std::size_t offset = 3; offset < mip.rgbaPixels.size(); offset += 4)
        {
            mip.rgbaPixels[offset] = 255;
        }
    }
    MarkPixelsEdited(texture);
    return true;
}

bool TxdReader::LoadImageFile(const std::filesystem::path& path, TxdMipLevel& image, std::string& error)
{
    error.clear();
    try
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            error = "Could not open image file.";
            return false;
        }
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)), {});
        if (stream.bad() || bytes.empty() ||
            bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        {
            error = "The image file is empty, incomplete, or too large.";
            return false;
        }
        int width = 0;
        int height = 0;
        int components = 0;
        if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height,
                                   &components) ||
            width <= 0 || height <= 0 || width > MaximumEditedDimension || height > MaximumEditedDimension)
        {
            error = "Use a PNG, BMP, or TGA image with dimensions from 1 to 2048 pixels.";
            return false;
        }
        stbi_uc* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height,
                                                &components, 4);
        if (pixels == nullptr)
        {
            error = "Could not decode this image.";
            return false;
        }
        TxdMipLevel loaded{};
        loaded.width = static_cast<std::uint16_t>(width);
        loaded.height = static_cast<std::uint16_t>(height);
        try
        {
            loaded.rgbaPixels.assign(pixels, pixels + static_cast<std::size_t>(width) * height * 4);
        }
        catch (...)
        {
            stbi_image_free(pixels);
            throw;
        }
        stbi_image_free(pixels);
        image = std::move(loaded);
        return true;
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        return false;
    }
}

bool TxdReader::SaveImage(const TxdMipLevel& image, const std::filesystem::path& path, std::string& error)
{
    error.clear();
    if (!ValidImage(image, error))
    {
        return false;
    }
    try
    {
        const std::string extension = LowerTextureName(path.extension().string());
        std::vector<std::uint8_t> bytes;
        int result = 0;
        if (extension == ".png")
        {
            result = stbi_write_png_to_func(AppendImageBytes, &bytes, image.width, image.height, 4,
                                            image.rgbaPixels.data(), image.width * 4);
        }
        else if (extension == ".bmp")
        {
            result = stbi_write_bmp_to_func(AppendImageBytes, &bytes, image.width, image.height, 4,
                                            image.rgbaPixels.data());
        }
        else if (extension == ".tga")
        {
            result = stbi_write_tga_to_func(AppendImageBytes, &bytes, image.width, image.height, 4,
                                            image.rgbaPixels.data());
        }
        else
        {
            error = "Choose a .png, .bmp, or .tga file name.";
            return false;
        }
        if (result == 0 || bytes.empty())
        {
            error = "Could not encode the image.";
            return false;
        }
        return OdffFile::WriteAtomically(path, bytes, error);
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        return false;
    }
}
