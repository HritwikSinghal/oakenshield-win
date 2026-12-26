/*
 * customizations -- activate Windows and Office on this machine, unattended.
 *
 * What it does, with no arguments:
 *   1. checks for elevation and switches the edition to IoT Enterprise with
 *      its generic key (a key-only virtual edition change); waits up to 5
 *      minutes for HKLM\...\CurrentVersion\EditionID to become IoTEnterprise.
 *   2. activates Windows first: unattended MAS (Microsoft Activation Scripts)
 *      /Z-Windows (TSforge on purpose, not HWID: the license stays in this
 *      machine's disk, not against its hardware on Microsoft's servers).
 *      Success = MAS exits 0 AND the license status says Licensed afterwards
 *      (asked inside this program, answer read from the child's exit code,
 *      never printed; retried for up to a minute).
 *   3. activates Office with MAS /Ohook, even when the Windows activation
 *      failed.
 *   4. only when both activations succeeded, and as the program's very last
 *      action: creates the download folders in the user's Downloads
 *      directory, Downloads\qbit\downloads and Downloads\qbit\media, and one
 *      new empty file in each, named with the run's local timestamp, then
 *      verifies all four exist. Last action on purpose: Downloads\qbit is the
 *      done marker of the Ansible role that runs this program, so it must
 *      appear only when everything before it succeeded.
 *   5. marks every completed stage with one empty file in C:\tmp\custom:
 *      start, edition, 1-prepared, 1-downloaded, 1-extracted, 1-run,
 *      1-verified, 2-prepared, 2-downloaded, 2-extracted, 2-run, complete.
 *      Neutral names only -- nothing in that folder may name the activation
 *      or its tools. A fresh set at the start of each run; kept after it.
 *
 * Every step is verified and has its own exit code: 0 only when all passed,
 * 3-14 for a failed step (the EXIT_ defines below). The Ansible role reads the
 * code through the scheduled task's result, marks the run done on 0, and
 * names a failure by the code.
 *
 * The debug mode (the /debug argument) adds a timestamped line on stdout for
 * every step and does not silence the children, so the reason a step fails
 * becomes visible; it changes nothing else. The Ansible role turns it on
 * with its customization_debug variable.
 *
 * MAS runs offline, never through its online one-liner: Defender detects the
 * online form (irm ... then execute) as TrojanDownloader:Win32/ClickFixMs and
 * kills it mid-run (seen on VM 503, 2026-12-27). Instead the program puts a
 * work folder under ProgramData, excludes it in Defender, downloads the MAS
 * archive with the inbox curl.exe, extracts it with the inbox tar.exe, runs
 * the MAS All-In-One script with fixed switches, and removes folder and
 * exclusion afterwards.
 *
 * A launcher, not a reimplementation. The value is fixed arguments that cannot
 * be pasted wrong, an elevation check, and one program instead of a procedure.
 *
 * Use only on machines you own and are licensed to activate.
 * Proprietary and confidential, property of oak-ltd; `customizations -h` prints the notice.
 *
 * Build (cross, from Linux; details in README.md):
 *   cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw64.cmake
 *   cmake --build build
 * Build (on Windows):  cl /O2 customizations.c
 * Run (elevated):
 *   customizations
 *   customizations /debug    (log every step, children audible)
 * Verify afterwards:  slmgr /xpr
 * Output: nothing on the console except errors. The program writes no log;
 * everything its children print goes nowhere.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* The edition this program switches to, and the generic key it uses -- the
 * same key the install answer file puts in during specialize. */
#define TARGET_EDITION      "IoTEnterprise"
#define TARGET_EDITION_KEY  "XQQYW-NFFMW-XJPBH-K8732-CKFFD"
/* MAS runs offline: the online one-liner (irm + ScriptBlock::Create) is
 * detected by Defender as TrojanDownloader:Win32/ClickFixMs and killed
 * (VM 503, 2026-12-27). The archive is the GitHub branch zip; git.activated.win
 * is a cgit instance that does not serve this path and answers with an HTML
 * page, which tar then rejects (503 run, 2026-12-27). */
