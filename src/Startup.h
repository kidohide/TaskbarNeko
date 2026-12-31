#pragma once

#include <windows.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <memory>
#include <string>

namespace cat {
// The object's lifetime, not mutex ownership, marks a running widget.
class SingleInstance {
    HANDLE handle;
    bool first;
public:
    explicit SingleInstance(const wchar_t* name = L"Local\\TaskbarNeko.Widget")
        : handle(CreateMutexExW(nullptr, name, 0, SYNCHRONIZE)),
          first(handle && GetLastError() != ERROR_ALREADY_EXISTS) {}
    ~SingleInstance() { if (handle) CloseHandle(handle); }
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;
    bool valid() const { return handle != nullptr; }
    bool isFirst() const { return first; }
};

// Shell access is needed only while the user interacts with the menu.
class ShellApartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
public:
    ShellApartment() = default;
    ~ShellApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    ShellApartment(const ShellApartment&) = delete;
    ShellApartment& operator=(const ShellApartment&) = delete;
    bool ready() const { return SUCCEEDED(result); }
};

class StartupLink {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    static constexpr wchar_t description[] = L"TaskbarNeko - Start with Windows";
    std::wstring folder, executable, path;

    static bool openLink(ComPtr<IShellLinkW>& link, ComPtr<IPersistFile>& file) {
        return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                          IID_PPV_ARGS(&link))) && SUCCEEDED(link.As(&file));
    }

public:
    enum class State { off, on, moved, unavailable };

    StartupLink() = default;
    StartupLink(const std::wstring& directory, const std::wstring& target)
        : folder(directory), executable(target), path(directory + L"\\TaskbarNeko.lnk") {}

    static StartupLink currentUser(bool create) {
        PWSTR raw = nullptr;
        const HRESULT hr = SHGetKnownFolderPath(FOLDERID_Startup,
            create ? KF_FLAG_CREATE : KF_FLAG_DONT_VERIFY, nullptr, &raw);
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> directory(raw, CoTaskMemFree);
        wchar_t module[MAX_PATH];
        const DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
        if (FAILED(hr) || !directory || !length || length >= MAX_PATH) return {};
        return StartupLink(directory.get(), module);
    }

    State state() const {
        if (folder.empty() || executable.empty() || path.size() >= MAX_PATH)
            return State::unavailable;
        const DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD error = GetLastError();
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                ? State::off : State::unavailable;
        }
        if (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            return State::unavailable;
        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> file;
        wchar_t value[MAX_PATH]{};
        // Don't resolve missing targets or modify another program's shortcut.
        if (!openLink(link, file) || FAILED(file->Load(path.c_str(), STGM_READ)) ||
            FAILED(link->GetDescription(value, MAX_PATH)) || lstrcmpW(value, description) != 0 ||
            FAILED(link->GetArguments(value, MAX_PATH)) || value[0] ||
            link->GetPath(value, MAX_PATH, nullptr, SLGP_RAWPATH) != S_OK)
            return State::unavailable;
        return CompareStringOrdinal(value, -1, executable.c_str(), -1, TRUE) == CSTR_EQUAL
            ? State::on : State::moved;
    }

    bool setEnabled(bool enable) const {
        const auto previous = state();
        if (previous == State::unavailable) return false;
        if (!enable) return previous == State::off ||
            (previous == State::on && DeleteFileW(path.c_str()) != FALSE);
        if (previous == State::on) return true;

        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> file;
        const auto workingDir = executable.substr(0, executable.find_last_of(L"\\/") + 1);
        if (!openLink(link, file) || FAILED(link->SetPath(executable.c_str())) ||
            FAILED(link->SetWorkingDirectory(workingDir.c_str())) ||
            FAILED(link->SetDescription(description))) return false;

        // Publish a complete shortcut. Never replace an unrelated existing file.
        wchar_t temp[MAX_PATH];
        if (!GetTempFileNameW(folder.c_str(), L"tnk", 0, temp)) return false;
        if (SUCCEEDED(file->Save(temp, FALSE)) && state() == previous &&
            MoveFileExW(temp, path.c_str(), previous == State::moved ? MOVEFILE_REPLACE_EXISTING : 0))
            return state() == State::on;
        DeleteFileW(temp);
        return false;
    }
};
} // namespace cat
