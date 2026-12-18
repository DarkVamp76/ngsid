/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Android glue of ngSid: what main.c and hvsc.c ask from the platform through the ios_* names (NG_IOS covers iOS and Android, see ngos.h).
 * The Java side is NgActivity.java / NgService.java (HTTP, the media notification, the system bar insets). */
#ifdef __ANDROID__
#include <jni.h>
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static jobject act_class_local(JNIEnv *env, jobject act, jclass *cls) { *cls = (*env)->GetObjectClass(env, act); return act; }

/* 0 = filled in (pixels), 1 = not known */
int ios_safe_insets(SDL_Window *win, float *l, float *t, float *r, float *b) {
    (void)win;
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv(); jobject act = (jobject)SDL_AndroidGetActivity(); int rc = 1;
    if (!env || !act) return 1;
    jclass cls; act_class_local(env, act, &cls);
    jmethodID m = (*env)->GetMethodID(env, cls, "getInsets", "()[I");
    if (m) {
        jintArray a = (jintArray)(*env)->CallObjectMethod(env, act, m);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        else if (a) { jint v[4]; (*env)->GetIntArrayRegion(env, a, 0, 4, v); *l = (float)v[0]; *t = (float)v[1]; *r = (float)v[2]; *b = (float)v[3]; rc = 0; (*env)->DeleteLocalRef(env, a); }
    }
    (*env)->DeleteLocalRef(env, cls); (*env)->DeleteLocalRef(env, act);
    return rc;
}

/* NewStringUTF wants valid (modified) UTF-8: anything else becomes '?' */
static void clean_utf8(const char *in, char *out, size_t n) {
    size_t o = 0; const unsigned char *p = (const unsigned char *)(in ? in : "");
    while (*p && o + 5 < n) {
        int len = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : 0, ok = len > 0;
        for (int k = 1; ok && k < len; k++) if ((p[k] & 0xC0) != 0x80) ok = 0;
        if (ok && len == 1 && *p < 0x20) ok = 0;
        if (ok) { memcpy(out + o, p, (size_t)len); o += (size_t)len; p += len; } else { out[o++] = '?'; p++; }
    }
    out[o] = 0;
}

void ios_media_update(const char *title, const char *artist, const char *album, int playing, double pos, double dur) {
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv(); jobject act = (jobject)SDL_AndroidGetActivity();
    if (!env || !act) return;
    jclass cls; act_class_local(env, act, &cls);
    jmethodID m = (*env)->GetMethodID(env, cls, "mediaUpdate", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ZJJ)V");
    if (m) {
        char a[400], b[300], c[300]; clean_utf8(title, a, sizeof a); clean_utf8(artist, b, sizeof b); clean_utf8(album, c, sizeof c);
        jstring ja = (*env)->NewStringUTF(env, a), jb = (*env)->NewStringUTF(env, b), jc = (*env)->NewStringUTF(env, c);
        (*env)->CallVoidMethod(env, act, m, ja, jb, jc, (jboolean)(playing != 0), (jlong)(pos * 1000.0), (jlong)(dur * 1000.0));
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, ja); (*env)->DeleteLocalRef(env, jb); (*env)->DeleteLocalRef(env, jc);
    }
    (*env)->DeleteLocalRef(env, cls); (*env)->DeleteLocalRef(env, act);
}

int ios_media_poll(void) {      /* 0 play, 1 pause, 2 next, 3 previous, -1 none */
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv(); jobject act = (jobject)SDL_AndroidGetActivity(); int r = -1;
    if (!env || !act) return -1;
    jclass cls; act_class_local(env, act, &cls);
    jmethodID m = (*env)->GetMethodID(env, cls, "mediaPoll", "()I");
    if (m) { r = (int)(*env)->CallIntMethod(env, act, m); if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = -1; } }
    (*env)->DeleteLocalRef(env, cls); (*env)->DeleteLocalRef(env, act);
    return r;
}

/* HTTP(S) GET: with outfile into that file, else into a malloc'd buffer (at most max_body bytes). 0 = ok */
int ios_http_get(const char *url, const char *outfile, char **buf, size_t *len, int timeout_s, size_t max_body) {
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv(); jobject act = (jobject)SDL_AndroidGetActivity(); int r = -1;
    if (!env || !act) return -1;
    jclass cls; act_class_local(env, act, &cls);
    jstring ju = (*env)->NewStringUTF(env, url);
    if (outfile) {
        jmethodID m = (*env)->GetStaticMethodID(env, cls, "httpGet", "(Ljava/lang/String;Ljava/lang/String;I)I");
        jstring jo = (*env)->NewStringUTF(env, outfile);
        if (m) { r = (int)(*env)->CallStaticIntMethod(env, cls, m, ju, jo, (jint)timeout_s); if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = -1; } }
        (*env)->DeleteLocalRef(env, jo);
    } else {
        jmethodID m = (*env)->GetStaticMethodID(env, cls, "httpGetBytes", "(Ljava/lang/String;II)[B");
        if (m) {
            jbyteArray a = (jbyteArray)(*env)->CallStaticObjectMethod(env, cls, m, ju, (jint)timeout_s, (jint)max_body);
            if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
            else if (a) {
                jsize n = (*env)->GetArrayLength(env, a);
                char *p = (char *)malloc((size_t)n + 1);
                if (p) { (*env)->GetByteArrayRegion(env, a, 0, n, (jbyte *)p); p[n] = 0; *buf = p; *len = (size_t)n; r = 0; }
                (*env)->DeleteLocalRef(env, a);
            }
        }
    }
    (*env)->DeleteLocalRef(env, ju); (*env)->DeleteLocalRef(env, cls); (*env)->DeleteLocalRef(env, act);
    return r == 0 ? 0 : -1;
}

int ios_music_dir(char *out, int outlen) {         /* the music folder of the app (reachable by a file manager / USB): Android/data/<package>/files/Music */
    const char *p = SDL_AndroidGetExternalStoragePath();
    if (!p) p = SDL_AndroidGetInternalStoragePath();
    if (!p) return -1;
    snprintf(out, (size_t)outlen, "%s/Music", p);
    SDL_Log("music dir %s", out);
    return 0;
}

/* nothing to do on Android (the features of the iOS glue that have no counterpart here) */
void ios_media_setup(void) {}
int ios_hinge_status(SDL_Window *win) { (void)win; return -1; }
int ios_launched_in_background(void) { return 0; }
int ios_is_testflight(void) { return 0; }
int ios_app_active(void) { return 1; }
void ios_media_set_cover(const unsigned char *px, int w, int h) { (void)px; (void)w; (void)h; }
int ios_carplay_connected(void) { return 0; }
void ios_media_set_cover_icon(const char *name) { (void)name; }
int ios_media_set_cover_info(int model, const char *title, const char *rows) { (void)model; (void)title; (void)rows; return 0; }
int ios_media_take_rel(char *buf, int cap) { (void)buf; (void)cap; return 0; }
void ios_media_fav(int on) { (void)on; }
void ios_audio_longform(void) {}
void ios_airplay_place(SDL_Window *win, float x, float y, float size, int visible) { (void)win; (void)x; (void)y; (void)size; (void)visible; }
float ios_output_latency_ms(void) { return 0; }
int ios_audio_event_poll(void) { return 0; }
#endif
