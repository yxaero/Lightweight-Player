#pragma once

#include <objidl.h>
#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace lp {

// Constructs a self-contained clipboard data object. The caller owns the returned
// reference and decides whether to publish it to a window station's clipboard.
HRESULT frameDataObject(std::span<const BYTE> png, unsigned width, unsigned height, IDataObject **out);

struct CaptureRequest;
using FrameRequest = std::shared_ptr<CaptureRequest>;

// One reader and two waiting requests. Each command gets a distinct pipe, so a later
// source cannot supply pixels for an earlier command.
class FrameCaptures {
  public:
    explicit FrameCaptures(std::function<void(uint64_t, std::wstring)> notice);
    ~FrameCaptures();
    FrameRequest reserve(std::wstring sourceBase, std::wstring directory, bool clipboard,
                         uint64_t generation = 0);
    std::wstring prepare(const FrameRequest &request, DWORD process, unsigned width, unsigned height,
                         double sourceGamma = 0);
    int id(const FrameRequest &request) const;
    void reply(int id, bool success);
    void cancel();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace lp
