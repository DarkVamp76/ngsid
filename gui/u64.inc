/* C64 Ultimate: plays the tune on the real machine through its REST API (http://<host>/v1/runners:sidplay, machine:pause / resume / reset).
 * ngSid keeps running its own engine, muted, so the notes, effects, spectrum and the 3D C64 stay in step with what the hardware plays.
 * The host comes from NGSID_C64U or the first line of c64u.txt in the config folder (next to favorites.txt). No password: the device
 * has none unless one is set (then it would be the X-Password header, not supported yet). Desktop only (Linux, macOS, Windows).
 *
 * Which chip plays: the machine has four SID devices (UltiSID 1 and 2, SID socket 1 and 2). Per SID of the tune: a socket whose chip
 * is the model the tune asks for, else an UltiSID (also for "any model"). A third SID takes the socket that fits best. The others are
 * unmapped and muted in the mixer. All of that is changed through /v1/configs (the running configuration only: it is never written
 * to the flash), and the values found before are written back when the output is switched off or ngSid quits. */
#if defined(_WIN32)
#define U64_OK 1
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET u64_fd;
#define U64_BADFD INVALID_SOCKET
#define u64_closesock closesocket
#define U64_SEND(fd, p, n) send((fd), (p), (int)(n), 0)
#define U64_RECV(fd, p, n) recv((fd), (p), (int)(n), 0)
static void u64_net_init(void) { static int done; if (!done) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); done = 1; } }
#elif !defined(__EMSCRIPTEN__) && !(defined(__APPLE__) && (TARGET_OS_IPHONE || TARGET_OS_TV))
#define U64_OK 1
#include <sys/socket.h>
#include <netdb.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
typedef int u64_fd;
#define U64_BADFD (-1)
#define u64_closesock close
#define U64_SEND(fd, p, n) send((fd), (p), (n), MSG_NOSIGNAL)
#define U64_RECV(fd, p, n) recv((fd), (p), (n), 0)
static void u64_net_init(void) {}
#else
#define U64_OK 0
#endif

static char u64_host[128];                 /* empty: not configured */
static int u64_on;                         /* 1: the tune is sent to the C64 Ultimate and the local sound is muted */
static volatile int u64_err;               /* a request failed: the UI shows it once */
static volatile int u64_lead_ms = -470;     /* measured with the microphone test (NGSID_TEST_MIC): the real machine sounds about 470 ms after the picture would start, so the display waits this long (negative = later, positive = earlier; keys , and . change it, c64u.txt line 2) */
static volatile int u64_lead_rsid = -330;  /* RSID tunes are started as programs and sound later still: this is added to the lead (measured with the microphone test) */
static volatile int u64_hold;              /* 1 from handing a tune over until the machine has answered: the local engine waits, so the display starts with the hardware */
static volatile int u64_stat;              /* the options menu: 0 unknown, 1 asking, 2 answered, 3 not reachable */
static char u64_stat_txt[96];              /* "C64 Ultimate, firmware 1.2.1" */
static volatile int u64_find;              /* the search of the network: 0 idle, 1 searching, 2 found (u64_found), 3 nothing found */
static char u64_found[64];
static char u64_cfgdir[900];               /* where c64u.txt lives ("" = not known) */
static char u64_route[96];                 /* where the tune plays, for the info page ("" = not known yet); guarded by u64_mx */

#if U64_OK
static SDL_mutex *u64_mx;                  /* the pending job and u64_route */
static SDL_mutex *u64_io;                  /* one conversation with the machine at a time */
static SDL_sem *u64_sem;
static int u64_started;
typedef struct { uint8_t *buf; size_t len; int song, n; int model[3]; unsigned addr[3]; } u64_job;
static u64_job u64_pend; static int u64_have;                                  /* the pending tune (the latest wins) */
static int u64_stop, u64_want_pause, u64_sent_pause;
static char u64_vol_pend[16];                      /* the master volume to send ("" = nothing); the slider of ngSid works on 'Vol Master' of the machine */
static char u64_master_saved[16]; static int u64_master_touched; static float u64_vol_seen = -1;

