/*
 * <OpenGLES/ES3/gl.h> すり替えシム (krkreffekseer / Apple)
 *
 * Effekseer の GL レンダラは __EFFEKSEER_RENDERER_GLES3__ かつ __APPLE__ の
 * ビルドで <OpenGLES/ES3/gl.h> を取り込む (EffekseerRendererGL.Base.Pre.h /
 * .GLExtension.h)。しかし macOS デスクトップには iOS 用の OpenGLES フレームワーク
 * ヘッダ (OpenGLES/ES3/gl.h) は存在せず、そのままではビルドできない。
 *
 * 本プラグインは他プラットフォーム同様、ホスト(吉里吉里/ANGLE 等)から受け取った
 * getProcAddress で解決する glad の GLES ローダを使うため、この Apple 向けの
 * インクルードも compat/GLES3/gl3.h と同様に glad へ差し替える。
 *
 * 詳細は compat/GL/gl.h および README.md「GLES への差し替え」を参照。
 */
#ifndef KRKREFFEKSEER_COMPAT_OPENGLES_ES3_GL_H
#define KRKREFFEKSEER_COMPAT_OPENGLES_ES3_GL_H

#include <krkr_gles_compat.h>

/*
 * Effekseer の GLExtension.cpp は __APPLE__ のとき、GL_ARB_map_buffer_range が定義されていなければ
 * glMapBufferRange を呼ばずに nullptr を返す (macOS のデスクトップ GL 向けの分岐)。一方で
 * GLES3 では IsSupportedBufferRange() が真になるので、頂点バッファの更新が nullptr へ書き込んで
 * 落ちる。GLES 3.0 は glMapBufferRange を標準で持つ (glad で解決済み) ので、定義しておく。
 */
#ifndef GL_ARB_map_buffer_range
#define GL_ARB_map_buffer_range 1
#endif

#endif /* KRKREFFEKSEER_COMPAT_OPENGLES_ES3_GL_H */
