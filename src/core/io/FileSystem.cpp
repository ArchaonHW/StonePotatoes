#if !defined(_WIN32)
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#ifndef _LARGEFILE_SOURCE
#define _LARGEFILE_SOURCE 1
#endif
#endif
#include "FileSystem.h"
#include "../logging/Logger.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <limits>
#include <filesystem>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#else
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace StonePotatoes {
namespace IO {

namespace {

// Interpret incoming paths as UTF-8 so non-ASCII paths work on Windows.
// 將傳入路徑視為 UTF-8，讓 Windows 上的非 ASCII 路徑正常運作。
std::filesystem::path ToPath(const char* path) {
    if (!path) {
        return {};
    }
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path)));
}

const char* ToModeString(FileMode mode) {
    switch (mode) {
        case FileMode::Read:      return "rb";
        case FileMode::Write:     return "wb";
        case FileMode::Append:    return "ab";
        case FileMode::ReadWrite: return "r+b";
    }
    return "rb";
}

int ToSeekOrigin(SeekOrigin origin) {
    switch (origin) {
        case SeekOrigin::Begin:   return SEEK_SET;
        case SeekOrigin::Current: return SEEK_CUR;
        case SeekOrigin::End:     return SEEK_END;
    }
    return SEEK_SET;
}

} // namespace

// ---------------------------------------------------------------------------
// File
// ---------------------------------------------------------------------------

File::File()
    : m_Handle(nullptr) {
}

File::~File() {
    Close();
}

File::File(File&& other) noexcept
    : m_Handle(other.m_Handle) {
    other.m_Handle = nullptr;
}

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        Close();
        m_Handle = other.m_Handle;
        other.m_Handle = nullptr;
    }
    return *this;
}

bool File::Open(const char* path, FileMode mode) {
    Close();
    if (!path) {
        return false;
    }

#if defined(_WIN32)
    // fopen_s avoids deprecation warnings; _wfopen_s keeps UTF-8 paths working.
    const wchar_t* wmode = L"rb";
    switch (mode) {
        case FileMode::Read:      wmode = L"rb";  break;
        case FileMode::Write:     wmode = L"wb";  break;
        case FileMode::Append:    wmode = L"ab";  break;
        case FileMode::ReadWrite: wmode = L"r+b"; break;
    }
    const std::filesystem::path fsPath = ToPath(path);
    if (_wfopen_s(&m_Handle, fsPath.c_str(), wmode) != 0) {
        m_Handle = nullptr;
    }
#else
    m_Handle = std::fopen(path, ToModeString(mode));
#endif

    if (!m_Handle) {
        STONEPOTATOES_LOG_ERROR("File::Open failed: %s", path);
        return false;
    }
    return true;
}

void File::Close() {
    if (m_Handle) {
        std::fclose(m_Handle);
        m_Handle = nullptr;
    }
}

bool File::IsOpen() const {
    return m_Handle != nullptr;
}

size_t File::Read(void* buffer, size_t size) {
    if (!m_Handle || !buffer || size == 0) {
        return 0;
    }
    return std::fread(buffer, 1, size, m_Handle);
}

size_t File::Write(const void* buffer, size_t size) {
    if (!m_Handle || !buffer || size == 0) {
        return 0;
    }
    return std::fwrite(buffer, 1, size, m_Handle);
}

bool File::Seek(int64_t offset, SeekOrigin origin) {
    if (!m_Handle) {
        return false;
    }
#if defined(_WIN32)
    return _fseeki64(m_Handle, offset, ToSeekOrigin(origin)) == 0;
#else
    return ::fseeko(m_Handle, static_cast<off_t>(offset),
                    ToSeekOrigin(origin)) == 0;
#endif
}

int64_t File::Tell() const {
    if (!m_Handle) {
        return -1;
    }
#if defined(_WIN32)
    return _ftelli64(m_Handle);
#else
    const off_t position = ::ftello(m_Handle);
    if (position < 0 ||
        static_cast<uintmax_t>(position) >
            static_cast<uintmax_t>(std::numeric_limits<int64_t>::max())) {
        return -1;
    }
    return static_cast<int64_t>(position);
#endif
}

int64_t File::Size() {
    if (!m_Handle) {
        return -1;
    }
    const int64_t current = Tell();
    if (current < 0) return -1;
    if (!Seek(0, SeekOrigin::End)) {
        Seek(current, SeekOrigin::Begin);
        return -1;
    }
    const int64_t end = Tell();
    if (!Seek(current, SeekOrigin::Begin)) return -1;
    return end;
}

