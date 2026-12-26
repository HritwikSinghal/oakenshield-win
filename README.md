# oakenshield-win

`customizations.exe` runs the unattended MAS (Microsoft Activation
Scripts) activation on a Windows machine: it checks for elevation, optionally
switches the Windows edition, then runs MAS with fixed switches (/Z-Windows
for Windows, /Ohook for Office).

Use it only on machines you own and are licensed to activate.

## Build (Linux, cross)

In a Debian container (needs only podman on the host):

    make container-build

Or on any Linux with the mingw-w64 cross compiler and CMake:

    sudo pacman -S mingw-w64-gcc cmake        # Arch / Omarchy
    # Debian/Ubuntu: sudo apt install mingw-w64 cmake

    make build        # = the two cmake lines below
    cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw64.cmake
    cmake --build build

The exe is `build/customizations.exe`. On Windows itself, any VS
developer prompt also works: `cl /O2 customizations.c`.

## Run (inside Windows, elevated)

Copy `customizations.exe` to the machine, open an elevated PowerShell there:

    .\customizations.exe

It creates `Downloads\qbit\downloads` and `Downloads\qbit\media`. It also
switches the edition to IoT Enterprise first.
TSforge on purpose, not HWID: the license stays in the machine's disk, not
against its hardware on Microsoft's servers.

Verify afterwards: `slmgr /xpr` (Windows) and any Office app. The run takes a
few minutes. The exe prints nothing to the console except errors, and it writes
no log, so unattended runners pick up no activation output.


## Notice

PROPRIETARY AND CONFIDENTIAL -- property of oak-ltd. Unauthorized copying,
reverse engineering, decompilation, or analysis of this software, in whole or in
part, is prohibited except to the maximum extent permitted by applicable law.
Unauthorized use may result in civil and criminal penalties. `customizations -h`
prints this notice; it is compiled into the binary.
