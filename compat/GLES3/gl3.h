/*
 * <GLES3/gl3.h> すり替えシム (krkreffekseer)
 *
 * __EFFEKSEER_RENDERER_GLES3__ を定義してビルドすると Effekseer は
 * <GLES3/gl3.h> を取り込む。標準の GLES ヘッダは関数を直接宣言する
 * (= libGLESv2 とリンクする) が、本プラグインはホスト(吉里吉里/ANGLE)から
 * 受け取った getProcAddress でエントリポイントを解決したいので、
 * glad のローダヘッダへ差し替える。
 *
 * 詳細は compat/GL/gl.h および README.md「GLES への差し替え」を参照。
 */
#ifndef KRKREFFEKSEER_COMPAT_GLES3_GL3_H
#define KRKREFFEKSEER_COMPAT_GLES3_GL3_H

#include <krkr_gles_compat.h>

#endif /* KRKREFFEKSEER_COMPAT_GLES3_GL3_H */
