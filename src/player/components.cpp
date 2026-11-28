#include "components.hpp"
#include <windows.h>

// BCrypt uses the Windows base types from the preceding header.
#include <algorithm>
#include <array>
#include <bcrypt.h>
#include <dshow.h>
#include <wrl/client.h>

namespace lp {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

CameraList enumerateCameras() {
    CameraList result;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        result.error = L"Windows could not start the camera chooser.";
        return result;
    }
    {
        ComPtr<ICreateDevEnum> system;
        ComPtr<IEnumMoniker> devices;
        HRESULT hr =
            CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&system));
        if (SUCCEEDED(hr))
            hr = system->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &devices, 0);
        if (FAILED(hr))
            result.error = L"Windows could not list the available cameras.";
        ComPtr<IBindCtx> context;
        if (devices && SUCCEEDED(CreateBindCtx(0, &context))) {
            ComPtr<IMoniker> device;
            while (result.devices.size() < 64 && devices->Next(1, &device, nullptr) == S_OK) {
                ComPtr<IPropertyBag> bag;
                LPOLESTR display = nullptr;
                VARIANT name;
                VariantInit(&name);
                if (SUCCEEDED(device->BindToStorage(context.Get(), nullptr, IID_PPV_ARGS(&bag))) &&
                    SUCCEEDED(bag->Read(L"FriendlyName", &name, nullptr)) && name.vt == VT_BSTR &&
                    name.bstrVal && SUCCEEDED(device->GetDisplayName(context.Get(), nullptr, &display))) {
                    std::wstring selector(display);
                    std::replace(selector.begin(), selector.end(), L':', L'_');
                    result.devices.push_back({name.bstrVal, std::move(selector)});
                }
                CoTaskMemFree(display);
                VariantClear(&name);
                device.Reset();
            }
        }
    }
    CoUninitialize();
    return result;
}

namespace {
struct Handle {
    HANDLE value;
    ~Handle() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
struct Hash {
    BCRYPT_ALG_HANDLE provider{};
    BCRYPT_HASH_HANDLE hash{};
    ~Hash() {
        if (hash)
            BCryptDestroyHash(hash);
        if (provider)
            BCryptCloseAlgorithmProvider(provider, 0);
    }
};
struct Stage {
    fs::path path;
    ~Stage() { DeleteFileW(path.c_str()); }
};

enum class Verification { Approved, Different, Unreadable, CannotStage };

// Hash a bounded, locked file. During installation the very bytes being hashed
// are also written to the new file in the target volume.
Verification verify(HANDLE input, HANDLE output = INVALID_HANDLE_VALUE) {
    LARGE_INTEGER size{};
    constexpr auto limit = 512LL * 1024 * 1024;
    if (input == INVALID_HANDLE_VALUE || GetFileType(input) != FILE_TYPE_DISK ||
        !GetFileSizeEx(input, &size) || size.QuadPart <= 0 || size.QuadPart > limit)
        return Verification::Unreadable;
    Hash digest;
    if (BCryptOpenAlgorithmProvider(&digest.provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
        BCryptCreateHash(digest.provider, &digest.hash, nullptr, 0, nullptr, 0, 0) < 0)
        return Verification::Unreadable;
    std::array<UCHAR, 65536> buffer{};
    LONGLONG total = 0;
    for (;;) {
        DWORD got{};
        if (!ReadFile(input, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr))
            return Verification::Unreadable;
        if (!got)
            break;
        total += got;
        if (total > size.QuadPart || BCryptHashData(digest.hash, buffer.data(), got, 0) < 0)
            return Verification::Unreadable;
        DWORD written{};
        if (output != INVALID_HANDLE_VALUE &&
            (!WriteFile(output, buffer.data(), got, &written, nullptr) || written != got))
            return Verification::CannotStage;
    }
    std::array<UCHAR, 32> hash{};
    if (total != size.QuadPart ||
        BCryptFinishHash(digest.hash, hash.data(), static_cast<ULONG>(hash.size()), 0) < 0)
        return Verification::Unreadable;
    constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (auto b : hash) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return _stricmp(hex.c_str(), LP_MPV_SHA256) == 0 ? Verification::Approved : Verification::Different;
}

std::wstring verifyMessage(Verification result) {
    if (result == Verification::Different)
        return L"This file does not match the approved build. The installed component is unchanged.";
    if (result == Verification::CannotStage)
        return L"The player could not stage the component.";
    return L"The selected component could not be verified or exceeds the size limit.";
}
} // namespace

std::wstring installRuntime(const fs::path &source) {
    if (!source.is_absolute() || source.native().starts_with(L"\\\\") ||
        GetDriveTypeW(source.root_path().c_str()) == DRIVE_REMOTE)
        return L"Choose a playback component on a local drive.";
    Handle input{CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
    if (input.value == INVALID_HANDLE_VALUE)
        return L"The selected component could not be read.";
    std::array<wchar_t, 32768> path{};
    auto count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!count || count >= path.size())
        return L"Windows could not locate the player.";
    fs::path directory = fs::path(path.data()).parent_path() / L"runtime";
    const auto target = directory / L"mpv.exe";
    {
        Handle current{CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
        if (verify(current.value) == Verification::Approved) {
            const auto selected = verify(input.value);
            return selected == Verification::Approved ? L"The installed component matches the approved build."
                                                      : verifyMessage(selected);
        }
    }
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec)
        return L"The player could not write to its component folder.";
    GUID id{};
    wchar_t tag[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, tag, 40))
        return L"Component staging failed.";
    Stage staged{directory / (std::wstring(tag) + L".tmp")};
    {
        Handle out{CreateFileW(staged.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr)};
        if (out.value == INVALID_HANDLE_VALUE)
            return L"The player could not stage the component.";
        const auto selected = verify(input.value, out.value);
        if (selected != Verification::Approved)
            return verifyMessage(selected);
        if (!FlushFileBuffers(out.value))
            return L"The component could not be saved.";
    }
    if (!MoveFileExW(staged.path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return L"Windows could not replace the component. Close playback in all player windows and try "
               L"again.";
    return L"The approved playback component is installed and ready for the next file.";
}
} // namespace lp
