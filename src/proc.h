/* Random bytes and child processes for the mission editor's server (src/mods/cm_server.c). Linux
 * and Windows x64; CMake leaves it out of the classic Windows 98 / XP build. */
#ifndef SU_PROC_H
#define SU_PROC_H
#include <stdbool.h>
#include <stddef.h>

/* n random bytes from the system (getrandom / /dev/urandom; BCryptGenRandom / RtlGenRandom looked
 * up at run time). false: there are none, and the caller must not go on. */
bool proc_random(void *buf, size_t n);
/* this program's path (UTF-8) */
bool proc_self_exe(char *buf, size_t n);
/* Start this program again (argv[0] is ignored; NULL-terminated, UTF-8) as a separate process that a
 * Ctrl+C here doesn't reach. Its id (> 0), or -1 with a message. Never waits for it. May be called
 * with other threads running. */
long proc_spawn_self(const char *const *argv);
/* true with its exit code once a started process has ended (it is reaped). Never blocks. */
bool proc_done(long pid, int *code);

#endif
