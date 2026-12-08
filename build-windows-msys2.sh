#!/usr/bin/env bash
set -euo pipefail

project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$project_root/build-windows"

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
    echo "Please run this script from the MSYS2 UCRT64 terminal." >&2
    echo "Start: C:\\msys64\\ucrt64.exe" >&2
    exit 1
fi

command -v cmake >/dev/null || { echo "cmake is missing; install mingw-w64-ucrt-x86_64-cmake" >&2; exit 1; }
command -v ninja >/dev/null || { echo "ninja is missing; install mingw-w64-ucrt-x86_64-ninja" >&2; exit 1; }
command -v g++ >/dev/null || { echo "g++ is missing; install mingw-w64-ucrt-x86_64-gcc" >&2; exit 1; }

cmake -S "$project_root" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH=/ucrt64 \
    -DOPENSSL_ROOT_DIR=/ucrt64 \
    -DLAN_KVM_BUILD_APP=ON \
    -DLAN_KVM_BUILD_TESTS=ON

cmake --build "$build_dir" --parallel
ctest --test-dir "$build_dir" --output-on-failure

desktop_app="$build_dir/lan-kvm-desktop.exe"
agent_app="$build_dir/lan-kvm-agent.exe"
[[ -f "$desktop_app" ]] || { echo "Missing $desktop_app" >&2; exit 1; }
[[ -f "$agent_app" ]] || { echo "Missing $agent_app" >&2; exit 1; }

# Copy the runtime DLLs next to the executables. The OpenSSL ABI suffix can
# change between MSYS2 package updates (for example, -3-x64 and -4-x64).
shopt -s nullglob
runtime_dlls=(
    /ucrt64/bin/libcrypto-*-x64.dll
    /ucrt64/bin/libssl-*-x64.dll
    /ucrt64/bin/libgcc_s_seh-1.dll
    /ucrt64/bin/libstdc++-6.dll
    /ucrt64/bin/libwinpthread-1.dll
)
if (( ${#runtime_dlls[@]} == 0 )); then
    echo "Could not find MSYS2 runtime DLLs under /ucrt64/bin" >&2
    exit 1
fi
cp -f "${runtime_dlls[@]}" "$build_dir/"

echo "Windows desktop app: $desktop_app"
echo "Command-line agent:  $agent_app"
