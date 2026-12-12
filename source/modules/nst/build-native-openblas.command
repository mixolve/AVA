#!/bin/sh
set -eu
script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
source_dir=${1:?OpenBLAS source directory is required}
mkdir -p "$(dirname -- "$source_dir")"
llvm_root=${LLVM_MINGW_ROOT:-$HOME/.local/opt/llvm-mingw-20260908-ucrt-macos-universal}
fortran=${NST_GFORTRAN:-/opt/homebrew/bin/x86_64-w64-mingw32-gfortran}
if [ ! -x "$fortran" ]; then
    echo "Install the x86_64 Windows cross gfortran compiler or set NST_GFORTRAN." >&2
    exit 1
fi
if [ ! -f "$source_dir/Makefile" ]; then
    git clone --depth 1 --branch v0.3.33 https://github.com/OpenMathLib/OpenBLAS.git "$source_dir"
fi
cd "$source_dir"
if [ ! -s libopenblasp-r0.3.33.a ] || [ ! -f .nst-static-ready ]; then
    cmake -E rm -f driver/others/dynamic.obj
    make libs netlib -j"${NST_BUILD_JOBS:-4}" \
        AR="$llvm_root/bin/llvm-ar" RANLIB="$llvm_root/bin/llvm-ranlib" \
        CC="$llvm_root/bin/x86_64-w64-mingw32-clang" FC="$fortran" HOSTCC=clang \
        TARGET=HASWELL DYNAMIC_ARCH=1 DYNAMIC_LIST='CORE2 HASWELL' \
        CROSS=1 OSNAME=WINNT NO_SHARED=1 NO_LAPACKE=1 NUM_THREADS=4
    "$llvm_root/bin/llvm-ar" r libopenblasp-r0.3.33.a lapack-netlib/SRC/*.o
    "$llvm_root/bin/llvm-ranlib" libopenblasp-r0.3.33.a
fi
python3 "$script_dir/prepare_openblas_headers.py" "$source_dir"

touch .nst-static-ready
