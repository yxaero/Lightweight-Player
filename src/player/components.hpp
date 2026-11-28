#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace lp {
struct CameraDevice {
    std::wstring label, selector;
};
struct CameraList {
    std::vector<CameraDevice> devices;
    std::wstring error;
};
CameraList enumerateCameras();
std::wstring installRuntime(const std::filesystem::path &source);
} // namespace lp
