/*
 * <GL/gl.h> すり替えシム (krkreffekseer)
 *
 * Effekseer の OpenGL レンダラは Windows 向けビルドではデスクトップ GL
 * (<GL/gl.h> + opengl32.dll) を前提にしている。しかし吉里吉里プラグインとして
 * 動かす際に与えられるのは ANGLE 経由の OpenGL ES3 コンテキストであり、
 * opengl32 の関数を呼んではならない。
 *
 * このヘッダを含むディレクトリ (compat/) を Effekseer ターゲットの
 * インクルードパスへ加えることで、Effekseer 内の
 *     #include <GL/gl.h>
 * が本ファイルに解決される。中身は glad の GLES ローダヘッダなので、
 * 以降の GL 関数呼び出しはすべて glad の関数ポインタ経由となり、
 * ホストから受け取った getProcAddress で解決したエントリポイントへ届く。
 *
 * glad のロードは EffekseerDevice 生成時に TVPEffekseerInitGlad() で行う。
 */
#ifndef KRKREFFEKSEER_COMPAT_GL_GL_H
#define KRKREFFEKSEER_COMPAT_GL_GL_H

#include <krkr_gles_compat.h>

#endif /* KRKREFFEKSEER_COMPAT_GL_GL_H */
