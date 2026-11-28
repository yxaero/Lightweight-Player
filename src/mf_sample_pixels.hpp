#pragma once
#include <windows.h>

#include <bcrypt.h>
#include <mfobjects.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace mfprobe {
inline HRESULT copyPacked2D(IMF2DBuffer *buffer, std::vector<BYTE> &bytes) {
    DWORD length{};
    const auto hr = buffer->GetContiguousLength(&length);
    if (FAILED(hr))
        return hr;
    if (length != bytes.size())
        return E_INVALIDARG;
    return buffer->ContiguousCopyTo(bytes.data(), length);
}
inline std::string canonicalHash(const std::vector<BYTE> &bytes, unsigned width, unsigned height, bool packed,
                                 bool eight) {
    if (width == 0 || height == 0 || width > 384 || height > 64 || (width & 1) || (!packed && (height & 1)) ||
        (packed && eight))
        throw std::runtime_error("Invalid generated image layout");
    const auto stride = width * (packed ? 4u : eight ? 1u : 2u);
    const size_t expected = packed ? stride * height : stride * height * 3 / 2;
    if (bytes.size() != expected)
        throw std::runtime_error("Inconsistent packed image length");
    std::vector<BYTE> planar;
    planar.reserve(bytes.size());
    for (unsigned plane = 0; plane < 3; ++plane) {
        const auto rows = plane && !packed ? height / 2 : height;
        const auto cols = plane ? width / 2 : width;
        for (unsigned y = 0; y < rows; ++y)
            for (unsigned x = 0; x < cols; ++x) {
                const size_t index =
                    packed ? (plane ? 4 * x + (plane == 1 ? 1 : 3) : 2 * x) + 2 * width * y
                           : (plane ? width * height + width * y + 2 * x + plane - 1 : width * y + x);
                if (eight)
                    planar.push_back(bytes[index]);
                else {
                    const unsigned word =
                        bytes[2 * index] | (static_cast<unsigned>(bytes[2 * index + 1]) << 8);
                    if (word & 63u)
                        throw std::runtime_error(
                            "Returned words are not an exact left-aligned 10-bit representation");
                    const auto code = word >> 6;
                    planar.push_back(static_cast<BYTE>(code));
                    planar.push_back(static_cast<BYTE>(code >> 8));
                }
            }
    }
    BYTE digest[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, planar.data(), static_cast<ULONG>(planar.size()),
                   digest, sizeof(digest)) < 0)
        throw std::runtime_error("SHA-256 failed");
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto b : digest) {
        result += digits[b >> 4];
        result += digits[b & 15];
    }
    return result;
}
} // namespace mfprobe
