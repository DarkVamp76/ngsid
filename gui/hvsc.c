/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "hvsc.h"

#include <ctype.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include "win.h"
#else
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static const char *const MIRRORS[] = {
    "https://hvsc.brona.dk/HVSC/C64Music/",
    "http://hafnium.prg.dtu.dk/HVSC/C64Music/",
};
#define NMIRRORS ((int)(sizeof MIRRORS / sizeof *MIRRORS))
#define MAX_BODY (8u * 1024 * 1024)

static const char *mirror_base(int i) {
    const char *e = getenv("NGSID_HVSC_MIRROR");
    if (e && *e) return i == 0 ? e : NULL;
    return i < NMIRRORS ? MIRRORS[i] : NULL;
}

/* ---------------------------------------------------------------- path helpers */

static int safe_path(const char *p) {
    if (p[0] == '/') return 0;
    for (const char *s = p; *s;) {
        const char *e = strchr(s, '/');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l == 2 && s[0] == '.' && s[1] == '.') return 0;
        if (!e) break;
        s = e + 1;
    }
    return 1;
}

static void url_encode(const char *s, char *out, size_t cap) {
    size_t o = 0;
    for (; *s && o + 4 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') out[o++] = (char)c;
        else o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
    }
    out[o] = 0;
}

static int hexv(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *s, size_t n, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < cap; i++) {
        if (s[i] == '%' && i + 2 < n && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            out[o++] = (char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        } else
            out[o++] = s[i];
    }
    out[o] = 0;
}

static int mkdir_p(char *path) {
    for (char *p = path + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(path, 0755) && errno != EEXIST) { *p = '/'; return -1; }
        *p = '/';
    }
    return 0;
}

/* ---------------------------------------------------------------- curl */

#if (defined(__APPLE__) && TARGET_OS_IPHONE) || defined(NG_NET_NATIVE)
/* iOS and the sandboxed macOS app (-DNG_NET_NATIVE): no fork / exec of curl. The app glue (NSURLSession) does the request: with outfile the body goes to that file, otherwise into a malloc'd buffer
 * (at most max_body bytes). 0 = ok, else an error. */
int ios_http_get(const char *url, const char *outfile, char **buf, size_t *len, int timeout_s, size_t max_body);
static int run_curl(const char *url, const char *outfile, char **buf, size_t *len) {
    return ios_http_get(url, outfile, buf, len, 25, MAX_BODY) ? -1 : 0;
}
#elif defined(_WIN32)
/* Windows: WinINet instead of the curl program (same contract: outfile, or a malloc'd buffer) */
static int run_curl(const char *url, const char *outfile, char **buf, size_t *len) {
    char *b = NULL; size_t n = 0;
    int rc = win_http_get(url, outfile, outfile ? NULL : &b, outfile ? NULL : &n, 25, outfile ? 8000000 : MAX_BODY, "ngSid (+https://github.com/DarkVamp76/ngsid)");
    if (!outfile && !rc) { *buf = b; *len = n; }
    return rc ? -1 : 0;
}
#else
/* Run curl. With outfile the body goes to that file, otherwise into a malloc'd buffer. */
static int run_curl(const char *url, const char *outfile, char **buf, size_t *len) {
    int pfd[2] = { -1, -1 };
    char *argv[20];
    int k = 0;
    argv[k++] = "curl"; argv[k++] = "-fsSL";
    argv[k++] = "--max-time"; argv[k++] = "25";
    argv[k++] = "--connect-timeout"; argv[k++] = "8";
    argv[k++] = "--max-filesize"; argv[k++] = "8000000";
    argv[k++] = "-A"; argv[k++] = "ngSid (+https://github.com/DarkVamp76/ngsid)";
    if (outfile) { argv[k++] = "-o"; argv[k++] = (char *)outfile; }
    argv[k++] = "--"; argv[k++] = (char *)url; argv[k] = NULL;

    if (!outfile && pipe(pfd)) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        if (!outfile) { close(pfd[0]); close(pfd[1]); }
        return -1;
    }
    if (pid == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 0); dup2(dn, 2); }
        if (!outfile) { dup2(pfd[1], 1); close(pfd[0]); close(pfd[1]); }
        execvp("curl", argv);
        _exit(127);
    }
    int rc = 0;
    if (!outfile) {
        close(pfd[1]);
        size_t cap = 65536, n = 0;
        char *b = (char *)malloc(cap);
        for (;;) {
            if (n + 4096 > cap) {
                if (cap >= MAX_BODY) { rc = -1; break; }
                cap *= 2;
                b = (char *)realloc(b, cap);
            }
            ssize_t r = read(pfd[0], b + n, cap - n);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            n += (size_t)r;
        }
        close(pfd[0]);
        *buf = b;
        *len = n;
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(st) && WEXITSTATUS(st) == 127) { if (!outfile) { free(*buf); *buf = NULL; } return HVSC_ERR_NOCURL; }
    if (rc || !WIFEXITED(st) || WEXITSTATUS(st) != 0) { if (!outfile) { free(*buf); *buf = NULL; } return -1; }
    return 0;
}
#endif

