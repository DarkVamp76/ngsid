/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Windows: the few things the POSIX code does differently (gui/win.c). windows.h stays out of the other files,
 * its macros would collide with names there. */
#ifndef NGSID_WIN_H
#define NGSID_WIN_H
#ifdef _WIN32
#include <stddef.h>
#include <stdlib.h>
#include <direct.h>
#include <io.h>

#ifndef PATH_MAX
#define PATH_MAX 260
#endif
#define mkdir(p, m) _mkdir(p)
#define sleep(s) win_sleep_s(s)
void win_sleep_s(unsigned s);
int win_is_packaged(void);                                /* 1 = runs from an MSIX package (Microsoft Store): the Store delivers updates */

void win_env_init(void);                                  /* HOME, XDG_CONFIG_HOME, XDG_CACHE_HOME from the Windows user folders (with '/') */
/* HTTP(S) GET with WinINet: into outfile, or (outfile NULL) into a malloc'd buffer of at most max_body bytes. 0 = ok */
int win_http_get(const char *url, const char *outfile, char **buf, size_t *len, int timeout_s, size_t max_body, const char *agent);
/* one ngSid for links: a named pipe per user */
int win_ipc_send(const char *msg, size_t n);              /* 1 when a running ngSid took it */
int win_ipc_listen(void);
int win_ipc_read(char *buf, size_t cap);                  /* a message (0-terminated), 0 = none */
void win_ipc_close(void);
#endif
#endif
