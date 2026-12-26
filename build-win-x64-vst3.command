#!/bin/sh

set -eu

export NO_COLOR=1
export CLICOLOR=0
export CLICOLOR_FORCE=0
export CMAKE_COLOR_DIAGNOSTICS=OFF
export TERM=dumb
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"

warning_counts_file=$(mktemp)

ava_run_with_warnings() {
    status_file=$(mktemp)
    (
        set +e
        "$@"
        printf '%s' "$?" > "$status_file"
    ) 2>&1 | awk -v counts_file="$warning_counts_file" '
        BEGIN { count = 0 }
        {
            lower = tolower($0)
            if (lower ~ /warning/ && lower !~ /warnings? generated/) {
                ++count
                print "\033[38;5;208m" $0 "\033[0m"
            } else {
                print $0
            }
            fflush()
        }
        END { print count >> counts_file }
    '
    status=$(cat "$status_file" 2>/dev/null || printf '1')
    rm -f "$status_file"
    return "$status"
}

ava_command_exit() {
    status=$?
    trap - EXIT
    set +e
    warning_total=$(awk '{ total += $1 } END { print total + 0 }' "$warning_counts_file" 2>/dev/null || printf '0')
    if [ "$status" -eq 0 ]; then
        printf '\033[32mDONE\033[0m\n'
    else
        printf '\033[31mUNDONE\033[0m\n'
    fi
    printf 'Total warnings: %s\n' "$warning_total"
    rm -f "$warning_counts_file"
    if [ -t 0 ] && [ "${AVA_COMMAND_KEEP_OUTPUT:-1}" != "0" ] \
        && [ -z "${CMUX_BUNDLE_ID:-}${CMUX_WORKSPACE_ID:-}${CMUX_SURFACE_ID:-}${GHOSTTY_RESOURCES_DIR:-}" ]; then
        "${SHELL:-/bin/zsh}" -i
    fi
    exit "$status"
}

trap 'ava_command_exit' EXIT

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project_dir=$script_dir
temp_dir="$project_dir/temp"
toolchain_file="$project_dir/windows-x64-llvm-mingw.cmake"
build_dir="$temp_dir/builds/win-x64-vst3"

llvm_mingw_root=${LLVM_MINGW_ROOT:-"$HOME/.local/opt/llvm-mingw-20260908-ucrt-macos-universal"}
export LLVM_MINGW_ROOT="$llvm_mingw_root"

if [ ! -x "$llvm_mingw_root/bin/x86_64-w64-mingw32-clang++" ]; then
    printf 'LLVM-MinGW not found: %s\n' "$llvm_mingw_root" >&2
    exit 1
fi

cache_is_valid() {
    [ -f "$build_dir/CMakeCache.txt" ] \
        && grep -Fqx "CMAKE_HOME_DIRECTORY:INTERNAL=$project_dir" "$build_dir/CMakeCache.txt" \
        && grep -Fqx "CMAKE_CACHEFILE_DIR:INTERNAL=$build_dir" "$build_dir/CMakeCache.txt" \
        && grep -Fqx "CMAKE_BUILD_TYPE:STRING=Release" "$build_dir/CMakeCache.txt" \
        && grep -Eq "^CMAKE_TOOLCHAIN_FILE:(FILEPATH|UNINITIALIZED)=$toolchain_file$" "$build_dir/CMakeCache.txt" \
        && grep -Fqx "LLVM_MINGW_ROOT:PATH=$llvm_mingw_root" "$build_dir/CMakeCache.txt"
}

if [ -d "$build_dir" ] && ! cache_is_valid; then
    cmake -E rm -rf "$build_dir"
fi

nst_deps_dir="$temp_dir/_deps"
nst_fortran=${NST_GFORTRAN:-/opt/homebrew/bin/x86_64-w64-mingw32-gfortran}
export NST_GFORTRAN="$nst_fortran"
ava_run_with_warnings sh "$temp_dir/../source/modules/nst/build-native-openblas.command" "$nst_deps_dir/openblas-src"
nst_fortran_libraries="$("$nst_fortran" -print-file-name=libgfortran.a);$("$nst_fortran" -print-file-name=libquadmath.a);$("$nst_fortran" -print-file-name=libgcc.a)"

ava_run_with_warnings cmake -S "$project_dir" -B "$build_dir" -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$toolchain_file" \
    -DLLVM_MINGW_ROOT="$llvm_mingw_root" \
    -DMIXOLVE_AVA_ENABLE_NST=ON \
    -DNST_FORTRAN_LIBRARIES="$nst_fortran_libraries"

ava_run_with_warnings cmake --build "$build_dir" --target AVA_VST3 --parallel "${AVA_BUILD_JOBS:-4}"

module="$build_dir/AVA_artefacts/Release/VST3/AVA.vst3/Contents/x86_64-win/AVA.vst3"
if [ ! -f "$module" ] || ! file "$module" | grep -q 'PE32+.*x86-64'; then
    printf 'Windows x64 VST3 module missing or invalid: %s\n' "$module" >&2
    exit 1
fi
printf 'Windows x64 VST3: %s\n' "$module"
