#include "capture.hpp"

#include <objbase.h>
#include <ole2.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace lp {
namespace {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
constexpr size_t maxPixels = 4096ull * 2304;
constexpr size_t maxPng = maxPixels * 4 + 1024 * 1024;
constexpr DWORD timeout = 15000;
struct OwnedHandle {
    HANDLE h{};
    OwnedHandle() = default;
    explicit OwnedHandle(HANDLE value) : h(value == INVALID_HANDLE_VALUE ? nullptr : value) {}
    OwnedHandle(const OwnedHandle &) = delete;
    OwnedHandle &operator=(const OwnedHandle &) = delete;
    ~OwnedHandle() {
        if (h)
            CloseHandle(h);
    }
};

std::wstring uniqueName() {
    GUID guid{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, 40))
        return {};
    return text;
}

std::wstring timestamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t out[32]{};
    swprintf_s(out, L"%04u%02u%02u-%02u%02u%02u", time.wYear, time.wMonth, time.wDay, time.wHour,
               time.wMinute, time.wSecond);
    return out;
}
uint32_t big32(const BYTE *p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
}

// The capture worker is an OLE single-threaded apartment and owns the OLE clipboard window after
// a clipboard copy. Other applications send that window messages (for example when they empty the
// clipboard), and their call blocks until this thread retrieves messages. Every wait on this thread
// therefore dispatches sent and posted messages. Return values match WaitForMultipleObjects.
DWORD pumpWait(DWORD count, const HANDLE *handles, DWORD timeoutMs) {
    const auto start = GetTickCount64();
    for (;;) {
        DWORD remaining = timeoutMs;
        if (timeoutMs != INFINITE) {
            const auto elapsed = GetTickCount64() - start;
            remaining = elapsed >= timeoutMs ? 0 : static_cast<DWORD>(timeoutMs - elapsed);
        }
        const DWORD result =
            MsgWaitForMultipleObjectsEx(count, handles, remaining, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result != WAIT_OBJECT_0 + count)
            return result;
        // Nothing posts WM_QUIT to this worker; it is discarded rather than ending the apartment early.
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            if (message.message != WM_QUIT)
                DispatchMessageW(&message);
    }
}

// Keep only image data and attach a standard sRGB tag to the finished output.
bool tagSrgb(std::vector<BYTE> &png, unsigned width, unsigned height) {
    constexpr BYTE signature[]{137, 80, 78, 71, 13, 10, 26, 10};
    constexpr BYTE srgb[]{0, 0, 0, 1, 's', 'R', 'G', 'B', 0, 0xae, 0xce, 0x1c, 0xe9};
    if (png.size() < 45 || memcmp(png.data(), signature, 8) || big32(&png[8]) != 13 ||
        memcmp(&png[12], "IHDR", 4) || big32(&png[16]) != width || big32(&png[20]) != height ||
        png[24] != 8 || (png[25] != 2 && png[25] != 6))
        return false;
    size_t input = 33, output = 33;
    bool pixels = false, ended = false;
    while (input + 12 <= png.size()) {
        size_t size = big32(&png[input]);
        if (size > png.size() - input - 12 || ended)
            return false;
        const BYTE *name = &png[input + 4];
        bool data = !memcmp(name, "IDAT", 4);
        ended = !memcmp(name, "IEND", 4);
        if (ended && size)
            return false;
        if (data || ended) {
            memmove(&png[output], &png[input], size + 12);
            output += size + 12;
        } else if (!(name[0] & 32) && memcmp(name, "PLTE", 4))
            return false;
        pixels |= data;
        input += size + 12;
    }
    if (!ended || !pixels || input != png.size())
        return false;
    png.resize(output);
    png.insert(png.begin() + 33, std::begin(srgb), std::end(srgb));
    return true;
}

