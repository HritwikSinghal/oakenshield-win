/*
 * customizations -- activate Windows and Office on this machine, unattended.
 *
 * What it does, with no arguments:
 *   1. creates the download folders in the user's Downloads directory:
 *      Downloads\qbit\downloads and Downloads\qbit\media.
 *   2. switches the edition to IoT Enterprise with its generic key (a key-only
 *      virtual edition change); waits up to 5 minutes for
 *      HKLM\...\CurrentVersion\EditionID to become IoTEnterprise.
 *   3. unattended MAS (Microsoft Activation Scripts) activation: /Z-Windows
 *      (TSforge) for Windows, /Ohook for Office. TSforge on purpose, not HWID:
 *      the license stays in this machine's disk, not against its hardware on
 *      Microsoft's servers.
 *
 * A launcher, not a reimplementation. The value is fixed arguments that cannot
 * be pasted wrong, an elevation check, and one command instead of a procedure.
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
#define MAS_URL_DEFAULT     "https://get.activated.win"
#define MAS_SWITCHES_DEFAULT "/Z-Windows /Ohook" /* TSforge for Windows, Ohook for Office */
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

/* The download folders this program creates; its log lists only these. */
static int CreateOneDir(const char *dir)
{
    if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    return 0;
}

static int CreateQbitDirs(void)
{
    char profile[MAX_PATH];
    char downloads[MAX_PATH + 32];
    char qbit[MAX_PATH + 40];
    char dir[MAX_PATH + 48];
    DWORD n;

    n = GetEnvironmentVariableA("USERPROFILE", profile, sizeof(profile));
    if (n == 0 || n >= sizeof(profile))
        return -1;
    if (snprintf(downloads, sizeof(downloads), "%s\\Downloads", profile) >= (int)sizeof(downloads))
        return -1;
    if (snprintf(qbit, sizeof(qbit), "%s\\qbit", downloads) >= (int)sizeof(qbit))
        return -1;
    if (CreateOneDir(downloads) != 0 || CreateOneDir(qbit) != 0)
        return -1;
    if (snprintf(dir, sizeof(dir), "%s\\downloads", qbit) >= (int)sizeof(dir))
        return -1;
    if (CreateOneDir(dir) != 0)
        return -1;
    if (snprintf(dir, sizeof(dir), "%s\\media", qbit) >= (int)sizeof(dir))
        return -1;
    return CreateOneDir(dir);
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
 * The child's stdout and stderr go to the log, never to this exe's console. */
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

static int RunMas(void)
{
    char cmdline[2048];
    int code;
    char msg[64];

    /* What this runs, in full -- the documented unattended MAS form:
     *   powershell -NoProfile -ExecutionPolicy Bypass -Command
     *     "& ([ScriptBlock]::Create((irm '<url>'))) <switches>" */
    if (snprintf(cmdline, sizeof(cmdline),
                 "powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \""
                 "& ([ScriptBlock]::Create((irm '%s'))) %s\"",
                 MAS_URL_DEFAULT, MAS_SWITCHES_DEFAULT) >= (int)sizeof(cmdline))
        return Fail("command line too long");
    code = RunToExitCode(cmdline);
    if (code == 0)
        return 0;
    snprintf(msg, sizeof(msg), "the activation failed (exit code %d)", code);
    return Fail(msg);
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
    if (CreateQbitDirs() != 0)
        return Fail("could not create the download folders");
    if (!IsElevated())
        return Fail("must run as administrator");
    {
        int r = SwitchEdition();
        if (r != 0)
            return r;
    }
    return RunMas();
}