#define MAS_ARCHIVE_URL_DEFAULT "https://github.com/massgravel/Microsoft-Activation-Scripts/archive/refs/heads/master.zip"
#define MAS_ARCHIVE_SUBDIR "Microsoft-Activation-Scripts-master"
/* The All-In-One script inside the archive, relative to MAS_ARCHIVE_SUBDIR;
 * it takes the same switches as the online form. */
#define MAS_SCRIPT_RELPATH "MAS\\All-In-One-Version-KL\\MAS_AIO.cmd"
#define MAS_SWITCHES_WINDOWS "/Z-Windows /Z-SCID" /* TSforge, StaticCID method: the Auto method cannot activate IoT Enterprise on 26300+ (no activation ID), and still exits 0 */
#define MAS_SWITCHES_OFFICE  "/Ohook"     /* for Office; runs even after a Windows failure */
#define MAS_DIR_NAME       "customizations\\mas" /* under ProgramData; excluded in Defender while MAS runs */
#define MAS_DOWNLOAD_SECONDS 300
/* The license query forces a status refresh and is filtered inside WMI, so a
 * try costs ~3 s, not the ~19 s of an unfiltered client-side enumeration
 * (503, 2026-12-27); 30 s covers the store settling after an activation. */
#define LICENSE_WAIT_SECONDS 30
#define LICENSE_POLL_SECONDS 5
/* Stage markers, one empty file per completed stage, here. Nothing in this
 * folder may name the activation or its tools. */
#define STAGE_DIR          "C:\\tmp\\custom"
/* SoftwareLicensingProduct.ApplicationID that marks the Windows product. */
#define WINDOWS_APP_ID      "55c92734-d682-4d71-983e-d6ec3f16059f"
/* Exit codes, one per failed step: the Ansible role reads them through the
 * scheduled task's result and names them in its failure message. The same
 * table lives in the role's status.ps1.j2 -- keep the two in sync. */
#define EXIT_OK             0
#define EXIT_USAGE          2 /* a bad argument */
#define EXIT_NOT_ELEVATED   3
#define EXIT_EDITION        4
#define EXIT_WIN_BASE       5 /* +0 prepare or download, +1 extract, +2 missing script, +3 MAS failed */
#define EXIT_WIN_LICENSE    9 /* MAS exited 0, the license status never said Licensed */
#define EXIT_OFFICE_BASE    10 /* +0..+3 like the Windows leg */
#define EXIT_QBIT           14 /* the download folders or their run-marker files */
#define NOTICE \
    "PROPRIETARY AND CONFIDENTIAL -- property of oak-ltd. Unauthorized copying, " \
    "reverse engineering, decompilation, or analysis of this software, in whole " \
    "or in part, is prohibited except to the maximum extent permitted by " \
    "applicable law. Unauthorized use may result in civil and criminal penalties."
#define EDITION_WAIT_SECONDS 300
#define EDITION_POLL_SECONDS 10

/* Debug mode (/debug): one timestamped line on stdout per step, and the
 * children are not silenced, so the reason a step fails becomes visible.
 * Off by default; it changes nothing else about the run. */
static int g_debug;

