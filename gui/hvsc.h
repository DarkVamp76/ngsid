/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Online browsing of the High Voltage SID Collection (HVSC).
 *
 * Folder listings and single .sid files are fetched on demand from an HTTP mirror by running
 * the system's `curl` as a child process (no extra library). Nothing but the tunes you play is
 * stored: they are cached under $XDG_CACHE_HOME/ngsid (or ~/.cache/ngsid).
 *
 * Paths are relative to the collection root, decoded, with '/' separators and no leading
 * slash; a folder ends with '/', e.g. "MUSICIANS/H/Hubbard_Rob/". The root is "".
 * Set NGSID_HVSC_MIRROR to a base URL (ending in /) to use another mirror. */
#ifndef HVSC_H
#define HVSC_H

#include <stddef.h>

#define HVSC_ERR_NOCURL (-2)

typedef struct {
    char name[160];   /* decoded; folders without the trailing '/' */
    int dir;
} hvsc_entry;

/* Parse an Apache-style index page. Keeps sub folders and .sid files, folders first, sorted. */
int hvsc_parse_listing(const char *html, size_t len, hvsc_entry **out, int *n);

/* Blocking calls (run them in a worker thread). 0 = ok, HVSC_ERR_NOCURL = curl missing, else -1. */
int hvsc_list(const char *folder, hvsc_entry **out, int *n);
int hvsc_fetch(const char *file, char *cache_path, size_t cap);
#ifdef __EMSCRIPTEN__
void hvsc_web_prefetch(const char *kind, const char *path);   /* asynchronous request ("list" or "file"), taken later by hvsc_list / hvsc_fetch */
int hvsc_web_ready(const char *kind, const char *path);       /* 1 when that request has finished (or none is running) */
#endif

/* A random tune of the composers area (MUSICIANS/) from the song length database: path relative to the collection root into rel.
 * 1 = ok, -1 = the database is not (yet) there, 0 = none found. Web: 0 (no database in the browser). */
int hvsc_random_musician(char *rel, size_t cap);

/* Web build only: resolve a HVSC database id (hvsc.c64.org) to its path. 0 = ok, else -1. */
int hvsc_resolve_id(int id, char *path, size_t cap);

/* Blocking HTTPS GET through curl into a malloc'd buffer (caller frees). Same return codes. */
int hvsc_http_get(const char *url, char **buf, size_t *len);

/* ---- HVSC song lengths (DOCUMENTS/Songlengths.md5): the length of every sub tune, found by the MD5 of the whole file */
void hvsc_md5(const void *data, size_t n, unsigned char out[16]);
/* Native: load the database in a background thread (cached next to the tunes, fetched again after 30 days). Web: nothing. */
void hvsc_songlen_start(void);
/* The lengths of a tune ("3:12.500 0:45 ..." one per sub tune) into out: 1 = found, 0 = not in the database, -1 = database not (yet) there.
 * Web: asks the proxy (hvsc.php?len=MD5), blocking. */
int hvsc_songlen(const unsigned char md5[16], char *out, size_t cap);
/* State of the database: 0 = loading, 1 = there, -1 = the last download failed (tried again after a while). Web: always 1. */
int hvsc_songlen_state(void);
/* Milliseconds of sub tune song (1 = first) in such a line, 0 if it has none. */
int hvsc_songlen_ms(const char *line, int song);

#endif
