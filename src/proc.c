/* proc.h. Not built for the classic Win98/XP backend. */
#ifndef _WIN32
#define _GNU_SOURCE /* getrandom */
#endif
#include "proc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/random.h>
#endif
#endif

/* ---- random bytes ---- */

bool proc_random(void *buf, size_t n)
{
#ifdef _WIN32
    /* BCryptGenRandom (Vista+) with the system RNG, else advapi32's RtlGenRandom
     * (SystemFunction036); both looked up at run time, so no new imports */
    typedef LONG(WINAPI * bcrypt_fn)(void *, unsigned char *, ULONG, ULONG);
    HMODULE b = LoadLibraryA("bcrypt.dll");
    bcrypt_fn gen = b ? (bcrypt_fn)(void (*)(void))GetProcAddress(b, "BCryptGenRandom") : NULL;
    if (gen && gen(NULL, buf, (ULONG)n, 2 /* BCRYPT_USE_SYSTEM_PREFERRED_RNG */) == 0) return true;
    typedef BOOLEAN(WINAPI * rtl_fn)(void *, ULONG);
    HMODULE a = LoadLibraryA("advapi32.dll");
    rtl_fn rtl = a ? (rtl_fn)(void (*)(void))GetProcAddress(a, "SystemFunction036") : NULL;
    return rtl && rtl(buf, (ULONG)n);
#else
    unsigned char *p = buf;
#if defined(__linux__)
    while (n) {
        ssize_t k = getrandom(p, n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) break;
        p += k;
        n -= (size_t)k;
    }
    if (!n) return true;
#endif
    FILE *f = fopen("/dev/urandom", "rb");
    bool ok = f && fread(p, 1, n, f) == n;
    if (f) fclose(f);
    return ok;
#endif
}

/* ---- this program, started again ---- */

#ifdef _WIN32
static wchar_t *widen(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

bool proc_self_exe(char *buf, size_t n)
{
    wchar_t w[32768];
    DWORD k = GetModuleFileNameW(NULL, w, 32768);
    if (!k || k >= 32768) return false;
    w[k] = 0;
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, (int)n, NULL, NULL) > 0;
}

/* one argument quoted as CommandLineToArgvW / the CRT read it back */
static void quote_arg(wchar_t *out, size_t *k, size_t cap, const wchar_t *a)
{
#define PUT(c) do { if (*k + 1 < cap) out[(*k)++] = (c); } while (0)
    bool q = !*a || wcspbrk(a, L" \t\n\v\"") != NULL;
    if (q) PUT(L'"');
    for (const wchar_t *p = a;; p++) {
        size_t bs = 0;
        while (*p == L'\\') p++, bs++;
        if (!*p) { /* backslashes before the closing quote are doubled */
            for (size_t i = 0; i < (q ? bs * 2 : bs); i++) PUT(L'\\');
            break;
        }
        if (*p == L'"') {
            for (size_t i = 0; i < bs * 2 + 1; i++) PUT(L'\\');
        } else {
            for (size_t i = 0; i < bs; i++) PUT(L'\\');
        }
        PUT(*p);
    }
    if (q) PUT(L'"');
#undef PUT
}

#define MAX_KIDS 16
static struct { long pid; HANDLE h; } g_kids[MAX_KIDS];

long proc_spawn_self(const char *const *argv)
{
    wchar_t exe[32768];
    DWORD k = GetModuleFileNameW(NULL, exe, 32768);
    if (!k || k >= 32768) return -1;
    exe[k] = 0;
    int slot = -1;
    for (int i = 0; i < MAX_KIDS && slot < 0; i++)
        if (!g_kids[i].h) slot = i;
    if (slot < 0) {
        fprintf(stderr, "mission editor: too many games running\n");
        return -1;
    }
    size_t cap = 65536, n = 0;
    wchar_t *cmd = malloc(cap * sizeof *cmd);
    if (!cmd) return -1;
    quote_arg(cmd, &n, cap, exe);
    for (int i = 1; argv[i]; i++) {
        wchar_t *w = widen(argv[i]);
        if (!w) { free(cmd); return -1; }
        if (n + 1 < cap) cmd[n++] = L' ';
        quote_arg(cmd, &n, cap, w);
        free(w);
    }
    cmd[n] = 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    /* no handles inherited (the listening socket stays ours); a process group of its own, so a
     * Ctrl+C at the editor's console doesn't reach it */
    BOOL ok = CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_NEW_PROCESS_GROUP, NULL, NULL, &si, &pi);
    free(cmd);
    if (!ok) {
        fprintf(stderr, "mission editor: cannot start the game (CreateProcess error %lu)\n", (unsigned long)GetLastError());
        return -1;
    }
    CloseHandle(pi.hThread);
    g_kids[slot].pid = (long)pi.dwProcessId;
    g_kids[slot].h = pi.hProcess;
    return (long)pi.dwProcessId;
}

bool proc_done(long pid, int *code)
{
    for (int i = 0; i < MAX_KIDS; i++) {
        if (!g_kids[i].h || g_kids[i].pid != pid) continue;
        if (WaitForSingleObject(g_kids[i].h, 0) != WAIT_OBJECT_0) return false;
        DWORD c = 0;
        GetExitCodeProcess(g_kids[i].h, &c);
        CloseHandle(g_kids[i].h);
        g_kids[i].h = NULL;
        *code = (int)c;
        return true;
    }
    *code = -1;
    return true; /* not ours (any more) */
}
#else
bool proc_self_exe(char *buf, size_t n)
{
#if defined(__linux__)
    ssize_t k = readlink("/proc/self/exe", buf, n - 1);
    if (k <= 0) return false;
    buf[k] = 0;
    return true;
#else
    (void)buf, (void)n;
    return false;
#endif
}

long proc_spawn_self(const char *const *argv)
{
    char self[4096];
    if (!proc_self_exe(self, sizeof self)) {
        fprintf(stderr, "mission editor: cannot find the game's own program file\n");
        return -1;
    }
    int n = 0;
    while (argv[n]) n++;
    char **av = calloc((size_t)n + 1, sizeof *av);
    if (!av) return -1;
    av[0] = self;
    for (int i = 1; i < n; i++) av[i] = (char *)argv[i];
    pid_t pid = fork();
    if (pid == 0) { /* (other threads may hold locks: only async-signal-safe calls from here) */
        setsid(); /* its own session: a Ctrl+C at the editor's terminal doesn't stop the game */
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) dup2(nul, 0), close(nul);
        signal(SIGPIPE, SIG_DFL);
        for (int fd = 3; fd < 1024; fd++) close(fd); /* the server's sockets (another thread may just have opened one) */
        execv("/proc/self/exe", av);
        _exit(127);
    }
    free(av);
    if (pid < 0) {
        fprintf(stderr, "mission editor: cannot start the game (fork: %s)\n", strerror(errno));
        return -1;
    }
    return (long)pid;
}

bool proc_done(long pid, int *code)
{
    int st = 0;
    pid_t r = waitpid((pid_t)pid, &st, WNOHANG);
    if (r == 0) return false;
    if (r < 0) {
        *code = -1;
        return true; /* not ours (any more) */
    }
    *code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    return true;
}
#endif