static void Logf(const char *fmt, ...)
{
    SYSTEMTIME now;
    va_list ap;

    if (!g_debug)
        return;
    GetLocalTime(&now);
    printf("[%02u:%02u:%02u] ", (unsigned)now.wHour, (unsigned)now.wMinute,
           (unsigned)now.wSecond);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

/* The children print to NUL: an unattended runner (Ansible, a scheduled task)
 * picks up no activation output, and the program writes no log. Debug mode
 * lets them keep this exe's stdout instead (Logf above). */
static HANDLE g_child_output = INVALID_HANDLE_VALUE;

static void SilenceChildren(void)
{
    SECURITY_ATTRIBUTES inherit;

    if (g_debug)
        return;
    inherit.nLength = sizeof(inherit);
    inherit.lpSecurityDescriptor = NULL;
    inherit.bInheritHandle = TRUE;
    g_child_output = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

/* The download folders this program creates, and the run marker it leaves in
 * them. Called as the program's last action, only when everything before it
 * succeeded: Downloads\qbit is the done marker of the Ansible role that runs
 * this program, so if any step below fails, the marker is taken back out. */
static int CreateOneDir(const char *dir)
{
    if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    return 0;
}

/* One new empty file named with the run's local timestamp, YYYY-MM-DD_HH-MM-SS,
 * the same name in both folders. */
static int CreateStampFile(const char *dir, const char *stamp)
{
    char path[MAX_PATH + 72];
    HANDLE h;

    if (snprintf(path, sizeof(path), "%s\\%s", dir, stamp) >= (int)sizeof(path))
        return -1;
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    CloseHandle(h);
    return 0;
}

static int CreateQbitDirs(void)
{
    char profile[MAX_PATH];
    char downloads[MAX_PATH + 32];
    char qbit[MAX_PATH + 40];
    char leaf_down[MAX_PATH + 48];
    char leaf_media[MAX_PATH + 48];
    char stamp[24];
    SYSTEMTIME now;
    DWORD n;
    int ok;

    n = GetEnvironmentVariableA("USERPROFILE", profile, sizeof(profile));
    if (n == 0 || n >= sizeof(profile))
        return -1;
    if (snprintf(downloads, sizeof(downloads), "%s\\Downloads", profile) >= (int)sizeof(downloads))
        return -1;
    if (snprintf(qbit, sizeof(qbit), "%s\\qbit", downloads) >= (int)sizeof(qbit))
        return -1;
    if (snprintf(leaf_down, sizeof(leaf_down), "%s\\downloads", qbit) >= (int)sizeof(leaf_down))
        return -1;
    if (snprintf(leaf_media, sizeof(leaf_media), "%s\\media", qbit) >= (int)sizeof(leaf_media))
        return -1;
    GetLocalTime(&now);
    if (snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u_%02u-%02u-%02u",
                 (unsigned)now.wYear, (unsigned)now.wMonth, (unsigned)now.wDay,
                 (unsigned)now.wHour, (unsigned)now.wMinute,
                 (unsigned)now.wSecond) >= (int)sizeof(stamp))
        return -1;

    /* Everything that can fail has been decided above; from here on only the
     * filesystem acts. */
    if (CreateOneDir(downloads) != 0)
        return -1;
    if (CreateOneDir(qbit) != 0)
        return -1;
    ok = CreateOneDir(leaf_down) == 0 && CreateOneDir(leaf_media) == 0 &&
         CreateStampFile(leaf_down, stamp) == 0 &&
         CreateStampFile(leaf_media, stamp) == 0;
    if (ok) {
        char stamp_down[MAX_PATH + 72];
        char stamp_media[MAX_PATH + 72];

        /* Verify what the exit code is about to claim: both folders and both
         * run-marker files exist. */
        ok = snprintf(stamp_down, sizeof(stamp_down), "%s\\%s", leaf_down, stamp) < (int)sizeof(stamp_down) &&
             snprintf(stamp_media, sizeof(stamp_media), "%s\\%s", leaf_media, stamp) < (int)sizeof(stamp_media) &&
             GetFileAttributesA(leaf_down) != INVALID_FILE_ATTRIBUTES &&
             GetFileAttributesA(leaf_media) != INVALID_FILE_ATTRIBUTES &&
             GetFileAttributesA(stamp_down) != INVALID_FILE_ATTRIBUTES &&
             GetFileAttributesA(stamp_media) != INVALID_FILE_ATTRIBUTES;
    }
    if (!ok) {
        char path[MAX_PATH + 72];

        /* Take the done marker back out; best effort, a next run tolerates
         * whatever stays. */
        if (snprintf(path, sizeof(path), "%s\\%s", leaf_down, stamp) < (int)sizeof(path))
            DeleteFileA(path);
        if (snprintf(path, sizeof(path), "%s\\%s", leaf_media, stamp) < (int)sizeof(path))
            DeleteFileA(path);
        RemoveDirectoryA(leaf_down);
        RemoveDirectoryA(leaf_media);
        RemoveDirectoryA(qbit);
        return -1;
    }
    return 0;
}

/* Print why the run failed and return the step's exit code. The code, not
 * the text, is what the Ansible role reports: the run's output goes to NUL. */
static int FailCode(int code, const char *msg)
{
    fprintf(stderr, "customizations: %s\n", msg);
    return code;
}

/* Stage markers: one empty file per completed stage in STAGE_DIR. Neutral
 * names only -- nothing in this folder may name the activation or its tools
 * (the user's rule). Best effort: a marker that cannot be written never
 * fails the run. */
static const char *const k_stage_names[] = {
    "start", "edition",
    "1-prepared", "1-downloaded", "1-extracted", "1-run", "1-verified",
    "2-prepared", "2-downloaded", "2-extracted", "2-run",
    "complete",
};

static void MarkStage(const char *name)
{
    char path[MAX_PATH + 64];
    HANDLE h;

    if (snprintf(path, sizeof(path), "%s\\%s", STAGE_DIR, name) >= (int)sizeof(path))
        return;
    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
}

/* A stage of one leg, "1-run" and the like. */
static void MarkLegStage(const char *leg, const char *stage)
{
    char name[24];

    if (snprintf(name, sizeof(name), "%s-%s", leg, stage) >= (int)sizeof(name))
        return;
    MarkStage(name);
}

/* Clear the previous run's markers. Only the known names are touched: a
 * debug run keeps its log in the same folder, held open by the task. */
static void ClearStageMarkers(void)
{
    char path[MAX_PATH + 64];
    size_t i;

    for (i = 0; i < sizeof(k_stage_names) / sizeof(k_stage_names[0]); i++) {
        if (snprintf(path, sizeof(path), "%s\\%s", STAGE_DIR, k_stage_names[i]) < (int)sizeof(path))
            DeleteFileA(path);
    }
}

/* The activation writes to the licensing store and slmgr needs admin. */
static int IsElevated(void)
{
    BOOL elevated = FALSE;
    HANDLE token;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION te;
        DWORD len = 0;
        if (GetTokenInformation(token, TokenElevation, &te, sizeof(te), &len))
            elevated = te.TokenIsElevated;
        CloseHandle(token);
    }
    return elevated != 0;
}