/* a connection to host:80, with a time limit for the connect (a search has to give up on dead addresses quickly) */
#ifdef _WIN32
typedef int u64_slen;
#else
typedef socklen_t u64_slen;
#endif
static u64_fd u64_connect(const char *host, int ms) {
    u64_net_init();
    struct addrinfo hints, *ai = NULL;
    memset(&hints, 0, sizeof hints); hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, "80", &hints, &ai) || !ai) return U64_BADFD;
    u64_fd fd = socket(ai->ai_family, ai->ai_socktype, 0);
    if (fd == U64_BADFD) { freeaddrinfo(ai); return U64_BADFD; }
#ifdef _WIN32
    u_long nb = 1; ioctlsocket(fd, FIONBIO, &nb);
#else
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
#endif
    int ok = connect(fd, ai->ai_addr, (int)ai->ai_addrlen) == 0;
    if (!ok) {                                                                        /* in progress: wait for it, up to ms */
        fd_set w; FD_ZERO(&w); FD_SET(fd, &w);
        struct timeval tv; tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
        if (select((int)fd + 1, NULL, &w, NULL, &tv) > 0) { int err = 0; u64_slen l = sizeof err; getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&err, &l); ok = err == 0; }
    }
    freeaddrinfo(ai);
    if (!ok) { u64_closesock(fd); return U64_BADFD; }
#ifdef _WIN32
    nb = 0; ioctlsocket(fd, FIONBIO, &nb);
    DWORD tv2 = 6000;                                                                 /* milliseconds on Windows */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv2, sizeof tv2); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv2, sizeof tv2);
#else
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    struct timeval tv2 = { 6, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv2, sizeof tv2); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv2, sizeof tv2);
#endif
#ifdef SO_NOSIGPIPE
    { int one = 1; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); }
#endif
    return fd;
}

/* one request to host; with file the body is a multipart upload; json is sent as it is; body (if given) receives the text of the answer. 0 = answered 200 */
static int u64_http_h(const char *host, int conn_ms, const char *method, const char *path, const uint8_t *file, size_t flen, const char *json, char *body, size_t bcap) {
    u64_fd fd = u64_connect(host, conn_ms);
    if (fd == U64_BADFD) return -1;
    static const char bnd[] = "----ngsid-c64u";
    char pre[256] = "", post[64] = "", hd[512];
    size_t plen = 0, qlen = 0, jlen = json ? strlen(json) : 0;
    if (file) {
        plen = (size_t)snprintf(pre, sizeof pre, "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"tune.sid\"\r\nContent-Type: application/octet-stream\r\n\r\n", bnd);
        qlen = (size_t)snprintf(post, sizeof post, "\r\n--%s--\r\n", bnd);
    }
    int hl = snprintf(hd, sizeof hd, "%s %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n", method, path, host);
    if (file) hl += snprintf(hd + hl, sizeof hd - (size_t)hl, "Content-Type: multipart/form-data; boundary=%s\r\nContent-Length: %zu\r\n", bnd, plen + flen + qlen);
    else if (json) hl += snprintf(hd + hl, sizeof hd - (size_t)hl, "Content-Type: application/json\r\nContent-Length: %zu\r\n", jlen);
    else hl += snprintf(hd + hl, sizeof hd - (size_t)hl, "Content-Length: 0\r\n");
    hl += snprintf(hd + hl, sizeof hd - (size_t)hl, "\r\n");
    int ok = 1;
    #define SENDALL(p, n) do { const char *q_ = (const char *)(p); size_t r_ = (n); while (ok && r_) { long s_ = (long)U64_SEND(fd, q_, r_); if (s_ <= 0) ok = 0; else { q_ += s_; r_ -= (size_t)s_; } } } while (0)
    SENDALL(hd, (size_t)hl);
    if (file) { SENDALL(pre, plen); SENDALL(file, flen); SENDALL(post, qlen); }
    if (json) SENDALL(json, jlen);
    #undef SENDALL
    char first[256]; size_t got = 0; int status_ok = 0;
    if (ok) {
        char *dst = body ? body : first; size_t cap = body ? bcap - 1 : sizeof first - 1;
        long n;
        while (got < cap && (n = (long)U64_RECV(fd, dst + got, cap - got)) > 0) { got += (size_t)n; if (!body) break; }
        dst[got] = 0;
        status_ok = got > 0 && strstr(dst, " 200") && strstr(dst, " 200") < dst + 16;
        if (body && got) { char *b = strstr(dst, "\r\n\r\n"); if (b) memmove(dst, b + 4, strlen(b + 4) + 1); }      /* the text after the headers */
    }
    u64_closesock(fd);
    return status_ok ? 0 : -1;
}
#define u64_http(m, p, f, fl, j, b, bc) u64_http_h(u64_host, 6000, (m), (p), (f), (fl), (j), (b), (bc))

