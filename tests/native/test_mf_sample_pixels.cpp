#include "mf_sample_pixels.hpp"
#include <algorithm>
#include <iostream>
#include <mfapi.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
namespace {
void require(bool test, const char *reason) {
    if (!test)
        throw std::runtime_error(reason);
}
std::vector<BYTE> leftAligned(std::initializer_list<unsigned> words) {
    std::vector<BYTE> result;
    for (auto word : words) {
        result.push_back(static_cast<BYTE>(word << 6));
        result.push_back(static_cast<BYTE>(word >> 2));
    }
    return result;
}
void testImage(REFGUID format, const std::vector<BYTE> &raw, const std::string &expected) {
    const bool eight = format == MFVideoFormat_NV12,
               packed = format == MFVideoFormat_Y210 || format == MFVideoFormat_Y216;
    require(mfprobe::canonicalHash(raw, 4, 2, packed, eight) == expected,
            "Wrong planar hash for asymmetric samples");
}
void testPaddedBuffer() {
    ComPtr<IMFMediaBuffer> media;
    require(SUCCEEDED(MFCreate2DMediaBuffer(6, 4, MFVideoFormat_NV12.Data1, FALSE, &media)),
            "2D buffer creation");
    ComPtr<IMF2DBuffer2> buffer;
    require(SUCCEEDED(media.As(&buffer)), "2D buffer interface");
    BYTE *first{}, *base{};
    LONG pitch{};
    DWORD length{};
    require(SUCCEEDED(buffer->Lock2DSize(MF2DBuffer_LockFlags_Write, &first, &pitch, &base, &length)),
            "Lock2DSize");
    std::vector<BYTE> expected(36);
    for (unsigned i = 0; i < expected.size(); ++i)
        expected[i] = static_cast<BYTE>(5 * i + 13);
    const bool bounded =
        first == base && pitch > 6 && static_cast<unsigned long long>(pitch) * 5 + 6 <= length;
    if (bounded) {
        std::fill_n(base, length, 0xf1);
        for (unsigned row = 0; row < 6; ++row)
            std::copy_n(expected.data() + row * 6, 6, first + row * pitch);
    }
    require(SUCCEEDED(buffer->Unlock2D()), "Unlock2D");
    require(bounded, "Expected a positively pitched padded test allocation");
    std::vector<BYTE> got(36);
    require(SUCCEEDED(mfprobe::copyPacked2D(buffer.Get(), got)) && got == expected,
            "Padding or UV rows included");
    got.pop_back();
    require(FAILED(mfprobe::copyPacked2D(buffer.Get(), got)), "Accepted truncated destination");
    std::cout << "NV12 six-byte rows, actual pitch " << pitch << " bytes\n";
}
} // namespace
int main() {
    try {
        // Digests are SHA-256 of independently laid out Y, U and V reference planes.
        testImage(MFVideoFormat_NV12, {4, 8, 9, 21, 2, 202, 3, 101, 32, 240, 64, 108},
                  "fafa1c9ae0f1103fbc8791651293ba5ab7d5fd91d867e6351a2933d5af183165");
        testImage(MFVideoFormat_P010, leftAligned({1, 255, 511, 1023, 12, 43, 833, 56, 334, 548, 777, 987}),
                  "81d89d85f10e720008abcabf5782e5d9a312a728954070f2f49d8bd687619eec");
        auto packed =
            leftAligned({1, 334, 255, 548, 511, 777, 1023, 987, 12, 22, 43, 1000, 833, 911, 56, 13});
        for (auto *f : {&MFVideoFormat_Y210, &MFVideoFormat_Y216})
            testImage(*f, packed, "2017a4e84e6d439fc9abce341ff235b5eab56f9e06cbc2d651fee1b91e959864");
        packed[2] |= 1;
        bool rejected = false;
        try {
            (void)mfprobe::canonicalHash(packed, 4, 2, true, false);
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        require(rejected, "Accepted 16-bit Y216 codes with nonzero low bits as ten-bit output");
        require(SUCCEEDED(MFStartup(MF_VERSION)), "MF startup");
        struct End {
            ~End() { MFShutdown(); }
        } end;
        testPaddedBuffer();
        std::cout << "Four negotiated output layouts, 10-bit precision and padded rows verified\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
