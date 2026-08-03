/*
 * getProcAddress すり替えフック (krkreffekseer)
 *
 * EffekseerRendererGL.GLExtension.cpp は拡張関数を、
 *     Windows        : wglGetProcAddress("glXXX")
 *     GLES(非Windows): eglGetProcAddress("glXXX")
 * で解決する。吉里吉里側から渡されるのはホスト(gles.dll / ANGLE / OGLDrawDevice)の
 * getProcAddress なので、これらをそのまま呼ぶと解決できず GLExt::Initialize() が
 * 失敗する (macOS では eglGetProcAddress の宣言自体が無くビルドも通らない)。
 *
 * 本ヘッダは efk_renderer_gl ターゲットへ /FI (強制インクルード) される。呼び出し名を
 * ホスト側 getProcAddress を叩く関数へマクロで差し替える。Windows では windows.h を
 * 先に取り込んで wingdi.h 側の本来の宣言を確定させてからマクロを定義するので、
 * 置き換わるのは「呼び出し側」だけになる。macOS/GLES では eglGetProcAddress は
 * どのヘッダからも宣言されない (Android/Emscripten のみ <EGL/egl.h> を include)
 * ため、マクロ差し替えが実宣言と衝突することはない。
 *
 * 実装は src/GLHook.cpp。
 */
#ifndef KRKREFFEKSEER_COMPAT_GLHOOK_H
#define KRKREFFEKSEER_COMPAT_GLHOOK_H

#ifdef _WIN32

/* Effekseer のヘッダは std::min/std::max を使うため min/max マクロを抑止する */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ホスト(吉里吉里/ANGLE)の getProcAddress で GL エントリポイントを解決する。
 * 見つからない場合は OES / EXT / ANGLE 接尾辞つきの名前も試す
 * (GLES には存在しない glMapBuffer を glMapBufferOES へ回すなど)。
 */
PROC WINAPI TVPEffekseerGLGetProcAddress(LPCSTR name);

#ifdef __cplusplus
}
#endif

#define wglGetProcAddress TVPEffekseerGLGetProcAddress

#else /* !_WIN32 : GLES(非Windows) は eglGetProcAddress を差し替える */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ホスト(吉里吉里/ANGLE 等)の getProcAddress で GL エントリポイントを解決する。
 * Windows 版 TVPEffekseerGLGetProcAddress と同じく、見つからない場合は
 * OES / EXT / ANGLE 等の接尾辞つき名も試し、glMapBuffer にはスタブを返す。
 */
void *TVPEffekseerGLGetProcAddressGeneric(const char *name);

#ifdef __cplusplus
}
#endif

#define eglGetProcAddress TVPEffekseerGLGetProcAddressGeneric

#endif /* _WIN32 */

#endif /* KRKREFFEKSEER_COMPAT_GLHOOK_H */