// Pins every directory against rename while saving. Reject network drives, junctions
// and redirected/cloud placeholders before opening or creating anything beneath them.
struct Destination {
    std::vector<std::unique_ptr<OwnedHandle>> locks;
    fs::path directory;
    bool open(const std::wstring &requested) {
        if (requested.empty()) {
            PWSTR pictures{};
            if (FAILED(SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_DONT_VERIFY, nullptr, &pictures)))
                return false;
            directory = fs::path(pictures) / L"Player Captures";
            CoTaskMemFree(pictures);
        } else
            directory = requested;
        directory = directory.lexically_normal();
        auto path = directory.native();
        if (path.size() < 3 || !iswalpha(path[0]) || path[1] != L':' || path[2] != L'\\' ||
            path.find(L':', 2) != path.npos || path.find(L'\0') != path.npos)
            return false;
        const auto drive = GetDriveTypeW(directory.root_path().c_str());
        if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK)
            return false;
        auto current = directory.root_path();
        for (const auto &part : directory.relative_path()) {
            if (part.empty())
                continue;
            current /= part;
            if (requested.empty() && current == directory && !CreateDirectoryW(current.c_str(), nullptr) &&
                GetLastError() != ERROR_ALREADY_EXISTS)
                return false;
            // FILE_TRAVERSE makes the open subject to share checks, so the missing FILE_SHARE_DELETE
            // really blocks a rename. An attribute-only handle does not (verified on NTFS). Fall back to
            // the attribute-only pin if an unusual ACL denies traverse access.
            constexpr DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
            HANDLE raw =
                CreateFileW(current.c_str(), FILE_READ_ATTRIBUTES | FILE_TRAVERSE | SYNCHRONIZE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, flags, nullptr);
            // The weaker pin keeps the previous behavior when the stronger one is denied or conflicts with an
            // existing handle that does not share read access.
            if (raw == INVALID_HANDLE_VALUE &&
                (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION))
                raw = CreateFileW(current.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, flags, nullptr);
            auto handle = std::make_unique<OwnedHandle>(raw);
            BY_HANDLE_FILE_INFORMATION info{};
            if (!handle->h || !GetFileInformationByHandle(handle->h, &info) ||
                !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                return false;
            locks.push_back(std::move(handle));
        }
        return true;
    }
};

