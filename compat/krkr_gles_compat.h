/*
 * GLES(glad) 共通シム本体 (krkreffekseer)
 *
 * compat/ の各 GL ヘッダ差し替え (GL/gl.h, GLES3/gl3.h, OpenGLES/ES3/gl.h) は
 * すべて本ファイルへ集約する。glad の GLES ローダを取り込んだうえで、Effekseer の
 * デスクトップ GL 前提コードが参照するが GLES/glad には接尾辞つき (_EXT / _OES) でしか
 * 定義されていないトークンを、同値の別名として補う。
 *
 * 値はいずれも GLES 拡張版と完全に同一 (例: GL_BGRA=GL_BGRA_EXT=0x80E1)。
 * Windows SDK 等のデスクトップ GL ヘッダで既に定義済みの環境では #ifndef で温存する。
 */
#ifndef KRKREFFEKSEER_COMPAT_GLES_H
#define KRKREFFEKSEER_COMPAT_GLES_H

#include <glad/gles2.h>

/* テクスチャフォーマット */
#ifndef GL_BGRA
#define GL_BGRA GL_BGRA_EXT /* 0x80E1 */
#endif

/* 深度テクスチャの内部フォーマット */
#ifndef GL_DEPTH_COMPONENT32
#define GL_DEPTH_COMPONENT32 GL_DEPTH_COMPONENT32_OES /* 0x81A7 */
#endif

/* BPTC 圧縮テクスチャ (実行時は g_isSupportedBPTC=false で使用されないが宣言は要る) */
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM GL_COMPRESSED_RGBA_BPTC_UNORM_EXT /* 0x8E8C */
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM
#define GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT /* 0x8E8D */
#endif

#endif /* KRKREFFEKSEER_COMPAT_GLES_H */