/* Run a command line, wait for it, return its exit code, or -1 if it never ran.
 * The child's stdout and stderr go to NUL, never to this exe's console. */
static int RunToExitCode(char *cmdline)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (g_child_output != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = g_child_output;
        si.hStdError = g_child_output;
    }
    memset(&pi, 0, sizeof(pi));
    if (!CreateProcessA(NULL, cmdline, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
        return -1;
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = (DWORD)-1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
}

static int GetEdition(char *out, DWORD size)
{
    HKEY key;
    LONG r = RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                           "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                           0, KEY_QUERY_VALUE, &key);
    if (r != ERROR_SUCCESS)
        return -1;
    r = RegQueryValueExA(key, "EditionID", NULL, NULL, (LPBYTE)out, &size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS ? 0 : -1;
}

/* Switch Windows to TARGET_EDITION with TARGET_EDITION_KEY, whatever it is
 * now: a key-only virtual edition change, no reinstall. A machine already in
 * that edition is left alone: the key that put it there is installed, and
 * re-running slmgr to re-apply it cost ~20 s per run (503, 2026-12-27). */
static int SwitchEdition(void)
{
    char windir[MAX_PATH];
    char cmdline[1024];
    char current[256];

    if (GetEdition(current, sizeof(current)) == 0 &&
        _stricmp(current, TARGET_EDITION) == 0)
        return 0;
    GetWindowsDirectoryA(windir, sizeof(windir));
    if (snprintf(cmdline, sizeof(cmdline),
                 "cscript.exe //Nologo \"%s\\System32\\slmgr.vbs\" /ipk %s",
                 windir, TARGET_EDITION_KEY) >= (int)sizeof(cmdline))
        return FailCode(EXIT_EDITION, "edition key too long");
    if (RunToExitCode(cmdline) != 0)
        return FailCode(EXIT_EDITION, "the edition key was not accepted");
    for (int waited = 0; waited < EDITION_WAIT_SECONDS; waited += EDITION_POLL_SECONDS) {
        Sleep(EDITION_POLL_SECONDS * 1000);
        if (GetEdition(current, sizeof(current)) == 0 &&
            _stricmp(current, TARGET_EDITION) == 0)
            return 0;
    }
    return FailCode(EXIT_EDITION, "the edition did not become " TARGET_EDITION " within 5 minutes");
}

/* Remove the archive, the extracted tree, the work folder and the Defender
 * exclusion. Best effort: what cannot be removed stays, and the next run
 * tolerates all of it existing. */
static void CleanupMas(const char *masdir, const char *zip)
{
    char cmdline[MAX_PATH + 64];

    DeleteFileA(zip);
    if (snprintf(cmdline, sizeof(cmdline),
                 "cmd.exe /d /c rmdir /s /q \"%s\"", masdir) < (int)sizeof(cmdline))
        RunToExitCode(cmdline);
    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -NonInteractive -Command \""
                 "Remove-MpPreference -ExclusionPath '%s' -ErrorAction SilentlyContinue\"",
                 masdir) < (int)sizeof(cmdline))
        RunToExitCode(cmdline);
}