#ifdef __EMSCRIPTEN__
/* Browser: no fork/curl. Requests go to the same-origin PHP proxy (hvsc.php). The answer is written into the
 * in-memory file system, from where the normal C code reads it.
 * hvsc_web_prefetch starts an asynchronous request; web_get then takes its answer from Module.ngPre without
 * waiting. Without a prefetch it falls back to a synchronous request (that blocks the page and the sound). */
static void web_js_init(void) {
    EM_ASM({
        if (Module.ngPre) return;
        Module.ngPre = {};
        Module.ngStr = function (p) { var r = ''; for (var c; (c = HEAPU8[p++]);) r += String.fromCharCode(c); return r; };
        Module.ngUrl = function (kind, path) { return (window.NGWEB_HVSC_URL || 'hvsc.php') + '?' + kind + '=' + encodeURIComponent(path); };
    });
}

void hvsc_web_prefetch(const char *kind, const char *path) {
    char enc[1100];
    url_encode(path, enc, sizeof enc);
    web_js_init();
    EM_ASM({
        var kind = Module.ngStr($0);
        var path = decodeURIComponent(Module.ngStr($1));
        var key = kind + '|' + path;
        if (Module.ngPre[key]) return;
        var e = {}; e.done = false; e.data = null;
        Module.ngPre[key] = e;
        try {
            var x = new XMLHttpRequest();
            x.open('GET', Module.ngUrl(kind, path), true);
            x.responseType = 'arraybuffer';
            x.onload = function () { if (x.status === 200 && x.response) e.data = new Uint8Array(x.response); e.done = true; };
            x.onerror = x.onabort = x.ontimeout = function () { e.done = true; };
            x.send(null);
        } catch (err) { e.done = true; }
    }, kind, enc);
}

int hvsc_web_ready(const char *kind, const char *path) {
    char enc[1100];
    url_encode(path, enc, sizeof enc);
    web_js_init();
    return EM_ASM_INT({
        var e = Module.ngPre[Module.ngStr($0) + '|' + decodeURIComponent(Module.ngStr($1))];
        return !e || e.done ? 1 : 0;
    }, kind, enc);
}

static int web_get(const char *kind, const char *path, const char *outfile) {
    char enc[1100];
    url_encode(path, enc, sizeof enc);
    web_js_init();
    /* note: no top-level commas in the JS body (the C preprocessor would split the macro arguments there) */
    return EM_ASM_INT({
        try {
            var kind = Module.ngStr($0);
            var path = decodeURIComponent(Module.ngStr($1));
            var out = decodeURIComponent(escape(Module.ngStr($2)));
            var key = kind + '|' + path;
            var e = Module.ngPre[key];
            var b = null;
            if (e && e.done) {
                delete Module.ngPre[key];
                if (!e.data) return -1;
                b = e.data;
            } else {
                var x = new XMLHttpRequest();
                x.open('GET', Module.ngUrl(kind, path), false);
                x.overrideMimeType('text/plain; charset=x-user-defined');
                x.send(null);
                if (x.status !== 200) return -1;
                var s = x.responseText;
                b = new Uint8Array(s.length);
                for (var i = 0; i < s.length; i++) b[i] = s.charCodeAt(i) & 255;
            }
            var d = out.substring(0, out.lastIndexOf('/'));
            if (d) FS.mkdirTree(d);
            FS.writeFile(out, b);
            return b.length;
        } catch (err) { return -1; }
    }, kind, enc, outfile);
}
#endif

