#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct TxdMipLevel
{
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::vector<std::uint8_t> rgbaPixels;
};

struct TxdTextureInfo
{
    std::string name;
    std::string maskName;
    std::uint32_t platformId = 0;
    std::uint32_t rasterFormat = 0;
    std::uint32_t d3dFormat = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint8_t depth = 0;
    std::uint8_t mipmapCount = 0;
    std::uint8_t rasterType = 0;
    std::uint8_t compression = 0;
    std::uint32_t filterAddressing = 0;
    std::vector<TxdMipLevel> mipLevels;
    bool hasAlpha = false;
    bool sampAlphaCompatible = false;
    bool sampAlphaPreferred = false;
    bool sampAlphaExperimental = false;
    bool sampPreviewUsesAlpha = false;
    std::string sampCompatibility;
    std::string decodeError;
    std::vector<std::uint8_t> nativeChunk;
    bool modified = false;
    bool pixelsModified = false;
};

struct TxdData
{
    std::filesystem::path sourcePath;
    std::vector<TxdTextureInfo> textures;
    std::uint32_t renderWareVersion = 0;
    std::vector<std::uint8_t> sourceBytes;
};

class TxdReader
{
  public:
    bool Load(const std::filesystem::path& path, TxdData& txd, std::string& error);
    static bool LoadBytes(const std::vector<std::uint8_t>& bytes, TxdData& txd, std::string& error);
    static bool Encode(const TxdData& txd, std::vector<std::uint8_t>& bytes, std::string& error);
    static bool Save(TxdData& txd, const std::filesystem::path& path, std::string& error);
    static bool RenameTexture(TxdData& txd, std::size_t index, const std::string& name, std::string& error);
    static bool ReplaceImage(TxdTextureInfo& texture, const TxdMipLevel& image, std::string& error);
    static bool GenerateMipmaps(TxdTextureInfo& texture, std::string& error);
    static bool Resize(TxdTextureInfo& texture, std::uint16_t width, std::uint16_t height,
                       std::string& error);
    static bool Flip(TxdTextureInfo& texture, bool horizontal, std::string& error);
    static bool Tint(TxdTextureInfo& texture, const std::array<float, 4>& color, std::string& error);
    static bool SetOpaque(TxdTextureInfo& texture, std::string& error);
    static bool LoadImageFile(const std::filesystem::path& path, TxdMipLevel& image, std::string& error);
    static bool SaveImage(const TxdMipLevel& image, const std::filesystem::path& path, std::string& error);
};
