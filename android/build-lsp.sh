#!/bin/sh
# Builds libresidfp and libsidplayfp (the versions of the Makefile of ngsid, from third_party/*.tar.gz) as static libraries with the
# Android NDK. usage, in the repo root: sh android/build-lsp.sh [arm64-v8a|x86_64]   (ANDROID_HOME or ANDROID_NDK_HOME must point to the SDK / NDK)
# Output: third_party/android/<abi>/lib/libsidplayfp.a + libresidfp.a, the generated headers in third_party/android/<abi>/lsp (config.h differs per target)
# and the residfp headers in third_party/android/<abi>/rfp/include.
set -e
ABI=${1:-arm64-v8a}
R=$(cd "$(dirname "$0")/.." && pwd); cd "$R"
NDK=${ANDROID_NDK_HOME:-$(ls -d "${ANDROID_HOME:-$HOME/Android/Sdk}"/ndk/* | sort -V | tail -1)}
TC=$NDK/toolchains/llvm/prebuilt/linux-x86_64
API=26
case $ABI in
  arm64-v8a) TRIPLE=aarch64-linux-android; HOST=aarch64-linux-android ;;
  x86_64) TRIPLE=x86_64-linux-android; HOST=x86_64-linux-android ;;
  *) echo "unknown ABI $ABI"; exit 1 ;;
esac
VER=3.1.2; RVER=1.3.0
[ -d third_party/libsidplayfp-$VER ] || tar -xzf third_party/libsidplayfp-$VER.tar.gz -C third_party
[ -d third_party/libresidfp-$RVER ] || tar -xzf third_party/libresidfp-$RVER.tar.gz -C third_party
O="$R/third_party/android/$ABI"; rm -rf "$O"; mkdir -p "$O/rfpb" "$O/lsp" "$O/lib" "$O/rfp"
export CC="$TC/bin/$TRIPLE$API-clang" CXX="$TC/bin/$TRIPLE$API-clang++" AR="$TC/bin/llvm-ar" RANLIB="$TC/bin/llvm-ranlib" STRIP="$TC/bin/llvm-strip"
export CFLAGS="-O2 -fPIC" CXXFLAGS="-O2 -fPIC -std=c++14"
( cd "$O/rfpb" && "$R/third_party/libresidfp-$RVER/configure" --host=$HOST --disable-shared --enable-static --prefix="$O/rfp" > ../rfp.log 2>&1 )
make -C "$O/rfpb" -j$(nproc) >> "$O/rfp.log" 2>&1; make -C "$O/rfpb" install >> "$O/rfp.log" 2>&1
( cd "$O/lsp" && PKG_CONFIG_LIBDIR= PKG_CONFIG_PATH= "$R/third_party/libsidplayfp-$VER/configure" --host=$HOST --disable-shared --enable-static \
    --without-exsid --without-usbsid --disable-tests RESIDFP_CFLAGS="-I$O/rfp/include" RESIDFP_LIBS="-L$O/rfp/lib -lresidfp" > ../lsp.log 2>&1 )
grep -q '#define HAVE_RESIDFP 1' "$O/lsp/src/config.h" || { echo "libsidplayfp: libresidfp not found"; exit 1; }
make -C "$O/lsp" -j$(nproc) >> "$O/lsp.log" 2>&1
cp "$O/lsp/src/.libs/libsidplayfp.a" "$O/rfp/lib/libresidfp.a" "$O/lib/"
ls -l "$O/lib"