/* ---------------------------------------------------------------- listing */

static int cmp_entry(const void *a, const void *b) {
    const hvsc_entry *x = (const hvsc_entry *)a, *y = (const hvsc_entry *)b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcasecmp(x->name, y->name);
}

int hvsc_parse_listing(const char *html, size_t len, hvsc_entry **out, int *n) {
    hvsc_entry *e = NULL;
    int cnt = 0, cap = 0;
    const char *p = html, *end = html + len;
    static const char key[] = "<a href=\"";
    while (p < end) {
        const char *a = NULL;
        for (const char *q = p; q + sizeof key - 1 < end; q++)
            if (!strncasecmp(q, key, sizeof key - 1)) { a = q + sizeof key - 1; break; }
        if (!a) break;
        const char *z = memchr(a, '"', (size_t)(end - a));
        if (!z) break;
        p = z + 1;
        size_t hl = (size_t)(z - a);
        if (!hl || a[0] == '?' || a[0] == '/' || a[0] == '#' || memchr(a, ':', hl)) continue;
        char name[256];
        url_decode(a, hl, name, sizeof name);
        size_t nl = strlen(name);
        int dir = nl && name[nl - 1] == '/';
        if (dir) name[--nl] = 0;
        if (!nl || name[0] == '.' || strchr(name, '/')) continue;
        if (!dir && !(nl > 4 && !strcasecmp(name + nl - 4, ".sid"))) continue;
        if (cnt == cap) {
            cap = cap ? cap * 2 : 128;
            e = (hvsc_entry *)realloc(e, (size_t)cap * sizeof *e);
        }
        snprintf(e[cnt].name, sizeof e[cnt].name, "%s", name);
        e[cnt].dir = dir;
        cnt++;
    }
    if (cnt) qsort(e, (size_t)cnt, sizeof *e, cmp_entry);
    *out = e;
    *n = cnt;
    return 0;
}

int hvsc_http_get(const char *url, char **buf, size_t *len) {
    *buf = NULL; *len = 0;
#ifdef __EMSCRIPTEN__
    (void)url;
    return -1;
#endif
    return run_curl(url, NULL, buf, len);
}

int hvsc_list(const char *folder, hvsc_entry **out, int *n) {
    if (!safe_path(folder)) return -1;
#ifdef __EMSCRIPTEN__
    {
        const char *tmp = "/tmp/ngsid-hvsc-list.html";
        if (web_get("list", folder, tmp) < 0) return -1;
        FILE *f = fopen(tmp, "rb");
        if (!f) return -1;
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 0 || (size_t)sz > MAX_BODY) { fclose(f); return -1; }
        char *buf = (char *)malloc((size_t)sz);
        size_t got = buf ? fread(buf, 1, (size_t)sz, f) : 0;
        fclose(f);
        unlink(tmp);
        if (!buf || got != (size_t)sz) { free(buf); return -1; }
        int rc = hvsc_parse_listing(buf, got, out, n);
        free(buf);
        return rc;
    }
#endif
    char enc[1024];
    url_encode(folder, enc, sizeof enc);
    int rc = -1;
    for (int i = 0; mirror_base(i); i++) {
        char url[1400];
        snprintf(url, sizeof url, "%s%s", mirror_base(i), enc);
        char *buf = NULL;
        size_t len = 0;
        rc = run_curl(url, NULL, &buf, &len);
        if (rc == HVSC_ERR_NOCURL) return rc;
        if (rc == 0) {
            rc = hvsc_parse_listing(buf, len, out, n);
            free(buf);
            return rc;
        }
    }
    return -1;
}


