#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The prebuilt pi32v2 LLVM toolchain (jvitkauskas/pi32v2-llvm), for building LOOM natively on this Mac: no Docker, no
# JieLi toolchain. Unpacks into build/pi32v2-llvm-<version>/ (git-ignored); that directory is what PI32V2_LLVM names.
#   sh tools/fetch_llvm_toolchain.sh
# The archive's SHA256 is pinned here (the release's SHA256SUMS on 2026-12-24, the toolchain RESON-8 builds with),
# not read from the release: a replaced release fails instead of installing. A new version: a new V and SHA.
set -eu
cd "$(dirname "$0")/.."
V=23.1.8-5
SHA=102d3fcf95e2fea6411d816d062288df16755ce949b1dfeb6e84767389c1f83a
URL=https://github.com/jvitkauskas/pi32v2-llvm/releases/download/pi32v2-$V
PKG=pi32v2-llvm-$V-macos-arm64.tar.xz
OUT=build/pi32v2-llvm-$V
mkdir -p build
rm -f "build/$PKG.part"
curl -fL --retry 3 -o "build/$PKG.part" "$URL/$PKG"   # (a download cut short is never kept for the next run)
got=$(shasum -a 256 "build/$PKG.part" | cut -d' ' -f1)
if [ "$got" != "$SHA" ]; then
    rm -f "build/$PKG.part"
    echo "fetch_llvm_toolchain: $PKG has SHA256 $got, expected $SHA" >&2
    exit 1
fi
rm -rf "$OUT" "build/${PKG%.tar.xz}"
tar -xJf "build/$PKG.part" -C build
mv "build/${PKG%.tar.xz}" "$OUT"          # (the archive's own top directory keeps the platform in its name)
rm -f "build/$PKG.part"
for t in clang ld.lld llvm-objdump llvm-objcopy llvm-ar llvm-nm llvm-readelf; do
    [ -x "$OUT/bin/$t" ] || { echo "fetch_llvm_toolchain: $OUT/bin/$t is missing" >&2; exit 1; }
done
cat "$OUT/VERSION"
"$OUT/bin/clang" --version
echo "toolchain: $OUT ($(file -b "$OUT/bin/clang" | cut -d, -f1-2))"
