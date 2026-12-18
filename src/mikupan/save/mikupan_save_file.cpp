#include "mikupan_save_file.h"

#include <cstdio>
#include <chrono>
#include <fstream>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace MikuPanSave
{
namespace fs = std::filesystem;

bool ReadVersion(const fs::path& path, std::span<char> buffer, FileVersion& version)
{
    std::error_code ec;
    const auto modified = fs::last_write_time(path, ec);
    if (ec) return false;
    const auto size = fs::file_size(path, ec);
    if (ec || !size || size > buffer.size()) return false;
    std::ifstream input(path, std::ios::binary);
    if (!input.read(buffer.data(), size) || input.peek() != EOF || input.bad()) return false;
    if (fs::last_write_time(path, ec) != modified || ec) return false;
    version = {modified, static_cast<size_t>(size), std::hash<std::string_view>{}({buffer.data(), size})};
    return true;
}

bool PublishSave(const fs::path& path, std::span<const char> bytes, const FileVersion* selected)
{
    if (path.empty() || bytes.empty()) return false;
    auto lock_path = path;
    lock_path += ".mikupan.lock";
#ifdef _WIN32
    std::unique_ptr<void, decltype(&CloseHandle)> lock(
        CreateFileW(lock_path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                    FILE_FLAG_DELETE_ON_CLOSE, nullptr), CloseHandle);
    if (lock.get() == INVALID_HANDLE_VALUE)
    {
        lock.release();
        return false;
    }
#else
    std::unique_ptr<FILE, decltype(&std::fclose)> lock(std::fopen(lock_path.c_str(), "a"), std::fclose);
    if (!lock || flock(fileno(lock.get()), LOCK_EX | LOCK_NB) != 0) return false;
#endif
    auto temp = path;
    temp += ".mikupan-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    std::error_code ec;
#ifdef _WIN32
    // The Microsoft C runtime does not accept the non-standard "x" mode
    // reliably with _wfopen. Create the UTF-16 path exclusively first, then
    // wrap the descriptor as a binary stream.
    const int fd = _wopen(temp.c_str(), _O_WRONLY | _O_BINARY | _O_CREAT
                                      | _O_EXCL,
                          _S_IREAD | _S_IWRITE);
    FILE* out = nullptr;
    if (fd >= 0)
    {
        out = _fdopen(fd, "wb");
        if (out == nullptr)
        {
            _close(fd);
        }
    }
#else
    FILE* out = std::fopen(temp.c_str(), "wbx");
#endif
    if (!out) return false;
    bool ready = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size() && std::fflush(out) == 0;
#ifdef _WIN32
    ready = ready && _commit(_fileno(out)) == 0;
#else
    ready = ready && fsync(fileno(out)) == 0;
#endif
    if (std::fclose(out) != 0) ready = false;
    if (ready && selected)
    {
        std::vector<char> current(selected->size);
        FileVersion version{};
        ready = ReadVersion(path, current, version) && version == *selected;
    }
    if (ready)
    {
#ifdef _WIN32
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (selected ? MOVEFILE_REPLACE_EXISTING : 0);
        if (MoveFileExW(temp.c_str(), path.c_str(), flags)) return true;
#else
        if (selected && std::rename(temp.c_str(), path.c_str()) == 0) return true;
        if (!selected && link(temp.c_str(), path.c_str()) == 0)
        {
            fs::remove(temp, ec);
            return true;
        }
#endif
    }
    fs::remove(temp, ec);
    return false;
}
}