std::wstring save(const std::wstring &directory, const std::wstring &base, const std::vector<BYTE> &png,
                  HANDLE cancel) {
    Destination dest;
    if (!dest.open(directory))
        return L"Choose a writable local capture folder.";
    const auto token = uniqueName();
    if (token.empty())
        return L"Could not create a capture file.";
    const auto temporary = dest.directory / (L".lp-" + token + L".tmp");
    OwnedHandle file(CreateFileW(temporary.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.h)
        return L"Could not write to the capture folder.";
    // Until the final rename succeeds, cleanup is automatic, even on process termination.
    FILE_DISPOSITION_INFO disposition{TRUE};
    bool marked = SetFileInformationByHandle(file.h, FileDispositionInfo, &disposition, sizeof(disposition));
    DWORD written{};
    bool complete = marked &&
                    WriteFile(file.h, png.data(), static_cast<DWORD>(png.size()), &written, nullptr) &&
                    written == png.size() && FlushFileBuffers(file.h);
    if (!complete || WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0)
        return L"Capture was not saved.";
    disposition.DeleteFile = FALSE;
    if (!SetFileInformationByHandle(file.h, FileDispositionInfo, &disposition, sizeof(disposition)))
        return L"Capture was not saved.";
    static std::atomic_uint64_t sequence{};
    for (unsigned attempt = 0; attempt < 256; ++attempt) {
        const auto final = dest.directory / (base + L"_" + std::to_wstring(++sequence) + L".png");
        const auto bytes = static_cast<DWORD>(final.native().size() * sizeof(wchar_t));
        std::vector<BYTE> storage(sizeof(FILE_RENAME_INFO) + bytes);
        auto *rename = reinterpret_cast<FILE_RENAME_INFO *>(storage.data());
        rename->ReplaceIfExists = FALSE;
        rename->FileNameLength = bytes;
        memcpy(rename->FileName, final.c_str(), bytes);
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0)
            break;
        if (SetFileInformationByHandle(file.h, FileRenameInfo, rename, static_cast<DWORD>(storage.size())))
            return L"Frame saved to " + final.filename().native();
        DWORD error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
            break;
    }
    disposition.DeleteFile = TRUE;
    SetFileInformationByHandle(file.h, FileDispositionInfo, &disposition, sizeof(disposition));
    return L"Capture was not saved.";
}

} // namespace
HRESULT frameDataObject(std::span<const BYTE> png, unsigned width, unsigned height, IDataObject **out) {
    if (!out)
        return E_POINTER;
    *out = nullptr;
    if (png.empty() || png.size() > maxPng || !width || !height || uint64_t(width) * height > maxPixels)
        return E_INVALIDARG;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(
            stream->InitializeFromMemory(const_cast<BYTE *>(png.data()), static_cast<DWORD>(png.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)))
        return E_FAIL;
    UINT decodedWidth{}, decodedHeight{};
    if (FAILED(frame->GetSize(&decodedWidth, &decodedHeight)) || decodedWidth != width ||
        decodedHeight != height)
        return E_INVALIDARG;
    const auto pixelBytes = width * height * 4;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPV5HEADER) + pixelBytes);
    auto *header = memory ? static_cast<BITMAPV5HEADER *>(GlobalLock(memory)) : nullptr;
    if (!header) {
        GlobalFree(memory);
        return E_OUTOFMEMORY;
    }
    header->bV5Size = sizeof(*header);
    header->bV5Width = static_cast<LONG>(width);
    header->bV5Height = -static_cast<LONG>(height);
    header->bV5Planes = 1;
    header->bV5BitCount = 32;
    header->bV5Compression = BI_BITFIELDS;
    header->bV5SizeImage = pixelBytes;
    header->bV5RedMask = 0xff0000;
    header->bV5GreenMask = 0xff00;
    header->bV5BlueMask = 0xff;
    header->bV5CSType = LCS_sRGB;
    header->bV5Intent = LCS_GM_IMAGES;
    HRESULT result =
        converter->CopyPixels(nullptr, width * 4, pixelBytes, reinterpret_cast<BYTE *>(header + 1));
    GlobalUnlock(memory);
    ComPtr<IDataObject> data;
    if (SUCCEEDED(result))
        result = SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
    FORMATETC format{CF_DIBV5, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = memory;
    if (SUCCEEDED(result))
        result = data->SetData(&format, &medium, TRUE);
    if (FAILED(result)) {
        GlobalFree(memory);
        return result;
    }
    *out = data.Detach();
    return S_OK;
}
namespace {
std::wstring copy(const std::vector<BYTE> &png, unsigned width, unsigned height, HANDLE cancel) {
    ComPtr<IDataObject> data;
    HRESULT result = frameDataObject(png, width, height, &data);
    if (FAILED(result))
        return L"Could not prepare the clipboard image.";
    // Prepare all data before replacing the clipboard. Retain the prior data object
    // for recovery if a clipboard manager interrupts publication.
    ComPtr<IDataObject> previous;
    if (FAILED(OleGetClipboard(&previous)) || WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0)
        return L"Clipboard busy or capture canceled.";
    result = OleSetClipboard(data.Get());
    if (FAILED(result))
        return L"Could not copy the frame to the clipboard.";
    if (FAILED(OleFlushClipboard())) {
        if (OleIsCurrentClipboard(data.Get()) == S_OK) {
            if (SUCCEEDED(OleSetClipboard(previous.Get())))
                OleFlushClipboard();
        }
        return L"Could not copy the frame to the clipboard.";
    }
    return L"Frame copied to clipboard.";
}
} // namespace

