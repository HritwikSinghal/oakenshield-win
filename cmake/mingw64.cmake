# Cross toolchain: build customizations.exe for 64-bit Windows from Linux.
# Needs the mingw-w64 cross compiler on PATH:
#   Arch / Omarchy:  sudo pacman -S mingw-w64-gcc
#   Debian / Ubuntu: sudo apt install mingw-w64
#   Fedora:          sudo dnf install mingw64-gcc
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

# Every distro's package names the compiler like this. If yours differs, override
# on the command line: -DCMAKE_C_COMPILER=<your-cross-gcc>
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)

# Look for libraries and headers only inside the target sysroot, never on the
# build host.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
