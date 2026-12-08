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

for dll in \
    /ucrt64/bin/libcrypto-3-x64.dll \
    /ucrt64/bin/libssl-3-x64.dll \
    /ucrt64/bin/libgcc_s_seh-1.dll \
    /ucrt64/bin/libstdc++-6.dll \
    /ucrt64/bin/libwinpthread-1.dll; do
    if [[ -f "$dll" ]]; then
        cp -f "$dll" "$build_dir/"
    fi
done

echo "Windows desktop app: $desktop_app"
echo "Command-line agent:  $agent_app"
