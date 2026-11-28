#pragma once
#include <windows.h>

#include <bcrypt.h>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <vpl/mfxvideo.h>

// Produce the same visible planar byte order used by FFmpeg framehash. The caller
// maps the surface only during an explicitly requested validation pass.
inline std::string planar_sha256(const mfxFrameSurface1 &s) {
    const auto &f = s.Info;
    const auto &d = s.Data;
    const unsigned w = f.CropW, h = f.CropH, left = f.CropX, top = f.CropY;
    const size_t pitch = (static_cast<size_t>(d.PitchHigh) << 16) | d.PitchLow;
    const bool packed = f.FourCC == MFX_FOURCC_Y210 || f.FourCC == MFX_FOURCC_Y216;
    const bool eight = f.FourCC == MFX_FOURCC_NV12;
    if (!packed && !eight && f.FourCC != MFX_FOURCC_P010)
        throw std::runtime_error("Unimplemented validation pixel layout");
    if (!w || !h || w > 16384 || h > 16384 || f.BitDepthLuma < 8 || f.BitDepthLuma > 16 ||
        f.BitDepthChroma != f.BitDepthLuma || (left | w) % 2 || (!packed && (top | h) % 2) ||
        left + w > f.Width || top + h > f.Height || !d.Y || (!packed && !d.UV) ||
        pitch < (left + w) * (packed  ? 4u
                              : eight ? 1u
                                      : 2u))
        throw std::runtime_error("Invalid mapped surface layout");
    BCRYPT_HASH_HANDLE hash{};
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) < 0)
        throw std::runtime_error("BCryptCreateHash failed");
    struct Release {
        BCRYPT_HASH_HANDLE h;
        ~Release() { BCryptDestroyHash(h); }
    } release{hash};
    std::vector<unsigned char> row(w * 2u);
    for (unsigned plane = 0; plane < 3; ++plane) {
        const unsigned cols = plane ? w / 2 : w;
        const unsigned rows = plane && !packed ? h / 2 : h;
        const unsigned y0 = plane && !packed ? top / 2 : top;
        const unsigned x0 = plane ? left / 2 : left;
        for (unsigned y = 0; y < rows; ++y) {
            const auto *src = (plane && !packed ? d.UV : d.Y) + (y0 + y) * pitch;
            for (unsigned x = 0; x < cols; ++x) {
                const unsigned i = x + x0;
                if (eight)
                    row[x] = src[plane ? 2 * i + plane - 1 : i];
                else {
                    const unsigned word = packed ? (plane ? 4 * i + (plane == 1 ? 1 : 3) : 2 * i)
                                                 : (plane ? 2 * i + plane - 1 : i);
                    const auto value = static_cast<unsigned>(src[2 * word] |
                                                             (static_cast<unsigned>(src[2 * word + 1]) << 8));
                    const unsigned normalized = f.Shift ? value >> (16 - f.BitDepthLuma) : value;
                    row[2 * x] = static_cast<unsigned char>(normalized);
                    row[2 * x + 1] = static_cast<unsigned char>(normalized >> 8);
                }
            }
            if (BCryptHashData(hash, row.data(), cols * (eight ? 1 : 2), 0) < 0)
                throw std::runtime_error("BCryptHashData failed");
        }
    }
    unsigned char digest[32]{};
    if (BCryptFinishHash(hash, digest, 32, 0) < 0)
        throw std::runtime_error("BCryptFinishHash failed");
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (auto b : digest) {
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}
