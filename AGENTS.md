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

The GitHub remote must stay PRIVATE: it was public by accident on
2026-12-27 (the anonymous API answered 200 while both of the user's other
repos were 404). Before pushing here, check -- 404 from
`https://api.github.com/repos/HritwikSinghal/oakenshield-win` means
private -- and ask the user if it is not.

## Behavior contract

The program runs elevated in the signed-in user's session, prints nothing
except errors, and writes no log. When editing it, keep this contract
true:

1. Elevation check; switch the edition to IoT Enterprise when needed.
2. Activate Windows: MAS `/Z-Windows /Z-SCID` (the StaticCID method; the
   Auto method finds no activation ID for IoT Enterprise on 26300+ and
   exits 0 without activating). TSforge on purpose: the license stays in
   the machine's disk, not against its hardware on Microsoft's servers.
3. Windows activation succeeded = the MAS run exited 0 AND a
   license-status query made afterwards says Licensed. The query forces a
   status refresh and is filtered inside WMI (an unfiltered client-side
   enumeration cost ~9 s a try), runs inside the program, is parsed in
   memory, and is never printed; retried for up to 30 s.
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
6. Every step is verified and has its own exit code: 0 only when all passed,
   3-14 for a failed step (the EXIT_ defines in customizations.c). The Ansible
   role marks the run done on that code and names a failure by it; the same
   codes are mirrored in the role's templates/status.ps1.j2, in deliberately
   neutral wording (leg 1 / leg 2 / the script -- no activation or tool
   names in that repo). Keep the codes in sync. No qbit dirs on any failure,
   so the role fails.
7. MAS runs offline, never as its online one-liner: Defender detects the
   online form (irm + execute) as TrojanDownloader:Win32/ClickFixMs and
   kills it (VM 503, 2026-12-27). The program works from a Defender-excluded
   folder under ProgramData, downloads the MAS archive (the GitHub branch
   zip; git.activated.win is cgit and does not serve an archive at that path)
   with the inbox curl.exe, extracts it with the inbox tar.exe, runs the
   All-In-One MAS_AIO.cmd with the fixed switches, and removes folder and
   exclusion afterwards.
8. Every completed stage is marked with one empty file in C:\tmp\custom:
   start, edition, 1-prepared, 1-downloaded, 1-extracted, 1-run, 1-verified,
   2-prepared, 2-downloaded, 2-extracted, 2-run, complete. Neutral names
   only -- nothing in that folder may name the activation or its tools. The
   set is cleared at the start of each run and kept afterwards for diagnosis.
9. Debug mode is built into the single exe: the /debug argument logs every
   step to stdout and lets the children print; it changes nothing else. Use
   it only for a diagnosis the user asked for. The role's customization_debug
   variable turns it on and redirects the task output to
   customization_debug_log; that file holds activation output -- delete it
   when the diagnosis is done and never quote it in full.

## Secrets -- these rules override everything else

`customizations.c` embeds the MAS payload and the proprietary notice, and
the exe prints secrets when it runs. Therefore:

- Never run, trace or debug the exe; never `strings`, hexdump, decompile
  or disassemble it; never capture anything it prints. Never execute it
  anywhere to "test" it.
- Never print, quote or paste its embedded material (payload, notice,
  keys, program output) into replies, commit messages, docs, tracker
  files, tests or any other repo. Only `customizations.c` may hold it.
- Never mention this repo, its commits or its SHAs in the main repo
  (oakenshields-liar) -- not in commit messages, file contents or docs,
  not even as traceability on the commits that ship the exe. Such
  references were scrubbed and that history rewritten once already
  (2026-12-27).
- The main repo treats the program as a black box: its role files carry
  no debug info, no pointers to this repo, no program internals, and no
  activation or tool vocabulary at all -- neutral terms only (the
  program, leg 1 / leg 2, the script; that is why the code map in its
  status template reads the way it does). Done is "the program exited
  0"; a failure is named by its exit code. Its origin pushes to a
  private Forgejo AND a GitHub mirror at once, so anything committed
  there lands on both.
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
committed exe (the commit there must not name this repo -- secrets
rules). The role writes it into `C:\ProgramData\customizations`
and runs it through a scheduled task as the signed-in admin user,
`RunLevel Highest`, with all output sent to NUL.

Verification ends at `make check` plus a clean build. The real runs are
gates the user performs from the main repo's playbooks; agents never run
playbooks against real hosts, never start or stop VMs, and never run
`terraform apply` there.

## Testing

Local gates, before shipping a build:

    make check             # -Wall -Wextra -Werror syntax gate
    make container-build   # -> build/customizations.exe

The role's PowerShell templates, rendered and parsed (host ansible + the
pwsh container):

    cp ~/Projects/oakenshields-liar/trashOS/ansible/roles/customization/templates/{status,common}.ps1.j2 /tmp/opencode/render/
    ansible localhost -i 'localhost,' -c local -m ansible.builtin.template \
      -a 'src=/tmp/opencode/render/status.ps1.j2 dest=/tmp/opencode/render/status.ps1' \
      -e 'customization_task=customizations customization_windows_user=TrashGame customization_done_dir=qbit customization_exe=customizations.exe'
    podman run --rm -v /tmp/opencode/render:/r:Z mcr.microsoft.com/powershell \
      pwsh -NoProfile -Command "try { [void][scriptblock]::Create((Get-Content -Raw /r/status.ps1)); 'parse ok' } catch { \$_.Exception.Message; exit 1 }"

Read-only guest checks on 503, through qga-ps (never view the Windows run
logs under C:\ProgramData\trashos -- they hold passwords):

    ssh gondor '/usr/local/sbin/qga-ps 503 --timeout 60' <<'PS'
    (Get-ScheduledTask -TaskName customizations -ErrorAction SilentlyContinue).State
    (Get-ScheduledTaskInfo -TaskName customizations).LastTaskResult
    if (Test-Path C:\tmp\custom) { (Get-ChildItem C:\tmp\custom | Select-Object -ExpandProperty Name) -join ', ' }
    if (Test-Path C:\tmp\custom\debug.log) { Get-Content -Tail 60 C:\tmp\custom\debug.log }
    PS

The real runs are the user's gates (agents never run playbooks against real
hosts, unless the user says so in the session, as on 2026-12-27):

    cd ~/Projects/oakenshields-liar/ansible && ansible-playbook playbooks/windows_postinstall.yml --tags customization
    cd ~/Projects/oakenshields-liar/ansible && ansible-playbook playbooks/windows_postinstall.yml --tags customization -e "customization_debug=true"
    cd ~/Projects/oakenshields-liar/omarchy/ansible && ansible-playbook playbooks/windows.yml --tags windows_config

## Pointers into the main repo

- Role: `trashOS/ansible/roles/customization/` (README.md, defaults,
  templates: done marker `qbit`, scheduled-task mechanics, no_log).
- Design and live status: `claude/workstreams/trashos-windows.md` and
  `claude/workstreams/trashos-windows-plan.md` (start at "Resume here"),
  plus the root `claude/todo.md` and `claude/progress.md`.
- Conventions: ASCII only in every file; code lands in logical commits
  as work proceeds; tracker files under `claude/` only when the user
  says so.
