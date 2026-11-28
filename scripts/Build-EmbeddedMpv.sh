#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=1767225600
cold="$(cygpath -u "$EMBED_COLD_ROOT")"
native="$(cygpath -u "$LIC_NATIVE_TOOLS")"
export PATH="$native:/clang64/bin:/usr/bin"
export CC=clang CXX=clang++ AR=llvm-ar NM=llvm-nm STRIP=llvm-strip WINDRES=llvm-windres
export LDFLAGS=-Wl,--no-insert-timestamp
prefix="$(cygpath -am "$cold/component-first/stage/opt/lightweight-player")"
bridge="$prefix/lib/pkgconfig"
systempc="$(cygpath -m /clang64/lib/pkgconfig)"
export MSYS2_ENV_CONV_EXCL='PKG_CONFIG_PATH;PKG_CONFIG_LIBDIR'
export PKG_CONFIG_PATH="$bridge;$systempc"
export PKG_CONFIG_LIBDIR="$PKG_CONFIG_PATH"
pkgconf --variable=prefix libavcodec | grep -Fq "$prefix"
meson setup build "$(cygpath -am sources/mpv-b0841e8c4d156b8403dc1876c4cbd9011eb583f3)" \
    --buildtype=release --strip --wrap-mode=nodownload --prefix=C:/LightweightPlayerCandidate \
    -Dauto_features=disabled -Db_ndebug=true -Dlua=lua5.1 -Dwin32-threads=enabled \
    -Dbuild-date=false -Dcplayer=false -Dlibmpv=true -Dgpl=true -Dwasapi=enabled \
    -Dlibavdevice=enabled -Dgl=disabled -Dshaderc=enabled -Dspirv-cross=enabled \
    -Dd3d11=enabled -Dd3d-hwaccel=enabled > configure.log 2>&1
ninja -C build -j4 > build.log 2>&1

