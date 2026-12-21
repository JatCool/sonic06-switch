#!/usr/bin/env bash
# Static ffmpeg 7.1 for Switch with ffmpeg-core's xmaframes decoder (devkitPro's switch-ffmpeg lacks it).
# Run in devkitPro's msys2:  C:/devkitPro/msys2/usr/bin/env MSYSTEM=MSYS C:/devkitPro/msys2/usr/bin/bash -l toolchains/build_switch_ffmpeg.sh
# HOST_CC must point at any native gcc (ffmpeg builds small host tools); devkitPro's msys2 has none.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/out/ffmpeg-switch-src"
PREFIX="$ROOT/out/ffmpeg-switch"
VER=7.1
: "${HOST_CC:=$(command -v gcc || echo /c/Users/$USER/AppData/Local/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin/gcc.exe)}"

export DEVKITPRO=/opt/devkitpro
export PATH="$DEVKITPRO/devkitA64/bin:$PATH"

mkdir -p "$SRC" && cd "$SRC"
if [ ! -d "ffmpeg-$VER" ]; then
    curl -fL -o "ffmpeg-$VER.tar.xz" "https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz"
    tar xf "ffmpeg-$VER.tar.xz" && rm "ffmpeg-$VER.tar.xz"

    # The real patch is embedded (as a vcpkg port file) in ffmpeg-core's patch, one '+' deep.
    awk '/^\+\+\+ b\/ports\/ffmpeg\/0008-xmaframes.patch/{f=1; next} f && /^diff --git/{exit} f && /^\+/{print substr($0, 2)}' \
        "$ROOT/thirdparty/ffmpeg-core/ffmpeg.patch" > 0008-xmaframes.patch
    # codec_id.h's hunk targets a newer ffmpeg (anchors G728/AHX); 7.1 gets the enum by hand below.
    (cd "ffmpeg-$VER" && patch -p1 --forward < ../0008-xmaframes.patch || true)
    grep -q AV_CODEC_ID_XMAFRAMES "ffmpeg-$VER/libavcodec/codec_id.h" ||
        sed -i 's/^    AV_CODEC_ID_LC3,$/    AV_CODEC_ID_LC3,\n    AV_CODEC_ID_XMAFRAMES,/' "ffmpeg-$VER/libavcodec/codec_id.h"
    for f in allcodecs.c codec_desc.c codec_id.h wmaprodec.c; do
        grep -qi xmaframes "ffmpeg-$VER/libavcodec/$f" || { echo "xmaframes patch missing in $f"; exit 1; }
    done
fi

rm -rf bld && mkdir bld && cd bld
CF="-O2 -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIC -ftls-model=local-exec -D__SWITCH__ -D_GNU_SOURCE -isystem $DEVKITPRO/libnx/include"
# Decoder/demuxer set from ffmpeg-core's vcpkg portfile (what the PC build ships).
"../ffmpeg-$VER/configure" --prefix="$PREFIX" \
    --host-cc="$HOST_CC" --cross-prefix=aarch64-none-elf- --enable-cross-compile --arch=aarch64 --target-os=none \
    --enable-static --disable-shared --enable-pic --disable-runtime-cpudetect \
    --disable-programs --disable-doc --disable-network --disable-debug --disable-autodetect \
    --disable-everything --disable-avdevice --disable-avfilter --disable-postproc \
    --enable-decoder=xmaframes,xma1,xma2,wmv3,wmav2,wmapro,theora,vorbis,h264,aac,flac,opus,mp3float,pcm_s16le,pcm_s24le,pcm_f32le \
    --enable-demuxer=asf,ogg,mov,wav,flac,mp3 \
    --enable-parser=vorbis,h264,aac,flac,opus,mpegaudio \
    --enable-protocol=file \
    --extra-cflags="$CF" --extra-cxxflags="$CF" \
    --extra-ldflags="-specs=$DEVKITPRO/libnx/switch.specs -L$DEVKITPRO/libnx/lib"
make -j"$(nproc)" && make install
cd .. && rm -rf bld
aarch64-none-elf-nm "$PREFIX/lib/libavcodec.a" | grep -q ff_xmaframes_decoder && echo "OK: xmaframes in $PREFIX"