/* ---- the four SID devices */
enum { UD_U1, UD_U2, UD_S1, UD_S2, UD_N };
static const char *UD_ADDR[UD_N] = { "UltiSID 1 Address", "UltiSID 2 Address", "SID Socket 1 Address", "SID Socket 2 Address" };
static const char *UD_VOL[UD_N]  = { "Vol UltiSid 1", "Vol UltiSid 2", "Vol Socket 1", "Vol Socket 2" };
static const char *UD_PAN[UD_N]  = { "Pan UltiSID 1", "Pan UltiSID 2", "Pan Socket 1", "Pan Socket 2" };
static const char *UD_NAME[UD_N] = { "UltiSID 1", "UltiSID 2", "Socket 1", "Socket 2" };
typedef struct { char addr[16], vol[16], pan[24]; } u64_dev_cfg;
static u64_dev_cfg u64_saved[UD_N]; static int u64_saved_ok;
static int u64_sock_model[2], u64_sock_on[2], u64_probed;                       /* socket chips: 1 = 6581, 2 = 8580, 0 = none / unknown */

/* "Key" : "value" (or a bare value) out of the machine's JSON; 0 = found */
static int u64_json(const char *body, const char *key, char *out, size_t cap) {
    char k[96]; snprintf(k, sizeof k, "\"%s\"", key);
    const char *p = strstr(body, k);
    if (!p) return -1;
    p += strlen(k);
    while (*p == ' ' || *p == ':') p++;
    size_t i = 0;
    if (*p == '"') { p++; while (*p && *p != '"' && i + 1 < cap) out[i++] = *p++; }
    else while (*p && *p != ',' && *p != '}' && *p != ' ' && *p != '\n' && i + 1 < cap) out[i++] = *p++;
    out[i] = 0;
    return 0;
}
/* what the sockets hold and the current setting of every item that is changed (to put it back at the end) */
static int u64_probe(void) {
    char body[3072], v[48];
    if (u64_http("GET", "/v1/configs/SID%20Sockets%20Configuration", NULL, 0, NULL, body, sizeof body)) return -1;
    for (int s = 0; s < 2; s++) {
        char k[48]; snprintf(k, sizeof k, "SID Socket %d", s + 1);
        u64_sock_on[s] = !u64_json(body, k, v, sizeof v) && !strcmp(v, "Enabled");
        snprintf(k, sizeof k, "SID Detected Socket %d", s + 1);
        u64_sock_model[s] = !u64_json(body, k, v, sizeof v) ? (strstr(v, "6581") ? 1 : strstr(v, "8580") ? 2 : 0) : 0;
    }
    if (!u64_saved_ok) {
        char mix[3072], adr[3072];
        if (u64_http("GET", "/v1/configs/Audio%20Mixer", NULL, 0, NULL, mix, sizeof mix) || u64_http("GET", "/v1/configs/SID%20Addressing", NULL, 0, NULL, adr, sizeof adr)) return -1;
        for (int d = 0; d < UD_N; d++) {
            if (u64_json(adr, UD_ADDR[d], u64_saved[d].addr, sizeof u64_saved[d].addr) || u64_json(mix, UD_VOL[d], u64_saved[d].vol, sizeof u64_saved[d].vol) ||
                u64_json(mix, UD_PAN[d], u64_saved[d].pan, sizeof u64_saved[d].pan)) return -1;
        }
        if (u64_json(mix, "Vol Master", u64_master_saved, sizeof u64_master_saved)) snprintf(u64_master_saved, sizeof u64_master_saved, " 0 dB");
        u64_saved_ok = 1;
    }
    u64_probed = 1;
    return 0;
}
static int u64_apply(const char *const addr[UD_N], const char *const vol[UD_N], const char *const pan[UD_N]) {
    char js[1800]; int n = snprintf(js, sizeof js, "{\"SID Addressing\":{");
    for (int d = 0; d < UD_N; d++) n += snprintf(js + n, sizeof js - (size_t)n, "%s\"%s\":\"%s\"", d ? "," : "", UD_ADDR[d], addr[d]);
    n += snprintf(js + n, sizeof js - (size_t)n, "},\"Audio Mixer\":{");
    for (int d = 0; d < UD_N; d++) n += snprintf(js + n, sizeof js - (size_t)n, "%s\"%s\":\"%s\",\"%s\":\"%s\"", d ? "," : "", UD_VOL[d], vol[d], UD_PAN[d], pan[d]);
    snprintf(js + n, sizeof js - (size_t)n, "}}");
    return u64_http("POST", "/v1/configs", NULL, 0, js, NULL, 0);
}
static int u64_set_master(const char *v) {
    char js[96]; snprintf(js, sizeof js, "{\"Audio Mixer\":{\"Vol Master\":\"%s\"}}", v);
    return u64_http("POST", "/v1/configs", NULL, 0, js, NULL, 0);
}
static int u64_restore(void) {
    if (!u64_saved_ok) return 0;
    if (u64_master_touched && !u64_set_master(u64_master_saved)) u64_master_touched = 0;
    const char *a[UD_N], *v[UD_N], *p[UD_N];
    for (int d = 0; d < UD_N; d++) { a[d] = u64_saved[d].addr; v[d] = u64_saved[d].vol; p[d] = u64_saved[d].pan; }
    int rc = u64_apply(a, v, p);
    if (!rc) { u64_saved_ok = 0; u64_probed = 0; }                                   /* the next switch-on reads the machine again */
    return rc;
}