/* Run one unattended MAS activation, offline: a work folder under ProgramData,
 * excluded in Defender while MAS is in it; the official MAS archive downloaded
 * with the inbox curl.exe and extracted with the inbox tar.exe; the All-In-One
 * script run with fixed switches; folder and exclusion removed again. `leg`
 * is the stage-marker prefix, "1" or "2". Returns 0 when the script exited 0,
 * the script's positive exit code when it failed, -1 when the work folder or
 * the download failed, -2 when the extraction failed, -3 when the script was
 * missing afterwards. */
static int RunMas(const char *switches, const char *leg)
{
    char programdata[MAX_PATH];
    char masdir[MAX_PATH + 32];
    char zip[MAX_PATH + 40];
    char script[MAX_PATH + 96];
    char cmdline[2048];
    DWORD n;
    int code;

    n = GetEnvironmentVariableA("ProgramData", programdata, sizeof(programdata));
    if (n == 0 || n >= sizeof(programdata))
        return -1;
    if (snprintf(masdir, sizeof(masdir), "%s\\%s", programdata, MAS_DIR_NAME) >= (int)sizeof(masdir))
        return -1;
    if (snprintf(zip, sizeof(zip), "%s\\mas.zip", masdir) >= (int)sizeof(zip))
        return -1;
    if (snprintf(script, sizeof(script), "%s\\%s\\%s", masdir, MAS_ARCHIVE_SUBDIR,
                 MAS_SCRIPT_RELPATH) >= (int)sizeof(script))
        return -1;
    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -NonInteractive -Command \""
                 "Add-MpPreference -ExclusionPath '%s' -ErrorAction SilentlyContinue\"",
                 masdir) >= (int)sizeof(cmdline))
        return -1;
    if (CreateOneDir(masdir) != 0) {
        Logf("leg %s: the work folder could not be created", leg);
        return -1;
    }

    /* Best effort: a machine without Defender has no Add-MpPreference, and
     * needs no exclusion either. */
    RunToExitCode(cmdline);
    MarkLegStage(leg, "prepared");
    Logf("leg %s: work folder up, exclusion set", leg);

    if (snprintf(cmdline, sizeof(cmdline),
                 "curl.exe -L --fail --connect-timeout 30 --max-time %d -o \"%s\" %s",
                 MAS_DOWNLOAD_SECONDS, zip, MAS_ARCHIVE_URL_DEFAULT) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -1;
    }
    if (RunToExitCode(cmdline) != 0) {
        Logf("leg %s: the download failed", leg);
        CleanupMas(masdir, zip);
        return -1;
    }
    MarkLegStage(leg, "downloaded");
    Logf("leg %s: archive downloaded", leg);
    if (snprintf(cmdline, sizeof(cmdline),
                 "tar.exe -xf \"%s\" -C \"%s\"", zip, masdir) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -2;
    }
    if (RunToExitCode(cmdline) != 0) {
        Logf("leg %s: the extraction failed", leg);
        CleanupMas(masdir, zip);
        return -2;
    }
    MarkLegStage(leg, "extracted");
    Logf("leg %s: archive extracted", leg);
    if (GetFileAttributesA(script) == INVALID_FILE_ATTRIBUTES) {
        Logf("leg %s: the script was missing after extraction", leg);
        CleanupMas(masdir, zip);
        return -3;
    }
    if (snprintf(cmdline, sizeof(cmdline),
                 "cmd.exe /d /s /c \"\"%s\" %s\"", script, switches) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -3;
    }
    Logf("leg %s: running the script", leg);
    {
        ULONGLONG t = GetTickCount64();

        code = RunToExitCode(cmdline);
        Logf("leg %s: the script exited %d (%llu s)", leg, code,
             (unsigned long long)((GetTickCount64() - t) / 1000));
    }
    if (code == 0)
        MarkLegStage(leg, "run");
    CleanupMas(masdir, zip);
    return code;
}

