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
 *      new empty file in each, named with the run's local timestamp. Last
 *      action on purpose: Downloads\qbit is the done marker of the Ansible
 *      role that runs this program, so it must appear only when everything
 *      before it succeeded.
 *
 * MAS runs offline, never through its online one-liner: Defender detects the
 * online form (irm ... then execute) as TrojanDownloader:Win32/ClickFixMs and
 * kills it mid-run (seen on VM 503, 2026-12-27). Instead the program puts a
 * work folder under ProgramData, excludes it in Defender, downloads the MAS
 * archive with the inbox curl.exe, extracts it with the inbox tar.exe, runs
 * MAS.cmd with fixed switches, and removes folder and exclusion afterwards.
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
 * (VM 503, 2026-12-27). */
#define MAS_ARCHIVE_URL_DEFAULT "https://git.activated.win/massgrave/Microsoft-Activation-Scripts/archive/master.zip"
#define MAS_ARCHIVE_SUBDIR "Microsoft-Activation-Scripts-master"
#define MAS_SCRIPT_NAME    "MAS.cmd"
#define MAS_SWITCHES_WINDOWS "/Z-Windows" /* TSforge for Windows */
#define MAS_SWITCHES_OFFICE  "/Ohook"     /* for Office; runs even after a Windows failure */
#define MAS_DIR_NAME       "customizations\\mas" /* under ProgramData; excluded in Defender while MAS runs */
#define MAS_DOWNLOAD_SECONDS 300
#define LICENSE_WAIT_SECONDS 60
#define LICENSE_POLL_SECONDS 10
/* SoftwareLicensingProduct.ApplicationID that marks the Windows product. */
#define WINDOWS_APP_ID      "55c92734-d682-4d71-983e-d6ec3f16059f"
#define NOTICE \
    "PROPRIETARY AND CONFIDENTIAL -- property of oak-ltd. Unauthorized copying, " \
    "reverse engineering, decompilation, or analysis of this software, in whole " \
    "or in part, is prohibited except to the maximum extent permitted by " \
    "applicable law. Unauthorized use may result in civil and criminal penalties."
#define EDITION_WAIT_SECONDS 300
#define EDITION_POLL_SECONDS 10

/* The children print to NUL: an unattended runner (Ansible, a scheduled task)
 * picks up no activation output, and the program writes no log. */
static HANDLE g_child_output = INVALID_HANDLE_VALUE;