/* which device plays which SID of the tune. dev[i] = UD_*, -1 = none. */
static void u64_assign(const u64_job *j, int dev[3]) {
    int freed[UD_N] = { 1, 1, u64_sock_on[0] && u64_sock_model[0], u64_sock_on[1] && u64_sock_model[1] };   /* a socket is usable if enabled and a chip is in it */
    for (int i = 0; i < 3; i++) dev[i] = -1;
    for (int i = 0; i < j->n; i++)                                                  /* a socket with the chip the tune asks for */
        if (j->model[i] == 1 || j->model[i] == 2)
            for (int s = 0; s < 2; s++) if (freed[UD_S1 + s] && u64_sock_model[s] == j->model[i]) { dev[i] = UD_S1 + s; freed[UD_S1 + s] = 0; break; }
    for (int i = 0; i < j->n; i++) {                                                /* the rest: UltiSID 1, then 2 */
        if (dev[i] >= 0) continue;
        for (int d = UD_U1; d <= UD_U2; d++) if (freed[d]) { dev[i] = d; freed[d] = 0; break; }
    }
    for (int i = 0; i < j->n; i++) {                                                /* a third SID: the socket that fits best (the one with its model, else any) */
        if (dev[i] >= 0) continue;
        for (int s = 0; s < 2 && dev[i] < 0; s++) if (freed[UD_S1 + s] && u64_sock_model[s] == j->model[i]) { dev[i] = UD_S1 + s; freed[UD_S1 + s] = 0; }
        for (int s = 0; s < 2 && dev[i] < 0; s++) if (freed[UD_S1 + s]) { dev[i] = UD_S1 + s; freed[UD_S1 + s] = 0; }
    }
}
static void u64_route_text(const u64_job *j, const int dev[3]) {
    char t[96] = ""; size_t n = 0;
    for (int i = 0; i < j->n; i++) {
        if (dev[i] < 0) continue;
        char one[40];
        if (dev[i] >= UD_S1) snprintf(one, sizeof one, "SOCKET %d (%s)", dev[i] - UD_S1 + 1, u64_sock_model[dev[i] - UD_S1] == 1 ? "6581" : "8580");
        else snprintf(one, sizeof one, "ULTISID %d", dev[i] + 1);
        n += (size_t)snprintf(t + n, sizeof t - n, "%s%s", n ? " + " : "", one);
    }
    SDL_LockMutex(u64_mx); snprintf(u64_route, sizeof u64_route, "%s", t); SDL_UnlockMutex(u64_mx);
}
static int u64_route_tune(const u64_job *j) {                                       /* put the devices in place for this tune */
    if (!u64_probed && u64_probe()) return -1;
    int dev[3]; u64_assign(j, dev);
    const char *addr[UD_N], *vol[UD_N], *pan[UD_N]; char ab[3][16];
    for (int d = 0; d < UD_N; d++) { addr[d] = "Unmapped"; vol[d] = "OFF"; pan[d] = u64_saved[d].pan; }
    for (int i = 0; i < j->n; i++) {
        if (dev[i] < 0) continue;
        snprintf(ab[i], sizeof ab[i], "$%04X", i == 0 ? 0xD400u : j->addr[i]);
        addr[dev[i]] = ab[i]; vol[dev[i]] = " 0 dB";
        pan[dev[i]] = j->n == 1 ? "Center" : (i == 0 ? "Left 3" : i == 1 ? "Right 3" : "Center");
    }
    int rc = u64_apply(addr, vol, pan);
    if (!rc) u64_route_text(j, dev);
    return rc;
}

