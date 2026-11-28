#include "player/navigation.hpp"
#include "player/share_path.hpp"

#include <iostream>

int main() {
    using lp::shareMediaPath;
    for (const auto input : {LR"(\\nas\video\Generated Movie.mp4)", LR"(\\192.0.2.1\my share\a\b.MKV)",
                             L"\\\\nas\\\u5f71\u7247\\\u5f55\u50cf.mov", LR"(\\nas\hidden$\name & 2.mp4)"}) {
        if (!shareMediaPath(input)) {
            std::cerr << "Conventional share file rejected\n";
            return 1;
        }
    }
    for (const auto input :
         {LR"(C:\video.mp4)", LR"(Z:relative.mp4)", LR"(\\nas)", LR"(\\nas\share)", LR"(\\nas\share\)",
          LR"(\\?\UNC\nas\share\video.mp4)", LR"(\\.\pipe\video.mp4)", LR"(\\nas\IPC$\video.mp4)",
          LR"(\\nas\PIPE\video.mp4)", LR"(\\nas\mailslot\video.mp4)", LR"(\\nas\share\..\other\video.mp4)",
          LR"(\\nas\share\video.mp4:stream)", LR"(\\nas\share\folder.\video.mp4)",
          LR"(\\nas@SSL\share\video.mp4)", LR"(\\nas\DavWWWRoot\video.mp4)", L"smb://nas/share/video.mp4",
          L"https://nas/share/video.mp4", L"\\\\nas\\share\\a\nb.mp4"}) {
        if (shareMediaPath(input)) {
            std::cerr << "Non-share or reserved path accepted\n";
            return 1;
        }
    }
    // The same media filter is applied before any UNC or mapped-drive I/O.
    if (lp::selectedMediaName(L"list.m3u8") || lp::selectedMediaName(L"list.pls") ||
        lp::selectedMediaName(L"source.url") || !lp::selectedMediaName(L"generated.MP4"))
        return 1;
    return 0;
}
