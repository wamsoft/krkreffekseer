#ifndef __KRKR_EFFEKSEER_GLHOOK_H__
#define __KRKR_EFFEKSEER_GLHOOK_H__

/**
 * ホスト(吉里吉里)から渡された getProcAddress を登録し、glad をロードする。
 *
 * @param loader  oglbase.GLGetProcAddress が返す関数ポインタ
 *                (const char* を受け取り関数ポインタを返す C 関数)
 * @return 成功したら true
 *
 * プラグイン DLL は自前の GL 関数ポインタ表を持つ必要があるため、
 * ホスト側が既に glad を初期化済みでも改めてロードする。
 */
bool TVPEffekseerInitGlad(void *loader);

//! glad がロード済みか
bool TVPEffekseerIsGladLoaded();

#endif  // __KRKR_EFFEKSEER_GLHOOK_H__
