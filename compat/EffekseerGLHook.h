/*
 * wglGetProcAddress すり替えフック (krkreffekseer)
 *
 * EffekseerRendererGL.GLExtension.cpp は Windows ビルドでは
 *     g_glXXX = (FP_glXXX)wglGetProcAddress("glXXX");
 * で拡張関数を解決する。吉里吉里側から渡されるのは ANGLE(EGL) の
 * getProcAddress なので、wglGetProcAddress をそのまま呼ぶと NULL が返り
 * GLExt::Initialize() が失敗する。
 *
 * 本ヘッダは efk_renderer_gl ターゲットへ /FI (強制インクルード) される。
 * windows.h を先に取り込んで wingdi.h 側の本来の宣言を確定させてから
 * マクロを定義するので、置き換わるのは「呼び出し側」だけになる。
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

#endif /* _WIN32 */

#endif /* KRKREFFEKSEER_COMPAT_GLHOOK_H */
