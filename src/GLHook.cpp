/**
 * GL エントリポイント解決まわり
 *
 * 吉里吉里側 (gles.dll / ANGLE) が公開する GLGetProcAddress を受け取り、
 *   1. 本 DLL 内の glad 関数ポインタ表をロードする (GL 呼び出し全般)
 *   2. Effekseer の GLExt が呼ぶ wglGetProcAddress の代替を提供する
 * の 2 役を担う。2. の宣言と wglGetProcAddress へのマクロ差し替えは
 * compat/EffekseerGLHook.h 側にあり、efk_renderer_gl へ /FI で強制適用される。
 */
#include <string.h>

#include <glad/gles2.h>

#include "EffekseerGLHook.h"  // compat/ にある。TVPEffekseerGLGetProcAddress の宣言
#include "GLHook.h"

//! ホスト側の getProcAddress。gles.dll では eglGetProcAddress のラッパ。
typedef void *(*TVPHostGLLoaderFunc)(const char *name);

static TVPHostGLLoaderFunc sHostLoader = nullptr;
static bool sGladLoaded = false;

static GLADapiproc TVPGladLoad(const char *name) {
  return sHostLoader ? (GLADapiproc)sHostLoader(name) : (GLADapiproc) nullptr;
}

bool TVPEffekseerInitGlad(void *loader) {
  sHostLoader = (TVPHostGLLoaderFunc)loader;
  if (!sHostLoader) return false;
  if (sGladLoaded) return true;
  sGladLoaded = (gladLoadGLES2(TVPGladLoad) != 0);
  return sGladLoaded;
}

bool TVPEffekseerIsGladLoaded() { return sGladLoaded; }

// ---------------------------------------------------------------------------

//! glMapBuffer の代替。GLES3 には該当関数がなく、GL_OES_mapbuffer も無い環境が
//! ありうる。Effekseer は解決失敗を致命エラー扱いにするが、実際には
//! IsSupportedMapBuffer() の判定にしか使われず呼び出されないため、
//! 「常に失敗する実装」を返して初期化だけ通す。
static void *GLAD_API_PTR TVPStubMapBuffer(GLenum /*target*/, GLenum /*access*/) {
  return nullptr;
}

//! ホスト getProcAddress によるエントリポイント解決 (プラットフォーム共通)。
//! 直接名 → OES/EXT/ANGLE 等の接尾辞つき名 → glMapBuffer スタブ の順で試す。
static void *TVPResolveProc(const char *name) {
  if (!sHostLoader || !name) return nullptr;

  if (void *p = sHostLoader(name)) return p;

  // GLES では別名(拡張名)で提供されている関数を拾う。
  // 例) glMapBuffer -> glMapBufferOES, glGenQueries -> glGenQueriesEXT
  static const char *const kSuffixes[] = {"OES", "EXT", "ANGLE", "ARB", "NV"};
  const size_t len = strlen(name);
  if (len < 96) {
    char buf[128];
    memcpy(buf, name, len);
    for (const char *suffix : kSuffixes) {
      strcpy(buf + len, suffix);
      if (void *p = sHostLoader(buf)) return p;
    }
  }

  if (strcmp(name, "glMapBuffer") == 0) {
    return (void *)TVPStubMapBuffer;
  }
  return nullptr;
}

#ifdef _WIN32

// Effekseer の GLExt は Windows では wglGetProcAddress を呼ぶ (compat フックで差替)。
PROC WINAPI TVPEffekseerGLGetProcAddress(LPCSTR name) {
  return (PROC)TVPResolveProc(name);
}

#else

// GLES(非Windows) では eglGetProcAddress を呼ぶ (compat フックで差替)。
extern "C" void *TVPEffekseerGLGetProcAddressGeneric(const char *name) {
  return TVPResolveProc(name);
}

#endif  // _WIN32