static int u64_worker(void *arg) {
    (void)arg;
    for (;;) {
        SDL_SemWait(u64_sem);
        SDL_LockMutex(u64_mx);
        u64_job j = u64_pend; int have = u64_have, stop = u64_stop, wp = u64_want_pause;
        u64_have = 0; u64_stop = 0; u64_pend.buf = NULL;
        SDL_UnlockMutex(u64_mx);
        SDL_LockMutex(u64_io);
        int bad = 0;
        if (stop) {
            bad |= u64_http("PUT", "/v1/machine:reset", NULL, 0, NULL, NULL, 0); u64_sent_pause = 0;
            bad |= u64_restore();
            SDL_LockMutex(u64_mx); u64_route[0] = 0; SDL_UnlockMutex(u64_mx);
        }
        if (have) {
            char path[96]; snprintf(path, sizeof path, "/v1/runners:sidplay?songnr=%d", j.song);
            if (u64_route_tune(&j)) bad = 1;
            else bad |= u64_http("POST", path, j.buf, j.len, NULL, NULL, 0);
            free(j.buf);
            u64_hold = 0;                                                 /* the machine plays: the engine starts now */
            u64_sent_pause = 0;                                           /* a new tune starts running */
        }
        if (!stop && wp != u64_sent_pause) { bad |= u64_http("PUT", wp ? "/v1/machine:pause" : "/v1/machine:resume", NULL, 0, NULL, NULL, 0); if (!bad) u64_sent_pause = wp; }
        if (!stop && u64_vol_pend[0]) {
            char v[16]; SDL_LockMutex(u64_mx); snprintf(v, sizeof v, "%s", u64_vol_pend); u64_vol_pend[0] = 0; SDL_UnlockMutex(u64_mx);
            if (!u64_probed && !u64_saved_ok) u64_probe();                           /* the old value first, so that it can be put back */
            if (u64_set_master(v)) bad = 1; else u64_master_touched = 1;
        }
        SDL_UnlockMutex(u64_io);
        if (bad) u64_err = 1;
        SDL_LockMutex(u64_mx); int more = u64_have; SDL_UnlockMutex(u64_mx);
        if (!more) u64_hold = 0;                                         /* whatever happened, never leave the engine waiting */
    }
    return 0;
}