int hvsc_resolve_id(int id, char *path, size_t cap) {
#ifdef __EMSCRIPTEN__
    char num[16];
    snprintf(num, sizeof num, "%d", id);
    const char *tmp = "/tmp/ngsid-hvsc-id.txt";
    if (id <= 0 || web_get("id", num, tmp) < 0) return -1;
    FILE *f = fopen(tmp, "rb");
    if (!f) return -1;
    size_t n = fread(path, 1, cap - 1, f);
    fclose(f);
    unlink(tmp);
    path[n] = 0;
    while (n && (path[n - 1] == '\n' || path[n - 1] == '\r' || path[n - 1] == ' ')) path[--n] = 0;
    return (n && safe_path(path)) ? 0 : -1;
#else
    (void)id; (void)path; (void)cap;
    return -1;
#endif
}

/* ---------------------------------------------------------------- download */

int hvsc_fetch(const char *file, char *cache_path, size_t cap) {
    if (!safe_path(file) || !*file) return -1;
    const char *xdg = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    char base[512];
    if (xdg && *xdg) snprintf(base, sizeof base, "%s/ngsid/hvsc", xdg);
    else if (home && *home) snprintf(base, sizeof base, "%s/.cache/ngsid/hvsc", home);
    else snprintf(base, sizeof base, "/tmp/ngsid-cache/hvsc");
    if ((size_t)snprintf(cache_path, cap, "%s/%s", base, file) >= cap) return -1;
    struct stat st;
    if (!stat(cache_path, &st) && st.st_size > 0) return 0;
#ifdef __EMSCRIPTEN__
    return web_get("file", file, cache_path) > 0 ? 0 : -1;
#endif
    char dirs[1100];
    snprintf(dirs, sizeof dirs, "%s", cache_path);
    if (mkdir_p(dirs)) return -1;
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.part", cache_path);
    char enc[1024];
    url_encode(file, enc, sizeof enc);
    int rc = -1;
    for (int i = 0; mirror_base(i); i++) {
        char url[1400];
        snprintf(url, sizeof url, "%s%s", mirror_base(i), enc);
        rc = run_curl(url, tmp, NULL, NULL);
        if (rc == HVSC_ERR_NOCURL) return rc;
        if (rc == 0) break;
    }
    if (rc == 0 && (stat(tmp, &st) || st.st_size <= 0 || rename(tmp, cache_path))) rc = -1;
    if (rc) unlink(tmp);
    return rc;
}

/* ---------------------------------------------------------------- song lengths */

/* MD5 (RFC 1321) */
static const uint32_t MD5_K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
static const uint8_t MD5_R[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };
static void md5_block(uint32_t h[4], const uint8_t *p) {
    uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] | (uint32_t)p[i * 4 + 1] << 8 | (uint32_t)p[i * 4 + 2] << 16 | (uint32_t)p[i * 4 + 3] << 24;
    for (int i = 0; i < 64; i++) {
        uint32_t f; int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        uint32_t t = d; d = c; c = b;
        uint32_t x = a + f + MD5_K[i] + w[g];
        b = b + ((x << MD5_R[i]) | (x >> (32 - MD5_R[i])));
        a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
}
void hvsc_md5(const void *data, size_t n, unsigned char out[16]) {
    uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    const uint8_t *p = (const uint8_t *)data;
    size_t i = 0;
    for (; i + 64 <= n; i += 64) md5_block(h, p + i);
    uint8_t last[128] = { 0 };
    size_t r = n - i;
    if (r) memcpy(last, p + i, r);
    last[r] = 0x80;
    size_t tot = r + 1 + 8 <= 64 ? 64 : 128;
    uint64_t bits = (uint64_t)n * 8;
    for (int k = 0; k < 8; k++) last[tot - 8 + k] = (uint8_t)(bits >> (8 * k));
    md5_block(h, last);
    if (tot == 128) md5_block(h, last + 64);
    for (int k = 0; k < 16; k++) out[k] = (unsigned char)(h[k >> 2] >> (8 * (k & 3)));
}