bool File::Flush() {
    return m_Handle && std::fflush(m_Handle) == 0;
}

// ---------------------------------------------------------------------------
// FileSystem
// ---------------------------------------------------------------------------

bool FileSystem::Exists(const char* path) {
    std::error_code ec;
    return std::filesystem::exists(ToPath(path), ec);
}

bool FileSystem::IsFile(const char* path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(ToPath(path), ec);
}

bool FileSystem::IsDirectory(const char* path) {
    std::error_code ec;
    return std::filesystem::is_directory(ToPath(path), ec);
}

int64_t FileSystem::GetFileSize(const char* path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(ToPath(path), ec);
    return ec ? -1 : static_cast<int64_t>(size);
}

bool FileSystem::ReadTextFile(const char* path, std::string& outContents) {
    File file;
    if (!file.Open(path, FileMode::Read)) {
        return false;
    }
    const int64_t size = file.Size();
    if (size < 0 || static_cast<uint64_t>(size) >
                        std::numeric_limits<size_t>::max()) {
        return false;
    }
    std::string contents(static_cast<size_t>(size), '\0');
    if (file.Read(contents.data(), contents.size()) != contents.size()) {
        return false;
    }
    outContents.swap(contents);
    return true;
}

bool FileSystem::ReadBinaryFile(const char* path, std::vector<uint8_t>& outData) {
    File file;
    if (!file.Open(path, FileMode::Read)) {
        return false;
    }
    const int64_t size = file.Size();
    if (size < 0 || static_cast<uint64_t>(size) >
                        std::numeric_limits<size_t>::max()) {
        return false;
    }
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (file.Read(data.data(), data.size()) != data.size()) {
        return false;
    }
    outData.swap(data);
    return true;
}

bool FileSystem::WriteTextFile(const char* path, const std::string& contents) {
    return WriteBinaryFile(path, contents.data(), contents.size());
}

bool FileSystem::WriteTextFileAtomic(const char* path,
                                     const std::string& contents) {
    return WriteBinaryFileAtomic(path, contents.data(), contents.size());
}

bool FileSystem::WriteBinaryFile(const char* path, const void* data, size_t size) {
    File file;
    if (!file.Open(path, FileMode::Write)) {
        return false;
    }
    return file.Write(data, size) == size && file.Flush();
}

bool FileSystem::WriteBinaryFileAtomic(const char* path, const void* data,
                                       size_t size) {
    if (!path || (size != 0 && !data)) {
        STONEPOTATOES_LOG_ERROR("FileSystem::WriteBinaryFileAtomic received invalid arguments");
        return false;
    }
    const std::filesystem::path destination = ToPath(path);
    if (destination.empty()) return false;

    static std::atomic<uint64_t> sequence{0};
    constexpr unsigned kMaxNameAttempts = 32;
    for (unsigned attempt = 0; attempt < kMaxNameAttempts; ++attempt) {
        const uint64_t id = sequence.fetch_add(1, std::memory_order_relaxed);
        std::filesystem::path temporary = destination;
#if defined(_WIN32)
        std::wstring suffix = L".tmp." + std::to_wstring(
            static_cast<unsigned long long>(GetCurrentProcessId())) + L"." +
            std::to_wstring(static_cast<unsigned long long>(id));
        temporary += suffix;
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                                  CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS)
                continue;
            STONEPOTATOES_LOG_ERROR("FileSystem: cannot create temporary save for %s", path);
            return false;
        }

        bool writtenAll = true;
        size_t offset = 0;
        const auto* source = static_cast<const uint8_t*>(data);
        while (offset < size) {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(
                size - offset, std::numeric_limits<DWORD>::max()));
            DWORD written = 0;
            if (!WriteFile(file, source + offset, chunk, &written, nullptr) ||
                written == 0) {
                writtenAll = false;
                break;
            }
            offset += written;
        }
        if (writtenAll && !FlushFileBuffers(file)) writtenAll = false;
        if (!CloseHandle(file)) writtenAll = false;
        if (!writtenAll) {
            DeleteFileW(temporary.c_str());
            STONEPOTATOES_LOG_ERROR("FileSystem: failed writing temporary file for %s", path);
            return false;
        }
        if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(temporary.c_str());
            STONEPOTATOES_LOG_ERROR("FileSystem: cannot replace %s with completed temporary file", path);
            return false;
        }