/* ---- the options menu: is the machine there, and where is it? */
static int u64_info(const char *host, int conn_ms, char *txt, size_t cap) {          /* 0 = a C64 Ultimate answered */
    char body[1100], prod[48] = "", fw[32] = "";
    if (u64_http_h(host, conn_ms, "GET", "/v1/info", NULL, 0, NULL, body, sizeof body)) return -1;
    if (u64_json(body, "product", prod, sizeof prod) || !strstr(prod, "Ultimate")) return -1;
    if (u64_json(body, "firmware_version", fw, sizeof fw)) fw[0] = 0;
    snprintf(txt, cap, "%s, firmware %s", prod, fw[0] ? fw : "?");
    return 0;
}
static int u64_stat_thread(void *arg) {
    char *host = (char *)arg, txt[96] = "";
    int rc = u64_info(host, 2500, txt, sizeof txt);
    if (!strcmp(host, u64_host)) { snprintf(u64_stat_txt, sizeof u64_stat_txt, "%s", rc ? "" : txt); u64_stat = rc ? 3 : 2; }     /* only if the address is still the one asked */
    free(host);
    return 0;
}
static void u64_stat_start(void) {                                                    /* asks the machine at u64_host who it is */
    if (!u64_host[0]) { u64_stat = 0; return; }
    char *h = strdup(u64_host); if (!h) return;
    u64_stat = 1;
    SDL_Thread *t = SDL_CreateThread(u64_stat_thread, "c64u-stat", h);
    if (t) SDL_DetachThread(t); else { free(h); u64_stat = 3; }
}
static SDL_atomic_t u64_scan_next, u64_scan_alive, u64_scan_hit;
static char u64_scan_base[48];
static int u64_scan_worker(void *arg) {
    (void)arg;
    for (;;) {
        if (SDL_AtomicGet(&u64_scan_hit)) break;
        int i = SDL_AtomicAdd(&u64_scan_next, 1);
        if (i > 254) break;
        char ip[64], txt[96]; snprintf(ip, sizeof ip, "%s%d", u64_scan_base, i);
        if (!u64_info(ip, 350, txt, sizeof txt) && SDL_AtomicCAS(&u64_scan_hit, 0, 1)) snprintf(u64_found, sizeof u64_found, "%s", ip);
    }
    if (SDL_AtomicAdd(&u64_scan_alive, -1) == 1) u64_find = SDL_AtomicGet(&u64_scan_hit) ? 2 : 3;     /* the last one to finish says how it went */
    return 0;
}
/* the first three numbers of this computer's address (a UDP "connect" sends nothing, it only asks the system which way a packet would go) */
static int u64_local_base(char *base, size_t cap) {
    u64_net_init();
    u64_fd fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == U64_BADFD) return -1;
    struct sockaddr_in a, me; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9); a.sin_addr.s_addr = inet_addr("192.0.2.1");
    u64_slen l = sizeof me;
    int bad = connect(fd, (struct sockaddr *)&a, sizeof a) || getsockname(fd, (struct sockaddr *)&me, &l);
    u64_closesock(fd);
    if (bad) return -1;
    const unsigned char *b = (const unsigned char *)&me.sin_addr;
    snprintf(base, cap, "%d.%d.%d.", b[0], b[1], b[2]);
    return 0;
}
static void u64_find_start(void) {                                                    /* looks for a C64 Ultimate in the network of this computer (the /24 around its address) */
    if (u64_find == 1) return;
    if (u64_local_base(u64_scan_base, sizeof u64_scan_base)) { u64_find = 3; return; }
    SDL_AtomicSet(&u64_scan_next, 1); SDL_AtomicSet(&u64_scan_hit, 0); u64_found[0] = 0;
    enum { N = 24 };
    SDL_AtomicSet(&u64_scan_alive, N + 1);                                           /* +1: this function itself, so that a quick finish cannot report before the last thread started */
    u64_find = 1;
    for (int i = 0; i < N; i++) {
        SDL_Thread *t = SDL_CreateThread(u64_scan_worker, "c64u-scan", NULL);
        if (t) SDL_DetachThread(t); else SDL_AtomicAdd(&u64_scan_alive, -1);
    }
    if (SDL_AtomicAdd(&u64_scan_alive, -1) == 1) u64_find = SDL_AtomicGet(&u64_scan_hit) ? 2 : 3;
}
static void u64_save_host(void) {                                                    /* c64u.txt next to favorites.txt (the folder has to exist) */
    if (!u64_cfgdir[0]) return;
    char p[1000]; snprintf(p, sizeof p, "%s/c64u.txt", u64_cfgdir);
    FILE *f = fopen(p, "w"); if (!f) return;
    fprintf(f, "%s\nlead=%d\nxfade=%d\nresidfilter=%d\n", u64_host, u64_lead_ms, g_xfade, g_resid_filter); fclose(f);
}
static void u64_start_worker(void) {
    if (u64_started) return;
    u64_mx = SDL_CreateMutex(); u64_io = SDL_CreateMutex(); u64_sem = SDL_CreateSemaphore(0);
    SDL_Thread *th = SDL_CreateThread(u64_worker, "c64u", NULL);
    if (th) { SDL_DetachThread(th); u64_started = 1; }
}
/* the tune (the whole SID file) and its subsong go to the machine; a newer one replaces one that has not been sent yet */
static void u64_play(const uint8_t *buf, size_t len, int song, const psid_info *pi) {
    if (!u64_on || !u64_started || !buf || !len || !pi) { u64_hold = 0; return; }
    uint8_t *cp = (uint8_t *)malloc(len); if (!cp) { u64_hold = 0; return; }
    memcpy(cp, buf, len);
    u64_job j; memset(&j, 0, sizeof j);
    j.buf = cp; j.len = len; j.song = song;
    j.n = 1 + (pi->sid2 ? 1 : 0) + (pi->sid3 ? 1 : 0);
    int m1 = pi->sid_model, m2 = (pi->flags >> 6) & 3, m3 = (pi->flags >> 8) & 3;
    j.model[0] = m1; j.model[1] = m2 ? m2 : m1; j.model[2] = m3 ? m3 : m1;      /* 0 = same as the first SID; 0 / 3 = any model */
    j.addr[1] = pi->sid2; j.addr[2] = pi->sid3;
    if (j.n == 2 && !pi->sid2) j.n = 1;
    SDL_LockMutex(u64_mx);
    free(u64_pend.buf); u64_pend = j; u64_have = 1; u64_hold = 1;
    SDL_UnlockMutex(u64_mx);
    SDL_SemPost(u64_sem);
}
/* the slider (0..1) on the machine's master volume: 0 = OFF, 1 = 0 dB, in between in dB steps the machine offers (-42 .. 0). Only after the slider has been moved. */
static void u64_volume_sync(float v) {
    if (!u64_on || !u64_started) return;
    if (u64_vol_seen < 0) { u64_vol_seen = v; return; }
    if (fabsf(v - u64_vol_seen) < 0.004f) return;
    u64_vol_seen = v;
    char s[16];
    if (v < 0.02f) snprintf(s, sizeof s, "OFF");
    else {
        float d = -42.0f * (1.0f - v);
        if (d > -17.5f) { int n = (int)lroundf(d); if (n == 0) snprintf(s, sizeof s, " 0 dB"); else snprintf(s, sizeof s, "%d dB", n); }
        else { static const int st[6] = { -18, -24, -27, -30, -36, -42 }; int b = 0; for (int i = 1; i < 6; i++) if (fabsf(d - (float)st[i]) < fabsf(d - (float)st[b])) b = i; snprintf(s, sizeof s, "%d dB", st[b]); }
    }
    SDL_LockMutex(u64_mx); snprintf(u64_vol_pend, sizeof u64_vol_pend, "%s", s); SDL_UnlockMutex(u64_mx);
    SDL_SemPost(u64_sem);
}
static void u64_pause_sync(int paused) {                                  /* called every frame: only a change is sent */
    if (!u64_on || !u64_started || paused == u64_want_pause) return;
    SDL_LockMutex(u64_mx); u64_want_pause = paused; SDL_UnlockMutex(u64_mx);
    SDL_SemPost(u64_sem);
}
static void u64_stop_now(void) {
    if (!u64_started) return;
    SDL_LockMutex(u64_mx); free(u64_pend.buf); u64_pend.buf = NULL; u64_have = 0; u64_stop = 1; u64_hold = 0; SDL_UnlockMutex(u64_mx);
    SDL_SemPost(u64_sem);
}
/* at quit: puts the machine's settings back before the process ends (the worker may be asleep, so this runs here) */
static void u64_finish(void) {
    if (!u64_on || !u64_started) return;
    u64_on = 0; u64_vol_seen = -1;
    SDL_LockMutex(u64_io);
    u64_http("PUT", "/v1/machine:reset", NULL, 0, NULL, NULL, 0);
    u64_restore();
    SDL_UnlockMutex(u64_io);
}
#else
static void u64_play(const uint8_t *buf, size_t len, int song, const psid_info *pi) { (void)buf; (void)len; (void)song; (void)pi; }
static void u64_pause_sync(int paused) { (void)paused; }
static void u64_volume_sync(float v) { (void)v; }
static void u64_stop_now(void) {}
static void u64_finish(void) {}
static void u64_stat_start(void) {}
static void u64_find_start(void) {}
static void u64_save_host(void) {}
#endif
static int u64_started_ok(void) {
#if U64_OK
    return u64_started;
#else
    return 0;
#endif
}
static void u64_route_get(char *out, size_t cap) {                          /* the place where the tune plays ("" = not known) */
    out[0] = 0;
#if U64_OK
    if (!u64_started) return;
    SDL_LockMutex(u64_mx); snprintf(out, cap, "%s", u64_route); SDL_UnlockMutex(u64_mx);
#endif
}

/* the address: NGSID_C64U, else the first line of c64u.txt next to favorites.txt */
static void u64_configure(const char *cfgdir) {
    if (cfgdir) snprintf(u64_cfgdir, sizeof u64_cfgdir, "%s", cfgdir);
    const char *e = getenv("NGSID_C64U");
    const char *le = getenv("NGSID_U64_LEAD"); if (le && *le) u64_lead_ms = atoi(le);
    if (e && *e) { snprintf(u64_host, sizeof u64_host, "%s", e); return; }
    if (!cfgdir) return;
    char p[1000]; snprintf(p, sizeof p, "%s/c64u.txt", cfgdir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char l[128] = "";
    if (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n \t")] = 0; snprintf(u64_host, sizeof u64_host, "%s", l); }
    if (fgets(l, sizeof l, f) && !strncmp(l, "lead=", 5) && !(le && *le)) { int v = atoi(l + 5); if (v >= -3000 && v <= 2000) u64_lead_ms = v; }
    while (fgets(l, sizeof l, f)) {
        if (!strncmp(l, "xfade=", 6)) g_xfade = atoi(l + 6) != 0;
        else if (!strncmp(l, "residfilter=", 12)) g_resid_filter = atoi(l + 12) != 0;
    }
    fclose(f);
}