int hvsc_songlen_ms(const char *line, int song) {
    if (!line || song < 1) return 0;
    const char *p = line;
    for (int k = 1; ; k++) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\r' || *p == '\n') return 0;
        if (k == song) {
            int m = 0, s = 0, ms = 0, dig = 0;
            while (*p >= '0' && *p <= '9') m = m * 10 + (*p++ - '0');
            if (*p != ':') return 0;
            p++;
            while (*p >= '0' && *p <= '9') s = s * 10 + (*p++ - '0');
            if (*p == '.') { p++; while (*p >= '0' && *p <= '9' && dig < 3) { ms = ms * 10 + (*p++ - '0'); dig++; } while (dig && dig < 3) { ms *= 10; dig++; } }
            return m * 60000 + s * 1000 + ms;
        }
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    }
}

static int hexn(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

#ifdef __EMSCRIPTEN__
int hvsc_songlen_state(void) { return 1; }
int hvsc_random_musician(char *rel, size_t cap) { (void)rel; (void)cap; return 0; }
void hvsc_songlen_start(void) {}
int hvsc_songlen(const unsigned char md5[16], char *out, size_t cap) {
    char hex[33], tmp[] = "/tmp/ngsid-hvsc-len.txt";
    for (int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", md5[i]);
    out[0] = 0;
    int n = web_get("len", hex, tmp);
    if (n < 0) { unlink(tmp); return 0; }
    FILE *f = fopen(tmp, "rb");
    if (!f) return 0;
    size_t k = fread(out, 1, cap - 1, f);
    fclose(f);
    unlink(tmp);
    out[k] = 0;
    while (k && (out[k - 1] == '\n' || out[k - 1] == '\r' || out[k - 1] == ' ')) out[--k] = 0;
    return k ? 1 : 0;
}
#else
#include <pthread.h>
typedef struct { unsigned char md5[16]; uint32_t off; } sl_rec;
static char *sl_text;                    /* the file, kept: the records point into it */
static size_t sl_len;                    /* its length */
static sl_rec *sl_recs;
static size_t sl_n;
static volatile int sl_ready;            /* set once, after the table is complete */
static volatile int sl_failed;           /* the last download failed; the thread tries again */
int hvsc_songlen_state(void) { return sl_ready ? 1 : sl_failed ? -1 : 0; }

static int cmp_rec(const void *a, const void *b) { return memcmp(((const sl_rec *)a)->md5, ((const sl_rec *)b)->md5, 16); }

static int sl_parse(char *t, size_t n) {
    size_t cap = 0, cnt = 0;
    sl_rec *r = NULL;
    for (size_t i = 0; i < n;) {
        size_t e = i;
        while (e < n && t[e] != '\n') e++;
        if (e - i > 33 && t[i + 32] == '=') {
            sl_rec x;
            int ok = 1;
            for (int k = 0; k < 16 && ok; k++) {
                int h = hexn(t[i + 2 * k]), l = hexn(t[i + 2 * k + 1]);
                if (h < 0 || l < 0) ok = 0; else x.md5[k] = (unsigned char)(h << 4 | l);
            }
            if (ok) {
                if (cnt == cap) { cap = cap ? cap * 2 : 65536; sl_rec *nr = (sl_rec *)realloc(r, cap * sizeof *r); if (!nr) { free(r); return -1; } r = nr; }
                x.off = (uint32_t)(i + 33);
                r[cnt++] = x;
            }
        }
        if (e < n) t[e] = 0;             /* each line ends in a NUL: the lengths can be read as a string */
        i = e + 1;
    }
    if (!cnt) { free(r); return -1; }
    qsort(r, cnt, sizeof *r, cmp_rec);
    sl_recs = r; sl_n = cnt;
    return 0;
}

static void *sl_thread(void *ud) {
    (void)ud;
    const char *xdg = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    char path[600], old[620];
    if (xdg && *xdg) snprintf(path, sizeof path, "%s/ngsid/hvsc/DOCUMENTS/Songlengths.md5", xdg);
    else if (home && *home) snprintf(path, sizeof path, "%s/.cache/ngsid/hvsc/DOCUMENTS/Songlengths.md5", home);
    else snprintf(path, sizeof path, "/tmp/ngsid-cache/hvsc/DOCUMENTS/Songlengths.md5");
    snprintf(old, sizeof old, "%s.old", path);
    struct stat st;
    int have = !stat(path, &st) && st.st_size > 0;
    if (have && time(NULL) - st.st_mtime > 30L * 86400) {       /* HVSC is updated a few times a year: fetch it again after a month */
        remove(old);                                           /* (Windows: rename does not replace a left-over .old) */
        rename(path, old);
        char got[700];
        if (hvsc_fetch("DOCUMENTS/Songlengths.md5", got, sizeof got)) rename(old, path);     /* offline: keep the old one */
        else unlink(old);
    } else if (!have) {                                        /* no network yet (woken by CarPlay, in a tunnel ...): try again, with growing pauses */
        char got[700];
        for (int wait = 30; hvsc_fetch("DOCUMENTS/Songlengths.md5", got, sizeof got); wait = wait < 600 ? wait * 2 : 600) {
            sl_failed = 1;
            sleep((unsigned)wait);
        }
        sl_failed = 0;
    }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *t = n > 0 && n < (64L << 20) ? (char *)malloc((size_t)n + 1) : NULL;
    if (!t || fread(t, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(t); return NULL; }
    fclose(f);
    t[n] = 0;
    if (sl_parse(t, (size_t)n)) { free(t); return NULL; }
    sl_text = t; sl_len = (size_t)n;
    __sync_synchronize();
    sl_ready = 1;
    return NULL;
}

void hvsc_songlen_start(void) {
    static int started;
    if (started) return;
    started = 1;
    pthread_t th;
    if (!pthread_create(&th, NULL, sl_thread, NULL)) pthread_detach(th);
}

int hvsc_random_musician(char *rel, size_t cap) {
    if (!sl_ready || !sl_len) return -1;
    __sync_synchronize();
    static unsigned long long s;
    if (!s) s = ((unsigned long long)time(NULL) * 6364136223846793005ULL) ^ (unsigned long long)clock() ^ 0x9E3779B97F4A7C15ULL;
    for (int tries = 0; tries < 4; tries++) {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        size_t o = (size_t)(s % sl_len);
        while (o < sl_len && sl_text[o]) o++;               /* the end of this line (every line ends in a NUL) */
        o++;
        for (int k = 0; k < 600 && o < sl_len; k++) {       /* the next comment line "; /MUSICIANS/....sid" */
            const char *l = sl_text + o;
            size_t ll = strlen(l), e = ll;
            while (e && (l[e - 1] == '\r' || l[e - 1] == ' ')) e--;
            if (e > 17 && !strncmp(l, "; /MUSICIANS/", 13) && !strncmp(l + e - 4, ".sid", 4)) { snprintf(rel, cap, "%.*s", (int)(e - 3), l + 3); return 1; }
            o += ll + 1;
        }
    }
    return 0;
}

int hvsc_songlen(const unsigned char md5[16], char *out, size_t cap) {
    out[0] = 0;
    if (!sl_ready) return -1;
    __sync_synchronize();
    sl_rec key;
    memcpy(key.md5, md5, 16);
    const sl_rec *r = (const sl_rec *)bsearch(&key, sl_recs, sl_n, sizeof *sl_recs, cmp_rec);
    if (!r) return 0;
    snprintf(out, cap, "%s", sl_text + r->off);
    size_t k = strlen(out);
    while (k && (out[k - 1] == '\r' || out[k - 1] == ' ')) out[--k] = 0;
    return 1;
}
#endif