/* Ask the licensing store whether the Windows product is Licensed. The store
 * is told to re-evaluate first (its cached answer can lag behind an
 * activation), and the query is filtered inside WMI -- enumerating every
 * product row client-side cost ~9 s per try (503, 2026-12-27). Like every
 * child, its output goes to NUL and the answer comes back only as its exit
 * code, so no activation detail is ever printed or kept. Fails closed: a
 * query that cannot run or decide counts as not Licensed. */
static int LicenseStatusLicensed(void)
{
    char cmdline[512];

    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -NonInteractive -Command \""
                 "$null = ([wmiclass]'root\\cimv2:SoftwareLicensingService').RefreshLicenseStatus(); "
                 "$p = Get-WmiObject -Class SoftwareLicensingProduct "
                 "-Filter 'ApplicationID=''%s'' AND PartialProductKey IS NOT NULL'; "
                 "if ($p | Where-Object { $_.LicenseStatus -eq 1 }) "
                 "{ exit 0 } else { exit 1 }\"",
                 WINDOWS_APP_ID) >= (int)sizeof(cmdline))
        return 0;
    return RunToExitCode(cmdline) == 0;
}

/* The store can need a moment after the activation before it answers
 * Licensed; keep asking for up to LICENSE_WAIT_SECONDS. */
static int WindowsActivationSucceeded(void)
{
    int tries = LICENSE_WAIT_SECONDS / LICENSE_POLL_SECONDS;

    for (int i = 0; i < tries; i++) {
        int licensed = LicenseStatusLicensed();

        Logf("license check %d/%d: %s", i + 1, tries,
             licensed ? "Licensed" : "not Licensed");
        if (licensed)
            return 1;
        if (i + 1 < tries)
            Sleep(LICENSE_POLL_SECONDS * 1000);
    }
    return 0;
}

/* RunMas's answer, as the exit code the Ansible role reports for that leg:
 * base+0 the work folder or download, +1 the extraction, +2 the missing
 * script, +3 the script ran and failed. */
