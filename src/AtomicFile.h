#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace OdffFile
{
    inline bool WriteAtomically(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes,
                                std::string& error)
    {
        error.clear();
        if (path.empty() || path.filename().empty())
        {
            error = "Choose a file name before saving.";
            return false;
        }

        static std::atomic<std::uint64_t> nextIdentifier{0};
        const std::uint64_t stamp =
            static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        std::filesystem::path temporary;

#ifdef _WIN32
        HANDLE handle = INVALID_HANDLE_VALUE;
        for (unsigned int attempt = 0; attempt < 128; ++attempt)
        {
            temporary =
                path.parent_path() /
                (path.filename().wstring() + L".odff-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                 std::to_wstring(stamp) + L"-" + std::to_wstring(nextIdentifier.fetch_add(1)) + L".tmp");
            handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle != INVALID_HANDLE_VALUE)
            {
                break;
            }
            const DWORD code = GetLastError();
            if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS)
            {
                error = "Could not create a temporary save file: " +
                        std::error_code(static_cast<int>(code), std::system_category()).message();
                return false;
            }
        }
        if (handle == INVALID_HANDLE_VALUE)
        {
            error = "Could not create a unique temporary save file.";
            return false;
        }

        bool written = true;
        std::size_t offset = 0;
        while (offset < bytes.size())
        {
            const DWORD requested = static_cast<DWORD>(
                std::min<std::size_t>(bytes.size() - offset, std::numeric_limits<DWORD>::max()));
            DWORD count = 0;
            if (!WriteFile(handle, bytes.data() + offset, requested, &count, nullptr) || count == 0)
            {
                error = "The file could not be written completely.";
                written = false;
                break;
            }
            offset += count;
        }
        if (written && !FlushFileBuffers(handle))
        {
            error = "The file could not be flushed to disk.";
            written = false;
        }
        if (!CloseHandle(handle))
        {
            error = "The temporary save file could not be closed.";
            written = false;
        }
        if (written &&
            !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            const DWORD code = GetLastError();
            error = "Could not replace the destination file: " +
                    std::error_code(static_cast<int>(code), std::system_category()).message();
            written = false;
        }
        if (!written)
        {
            DeleteFileW(temporary.c_str());
        }
        return written;
#else
        int descriptor = -1;
        for (unsigned int attempt = 0; attempt < 128; ++attempt)
        {
            temporary = path.parent_path() /
                        (path.filename().string() + ".odff-" +
                         std::to_string(static_cast<unsigned long long>(getpid())) + "-" +
                         std::to_string(stamp) + "-" + std::to_string(nextIdentifier.fetch_add(1)) + ".tmp");
            descriptor = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (descriptor >= 0)
            {
                break;
            }
            if (errno != EEXIST)
            {
                error = "Could not create a temporary save file: " +
                        std::error_code(errno, std::generic_category()).message();
                return false;
            }
        }
        if (descriptor < 0)
        {
            error = "Could not create a unique temporary save file.";
            return false;
        }

        bool written = true;
        std::size_t offset = 0;
        while (offset < bytes.size())
        {
            const std::size_t requested = std::min<std::size_t>(
                bytes.size() - offset, static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
            const ssize_t count = write(descriptor, bytes.data() + offset, requested);
            if (count < 0 && errno == EINTR)
            {
                continue;
            }
            if (count <= 0)
            {
                error = "The file could not be written completely.";
                written = false;
                break;
            }
            offset += static_cast<std::size_t>(count);
        }
        if (written && fsync(descriptor) != 0)
        {
            error = "The file could not be flushed to disk.";
            written = false;
        }
        if (close(descriptor) != 0)
        {
            error = "The temporary save file could not be closed.";
            written = false;
        }
        if (written && rename(temporary.c_str(), path.c_str()) != 0)
        {
            error = "Could not replace the destination file: " +
                    std::error_code(errno, std::generic_category()).message();
            written = false;
        }
        if (!written)
        {
            unlink(temporary.c_str());
        }
        return written;
#endif
    }
}