struct CaptureRequest {
    int id{};
    uint64_t generation{};
    std::wstring base, directory, name;
    bool clipboard{};
    DWORD process{};
    unsigned width{}, height{};
    double gamma{};
    OwnedHandle armed{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OwnedHandle canceled{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OwnedHandle replied{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OwnedHandle ioEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OwnedHandle pipe;
    OVERLAPPED connect{};
    bool connecting{};
    std::atomic_bool success{};
    ~CaptureRequest() {
        if (connecting) {
            DWORD count{};
            CancelIoEx(pipe.h, &connect);
            GetOverlappedResult(pipe.h, &connect, &count, TRUE);
        }
    }
};

namespace {
// BT.1886 uses an ideal black reference. Other supported power-law transfers use
// their specified exponent. Rec.709 and sRGB have identical primary chromaticities.
bool convertTransfer(CaptureRequest &r, std::vector<BYTE> &png) {
    if (!r.gamma)
        return tagSrgb(png, r.width, r.height);
    if (png.size() < 33 || big32(&png[16]) != r.width || big32(&png[20]) != r.height || png[24] != 8)
        return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> input;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> source;
    ComPtr<IStream> output;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> target;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&input)) ||
        FAILED(input->InitializeFromMemory(png.data(), static_cast<DWORD>(png.size()))) ||
        FAILED(factory->CreateDecoderFromStream(input.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&source)) ||
        FAILED(source->Initialize(frame.Get(), format, WICBitmapDitherTypeNone, nullptr, 0,
                                  WICBitmapPaletteTypeCustom)) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &output)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&target, nullptr)) || FAILED(target->Initialize(nullptr)) ||
        FAILED(target->SetSize(r.width, r.height)) || FAILED(target->SetPixelFormat(&format)) ||
        format != GUID_WICPixelFormat24bppBGR)
        return false;
    std::array<BYTE, 256> lut{};
    for (size_t i = 0; i < lut.size(); ++i) {
        double linear = std::pow(static_cast<double>(i) / 255, r.gamma);
        double srgb = linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - 0.055;
        lut[i] = static_cast<BYTE>(std::lround(srgb * 255));
    }
    const UINT stride = r.width * 3;
    std::vector<BYTE> strip(stride * std::min(32u, r.height));
    for (UINT y = 0; y < r.height; y += 32) {
        UINT rows = std::min(32u, r.height - y), size = rows * stride;
        WICRect region{0, static_cast<INT>(y), static_cast<INT>(r.width), static_cast<INT>(rows)};
        if (WaitForSingleObject(r.canceled.h, 0) == WAIT_OBJECT_0 ||
            FAILED(source->CopyPixels(&region, stride, size, strip.data())))
            return false;
        for (size_t i = 0; i < size; ++i)
            strip[i] = lut[strip[i]];
        if (FAILED(target->WritePixels(rows, stride, size, strip.data())))
            return false;
    }
    STATSTG stat{};
    if (FAILED(target->Commit()) || FAILED(encoder->Commit()) ||
        FAILED(output->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart > maxPng ||
        FAILED(output->Seek({}, STREAM_SEEK_SET, nullptr)))
        return false;
    // The input stream retains a pointer into png until the decoder and source release it.
    source.Reset();
    frame.Reset();
    decoder.Reset();
    input.Reset();
    png.resize(static_cast<size_t>(stat.cbSize.QuadPart));
    ULONG read{};
    return SUCCEEDED(output->Read(png.data(), static_cast<ULONG>(png.size()), &read)) && read == png.size() &&
           tagSrgb(png, r.width, r.height);
}
bool collect(CaptureRequest &r, std::vector<BYTE> &png) {
    HANDLE setup[]{r.canceled.h, r.armed.h, r.replied.h};
    if (pumpWait(3, setup, timeout) != WAIT_OBJECT_0 + 1 || !r.pipe.h)
        return false;
    const ULONGLONG deadline = GetTickCount64() + timeout;
    auto &op = r.connect;
    auto complete = [&](DWORD &count) {
        HANDLE wait[]{r.canceled.h, r.ioEvent.h, r.replied.h};
        auto now = GetTickCount64();
        DWORD remaining = now >= deadline ? 0 : static_cast<DWORD>(deadline - now);
        // A successful command reply can precede our final pipe read. It guarantees
        // the writer closed; finish draining until EOF instead of treating it as cancel.
        const auto result = pumpWait(r.success ? 2 : 3, wait, remaining);
        if (result != WAIT_OBJECT_0 + 1 && !(result == WAIT_OBJECT_0 + 2 && r.success)) {
            CancelIoEx(r.pipe.h, &op);
            GetOverlappedResult(r.pipe.h, &op, &count, TRUE);
            SetLastError(ERROR_OPERATION_ABORTED);
            return false;
        }
        return GetOverlappedResult(r.pipe.h, &op, &count, TRUE) != FALSE;
    };
    DWORD count{};
    if (r.connecting) {
        const bool connected = complete(count);
        r.connecting = false;
        if (!connected)
            return false;
    }
    ULONG pid{};
    if (!GetNamedPipeClientProcessId(r.pipe.h, &pid) || pid != r.process)
        return false;
    std::array<BYTE, 64 * 1024> buffer;
    for (;;) {
        if (GetTickCount64() >= deadline || WaitForSingleObject(r.canceled.h, 0) == WAIT_OBJECT_0)
            return false;
        ResetEvent(r.ioEvent.h);
        op = {};
        op.hEvent = r.ioEvent.h;
        if (!ReadFile(r.pipe.h, buffer.data(), static_cast<DWORD>(buffer.size()), &count, &op)) {
            DWORD error = GetLastError();
            if (error == ERROR_IO_PENDING && !complete(count))
                error = GetLastError();
            else if (error == ERROR_IO_PENDING)
                error = ERROR_SUCCESS;
            if (error == ERROR_BROKEN_PIPE)
                break;
            if (error != ERROR_SUCCESS)
                return false;
        }
        if (!count)
            break;
        if (count > maxPng - png.size())
            return false;
        png.insert(png.end(), buffer.begin(), buffer.begin() + count);
    }
    HANDLE done[]{r.canceled.h, r.replied.h};
    return pumpWait(2, done, timeout) == WAIT_OBJECT_0 + 1 && r.success && convertTransfer(r, png);
}
} // namespace

