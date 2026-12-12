"""Space-safe CMake fixes for pinned native dependencies."""
from pathlib import Path
import re,sys
def write_if_changed(path, text):
    if path.read_text() != text:
        path.write_text(text)
root=Path(sys.argv[1])
p=root/'sentencepiece-src/CMakeLists.txt'
s=p.read_text()
s=re.sub(r'cmake_minimum_required\(VERSION [^)]*\)', 'cmake_minimum_required(VERSION 3.10...3.22)', s, count=1, flags=re.I)
s=s.replace('string(APPEND CMAKE_CXX_FLAGS " -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=\'\'")','string(APPEND CMAKE_CXX_FLAGS " \\\"-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=\\\"")')
write_if_changed(p,s)
p=root/'soxr-src/CMakeLists.txt';s=p.read_text()
assert len(s)>1000,'Invalid SoXR source checkout'
s=re.sub(r'cmake_minimum_required \(VERSION [^)]*\)', 'cmake_minimum_required (VERSION 3.10...3.22)', s, count=1, flags=re.I)
s=s.replace('${CMAKE_SOURCE_DIR}', '${PROJECT_SOURCE_DIR}')
# stdbool.h uses C99 _Bool on LLVM-MinGW; build in that language standard.
s=s.replace('-std=gnu89', '-std=gnu99')
s=re.sub(r'cmake_dependent_option \(BUILD_LSR_TESTS[^\n]*\n[^\n]*', 'set(BUILD_LSR_TESTS OFF)',s)
write_if_changed(p,s)

# SoXR's legacy source lists omit .c; modern CMP0115 requires explicit extensions.
p=root/'soxr-src/src/CMakeLists.txt';s=p.read_text()
s=s.replace('list (APPEND SOURCES ${source})', 'set (source "${source}.c")\n    list (APPEND SOURCES ${source})') if 'set (source "${source}.c")' not in s else s
marker='# NST: explicit C source extensions'
if marker not in s:
    s=s.replace('add_library (${PROJECT_NAME} ${LIB_TYPE} ${SOURCES})', marker+"\n"+'''set (NST_SOXR_SOURCES)
foreach (source IN LISTS SOURCES)
  if (NOT source MATCHES "\\.c$")
    string (APPEND source ".c")
  endif ()
  list (APPEND NST_SOXR_SOURCES "${source}")
endforeach ()
add_library (${PROJECT_NAME} ${LIB_TYPE} ${NST_SOXR_SOURCES})''')
write_if_changed(p,s)

# Make SIMD accumulator initialization explicit for modern Clang analysis.
p=root/'soxr-src/src/half-fir.h';s=p.read_text()
s=s.replace('#define BEGINNING v4_t sum, q1, q2, t',
            '#define BEGINNING v4_t sum = vSet1(0), q1, q2, t')
write_if_changed(p,s)
