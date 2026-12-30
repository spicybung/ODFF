#include "FileDialog.h"

#ifdef _WIN32

#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>

#include <array>

namespace
{
    std::vector<std::filesystem::path> ParseMultiSelectBuffer(const wchar_t* buffer)
    {
        std::vector<std::filesystem::path> paths;

        const std::filesystem::path first(buffer);
        const wchar_t* cursor = buffer + first.native().size() + 1;

        if (*cursor == L'\0')
        {
            paths.push_back(first);
            return paths;
        }

        while (*cursor != L'\0')
        {
            const std::filesystem::path name(cursor);
            paths.push_back(first / name);
            cursor += name.native().size() + 1;
        }

        return paths;
    }

    std::vector<std::filesystem::path> OpenFiles(const wchar_t* filter, bool multiple)
    {
        std::vector<wchar_t> buffer(65536, L'\0');

        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = buffer.data();
        dialog.nMaxFile = static_cast<DWORD>(buffer.size());
        dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

        if (multiple)
        {
            dialog.Flags |= OFN_ALLOWMULTISELECT;
        }

        if (!GetOpenFileNameW(&dialog))
        {
            return {};
        }

        return ParseMultiSelectBuffer(buffer.data());
    }

    std::filesystem::path SaveFile(const wchar_t* filter, const std::wstring& suggestedName,
                                   const wchar_t* extension = L"dff")
    {
        std::array<wchar_t, 4096> buffer{};
        wcsncpy_s(buffer.data(), buffer.size(), suggestedName.c_str(), _TRUNCATE);

        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = buffer.data();
        dialog.nMaxFile = static_cast<DWORD>(buffer.size());
        dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        dialog.lpstrDefExt = extension;

        if (!GetSaveFileNameW(&dialog))
        {
            return {};
        }

        return std::filesystem::path(buffer.data());
    }
}

std::vector<std::filesystem::path> FileDialog::OpenDffFiles(bool multiple)
{
    return OpenFiles(L"Models (*.dff, *.col3, *.col)\0*.dff;*.col3;*.col\0All files (*.*)\0*.*\0", multiple);
}

std::filesystem::path FileDialog::OpenTxdFile()
{
    const auto files = OpenFiles(L"RenderWare TXD (*.txd)\0*.txd\0All files (*.*)\0*.*\0", false);

    return files.empty() ? std::filesystem::path{} : files.front();
}

std::vector<std::filesystem::path> FileDialog::OpenColFiles()
{
    return OpenFiles(L"GTA Collision Library (*.col, *.col3)\0*.col;*.col3\0All files (*.*)\0*.*\0", true);
}

std::filesystem::path SelectFolderWithTitle(const wchar_t* title)
{
    BROWSEINFOW browse{};
    browse.lpszTitle = title;
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE item = SHBrowseForFolderW(&browse);
    if (item == nullptr)
    {
        return {};
    }

    std::array<wchar_t, MAX_PATH> path{};
    const bool success = SHGetPathFromIDListW(item, path.data()) != FALSE;
    CoTaskMemFree(item);

    return success ? std::filesystem::path(path.data()) : std::filesystem::path{};
}

std::filesystem::path FileDialog::SelectDffFolder()
{
    return SelectFolderWithTitle(L"Select a folder containing DFF files");
}

std::filesystem::path FileDialog::SelectExportFolder()
{
    return SelectFolderWithTitle(L"Select an ODFF DFF export folder");
}

std::filesystem::path FileDialog::SaveDffFile(const std::string& suggestedName)
{
    const std::wstring wideName = std::filesystem::u8path(suggestedName).wstring();

    return SaveFile(L"RenderWare DFF (*.dff)\0*.dff\0All files (*.*)\0*.*\0", wideName);
}

std::filesystem::path FileDialog::OpenProjectFile()
{
    const auto files = OpenFiles(L"ODFF project (*.odff)\0*.odff\0All files (*.*)\0*.*\0", false);
    return files.empty() ? std::filesystem::path{} : files.front();
}

std::filesystem::path FileDialog::SaveProjectFile(const std::string& suggestedName)
{
    return SaveFile(L"ODFF project (*.odff)\0*.odff\0", std::filesystem::u8path(suggestedName).wstring(),
                    L"odff");
}

std::filesystem::path FileDialog::SaveTxdFile(const std::string& suggestedName)
{
    return SaveFile(L"RenderWare TXD (*.txd)\0*.txd\0", std::filesystem::u8path(suggestedName).wstring(),
                    L"txd");
}

std::filesystem::path FileDialog::OpenImageFile()
{
    const auto files =
        OpenFiles(L"Texture image (*.png;*.bmp;*.tga)\0*.png;*.bmp;*.tga\0All files (*.*)\0*.*\0", false);
    return files.empty() ? std::filesystem::path{} : files.front();
}

std::filesystem::path FileDialog::SaveImageFile(const std::string& suggestedName)
{
    return SaveFile(L"PNG image (*.png)\0*.png\0TGA image (*.tga)\0*.tga\0BMP image (*.bmp)\0*.bmp\0",
                    std::filesystem::u8path(suggestedName).wstring(), L"png");
}

#else

std::vector<std::filesystem::path> FileDialog::OpenDffFiles(bool)
{
    return {};
}

std::filesystem::path FileDialog::OpenTxdFile()
{
    return {};
}

std::vector<std::filesystem::path> FileDialog::OpenColFiles()
{
    return {};
}

std::filesystem::path FileDialog::SelectDffFolder()
{
    return {};
}

std::filesystem::path FileDialog::SelectExportFolder()
{
    return {};
}

std::filesystem::path FileDialog::SaveDffFile(const std::string&)
{
    return {};
}

std::filesystem::path FileDialog::OpenProjectFile()
{
    return {};
}
std::filesystem::path FileDialog::SaveProjectFile(const std::string&)
{
    return {};
}
std::filesystem::path FileDialog::SaveTxdFile(const std::string&)
{
    return {};
}
std::filesystem::path FileDialog::OpenImageFile()
{
    return {};
}
std::filesystem::path FileDialog::SaveImageFile(const std::string&)
{
    return {};
}

#endif

std::filesystem::path FileDialog::SaveCol3File(const std::string& name)
{
#ifdef _WIN32
    return SaveFile(L"COL3 mesh (*.col3)\0*.col3\0GTA Collision (*.col)\0*.col\0",
                    std::filesystem::u8path(name).replace_extension(".col3").wstring(), L"col3");
#else
    return {};
#endif
}

std::filesystem::path FileDialog::OpenIpl()
{
#ifdef _WIN32
    const auto files = OpenFiles(L"IPL placements (*.ipl)\0*.ipl\0", false);
    if (!files.empty())
    {
        return files.front();
    }
#endif
    return {};
}

std::filesystem::path FileDialog::IdeFolder()
{
#ifdef _WIN32
    return SelectFolderWithTitle(L"Search this folder and subfolders for IDE and DFF files");
#else
    return {};
#endif
}

std::filesystem::path FileDialog::SavePawn(const std::string& name)
{
#ifdef _WIN32
    return SaveFile(L"Pawn filterscript (*.pwn)\0*.pwn\0",
                    std::filesystem::u8path(name).replace_extension(".pwn").wstring(), L"pwn");
#else
    return {};
#endif
}

std::filesystem::path FileDialog::OpenIfp()
{
#ifdef _WIN32
    const auto files = OpenFiles(L"Ped animations (*.ifp)\0*.ifp\0", false);
    if (!files.empty())
    {
        return files.front();
    }
#endif
    return {};
}
