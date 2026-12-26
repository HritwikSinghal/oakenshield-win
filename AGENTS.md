# oakenshield-win -- rules for agents

Read this before touching anything here. It complements README.md (the
program itself) with the rules agents must follow around it.

## What this repo is

The source of `customizations.exe`: one C file (`customizations.c`, C99)
cross-built with mingw-w64 (CMake + Makefile; `Containerfile` for a
reproducible Debian/podman build). The exe is gitignored here; the only
committed copy ships from the main repo,
`~/Projects/oakenshields-liar/trashOS/ansible/roles/customization/files/customizations.exe`,
through the shared `customization` Ansible role. It runs on exactly two
Windows machines: the laptop's WinPodX VM and VM 503 (trashgaming) on
gondor. Nowhere else, and only on machines you own and are licensed to
activate.

## Behavior contract

The program runs elevated in the signed-in user's session, prints nothing
except errors, and writes no log. When editing it, keep this contract
true:

1. Elevation check; switch the edition to IoT Enterprise when needed.
2. Activate Windows: MAS `/Z-Windows`. TSforge on purpose: the license
   stays on the machine's disk, not against its hardware on Microsoft's
   servers.
3. Windows activation succeeded = the MAS run exited 0 AND a
   license-status query made afterwards says Licensed. The query runs
   inside the program, is parsed in memory, and is never printed.
4. Office activation (MAS `/Ohook`) runs even when Windows activation
   failed.
5. Only when both activations succeeded, create, as the program's last
   action, the two qbit dirs in the signed-in user's Downloads:
   `qbit\downloads` and `qbit\media`, each holding one new empty file
   named with the run's local timestamp, format `YYYY-MM-DD_HH-MM-SS`
   (no extension), the same name in both. Last action on purpose:
   `Downloads\qbit` is the Ansible role's done marker, so a crash after
   creating it would look "done"; if any step of the creation fails, the
   program takes the folder back out.
6. Exit non-zero when either activation failed. No qbit dirs then, so
   the role fails with "exited without creating Downloads\qbit".
7. MAS runs offline, never as its online one-liner: Defender detects the
   online form (irm + execute) as TrojanDownloader:Win32/ClickFixMs and
   kills it (VM 503, 2026-12-27). The program works from a Defender-excluded
   folder under ProgramData, downloads the MAS archive with the inbox
   curl.exe, extracts it with the inbox tar.exe, runs MAS.cmd with the fixed
   switches, and removes folder and exclusion afterwards.

## Secrets -- these rules override everything else

`customizations.c` embeds the MAS payload and the proprietary notice, and
the exe prints secrets when it runs. Therefore:

- Never run, trace or debug the exe; never `strings`, hexdump, decompile
  or disassemble it; never capture anything it prints. Never execute it
  anywhere to "test" it.
- Never print, quote or paste its embedded material (payload, notice,
  keys, program output) into replies, commit messages, docs, tracker
  files, tests or any other repo. Only `customizations.c` may hold it.
- Reading `customizations.c` is allowed only when the user explicitly
  asks for a change to the program in that session. Never open it
  proactively. When editing, change and show only the lines that must
  change; leave the payload hunks untouched.
- The Windows run logs hold passwords: never view them either; report
  their locations only.

## Build and ship

The host has the toolchain (`x86_64-w64-mingw32-gcc`, cmake, make,
podman):

    make check             # syntax gate: -O2 -Wall -Wextra -Werror
    make build             # -> build/customizations.exe
    make container-build   # same build, inside the Debian container

After a clean build, copy `build/customizations.exe` over the tracked
copy in the main repo's `customization` role; that copy is the only
committed exe. The role writes it into `C:\ProgramData\customizations`
and runs it through a scheduled task as the signed-in admin user,
`RunLevel Highest`, with all output sent to NUL.

Verification ends at `make check` plus a clean build. The real runs are
gates the user performs from the main repo's playbooks; agents never run
playbooks against real hosts, never start or stop VMs, and never run
`terraform apply` there.

## Pointers into the main repo

- Role: `trashOS/ansible/roles/customization/` (README.md, defaults,
  templates: done marker `qbit`, scheduled-task mechanics, no_log).
- Design and live status: `claude/workstreams/trashos-windows.md` and
  `claude/workstreams/trashos-windows-plan.md` (start at "Resume here"),
  plus the root `claude/todo.md` and `claude/progress.md`.
- Conventions: ASCII only in every file; code lands in logical commits
  as work proceeds; tracker files under `claude/` only when the user
  says so.
