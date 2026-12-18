/* NG_IOS: the phone platforms that share the touch app code paths: iOS / tvOS (TargetConditionals) and Android. The platform glue behind the
 * ios_* functions is ios_glue.m on Apple and gui/android_glue.c on Android (it maps them onto JNI, see gui/android_glue.h). */
#ifndef NGOS_H
#define NGOS_H
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
#define NG_IOS 1
#else
#define NG_IOS 0
#endif
#ifdef __ANDROID__
#include <android/log.h>
/* stderr goes nowhere on Android: the messages of main.c go to the log (logcat -s ngSid) */
#define NG_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "ngSid", __VA_ARGS__)
#else
#define NG_ERR(...) fprintf(stderr, __VA_ARGS__)
#endif
#endif