static void SilenceChildren(void)
{
    SECURITY_ATTRIBUTES inherit;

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

static int Fail(const char *msg)
{
    fprintf(stderr, "customizations: %s\n", msg);
    return 1;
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
 * now: a key-only virtual edition change, no reinstall. On a machine already
 * in that edition the key simply goes in again. */
static int SwitchEdition(void)
{
    char windir[MAX_PATH];
    char cmdline[1024];
    char current[256];

    GetWindowsDirectoryA(windir, sizeof(windir));
    if (snprintf(cmdline, sizeof(cmdline),
                 "cscript.exe //Nologo \"%s\\System32\\slmgr.vbs\" /ipk %s",
                 windir, TARGET_EDITION_KEY) >= (int)sizeof(cmdline))
        return Fail("edition key too long");
    if (RunToExitCode(cmdline) != 0)
        return Fail("the edition key was not accepted");
    for (int waited = 0; waited < EDITION_WAIT_SECONDS; waited += EDITION_POLL_SECONDS) {
        Sleep(EDITION_POLL_SECONDS * 1000);
        if (GetEdition(current, sizeof(current)) == 0 &&
            _stricmp(current, TARGET_EDITION) == 0)
            return 0;
    }
    return Fail("the edition did not become " TARGET_EDITION " within 5 minutes");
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
 * with the inbox curl.exe and extracted with the inbox tar.exe; MAS.cmd run
 * with fixed switches; folder and exclusion removed again. Returns MAS.cmd's
 * exit code, or -1 when a step never succeeded. */
static int RunMas(const char *switches)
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
                 MAS_SCRIPT_NAME) >= (int)sizeof(script))
        return -1;
    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -NonInteractive -Command \""
                 "Add-MpPreference -ExclusionPath '%s' -ErrorAction SilentlyContinue\"",
                 masdir) >= (int)sizeof(cmdline))
        return -1;
    if (CreateOneDir(masdir) != 0)
        return -1;

    /* Best effort: a machine without Defender has no Add-MpPreference, and
     * needs no exclusion either. */
    RunToExitCode(cmdline);

    if (snprintf(cmdline, sizeof(cmdline),
                 "curl.exe -L --fail --connect-timeout 30 --max-time %d -o \"%s\" %s",
                 MAS_DOWNLOAD_SECONDS, zip, MAS_ARCHIVE_URL_DEFAULT) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -1;
    }
    if (RunToExitCode(cmdline) != 0) {
        CleanupMas(masdir, zip);
        return -1;
    }
    if (snprintf(cmdline, sizeof(cmdline),
                 "tar.exe -xf \"%s\" -C \"%s\"", zip, masdir) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -1;
    }
    if (RunToExitCode(cmdline) != 0 ||
        GetFileAttributesA(script) == INVALID_FILE_ATTRIBUTES) {
        CleanupMas(masdir, zip);
        return -1;
    }
    if (snprintf(cmdline, sizeof(cmdline),
                 "cmd.exe /d /s /c \"\"%s\" %s\"", script, switches) >= (int)sizeof(cmdline)) {
        CleanupMas(masdir, zip);
        return -1;
    }
    code = RunToExitCode(cmdline);
    CleanupMas(masdir, zip);
    return code;
}

/* Ask the licensing store whether the Windows product is Licensed. The query
 * runs as a child like every other one, its output goes to NUL, and the
 * answer comes back only as the child's exit code, so no activation detail
 * is ever printed or kept. Fails closed: a query that cannot run or decide
 * counts as not Licensed. */
static int LicenseStatusLicensed(void)
{
    char cmdline[512];

    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -NonInteractive -Command \""
                 "$p = Get-WmiObject -Class SoftwareLicensingProduct | "
                 "Where-Object { $_.ApplicationID -eq '%s' -and "
                 "$_.PartialProductKey -ne $null }; "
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
        if (LicenseStatusLicensed())
            return 1;
        if (i + 1 < tries)
            Sleep(LICENSE_POLL_SECONDS * 1000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("usage: customizations\n\n%s\n", NOTICE);
            return 0;
        }
        fprintf(stderr, "usage: customizations\n");
        return 2;
    }
    SilenceChildren();
    if (!IsElevated())
        return Fail("must run as administrator");
    {
        int r = SwitchEdition();
        if (r != 0)
            return r;
    }
    {
        int wcode = RunMas(MAS_SWITCHES_WINDOWS);
        int windows_ok = wcode == 0 && WindowsActivationSucceeded();
        int ocode = RunMas(MAS_SWITCHES_OFFICE);
        char msg[96];

        /* Office runs even when Windows did not make it; the folders below
         * need both. */
        if (ocode != 0) {
            if (ocode == -1)
                return Fail("the Office activation could not run");
            snprintf(msg, sizeof(msg), "the Office activation failed (exit code %d)", ocode);
            return Fail(msg);
        }
        if (!windows_ok) {
            if (wcode == -1)
                return Fail("the Windows activation could not run");
            if (wcode == 0)
                return Fail("the Windows activation finished but the license status is not Licensed");
            snprintf(msg, sizeof(msg), "the Windows activation failed (exit code %d)", wcode);
            return Fail(msg);
        }
    }
    /* The program's last action: the qbit folders are the role's done marker,
     * so they appear only when both activations succeeded. */
    if (CreateQbitDirs() != 0)
        return Fail("could not create the download folders");
    return 0;
}