#else
        const std::string suffix = ".tmp." + std::to_string(
            static_cast<unsigned long long>(::getpid())) + "." +
            std::to_string(static_cast<unsigned long long>(id));
        temporary += suffix;
        const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL,
                                0666);
        if (file < 0) {
            if (errno == EEXIST) continue;
            STONEPOTATOES_LOG_ERROR("FileSystem: cannot create temporary save for %s", path);
            return false;
        }

        bool writtenAll = true;
        size_t offset = 0;
        const auto* source = static_cast<const uint8_t*>(data);
        while (offset < size) {
            const size_t chunk = std::min<size_t>(
                size - offset, static_cast<size_t>(std::numeric_limits<ssize_t>::max()));
            const ssize_t written = ::write(file, source + offset, chunk);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {
                writtenAll = false;
                break;
            }
            offset += static_cast<size_t>(written);
        }
        if (writtenAll && ::fsync(file) != 0) writtenAll = false;
        if (::close(file) != 0) writtenAll = false;
        if (!writtenAll) {
            ::unlink(temporary.c_str());
            STONEPOTATOES_LOG_ERROR("FileSystem: failed writing temporary file for %s", path);
            return false;
        }
        if (::rename(temporary.c_str(), destination.c_str()) != 0) {
            ::unlink(temporary.c_str());
            STONEPOTATOES_LOG_ERROR("FileSystem: cannot replace %s with completed temporary file", path);
            return false;
        }
#endif
        return true;
    }

    STONEPOTATOES_LOG_ERROR("FileSystem: could not reserve a unique temporary file for %s", path);
    return false;
}

bool FileSystem::CreateDirectories(const char* path) {
    std::error_code ec;
    if (std::filesystem::exists(ToPath(path), ec)) {
        return IsDirectory(path);
    }
    return std::filesystem::create_directories(ToPath(path), ec);
}

bool FileSystem::Delete(const char* path) {
    if (!path || *path == '\0') {
        return false;
    }
    std::error_code ec;
    std::filesystem::remove_all(ToPath(path), ec);
    return !ec;
}

bool FileSystem::Copy(const char* from, const char* to, bool overwrite) {
    std::error_code ec;
    const auto options = overwrite
        ? std::filesystem::copy_options::overwrite_existing
        : std::filesystem::copy_options::none;
    return std::filesystem::copy_file(ToPath(from), ToPath(to), options, ec);
}

std::vector<std::string> FileSystem::ListDirectory(const char* path) {
    std::vector<std::string> entries;
    if (!ListDirectory(path, entries)) {
        return {};
    }
    return entries;
}

bool FileSystem::ListDirectory(const char* path,
                               std::vector<std::string>& outEntries) {
    if (!path || *path == '\0') {
        STONEPOTATOES_LOG_ERROR("FileSystem::ListDirectory received an invalid path");
        return false;
    }

    std::vector<std::string> entries;
    std::error_code ec;
    const std::filesystem::directory_iterator end;
    auto it = std::filesystem::directory_iterator(ToPath(path), ec);
    while (!ec && it != end) {
        const auto& entry = *it;
        const auto u8 = entry.path().filename().u8string();
        entries.emplace_back(reinterpret_cast<const char*>(u8.c_str()));
        it.increment(ec);
    }
    if (ec) {
        STONEPOTATOES_LOG_ERROR("FileSystem::ListDirectory failed: %s", path ? path : "(null)");
        return false;
    }
    outEntries.swap(entries);
    return true;
}

std::string FileSystem::GetDirectory(const char* path) {
    const auto parent = ToPath(path).parent_path();
    const auto u8 = parent.u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

std::string FileSystem::GetFilename(const char* path) {
    const auto u8 = ToPath(path).filename().u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

std::string FileSystem::GetStem(const char* path) {
    const auto u8 = ToPath(path).stem().u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

std::string FileSystem::GetExtension(const char* path) {
    const auto u8 = ToPath(path).extension().u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

std::string FileSystem::Combine(const char* lhs, const char* rhs) {
    const auto u8 = (ToPath(lhs) / ToPath(rhs)).u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

std::string FileSystem::Normalize(const char* path) {
    const auto u8 = ToPath(path).lexically_normal().u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()));
}

} // namespace IO
} // namespace StonePotatoes
