#include "TxdReader.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Bytes = std::vector<std::uint8_t>;
    constexpr std::uint32_t Version = 0x1803FFFF;

    void Require(bool condition, const std::string& message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void Word(Bytes& bytes, std::uint16_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    void Dword(Bytes& bytes, std::uint32_t value)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
        bytes.push_back(static_cast<std::uint8_t>(value >> 16));
        bytes.push_back(static_cast<std::uint8_t>(value >> 24));
    }

    void Append(Bytes& bytes, const Bytes& added)
    {
        bytes.insert(bytes.end(), added.begin(), added.end());
    }

    Bytes Chunk(std::uint32_t type, const Bytes& payload)
    {
        Bytes bytes;
        Dword(bytes, type);
        Dword(bytes, static_cast<std::uint32_t>(payload.size()));
        Dword(bytes, Version);
        Append(bytes, payload);
        return bytes;
    }

    std::uint32_t Value(const Bytes& bytes, std::size_t offset)
    {
        return static_cast<std::uint32_t>(bytes.at(offset)) |
            static_cast<std::uint32_t>(bytes.at(offset + 1)) << 8 |
            static_cast<std::uint32_t>(bytes.at(offset + 2)) << 16 |
            static_cast<std::uint32_t>(bytes.at(offset + 3)) << 24;
    }

    Bytes ReadFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        return Bytes((std::istreambuf_iterator<char>(stream)), {});
    }

    TxdMipLevel MakeImage(std::uint16_t width, std::uint16_t height)
    {
        TxdMipLevel image;
        image.width = width;
        image.height = height;
        for (std::size_t index = 0; index < static_cast<std::size_t>(width) * height; ++index)
        {
            image.rgbaPixels.push_back(static_cast<std::uint8_t>(index * 31 + 23));
            image.rgbaPixels.push_back(static_cast<std::uint8_t>(index * 59 + 71));
            image.rgbaPixels.push_back(static_cast<std::uint8_t>(index * 19 + 11));
            image.rgbaPixels.push_back(static_cast<std::uint8_t>(index * 37));
        }
        return image;
    }

    Bytes CompressedNative()
    {
        Bytes values;
        Dword(values, 9);
        Dword(values, 0x1102);
        values.resize(72, 0);
        const std::string name = "compressed";
        std::copy(name.begin(), name.end(), values.begin() + 8);
        values[8 + name.size() + 1] = 0xCD;
        Dword(values, 0x0200);
        Dword(values, 0x31545844);
        Word(values, 4);
        Word(values, 4);
        values.push_back(16);
        values.push_back(1);
        values.push_back(4);
        values.push_back(8);
        Dword(values, 8);
        Word(values, 0xF800);
        Word(values, 0x07E0);
        Dword(values, 0xE4E4E4E4);
        Bytes payload = Chunk(1, values);
        Append(payload, Chunk(3, Chunk(0xDEADBEEF, {9, 8, 7, 6, 5})));
        return Chunk(0x15, payload);
    }

    Bytes MakeDictionary(const Bytes& native)
    {
        Bytes values;
        Word(values, 1);
        Word(values, 2);
        Bytes payload = Chunk(1, values);
        Append(payload, native);
        Append(payload, Chunk(3, Chunk(0x12345678, {1, 3, 5, 7})));
        Bytes result = Chunk(0x16, payload);
        Append(result, {0xA0, 0xB1, 0xC2, 0xD3, 0, 0, 0});
        return result;
    }

    Bytes PalettedNative(std::uint8_t depth)
    {
        Bytes values;
        Dword(values, 9);
        Dword(values, 0x1102);
        values.resize(72, 0);
        const std::string name = "palette";
        std::copy(name.begin(), name.end(), values.begin() + 8);
        Dword(values, 0x4500);
        Dword(values, 21);
        Word(values, 2);
        Word(values, 1);
        values.push_back(depth);
        values.push_back(1);
        values.push_back(4);
        values.push_back(1);
        Append(values, {245, 12, 34, 255, 40, 60, 222, 128});
        values.resize(88 + (depth == 4 ? 16 : 32) * 4, 0);
        Dword(values, depth == 4 ? 1 : 2);
        if (depth == 4) values.push_back(0x10);
        else Append(values, {0, 1});
        Bytes payload = Chunk(1, values);
        Append(payload, Chunk(3, {}));
        return Chunk(0x15, payload);
    }
}

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 2, "Pass a temporary output directory.");
        const std::filesystem::path directory = argv[1];
        std::filesystem::create_directories(directory);
        std::string error;
        const Bytes native = CompressedNative();
        const Bytes original = MakeDictionary(native);
        TxdData dictionary;
        Require(TxdReader::LoadBytes(original, dictionary, error), error);
        Require(dictionary.sourceBytes == original, "Source TXD bytes were not preserved.");
        Require(dictionary.textures.size() == 1, "Texture count mismatch.");
        Require(dictionary.textures[0].nativeChunk == native, "Native bytes were not preserved.");
        Require(dictionary.textures[0].mipLevels.size() == 1, "DXT1 decode failed.");
        Bytes output;
        Require(TxdReader::Encode(dictionary, output, error), error);
        Require(output == original, "Unchanged TXD did not round-trip exactly.");
        std::cout << "PASS: compressed TXD, native extensions, root extension, and trailer round trip\n";

        for (std::uint8_t depth : {4, 8})
        {
            const Bytes paletteSource = MakeDictionary(PalettedNative(depth));
            TxdData paletted;
            Require(TxdReader::LoadBytes(paletteSource, paletted, error), error);
            Require(paletted.textures[0].mipLevels[0].rgbaPixels == Bytes({245, 12, 34, 255, 40, 60, 222, 128}),
                "PAL4 palette size, index depth, or color order is incorrect.");
            Require(TxdReader::Encode(paletted, output, error) && output == paletteSource,
                "Paletted native texture did not round trip exactly.");
        }
        std::cout << "PASS: PAL4 packed and byte indices, palette colors, and raw preservation\n";

        Require(TxdReader::RenameTexture(dictionary, 0, "renamed", error), error);
        Require(dictionary.textures[0].modified && !dictionary.textures[0].pixelsModified,
            "Rename changed pixel state.");
        Require(TxdReader::Encode(dictionary, output, error), error);
        TxdData renamed;
        Require(TxdReader::LoadBytes(output, renamed, error), error);
        Require(renamed.textures[0].name == "renamed", "Rename was lost.");
        Bytes renamedNative = renamed.textures[0].nativeChunk;
        std::copy(native.begin() + 32, native.begin() + 64, renamedNative.begin() + 32);
        Require(renamedNative == native, "Rename changed compressed pixels or other native bytes.");
        Require(Value(output, 4) == Value(original, 4), "Rename changed dictionary size.");
        Require(std::equal(original.end() - 7, original.end(), output.end() - 7), "Rename lost trailer.");
        std::cout << "PASS: compressed texture rename preserves pixel encoding\n";

        const TxdMipLevel image = MakeImage(4, 2);
        Require(TxdReader::ReplaceImage(dictionary.textures[0], image, error), error);
        Require(TxdReader::GenerateMipmaps(dictionary.textures[0], error), error);
        Require(dictionary.textures[0].mipLevels.size() == 3, "Mipmap generation count mismatch.");
        Require(dictionary.textures[0].mipLevels[1].width == 2 &&
                dictionary.textures[0].mipLevels[1].height == 1 &&
                dictionary.textures[0].mipLevels[2].width == 1, "Mipmap dimensions mismatch.");
        Require(TxdReader::Encode(dictionary, output, error), error);
        TxdData edited;
        Require(TxdReader::LoadBytes(output, edited, error), error);
        Require(edited.textures[0].d3dFormat == 21 && edited.textures[0].depth == 32,
            "Pixel edit did not produce D3D9 RGBA8888.");
        Require(edited.textures[0].mipLevels[0].rgbaPixels == image.rgbaPixels,
            "RGBA pixel order or alpha changed during TXD encoding.");
        Require(edited.textures[0].sampPreviewUsesAlpha, "Edited RGBA alpha is not enabled.");
        Require(std::equal(original.end() - 7, original.end(), output.end() - 7), "Pixel edit lost trailer.");
        Require(std::search(edited.textures[0].nativeChunk.begin(), edited.textures[0].nativeChunk.end(),
            native.end() - 17, native.end()) != edited.textures[0].nativeChunk.end(),
            "Pixel edit lost the native extension.");
        std::cout << "PASS: RGBA editing, mipmaps, alpha flags, and extension preservation\n";

        TxdTextureInfo texture;
        texture.name = "test";
        Require(TxdReader::ReplaceImage(texture, image, error), error);
        Require(TxdReader::Flip(texture, true, error), error);
        Require(std::equal(texture.mipLevels[0].rgbaPixels.begin(),
            texture.mipLevels[0].rgbaPixels.begin() + 4, image.rgbaPixels.begin() + 12), "Horizontal flip failed.");
        Require(TxdReader::Flip(texture, true, error), error);
        Require(texture.mipLevels[0].rgbaPixels == image.rgbaPixels, "Double flip changed pixels.");
        Require(TxdReader::Flip(texture, false, error), error);
        Require(std::equal(texture.mipLevels[0].rgbaPixels.begin(),
            texture.mipLevels[0].rgbaPixels.begin() + 16, image.rgbaPixels.begin() + 16), "Vertical flip failed.");
        Require(TxdReader::Tint(texture, {0.5f, 1.0f, 1.0f, 1.0f}, error), error);
        Require(TxdReader::SetOpaque(texture, error), error);
        for (std::size_t offset = 3; offset < texture.mipLevels[0].rgbaPixels.size(); offset += 4)
            Require(texture.mipLevels[0].rgbaPixels[offset] == 255, "Set opaque failed.");
        Require(TxdReader::Resize(texture, 2, 1, error), error);
        Require(texture.width == 2 && texture.height == 1, "Resize failed.");
        const Bytes beforeInvalid = texture.mipLevels[0].rgbaPixels;
        Require(!TxdReader::Resize(texture, 0, 2, error), "Invalid size was accepted.");
        Require(texture.mipLevels[0].rgbaPixels == beforeInvalid, "Failed edit changed pixels.");
        std::cout << "PASS: flip, tint, opacity, resize, and rejected-edit preservation\n";

        for (const std::string extension : {".png", ".bmp", ".tga"})
        {
            const auto path = directory / ("image" + extension);
            Require(TxdReader::SaveImage(image, path, error), error);
            TxdMipLevel loaded;
            Require(TxdReader::LoadImageFile(path, loaded, error), error);
            Require(loaded.width == image.width && loaded.height == image.height &&
                loaded.rgbaPixels == image.rgbaPixels, "Image colors, row order, or alpha changed: " + extension);
        }
        std::cout << "PASS: PNG, BMP, TGA transparent image round trips\n";

        const auto savePath = directory / "atomic.txd";
        Require(TxdReader::Save(dictionary, savePath, error), error);
        Require(!dictionary.textures[0].modified && !dictionary.textures[0].pixelsModified,
            "Successful save did not reset edit state.");
        const Bytes saved = ReadFile(savePath);
        dictionary.textures.push_back(dictionary.textures.front());
        Require(!TxdReader::Save(dictionary, savePath, error), "Duplicate texture names were accepted.");
        Require(ReadFile(savePath) == saved, "Failed save overwrote the existing file.");
        dictionary.textures.pop_back();
        Require(!TxdReader::RenameTexture(dictionary, 0, std::string(32, 'x'), error), "Long name was accepted.");
        Bytes truncated = original;
        truncated.resize(20);
        Require(!TxdReader::LoadBytes(truncated, dictionary, error), "Truncated TXD was accepted.");
        Require(dictionary.textures.size() == 1, "Failed import destroyed the current dictionary.");
        Require(!TxdReader::Save(dictionary, directory, error), "Saving over a directory was accepted.");
        for (const auto& entry : std::filesystem::directory_iterator(directory))
            Require(entry.path().extension() != ".tmp", "Failed atomic replacement left a temporary file.");
        std::cout << "PASS: atomic save, duplicate/name validation, truncated input, and failure recovery\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
}
