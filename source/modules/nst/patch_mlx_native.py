"""Apply NST's static Windows build changes to the pinned MLX checkout."""
from pathlib import Path
import sys
def write_if_changed(path, text):
    if path.read_text() != text:
        path.write_text(text)
root=Path(sys.argv[1])
p=root/'CMakeLists.txt';s=p.read_text()
if 'NST_STATIC_OPENBLAS' not in s:
    start=s.index('  elseif(WIN32)\n',s.index('if(MLX_BUILD_CPU)'))
    end=s.index('  else()\n    if(${CMAKE_HOST_APPLE})',start)
    s=s[:start]+'''  elseif(WIN32)
    # NST_STATIC_OPENBLAS: no runtime DLL; the build supplies the static archive.
    if(NOT EXISTS "${NST_OPENBLAS_LIBRARY}")
      message(FATAL_ERROR "Build the static Windows OpenBLAS archive first")
    endif()
    target_include_directories(mlx PRIVATE "${NST_OPENBLAS_SOURCE}"
        "${NST_OPENBLAS_SOURCE}/lapack-netlib/LAPACKE/include")
    target_link_libraries(mlx PRIVATE "${NST_OPENBLAS_LIBRARY}" ${NST_FORTRAN_LIBRARIES})
'''+s[end:]
    s=s.replace('target_link_libraries(mlx PRIVATE Psapi.lib)','target_link_libraries(mlx PRIVATE psapi)')
    # Library installation is unused by NST; omit the upstream DLL installation.
    s=s.replace('install(FILES ${OPENBLAS_DLL_FILE} TYPE BIN)','')
    s=s.replace('install(FILES ${OPENBLAS_IMPORT_LIBRARY}\n            DESTINATION ${CMAKE_INSTALL_LIBDIR})','')
    write_if_changed(p,s)
p=root/'mlx/backend/cpu/CMakeLists.txt';s=p.read_text()
s=s.replace('if(WIN32)\n  set(SHELL_EXT ps1)','if(WIN32 AND NOT CMAKE_CROSSCOMPILING)\n  set(SHELL_EXT ps1)')
s=s.replace('if(IOS)\n  target_sources', 'if(IOS OR WIN32)\n  target_sources')
write_if_changed(p,s)

p=root/'CMakeLists.txt';s=p.read_text().replace('"${NST_OPENBLAS_SOURCE}"\n','"${NST_OPENBLAS_SOURCE}/nst-install/include"\n');write_if_changed(p,s)

p=root/'mlx/3rdparty/pocketfft.h';s=p.read_text();
if '#include <exception>' not in s: s='#include <exception>\n'+s
write_if_changed(p,s)

# The macOS 14 deployment target deliberately uses the non-NAX Metal kernels.
p=root/'mlx/backend/metal/CMakeLists.txt'
s=p.read_text()
s=s.replace('WARNING "NAX kernels require Metal 4, macOS SDK >= 26.2, and "',
            'STATUS "NAX kernels require Metal 4, macOS SDK >= 26.2, and "')
if p.read_text()!=s:
    p.write_text(s)
