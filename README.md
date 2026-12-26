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

Order: elevation check; edition switch to IoT Enterprise; Windows activation
(MAS `/Z-Windows /Z-SCID` -- the StaticCID method, because the Auto method
finds no activation ID for IoT Enterprise on 26300+; success = exit 0 and the
license status says Licensed afterwards, checked inside the program); Office
activation (MAS `/Ohook`, run even when the Windows activation failed). Only
when both activations
succeeded, and as the program's last action, it creates
`Downloads\qbit\downloads` and `Downloads\qbit\media`, each with one new
empty file named with the run's local timestamp (`YYYY-MM-DD_HH-MM-SS`).
`Downloads\qbit` is the done marker of the Ansible role that runs the exe, so
it appears only when everything before it succeeded; the program exits with a
step-specific error code when a step fails (the Ansible role names them), and
creates no folders then.
TSforge on purpose, not HWID: the license stays in the machine's disk, not
against its hardware on Microsoft's servers.

MAS runs offline: Defender detects its online one-liner (`irm` + execute) as
TrojanDownloader:Win32/ClickFixMs and kills it (seen on VM 503, 2026-12-27).
The program excludes its work folder (`C:\ProgramData\customizations\mas`) in
Defender, downloads the MAS archive with the inbox `curl.exe`, extracts it
with the inbox `tar.exe`, runs the All-In-One script
(`MAS/All-In-One-Version-KL/MAS_AIO.cmd`) with the switches above, then
removes folder and exclusion.

Verify afterwards: `slmgr /xpr` (Windows) and any Office app. The run takes a
few minutes. The exe prints nothing to the console except errors, and it writes
no log, so unattended runners pick up no activation output.

## Debug mode

    customizations /debug

The same exe logs every step to stdout with a timestamp and does not silence
the children, so the reason a step fails is visible; it changes nothing else.
The Ansible role turns it on with `-e customization_debug=true`, which also
redirects the scheduled task's output to `customization_debug_log` (default
`C:\tmp\custom\debug.log`). Watch that file while the run goes on, and delete
it afterwards: it holds activation output. Every completed stage is also
marked with an empty file in `C:\tmp\custom` (`start`, `edition`,
`1-prepared` ... `1-verified`, `2-*`, `complete`); nothing in that folder
names the activation.


## Notice

PROPRIETARY AND CONFIDENTIAL -- property of oak-ltd. Unauthorized copying,
reverse engineering, decompilation, or analysis of this software, in whole or in
part, is prohibited except to the maximum extent permitted by applicable law.
Unauthorized use may result in civil and criminal penalties. `customizations -h`
prints this notice; it is compiled into the binary.
