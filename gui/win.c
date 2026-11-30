/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Windows layer of ngSid (see win.h). Built only for Windows. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>
#include "win.h"

static void slashes(char *s) { for (; *s; s++) if (*s == '\\') *s = '/'; }

static void env_from(const char *name, const char *from) {
    const char *v = getenv(name); if (v && *v) return;
    const char *f = getenv(from); if (!f || !*f) return;
    char b[1024]; snprintf(b, sizeof b, "%s", f); slashes(b);
    _putenv_s(name, b);
}
void win_env_init(void) {
    env_from("HOME", "USERPROFILE");                       /* Music folder: %USERPROFILE%/Music */
    env_from("XDG_CONFIG_HOME", "APPDATA");                /* favorites, settings: %APPDATA%/ngsid */
    env_from("XDG_CACHE_HOME", "LOCALAPPDATA");            /* HVSC tunes, Songlengths.md5: %LOCALAPPDATA%/ngsid */
}

void win_sleep_s(unsigned s) { Sleep((DWORD)s * 1000); }

int win_is_packaged(void) {
    /* GetCurrentPackageFullName (Windows 8+): ERROR_INSUFFICIENT_BUFFER with a package identity,
     * APPMODEL_ERROR_NO_PACKAGE (15700) without one (ZIP, installer). Looked up at runtime. */
    typedef LONG (WINAPI *fn_t)(UINT32 *, PWSTR);
    HMODULE k = GetModuleHandleA("kernel32.dll");
    fn_t f = k ? (fn_t)(void *)GetProcAddress(k, "GetCurrentPackageFullName") : NULL;
    if (!f) return 0;
    UINT32 n = 0;
    return f(&n, NULL) == ERROR_INSUFFICIENT_BUFFER;
}

int win_http_get(const char *url, const char *outfile, char **buf, size_t *len, int timeout_s, size_t max_body, const char *agent) {
    if (buf) *buf = NULL;
    if (len) *len = 0;
    HINTERNET in = InternetOpenA(agent, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!in) return -1;
    DWORD ms = (DWORD)(timeout_s > 0 ? timeout_s : 25) * 1000, cms = 8000;
    InternetSetOptionA(in, INTERNET_OPTION_CONNECT_TIMEOUT, &cms, sizeof cms);
    InternetSetOptionA(in, INTERNET_OPTION_RECEIVE_TIMEOUT, &ms, sizeof ms);
    HINTERNET h = InternetOpenUrlA(in, url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI, 0);
    if (!h) { InternetCloseHandle(in); return -1; }
    DWORD st = 0, sl = sizeof st;
    if (HttpQueryInfoA(h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &st, &sl, NULL) && st >= 400) { InternetCloseHandle(h); InternetCloseHandle(in); return -1; }
    FILE *f = NULL; char *b = NULL; size_t n = 0, cap = 0;
    if (outfile) { f = fopen(outfile, "wb"); if (!f) { InternetCloseHandle(h); InternetCloseHandle(in); return -1; } }
    int rc = 0; DWORD t0 = GetTickCount(); char chunk[16384]; DWORD r;
    for (;;) {
        if (GetTickCount() - t0 > ms) { rc = -1; break; }
        if (!InternetReadFile(h, chunk, sizeof chunk, &r)) { rc = -1; break; }
        if (!r) break;
        if (n + r > max_body) { rc = -1; break; }
        if (f) { if (fwrite(chunk, 1, r, f) != r) { rc = -1; break; } }
        else {
            if (n + r + 1 > cap) { size_t nc = cap ? cap * 2 : 65536; while (nc < n + r + 1) nc *= 2; char *nb = (char *)realloc(b, nc); if (!nb) { rc = -1; break; } b = nb; cap = nc; }
            memcpy(b + n, chunk, r);
        }
        n += r;
    }
    InternetCloseHandle(h); InternetCloseHandle(in);
    if (f) { fclose(f); if (rc) remove(outfile); return rc; }
    if (rc) { free(b); return -1; }
    if (!b) { b = (char *)malloc(1); if (!b) return -1; }
    b[n] = 0; *buf = b; *len = n;
    return 0;
}

/* ---- one instance for links: \\.\pipe\ngsid-<user> */
static HANDLE g_pipe = INVALID_HANDLE_VALUE;
static void pipe_name(char *out, size_t cap) {
    const char *o = getenv("NGSID_SOCKET");                /* tests, several players (as the Unix socket path) */
    if (o && *o) { snprintf(out, cap, "\\\\.\\pipe\\%s", o); return; }
    char user[128] = "user"; DWORD n = sizeof user; GetUserNameA(user, &n);
    snprintf(out, cap, "\\\\.\\pipe\\ngsid-%s", user);
}
int win_ipc_send(const char *msg, size_t n) {
    char name[256]; pipe_name(name, sizeof name);
    HANDLE h = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeA(name, 500)) return 0;
        h = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) return 0;
    }
    DWORD w = 0; BOOL ok = WriteFile(h, msg, (DWORD)n, &w, NULL) && w == n;
    FlushFileBuffers(h); CloseHandle(h);
    return ok ? 1 : 0;
}
int win_ipc_listen(void) {
    char name[256]; pipe_name(name, sizeof name);
    g_pipe = CreateNamedPipeA(name, PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
                              1, 0, 4096, 0, NULL);
    return g_pipe == INVALID_HANDLE_VALUE ? -1 : 0;
}
int win_ipc_read(char *buf, size_t cap) {
    if (g_pipe == INVALID_HANDLE_VALUE || cap < 2) return 0;
    if (!ConnectNamedPipe(g_pipe, NULL)) {
        DWORD e = GetLastError();
        if (e == ERROR_PIPE_LISTENING) return 0;
        if (e != ERROR_PIPE_CONNECTED && e != ERROR_NO_DATA) return 0;
    }
    size_t n = 0; DWORD t0 = GetTickCount();
    while (n < cap - 1 && GetTickCount() - t0 < 300) {
        DWORD r = 0;
        if (ReadFile(g_pipe, buf + n, (DWORD)(cap - 1 - n), &r, NULL)) { n += r; continue; }
        if (GetLastError() == ERROR_NO_DATA) { Sleep(5); continue; }
        break;
    }
    DisconnectNamedPipe(g_pipe);
    buf[n] = 0;
    return (int)n;
}
void win_ipc_close(void) { if (g_pipe != INVALID_HANDLE_VALUE) { CloseHandle(g_pipe); g_pipe = INVALID_HANDLE_VALUE; } }
#endif