static int MasLegExit(int r, int base)
{
    switch (r) {
    case 0:  return EXIT_OK;
    case -1: return base;
    case -2: return base + 1;
    case -3: return base + 2;
    default: return base + 3;
    }
}

/* The part of the leg that never ran, for the console (manual runs only). */
static const char *MasStepText(int r)
{
    switch (r) {
    case -1: return "could not prepare the work folder or download the MAS archive";
    case -2: return "could not extract the MAS archive";
    case -3: return "the MAS script was missing after extraction";
    default: return "";
    }
}

int main(int argc, char **argv)
{
    ULONGLONG t_start;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("usage: customizations [/debug]\n\n%s\n", NOTICE);
            return 0;
        }
        if (strcmp(argv[i], "/debug") == 0 || strcmp(argv[i], "--debug") == 0) {
            g_debug = 1;
            continue;
        }
        fprintf(stderr, "usage: customizations [/debug]\n");
        return EXIT_USAGE;
    }
    t_start = GetTickCount64();
    SilenceChildren();
    if (!IsElevated())
        return FailCode(EXIT_NOT_ELEVATED, "must run as administrator");
    /* A fresh set of stage markers per run, kept afterwards for diagnosis. */
    CreateOneDir("C:\\tmp"); /* the parent of STAGE_DIR */
    if (CreateOneDir(STAGE_DIR) == 0) {
        ClearStageMarkers();
        MarkStage("start");
    }
    Logf("started, elevated");
    {
        ULONGLONG t = GetTickCount64();
        int r = SwitchEdition();

        if (r != 0)
            return r;
        MarkStage("edition");
        Logf("edition step done (%llu s)",
             (unsigned long long)((GetTickCount64() - t) / 1000));
    }
    {
        int wcode = RunMas(MAS_SWITCHES_WINDOWS, "1");
        int windows_ok = 0;
        int ocode;
        char msg[112];

        if (wcode == 0) {
            ULONGLONG t = GetTickCount64();

            windows_ok = WindowsActivationSucceeded();
            Logf("license phase: %s (%llu s)",
                 windows_ok ? "Licensed" : "not Licensed",
                 (unsigned long long)((GetTickCount64() - t) / 1000));
        }
        if (windows_ok)
            MarkStage("1-verified");
        ocode = RunMas(MAS_SWITCHES_OFFICE, "2"); /* runs even after a Windows failure */

        /* Report the first failed step in program order; its exit code names
         * it for the Ansible role. */
        if (wcode < 0) {
            snprintf(msg, sizeof(msg), "the Windows activation %s", MasStepText(wcode));
            return FailCode(MasLegExit(wcode, EXIT_WIN_BASE), msg);
        }
        if (wcode > 0) {
            snprintf(msg, sizeof(msg), "the Windows activation failed (MAS exit code %d)", wcode);
            return FailCode(MasLegExit(wcode, EXIT_WIN_BASE), msg);
        }
        if (!windows_ok)
            return FailCode(EXIT_WIN_LICENSE,
                            "the Windows activation finished but the license status is not Licensed");
        if (ocode < 0) {
            snprintf(msg, sizeof(msg), "the Office activation %s", MasStepText(ocode));
            return FailCode(MasLegExit(ocode, EXIT_OFFICE_BASE), msg);
        }
        if (ocode > 0) {
            snprintf(msg, sizeof(msg), "the Office activation failed (MAS exit code %d)", ocode);
            return FailCode(MasLegExit(ocode, EXIT_OFFICE_BASE), msg);
        }
    }
    /* The program's last action: the qbit folders are the role's durable skip
     * marker, so they appear only when both activations succeeded. */
    if (CreateQbitDirs() != 0)
        return FailCode(EXIT_QBIT, "could not create the download folders or their run-marker files");
    MarkStage("complete");
    Logf("complete: folders and run-marker files verified (%llu s total)",
         (unsigned long long)((GetTickCount64() - t_start) / 1000));
    return EXIT_OK;
}
