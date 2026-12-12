#!/bin/sh
# Builds, tests and packages Encore on Linux or macOS: dist/encore-<version>-<platform>.zip.
# Needs Python 3, CMake 3.20+, a C++17 compiler; Ninja when found.
set -e
cd "$(dirname "$0")"
[ "$1" = clean ] && rm -rf build
SDK=$(python3 tools/fetch_sdk.py)
if command -v ninja >/dev/null 2>&1; then
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
else
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
fi
cmake --build build
ctest --test-dir build --output-on-failure
python3 "$SDK/tools/package_mod.py" build/package/encore -o dist
echo "Done: the archive is in dist/. In the OpenRAC launcher: Mods, Add a mod, and choose it."
