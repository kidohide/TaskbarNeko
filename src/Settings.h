#pragma once

#include "CatColor.h"
#include <shlobj.h>
#include <charconv>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace cat {
struct Settings {
    static constexpr int range = 10000; // Hundredths of a percent of available travel.
    CatColor color = CatColor::black;
    int position = 7200;
};

class SettingsFile {
    std::wstring directory;
    std::wstring path;

    struct Handle {
        HANDLE value;
        explicit Handle(HANDLE h) : value(h) {}
        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }

        bool ordinary(bool folder) const {
            BY_HANDLE_FILE_INFORMATION info{};
            return value != INVALID_HANDLE_VALUE && GetFileType(value) == FILE_TYPE_DISK &&
                GetFileInformationByHandle(value, &info) &&
                !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == folder;
        }
    };

    // Pin the application directory without following a redirect or sharing deletion.
    Handle openDirectory() const {
        return Handle(CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    }

    static std::string_view trim(std::string_view s) {
        constexpr auto spaces = " \t\r";
        const auto first = s.find_first_not_of(spaces);
        if (first == s.npos) return {};
        return s.substr(first, s.find_last_not_of(spaces) - first + 1);
    }

    static Settings parse(std::string_view text) {
        Settings result;
        if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
        bool inSection = false;
        while (!text.empty()) {
            const auto end = text.find('\n');
            const auto line = trim(text.substr(0, end));
            text.remove_prefix(end == text.npos ? text.size() : end + 1);
            if (line.empty() || line.front() == ';' || line.front() == '#') continue;
            if (line.front() == '[') {
                inSection = line == "[TaskbarNeko]";
                continue;
            }
            const auto split = line.find('=');
            if (!inSection || split == line.npos) continue;
            const auto key = trim(line.substr(0, split));
            const auto value = trim(line.substr(split + 1));
            if (key == "Color") {
                result.color = value == "White" ? CatColor::white : CatColor::black;
            } else if (key == "Position" && !value.empty()) {
                int position = 0;
                const auto last = value.data() + value.size();
                const auto number = std::from_chars(value.data(), last, position);
                if (number.ec == std::errc{} && number.ptr == last &&
                    position >= 0 && position <= Settings::range)
                    result.position = position;
            }
        }
        return result;
    }

public:
    bool load(Settings& settings) {
        path.clear();
        settings = {};
        PWSTR folder = nullptr;
        const auto hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &folder);
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> root(folder, CoTaskMemFree);
        return SUCCEEDED(hr) && root && loadFrom(root.get(), settings);
    }

    // Direct file I/O keeps settings independent of Windows INI redirection.
    bool loadFrom(const std::wstring& root, Settings& settings) {
        settings = {};
        path.clear();
        if (root.empty()) return false;
        directory = root + L"\\TaskbarNeko";
        if (!CreateDirectoryW(directory.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        const auto folder = openDirectory();
        if (!folder.ordinary(true)) return false;
        const auto candidate = directory + L"\\設定.ini";
        Handle file(CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (file.value == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
            path = candidate;
            if (save(settings, false)) return true;
            path.clear();
            return false;
        }
        char buffer[8192];
        LARGE_INTEGER length{};
        if (!file.ordinary(false) || !GetFileSizeEx(file.value, &length) ||
            length.QuadPart < 0 || length.QuadPart >= LONGLONG(sizeof buffer)) return false;
        DWORD count = 0;
        if (!ReadFile(file.value, buffer, sizeof buffer, &count, nullptr) ||
            count != length.QuadPart) return false;
        settings = parse({buffer, count});
        path = candidate; // Never overwrite an INI that could not be read.
        return true;
    }

    bool save(const Settings& settings, bool replace = true) const {
        if (path.empty() || path.size() > 32767) return false;
        const auto folder = openDirectory();
        if (!folder.ordinary(true)) return false;
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
        char data[128];
        const std::string_view prefix = settings.color == CatColor::white
            ? "[TaskbarNeko]\r\nColor=White\r\nPosition="
            : "[TaskbarNeko]\r\nColor=Black\r\nPosition=";
        std::memcpy(data, prefix.data(), prefix.size());
        auto p = std::to_chars(data + prefix.size(), data + sizeof data - 2, settings.position).ptr;
        *p++ = '\r';
        *p++ = '\n';

        // Rename the handle we wrote, never reopen a temporary file by name.
        const DWORD nameBytes = DWORD(path.size() * sizeof(wchar_t));
        std::vector<BYTE> storage(sizeof(FILE_RENAME_INFO) + nameBytes);
        auto* rename = new (storage.data()) FILE_RENAME_INFO{};
        rename->ReplaceIfExists = replace;
        rename->FileNameLength = nameBytes;
        std::memcpy(rename->FileName, path.data(), nameBytes);
        const auto prefixPath = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".";
        Handle file(INVALID_HANDLE_VALUE);
        for (int i = 0; i < 8; ++i) {
            const auto name = prefixPath + std::to_wstring(i) + L".tmp";
            file.value = CreateFileW(name.c_str(), GENERIC_WRITE | DELETE, 0, nullptr,
                                     CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file.value != INVALID_HANDLE_VALUE) break;
            if (GetLastError() != ERROR_FILE_EXISTS) return false;
        }
        if (file.value == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const auto size = DWORD(p - data);
        if (WriteFile(file.value, data, size, &written, nullptr) && written == size &&
            FlushFileBuffers(file.value) &&
            SetFileInformationByHandle(file.value, FileRenameInfo, rename, DWORD(storage.size())))
            return true;
        FILE_DISPOSITION_INFO discard{TRUE};
        SetFileInformationByHandle(file.value, FileDispositionInfo, &discard, sizeof discard);
        return false;
    }
};
} // namespace cat