struct FrameCaptures::Impl {
    std::function<void(uint64_t, std::wstring)> notice;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<FrameRequest> jobs;
    int next = 1000;
    bool closing = false;
    // Auto-reset. Wakes the apartment thread for new work or shutdown while it keeps pumping messages.
    OwnedHandle work{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    std::thread thread;
    explicit Impl(std::function<void(uint64_t, std::wstring)> callback)
        : notice(std::move(callback)), thread([this] { run(); }) {}
    ~Impl() {
        {
            std::lock_guard lock(mutex);
            closing = true;
            for (const auto &job : jobs)
                SetEvent(job->canceled.h);
        }
        if (work.h)
            SetEvent(work.h);
        wake.notify_one();
        thread.join();
    }
    void signal() {
        if (work.h)
            SetEvent(work.h);
        wake.notify_one();
    }
    void run() noexcept {
        HRESULT ole = OleInitialize(nullptr);
        for (;;) {
            FrameRequest job;
            try {
                if (work.h) {
                    {
                        std::lock_guard lock(mutex);
                        if (closing)
                            break;
                        if (!jobs.empty())
                            job = jobs.front();
                    }
                    if (!job) {
                        pumpWait(1, &work.h, INFINITE);
                        continue;
                    }
                } else {
                    std::unique_lock lock(mutex);
                    wake.wait(lock, [&] { return closing || !jobs.empty(); });
                    if (closing)
                        break;
                    job = jobs.front();
                }
            } catch (...) {
                break; // Lock failure. The owner's join still completes.
            }
            std::wstring message;
            try {
                message = L"Could not capture this frame.";
                std::vector<BYTE> png;
                if (collect(*job, png))
                    message = job->clipboard
                                  ? (SUCCEEDED(ole) ? copy(png, job->width, job->height, job->canceled.h)
                                                    : L"Clipboard unavailable.")
                                  : save(job->directory, job->base, png, job->canceled.h);
                if (WaitForSingleObject(job->canceled.h, 0) == WAIT_OBJECT_0)
                    message = L"Frame capture canceled.";
            } catch (...) {
                message.clear(); // Reported below without allocating while memory is short.
            }
            try {
                {
                    std::lock_guard lock(mutex);
                    jobs.pop_front();
                }
                notice(job->generation,
                       message.empty() ? L"Insufficient resources for frame capture." : std::move(message));
            } catch (...) {
                // The notice is best effort; the request has completed and left the queue.
            }
        }
        if (SUCCEEDED(ole))
            OleUninitialize();
    }
};

FrameCaptures::FrameCaptures(std::function<void(uint64_t, std::wstring)> notice)
    : impl_(std::make_unique<Impl>(std::move(notice))) {}
FrameCaptures::~FrameCaptures() = default;
FrameRequest FrameCaptures::reserve(std::wstring sourceBase, std::wstring directory, bool clipboard,
                                    uint64_t generation) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->jobs.size() >= 3 || impl_->closing)
        return {};
    auto job = std::make_shared<CaptureRequest>();
    if (!job->armed.h || !job->canceled.h || !job->replied.h || !job->ioEvent.h)
        return {};
    job->id = impl_->next++;
    if (impl_->next == 65536)
        impl_->next = 1000;
    if (!clipboard) {
        for (auto &ch : sourceBase)
            if (ch < 32 || wcschr(L"<>:\"/\\|?*", ch))
                ch = L'_';
        sourceBase.resize(std::min<size_t>(sourceBase.size(), 120));
        if (!sourceBase.empty() && IS_HIGH_SURROGATE(sourceBase.back()))
            sourceBase.pop_back();
        job->base = (sourceBase.empty() ? L"Frame" : sourceBase) + L"_" + timestamp();
        job->directory = std::move(directory);
    }
    job->clipboard = clipboard;
    job->generation = generation;
    impl_->jobs.push_back(job);
    impl_->signal();
    return job;
}
std::wstring FrameCaptures::prepare(const FrameRequest &job, DWORD process, unsigned width, unsigned height,
                                    double sourceGamma) {
    if (!width || !height || uint64_t(width) * height > maxPixels || !std::isfinite(sourceGamma) ||
        (sourceGamma != 0 && (sourceGamma < 1.8 || sourceGamma > 2.8)) ||
        WaitForSingleObject(job->canceled.h, 0) == WAIT_OBJECT_0)
        return {};
    const auto guid = uniqueName();
    if (guid.empty())
        return {};
    job->name = L"\\\\.\\pipe\\LightweightPlayer-Frame-" + guid + L".png";
    job->pipe.h = CreateNamedPipeW(
        job->name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 65536, 0,
        nullptr);
    if (job->pipe.h == INVALID_HANDLE_VALUE) {
        job->pipe.h = nullptr;
        return {};
    }
    job->process = process;
    job->width = width;
    job->height = height;
    job->gamma = sourceGamma;
    job->connect.hEvent = job->ioEvent.h;
    if (!ConnectNamedPipe(job->pipe.h, &job->connect)) {
        auto error = GetLastError();
        if (error != ERROR_IO_PENDING && error != ERROR_PIPE_CONNECTED)
            return {};
        job->connecting = error == ERROR_IO_PENDING;
    }
    SetEvent(job->armed.h);
    return job->name;
}
int FrameCaptures::id(const FrameRequest &request) const { return request->id; }
void FrameCaptures::reply(int id, bool success) {
    std::lock_guard lock(impl_->mutex);
    for (const auto &job : impl_->jobs)
        if (job->id == id) {
            job->success = success;
            SetEvent(job->replied.h);
            return;
        }
}
void FrameCaptures::cancel() {
    std::lock_guard lock(impl_->mutex);
    for (const auto &job : impl_->jobs)
        SetEvent(job->canceled.h);
}
} // namespace lp
