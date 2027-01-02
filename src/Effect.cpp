/**
 * krkreffekseer — 吉里吉里Z 用 Effekseer プラグイン
 *
 * クラス構成は M2Motion プラグイン (krkrmotion) に準じる。
 *   EffekseerDevice … GLコンテキストごとに 1 つ。マネージャ/レンダラを保持。
 *   EffekseerEffect … 読み込み済みエフェクト素材。複数プレイヤーで共有可能。
 *   EffekseerPlayer … エフェクト 1 インスタンスの再生・配置・描画。
 *
 * 配置座標は「画面中央が原点 / X右・Y下 / ピクセル単位」。
 * M2Motion (krkrmotion) や Live2D プラグインと同じ流儀に揃えてある。
 * Effekseer 内部は右手系 Y-up なので「world = (x, -y, z)」の対応にしている
 * (updateMatrices / applyMatrix)。
 */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <ncbind.hpp>

#include <picojson/picojson.h>

#include <cmath>
#include <utility>
#include <vector>

#include "Effect.h"
#include "EffectFile.h"
#include "EffectZip.h"
#include "GLHook.h"
#include "utils.hpp"
#include "krkrz_log.h"

namespace {

const tjs_int kDefaultInstanceMax = 4000;
const tjs_int kDefaultSquareMaxCount = 8192;

//! OpenGL 用の右手系平行投影行列 (NDC z が -1..1)
//! Effekseer::Matrix44::OrthographicRH は z を 0..1 に写す D3D 規約なので自前で作る。
void MakeOrthographicRH_OpenGL(Effekseer::Matrix44 &o, float width, float height,
                               float zn, float zf) {
  o.Indentity();
  o.Values[0][0] = 2.0f / width;
  o.Values[1][1] = 2.0f / height;
  o.Values[2][2] = 2.0f / (zn - zf);
  o.Values[3][2] = (zn + zf) / (zn - zf);
  o.Values[3][3] = 1.0f;
  return;
}

//! 詳細ログの有無 (EffekseerDevice.verbose)
bool gVerbose = false;

//! Effekseer のログを吉里吉里のコンソールへ流す
void SetupLogger() {
  static bool initialized = false;
  if (initialized) return;
  initialized = true;
  Effekseer::SetLogger([](Effekseer::LogType type, const std::string &message) {
    if (!gVerbose &&
        (type == Effekseer::LogType::Debug || type == Effekseer::LogType::Info)) {
      return;
    }
    tjs_string msg;
    if (TVPUtf8ToUtf16(msg, message)) {
      const ttstr line = ttstr(TJS_W("Effekseer: ")) + ttstr(msg.c_str());
      if (type == Effekseer::LogType::Error) KRKRZ_LOG_ERROR(line);
      else if (type == Effekseer::LogType::Warning) KRKRZ_LOG_WARNING(line);
      else KRKRZ_LOG_INFO(line);
    }
  });
}

//! 数値プロパティを持つ辞書オブジェクトを作る
iTJSDispatch2 *CreateDict() { return TJSCreateDictionaryObject(); }

void DictSet(iTJSDispatch2 *obj, const tjs_char *name, const tTJSVariant &value) {
  tTJSVariant v(value);
  obj->PropSet(TJS_MEMBERENSURE, name, NULL, &v, obj);
}

tTJSVariant DictResult(iTJSDispatch2 *obj) {
  tTJSVariant result(obj, obj);
  obj->Release();
  return result;
}

//! picojson の値を TJS の値へ写す (辞書 -> Dictionary / 配列 -> Array)
tTJSVariant JsonToVariant(const picojson::value &value) {
  if (value.is<picojson::object>()) {
    iTJSDispatch2 *obj = CreateDict();
    if (!obj) return tTJSVariant();
    for (const auto &member : value.get<picojson::object>()) {
      tjs_string name;
      TVPUtf8ToUtf16(name, member.first);
      DictSet(obj, name.c_str(), JsonToVariant(member.second));
    }
    return DictResult(obj);
  }
  if (value.is<picojson::array>()) {
    iTJSDispatch2 *obj = TJSCreateArrayObject();
    if (!obj) return tTJSVariant();
    const picojson::array &items = value.get<picojson::array>();
    for (tjs_int i = 0; i < (tjs_int)items.size(); i++) {
      tTJSVariant v = JsonToVariant(items[i]);
      obj->PropSetByNum(TJS_MEMBERENSURE, i, &v, obj);
    }
    return DictResult(obj);
  }
  if (value.is<std::string>()) {
    tjs_string text;
    TVPUtf8ToUtf16(text, value.get<std::string>());
    return tTJSVariant(text.c_str());
  }
  if (value.is<double>()) {
    double n = value.get<double>();
    // 整数で表せるものは整数にしておく (添字などにそのまま使えるように)
    if (n == (double)(tjs_int)n) return tTJSVariant((tjs_int)n);
    return tTJSVariant((tjs_real)n);
  }
  if (value.is<bool>()) return tTJSVariant(value.get<bool>() ? 1 : 0);
  return tTJSVariant();  // null
}

//! バイト列を JSON として解釈する。壊れていれば void
tTJSVariant ParseJson(const std::vector<tjs_uint8> &bytes) {
  if (bytes.empty()) return tTJSVariant();
  const char *begin = (const char *)bytes.data();
  picojson::value value;
  std::string error;
  picojson::parse(value, begin, begin + bytes.size(), &error);
  if (!error.empty()) return tTJSVariant();
  return JsonToVariant(value);
}

//! TJS のオブジェクトから名前でメンバを取る。無ければ void
tTJSVariant MemberOf(const tTJSVariant &object, const tjs_char *name) {
  if (object.Type() != tvtObject) return tTJSVariant();
  iTJSDispatch2 *obj = object.AsObjectNoAddRef();
  if (!obj) return tTJSVariant();
  tTJSVariant result;
  if (TJS_FAILED(obj->PropGet(0, name, NULL, &result, obj))) return tTJSVariant();
  return result;
}

//! テクスチャ / モデルの読み込みに失敗したら警告を出すローダの包み。
//! ファイルが無いときは KrkrFileInterface が "resource not found" を出すが、
//! ファイルはあっても中身が読めないとき (Git LFS のポインタのままの PNG など) は
//! Effekseer が何も言わずに素材抜きで描くので、ここで気づけるようにする
class WarnTextureLoader : public Effekseer::TextureLoader {
public:
  explicit WarnTextureLoader(Effekseer::TextureLoaderRef inner) : mInner(std::move(inner)) {}
  Effekseer::TextureRef Load(const char16_t *path, Effekseer::TextureType type) override {
    Effekseer::TextureRef t = mInner->Load(path, type);
    if (t == nullptr) {
      KRKRZ_LOG_ERROR(ttstr(TJS_W("cannot load texture: ")) +
                         ttstr(reinterpret_cast<const tjs_char *>(path)));
    }
    return t;
  }
  Effekseer::TextureRef Load(const void *data, int32_t size, Effekseer::TextureType type,
                             bool isMipMapEnabled) override {
    return mInner->Load(data, size, type, isMipMapEnabled);
  }
  void Unload(Effekseer::TextureRef data) override { mInner->Unload(data); }

private:
  Effekseer::TextureLoaderRef mInner;
};

class WarnModelLoader : public Effekseer::ModelLoader {
public:
  explicit WarnModelLoader(Effekseer::ModelLoaderRef inner) : mInner(std::move(inner)) {}
  Effekseer::ModelRef Load(const char16_t *path) override {
    Effekseer::ModelRef m = mInner->Load(path);
    if (m == nullptr) {
      KRKRZ_LOG_ERROR(ttstr(TJS_W("cannot load model: ")) +
                         ttstr(reinterpret_cast<const tjs_char *>(path)));
    }
    return m;
  }
  Effekseer::ModelRef Load(const void *data, int32_t size) override {
    return mInner->Load(data, size);
  }
  void Unload(Effekseer::ModelRef data) override { mInner->Unload(data); }

private:
  Effekseer::ModelLoaderRef mInner;
};

}  // namespace

// ===========================================================================
// EffekseerDevice
// ===========================================================================

EffekseerDevice::EffekseerDevice(tTJSVariant glbase)
    : mSurfaceWidth(0),
      mSurfaceHeight(0),
      mInstanceMax(kDefaultInstanceMax),
      mSquareMaxCount(kDefaultSquareMaxCount),
      mPremultipliedAlpha(false),
      mProjectionMode(EffekseerProjectionOrthographic),
      mFov(45.0),
      mZNear(1.0),
      mZFar(10000.0),
      mCameraSpecified(false),
      mFrameRate(60.0),
      mRestorationOfStates(true),
      mClearDepth(true),
      mUpdating(false),
      mRendering(false),
      mGeneration(0),
      mAliveToken(std::make_shared<EffekseerDevice *>(this)) {
  mCameraPos[0] = mCameraPos[1] = mCameraPos[2] = 0.0;
  mCameraTarget[0] = mCameraTarget[1] = mCameraTarget[2] = 0.0;

#if defined(KRKREFFEKSEER_GPU) && defined(TVP_HAS_GPU_PLUGIN_API)
  // GPU モード (本体の SDL_GPU) なら GL は使わない。glbase は GL 版と同じスクリプトで
  // 動かすために受け取るだけ (GPU モードの GLCompositor は GLGetProcAddress が 0)
  mGpu = TVPGpuGetDevice() != nullptr;
#endif
  if (mGpu) {
    SetupLogger();
    mFileInterface = Effekseer::MakeRefPtr<KrkrFileInterface>();
    create();
    return;
  }

  // ホストが用意した GL コンテキストの getProcAddress を取得する
  tTJSVariantClosure clo = glbase.AsObjectClosureNoAddRef();
  tTJSVariant iface_v;
  if (TJS_FAILED(clo.PropGet(0, TJS_W("GLGetProcAddress"), NULL, &iface_v, NULL))) {
    TVPThrowExceptionMessage(TJS_W("Can't Retrieve GLGetProcAddress interface"));
  }
  void *loader = reinterpret_cast<void *>((tjs_int64)iface_v);
  if (!TVPEffekseerInitGlad(loader)) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: failed to load OpenGL ES entry points"));
  }

  SetupLogger();
  mFileInterface = Effekseer::MakeRefPtr<KrkrFileInterface>();
  create();
}

EffekseerDevice::~EffekseerDevice() {
  // 依存する Effect / Player が残っていても触りにこないようにする
  if (mAliveToken) *mAliveToken = nullptr;
  destroy();
}

void EffekseerDevice::create() {
  if (mGpu) {
#ifdef KRKREFFEKSEER_GPU
    SDL_GPUDevice *dev = static_cast<SDL_GPUDevice *>(TVPGpuGetDevice());
    mGraphicsDevice = dev ? EffekseerRendererSDLGPU::CreateGraphicsDevice(dev) : nullptr;
    if (mGraphicsDevice == nullptr) {
      TVPThrowExceptionMessage(TJS_W("Effekseer: failed to create graphics device"));
    }
    // 本体の描画先は premultiplied α なので、premultipliedAlpha の設定によらず
    // premultiplied で書き込む
    mGpuRenderer = EffekseerRendererSDLGPU::Renderer::Create(mGraphicsDevice, mSquareMaxCount, true);
    mRenderer = mGpuRenderer;
#endif
  } else {
    mGraphicsDevice = EffekseerRendererGL::CreateGraphicsDevice(
        EffekseerRendererGL::OpenGLDeviceType::OpenGLES3);
    if (mGraphicsDevice == nullptr) {
      TVPThrowExceptionMessage(TJS_W("Effekseer: failed to create graphics device"));
    }
    mGLRenderer = EffekseerRendererGL::Renderer::Create(
        mGraphicsDevice, mSquareMaxCount, mPremultipliedAlpha);
    mRenderer = mGLRenderer;
  }
  if (mRenderer == nullptr) {
    mGraphicsDevice.Reset();
    TVPThrowExceptionMessage(TJS_W("Effekseer: failed to create renderer"));
  }
  mRenderer->SetRestorationOfStatesFlag(mRestorationOfStates);

  mManager = Effekseer::Manager::Create(mInstanceMax);
  if (mManager == nullptr) {
    mRenderer.Reset();
    mGraphicsDevice.Reset();
    TVPThrowExceptionMessage(TJS_W("Effekseer: failed to create manager"));
  }

  mManager->SetSpriteRenderer(mRenderer->CreateSpriteRenderer());
  mManager->SetRibbonRenderer(mRenderer->CreateRibbonRenderer());
  mManager->SetRingRenderer(mRenderer->CreateRingRenderer());
  mManager->SetModelRenderer(mRenderer->CreateModelRenderer());
  mManager->SetTrackRenderer(mRenderer->CreateTrackRenderer());

  // 資材の読み込みはすべて吉里吉里のストレージ経由にする
  // (読めなかった素材を警告するため包んでおく)
  mManager->SetTextureLoader(Effekseer::MakeRefPtr<WarnTextureLoader>(
      mRenderer->CreateTextureLoader(mFileInterface)));
  mManager->SetModelLoader(Effekseer::MakeRefPtr<WarnModelLoader>(
      mRenderer->CreateModelLoader(mFileInterface)));
  // GPU 版はカスタムマテリアル (.efkmat) 未対応 (ローダが nullptr)
  mManager->SetMaterialLoader(mRenderer->CreateMaterialLoader(mFileInterface));
  mManager->SetCurveLoader(Effekseer::MakeRefPtr<Effekseer::CurveLoader>(mFileInterface));

  mGeneration++;
}

void EffekseerDevice::destroy() {
  if (mManager != nullptr) {
    mManager->StopAllEffects();
    mManager.Reset();
  }
  if (mRendering) onEndScene();
  mRenderer.Reset();
  mGLRenderer.Reset();
#ifdef KRKREFFEKSEER_GPU
  mGpuRenderer.Reset();
  if (mGpuDepth) {
    SDL_GPUDevice *dev = static_cast<SDL_GPUDevice *>(TVPGpuGetDevice());
    if (dev) SDL_ReleaseGPUTexture(dev, static_cast<SDL_GPUTexture *>(mGpuDepth));
    mGpuDepth = nullptr;
    mGpuDepthW = mGpuDepthH = 0;
  }
#endif
  mGraphicsDevice.Reset();
  mUpdating = false;
  mRendering = false;
}

void EffekseerDevice::setCapacity(tjs_int instanceMax, tjs_int squareMaxCount) {
  if (instanceMax <= 0 || squareMaxCount <= 0) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: invalid capacity"));
  }
  if (instanceMax == mInstanceMax && squareMaxCount == mSquareMaxCount) return;
  mInstanceMax = instanceMax;
  mSquareMaxCount = squareMaxCount;
  destroy();
  create();
}

void EffekseerDevice::setPremultipliedAlpha(bool state) {
  if (state == mPremultipliedAlpha) return;
  mPremultipliedAlpha = state;
  destroy();
  create();
}

void EffekseerDevice::setRestorationOfStates(bool state) {
  mRestorationOfStates = state;
  if (mRenderer != nullptr) mRenderer->SetRestorationOfStatesFlag(state);
}

void EffekseerDevice::setVerbose(bool state) {
  gVerbose = state;
  KrkrFileInterface::Verbose = state;
}

bool EffekseerDevice::getVerbose() const { return gVerbose; }

tjs_int EffekseerDevice::getGLError() { return mGpu ? 0 : (tjs_int)glGetError(); }

/**
 * 現在の GL ステートを辞書で返す。
 * 「パーティクルは生きているのに何も描かれない」ときの切り分け用。
 * 描画対象のフレームバッファ・ビューポート・シザー・深度/ブレンド状態を見る。
 */
tTJSVariant EffekseerDevice::getGLState() {
  if (mGpu) return tTJSVariant();
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();

  GLint iv[4] = {0, 0, 0, 0};
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, iv);
  DictSet(obj, TJS_W("framebuffer"), tTJSVariant((tjs_int)iv[0]));

  glGetIntegerv(GL_VIEWPORT, iv);
  DictSet(obj, TJS_W("viewportX"), tTJSVariant((tjs_int)iv[0]));
  DictSet(obj, TJS_W("viewportY"), tTJSVariant((tjs_int)iv[1]));
  DictSet(obj, TJS_W("viewportW"), tTJSVariant((tjs_int)iv[2]));
  DictSet(obj, TJS_W("viewportH"), tTJSVariant((tjs_int)iv[3]));

  glGetIntegerv(GL_SCISSOR_BOX, iv);
  DictSet(obj, TJS_W("scissorTest"),
          tTJSVariant((tjs_int)(glIsEnabled(GL_SCISSOR_TEST) ? 1 : 0)));
  DictSet(obj, TJS_W("scissorW"), tTJSVariant((tjs_int)iv[2]));
  DictSet(obj, TJS_W("scissorH"), tTJSVariant((tjs_int)iv[3]));

  DictSet(obj, TJS_W("depthTest"), tTJSVariant((tjs_int)(glIsEnabled(GL_DEPTH_TEST) ? 1 : 0)));
  DictSet(obj, TJS_W("stencilTest"), tTJSVariant((tjs_int)(glIsEnabled(GL_STENCIL_TEST) ? 1 : 0)));
  DictSet(obj, TJS_W("cullFace"), tTJSVariant((tjs_int)(glIsEnabled(GL_CULL_FACE) ? 1 : 0)));
  DictSet(obj, TJS_W("blend"), tTJSVariant((tjs_int)(glIsEnabled(GL_BLEND) ? 1 : 0)));

  GLboolean bv[4] = {0, 0, 0, 0};
  glGetBooleanv(GL_COLOR_WRITEMASK, bv);
  DictSet(obj, TJS_W("colorMask"),
          tTJSVariant((tjs_int)((bv[0] ? 8 : 0) | (bv[1] ? 4 : 0) | (bv[2] ? 2 : 0) |
                                (bv[3] ? 1 : 0))));

  DictSet(obj, TJS_W("glError"), tTJSVariant((tjs_int)glGetError()));
  return DictResult(obj);
}

/**
 * 現在バインドされているフレームバッファを実際に読み戻し、内容を要約する。
 * 「Effekseer は描画コマンドを出しているのに読み戻しに写っていない」ときに、
 * ホスト側の読み戻し前の時点で描けているかどうかを切り分けるために使う。
 */
tTJSVariant EffekseerDevice::probeFrameBuffer() {
  if (mGpu) return tTJSVariant();
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();

  GLint vp[4] = {0, 0, 0, 0};
  glGetIntegerv(GL_VIEWPORT, vp);
  const int w = vp[2] > 0 ? vp[2] : mSurfaceWidth;
  const int h = vp[3] > 0 ? vp[3] : mSurfaceHeight;
  if (w <= 0 || h <= 0) return DictResult(obj);

  std::vector<tjs_uint8> pixels((size_t)w * 4);
  int nonzero = 0, maxLum = 0, maxAlpha = 0;
  // 全面読むのは重いので数十ラインだけ抜き取る
  const int step = h / 32 > 0 ? h / 32 : 1;
  for (int y = 0; y < h; y += step) {
    glReadPixels(0, y, w, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    for (int x = 0; x < w; x++) {
      const tjs_uint8 *p = &pixels[(size_t)x * 4];
      const int lum = p[0] + p[1] + p[2];
      if (lum != 0 || p[3] != 0) nonzero++;
      if (lum > maxLum) maxLum = lum;
      if (p[3] > maxAlpha) maxAlpha = p[3];
    }
  }
  DictSet(obj, TJS_W("nonzero"), tTJSVariant((tjs_int)nonzero));
  DictSet(obj, TJS_W("maxLum"), tTJSVariant((tjs_int)maxLum));
  DictSet(obj, TJS_W("maxAlpha"), tTJSVariant((tjs_int)maxAlpha));
  DictSet(obj, TJS_W("glError"), tTJSVariant((tjs_int)glGetError()));
  return DictResult(obj);
}

void EffekseerDevice::setFrameRate(tjs_real fps) {
  if (fps <= 0.0) TVPThrowExceptionMessage(TJS_W("Effekseer: invalid frame rate"));
  mFrameRate = fps;
}

void EffekseerDevice::setProjectionMode(tjs_int mode) {
  mProjectionMode = (mode == EffekseerProjectionPerspective)
                        ? EffekseerProjectionPerspective
                        : EffekseerProjectionOrthographic;
}

void EffekseerDevice::setPerspective(tjs_real fovDegree, tjs_real znear, tjs_real zfar) {
  if (fovDegree <= 0.0 || fovDegree >= 180.0 || znear <= 0.0 || zfar <= znear) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: invalid perspective parameter"));
  }
  mProjectionMode = EffekseerProjectionPerspective;
  mFov = fovDegree;
  mZNear = znear;
  mZFar = zfar;
}

void EffekseerDevice::setOrthographic(tjs_real znear, tjs_real zfar) {
  if (znear <= 0.0 || zfar <= znear) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: invalid orthographic parameter"));
  }
  mProjectionMode = EffekseerProjectionOrthographic;
  mZNear = znear;
  mZFar = zfar;
}

void EffekseerDevice::setCamera(tjs_real px, tjs_real py, tjs_real pz,
                                tjs_real tx, tjs_real ty, tjs_real tz) {
  mCameraSpecified = true;
  mCameraPos[0] = px; mCameraPos[1] = py; mCameraPos[2] = pz;
  mCameraTarget[0] = tx; mCameraTarget[1] = ty; mCameraTarget[2] = tz;
}

void EffekseerDevice::resetCamera() { mCameraSpecified = false; }

void EffekseerDevice::updateMatrices() {
  if (mRenderer == nullptr) return;
  const float w = (float)mSurfaceWidth;
  const float h = (float)mSurfaceHeight;
  if (w <= 0.0f || h <= 0.0f) return;

  const float fovRad = (float)(mFov * 3.14159265358979323846 / 180.0);

  // 既定カメラの距離。透視投影では z=0 の平面で 1world = 1pixel になる距離、
  // 平行投影では奥行き範囲の中央に置く (平行投影ではスケールに影響しない)。
  const float defaultDistance =
      (mProjectionMode == EffekseerProjectionPerspective)
          ? (h * 0.5f) / std::tan(fovRad * 0.5f)
          : (float)((mZNear + mZFar) * 0.5);

  // 配置座標は「画面中央が原点」。M2Motion / Live2D と同じ流儀に合わせてある。
  // 既定カメラは原点の正面に置くので、ワールド (x, -y) がそのまま
  // 画面中央からのピクセルオフセット (x, y) になる。
  Effekseer::Vector3D eye, at;
  if (mCameraSpecified) {
    eye = Effekseer::Vector3D((float)mCameraPos[0], -(float)mCameraPos[1], (float)mCameraPos[2]);
    at  = Effekseer::Vector3D((float)mCameraTarget[0], -(float)mCameraTarget[1], (float)mCameraTarget[2]);
  } else {
    eye = Effekseer::Vector3D(0.0f, 0.0f, defaultDistance);
    at  = Effekseer::Vector3D(0.0f, 0.0f, 0.0f);
  }

  Effekseer::Matrix44 camera;
  camera.LookAtRH(eye, at, Effekseer::Vector3D(0.0f, 1.0f, 0.0f));

  // GPU 版 (SDL_GPU) は D3D 流のクリップ空間 (z: 0..1)
  Effekseer::Matrix44 proj;
  if (mProjectionMode == EffekseerProjectionPerspective) {
    if (mGpu) proj.PerspectiveFovRH(fovRad, w / h, (float)mZNear, (float)mZFar);
    else proj.PerspectiveFovRH_OpenGL(fovRad, w / h, (float)mZNear, (float)mZFar);
  } else {
    if (mGpu) proj.OrthographicRH(w, h, (float)mZNear, (float)mZFar);
    else MakeOrthographicRH_OpenGL(proj, w, h, (float)mZNear, (float)mZFar);
  }

  mRenderer->SetCameraMatrix(camera);
  mRenderer->SetProjectionMatrix(proj);
}

void EffekseerDevice::onBeginScene(tjs_int surfaceWidth, tjs_int surfaceHeight) {
  mSurfaceWidth = surfaceWidth;
  mSurfaceHeight = surfaceHeight;
  updateMatrices();
  if (mRenderer != nullptr && !mRendering) {
    if (mGpu) {
      if (!beginGpuScene()) return;
    } else if (mClearDepth) {
      clearDepthBuffer();
    }
    mRenderer->BeginRendering();
    mRendering = true;
  }
}

/**
 * GPU 版のシーン開始。本体のコマンドバッファを借り、今の Canvas の描画先
 * (GLCompositor.capture のコールバック中など) へ描く用意をする。
 * 深度バッファは自前で持ち、clearDepth が真ならシーンの最初にクリアする。
 */
bool EffekseerDevice::beginGpuScene() {
#ifdef KRKREFFEKSEER_GPU
  SDL_GPUDevice *dev = static_cast<SDL_GPUDevice *>(TVPGpuGetDevice());
  if (!dev || mGpuRenderer == nullptr) return false;

  tTVPGpuTextureInfo info = {};
  info.size = sizeof(info);
  if (!TVPGpuGetCurrentTarget(&info) || !info.texture ||
      !(info.flags & TVP_GPU_TEXTURE_RENDER_TARGET)) {
    if (gVerbose) KRKRZ_LOG_INFO(TJS_W("no GPU render target (call inside a capture callback)"));
    return false;
  }

  // 深度バッファ (描画先の実体と同じ大きさ)
  if (mGpuDepthFormat == 0) {
    mGpuDepthFormat = SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
                                                   SDL_GPU_TEXTURETYPE_2D,
                                                   SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                          ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
                          : SDL_GPU_TEXTUREFORMAT_D24_UNORM;
  }
  if (!mGpuDepth || mGpuDepthW != info.memoryWidth || mGpuDepthH != info.memoryHeight) {
    if (mGpuDepth) SDL_ReleaseGPUTexture(dev, static_cast<SDL_GPUTexture *>(mGpuDepth));
    SDL_GPUTextureCreateInfo ci = {};
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.format = (SDL_GPUTextureFormat)mGpuDepthFormat;
    ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    ci.width = info.memoryWidth;
    ci.height = info.memoryHeight;
    ci.layer_count_or_depth = 1;
    ci.num_levels = 1;
    ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    mGpuDepth = SDL_CreateGPUTexture(dev, &ci);
    mGpuDepthW = info.memoryWidth;
    mGpuDepthH = info.memoryHeight;
    if (!mGpuDepth) {
      mGpuDepthW = mGpuDepthH = 0;
      KRKRZ_LOG_ERROR(ttstr(TJS_W("cannot create depth texture: ")) + ttstr(SDL_GetError()));
      return false;
    }
  }

  SDL_GPUCommandBuffer *cmd = static_cast<SDL_GPUCommandBuffer *>(TVPGpuBeginExternal());
  if (!cmd) return false;
  mGpuExternal = true;

  EffekseerRendererSDLGPU::RenderTarget target;
  target.Color = static_cast<SDL_GPUTexture *>(info.texture);
  target.ColorFormat = (SDL_GPUTextureFormat)info.format;
  target.Width = info.width;
  target.Height = info.height;
  target.Depth = static_cast<SDL_GPUTexture *>(mGpuDepth);
  target.DepthFormat = (SDL_GPUTextureFormat)mGpuDepthFormat;
  target.ClearDepth = mClearDepth;
  target.ClearDepthValue = 1.0f;
  mGpuRenderer->SetCommandBuffer(cmd);
  mGpuRenderer->SetRenderTarget(target);
  return true;
#else
  return false;
#endif
}

void EffekseerDevice::endGpuScene() {
#ifdef KRKREFFEKSEER_GPU
  if (mGpuRenderer != nullptr) mGpuRenderer->SetCommandBuffer(nullptr);
  if (mGpuExternal) {
    TVPGpuEndExternal();
    mGpuExternal = false;
  }
#endif
}

/**
 * 深度バッファをクリアする。
 *
 * エフェクトのノードで深度テスト(ZTest)が有効になっていると、描画先の深度値と
 * 比較される。吉里吉里側が用意するオフスクリーンバッファは深度が未クリアの
 * ことがあり(krkrgles の capture はカラーとステンシルしかクリアしない)、
 * その場合エフェクトが一切見えなくなる。ここで毎フレーム 1.0 に初期化しておく。
 *
 * ステンシル/シザーの状態はクリア結果に影響するので、退避して戻す。
 */
void EffekseerDevice::clearDepthBuffer() {
  GLboolean depthMask = GL_TRUE;
  glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
  const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);

  if (scissor) glDisable(GL_SCISSOR_TEST);
  if (!depthMask) glDepthMask(GL_TRUE);

  glClearDepthf(1.0f);
  glClear(GL_DEPTH_BUFFER_BIT);

  if (!depthMask) glDepthMask(GL_FALSE);
  if (scissor) glEnable(GL_SCISSOR_TEST);
}

void EffekseerDevice::onEndScene() {
  if (mRenderer != nullptr && mRendering) {
    mRenderer->EndRendering();
  }
  if (mGpu) endGpuScene();
  mRendering = false;
}

void EffekseerDevice::update(tjs_real tick) {
  if (mManager == nullptr) return;
  mManager->Update(TickToFrame(tick));
}

void EffekseerDevice::beginUpdate() {
  if (mManager == nullptr || mUpdating) return;
  mManager->BeginUpdate();
  mUpdating = true;
}

void EffekseerDevice::endUpdate() {
  if (mManager == nullptr || !mUpdating) return;
  mManager->EndUpdate();
  mUpdating = false;
}

void EffekseerDevice::onLostDevice() {
  if (mRenderer != nullptr) mRenderer->OnLostDevice();
}

void EffekseerDevice::onResetDevice() {
  if (mRenderer != nullptr) mRenderer->OnResetDevice();
}

void EffekseerDevice::stopAll() {
  if (mManager != nullptr) mManager->StopAllEffects();
}

tjs_int EffekseerDevice::getTotalInstanceCount() {
  return mManager != nullptr ? (tjs_int)mManager->GetTotalInstanceCount() : 0;
}

tjs_int EffekseerDevice::getDrawCallCount() {
  return mRenderer != nullptr ? (tjs_int)mRenderer->GetDrawCallCount() : 0;
}

tjs_int EffekseerDevice::getDrawVertexCount() {
  return mRenderer != nullptr ? (tjs_int)mRenderer->GetDrawVertexCount() : 0;
}

tTJSVariant EffekseerDevice::getDeviceInfo() {
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();
  DictSet(obj, TJS_W("instanceMax"), tTJSVariant((tjs_int)mInstanceMax));
  DictSet(obj, TJS_W("squareMaxCount"), tTJSVariant((tjs_int)mSquareMaxCount));
  DictSet(obj, TJS_W("premultipliedAlpha"), tTJSVariant((tjs_int)(mPremultipliedAlpha ? 1 : 0)));
  DictSet(obj, TJS_W("surfaceWidth"), tTJSVariant((tjs_int)mSurfaceWidth));
  DictSet(obj, TJS_W("surfaceHeight"), tTJSVariant((tjs_int)mSurfaceHeight));
  DictSet(obj, TJS_W("projectionMode"), tTJSVariant((tjs_int)mProjectionMode));
  DictSet(obj, TJS_W("fov"), tTJSVariant(mFov));
  DictSet(obj, TJS_W("zNear"), tTJSVariant(mZNear));
  DictSet(obj, TJS_W("zFar"), tTJSVariant(mZFar));
  DictSet(obj, TJS_W("frameRate"), tTJSVariant(mFrameRate));
  DictSet(obj, TJS_W("backend"), tTJSVariant(ttstr(mGpu ? TJS_W("sdlgpu") : TJS_W("gl"))));
  if (mGLRenderer != nullptr) {
    DictSet(obj, TJS_W("vertexArrayObject"),
            tTJSVariant((tjs_int)(mGLRenderer->IsVertexArrayObjectSupported() ? 1 : 0)));
  }
  return DictResult(obj);
}

// ===========================================================================
// EffekseerEffect
// ===========================================================================

EffekseerEffect::EffekseerEffect(tTJSVariant deviceObj)
    : mDeviceObj(deviceObj), mMagnification(1.0), mGeneration(0) {
  EffekseerDevice *dev = ncbInstanceAdaptor<EffekseerDevice>::GetNativeInstance(
      mDeviceObj.AsObjectNoAddRef());
  if (!dev) {
    TVPThrowExceptionMessage(TJS_W("Invalid EffekseerDevice instance"));
  }
  mDeviceToken = dev->GetAliveToken();
}

EffekseerEffect::~EffekseerEffect() {
  clear();
  mDeviceToken.reset();
  mDeviceObj.Clear();
}

void EffekseerEffect::clear() {
  mEffect.Reset();
  mZip.reset();
  mFilename = ttstr();
  mMagnification = 1.0;
  mGeneration = 0;
  mMeta.Clear();
  mDynamicInputNames.clear();
  mDynamicInputDict.Clear();
}

// --- 付属情報 (effect.json) -------------------------------------------------

tTJSVariant EffekseerEffect::readMeta(ttstr name) {
  if (!mZip) return tTJSVariant();
  std::string entry;
  TVPUtf16ToUtf8(entry, name.c_str());
  std::vector<tjs_uint8> bytes;
  if (!mZip->read(entry, bytes)) return tTJSVariant();
  return ParseJson(bytes);
}

void EffekseerEffect::setDynamicInputNames(tTJSVariant names) {
  mDynamicInputNames.clear();
  mDynamicInputDict.Clear();
  if (names.Type() != tvtObject) return;

  iTJSDispatch2 *obj = names.AsObjectNoAddRef();
  if (!obj) return;

  // 配列なら要素を並べ直して持つ。辞書ならそのまま持って引くときに参照する。
  if (TJS_FAILED(obj->IsInstanceOf(0, NULL, NULL, TJS_W("Array"), obj))) {
    mDynamicInputDict = names;
    return;
  }

  tTJSVariant countVar;
  if (TJS_FAILED(obj->PropGet(0, TJS_W("count"), NULL, &countVar, obj))) return;
  const tjs_int count = (tjs_int)countVar;

  for (tjs_int i = 0; i < count; i++) {
    tTJSVariant item;
    if (TJS_FAILED(obj->PropGetByNum(0, i, &item, obj))) continue;

    if (item.Type() == tvtString) {
      // 名前だけ並べた形。並び順がそのまま入力番号になる。
      mDynamicInputNames.emplace_back(ttstr(item), i);
      continue;
    }

    tTJSVariant name = MemberOf(item, TJS_W("name"));
    if (name.Type() != tvtString) continue;
    tTJSVariant index = MemberOf(item, TJS_W("index"));
    mDynamicInputNames.emplace_back(
        ttstr(name), index.Type() == tvtVoid ? i : (tjs_int)index);
  }
}

tjs_int EffekseerEffect::findDynamicInput(ttstr name) const {
  for (const auto &entry : mDynamicInputNames) {
    if (entry.first == name) return entry.second;
  }
  if (mDynamicInputDict.Type() == tvtObject) {
    tTJSVariant index = MemberOf(mDynamicInputDict, name.c_str());
    if (index.Type() != tvtVoid) return (tjs_int)index;
  }
  return -1;
}

const Effekseer::EffectRef &EffekseerEffect::GetEffect() {
  // デバイスが作り直されていたら保持リソースは無効
  if (mEffect != nullptr && (!device() || mGeneration != device()->GetGeneration())) {
    clear();
  }
  return mEffect;
}

bool EffekseerEffect::isLoaded() { return GetEffect() != nullptr; }

//! 吉里吉里ストレージからファイル全体を読み込む
static void ReadWholeStorage(const ttstr &fullname, const ttstr &orig,
                             std::vector<tjs_uint8> &data) {
  iTJSBinaryStream *stream = TVPCreateStream(fullname, TJS_BS_READ);
  if (!stream) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: can't open effect file : %1"), orig);
  }
  try {
    const tjs_uint64 size = stream->GetSize();
    data.resize((size_t)size);
    if (size > 0 && stream->Read(data.data(), (tjs_uint)size) != (tjs_uint)size) {
      TVPThrowExceptionMessage(TJS_W("Effekseer: can't read effect file : %1"), orig);
    }
  } catch (...) {
    stream->Destruct();
    throw;
  }
  stream->Destruct();
}

void EffekseerEffect::doLoad(const ttstr &filename, tjs_real magnification,
                             const ttstr &entry) {
  clear();
  if (!device() || device()->GetManager() == nullptr) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: device is not ready"));
  }

  const ttstr fullname = TVPNormalizeStorageName(filename);

  std::vector<tjs_uint8> data;
  std::u16string materialPath;
  std::shared_ptr<EffekseerZip> zip;

  if (EffekseerZip::HasZipExtension(fullname)) {
    // .efkzip : エフェクト一式を固めた ZIP
    zip = std::make_shared<EffekseerZip>();
    if (!zip->open(fullname)) {
      TVPThrowExceptionMessage(TJS_W("Effekseer: can't open effect archive : %1"), filename);
    }
    // 展開対象のエントリ名。未指定なら .efkefc → .efk の順で最初のものを使う
    std::string name;
    if (!entry.IsEmpty()) {
      TVPUtf16ToUtf8(name, entry.c_str());
    } else {
      name = zip->findByExtension(".efkefc");
      if (name.empty()) name = zip->findByExtension(".efk");
    }
    if (name.empty() || !zip->read(name, data)) {
      TVPThrowExceptionMessage(
          TJS_W("Effekseer: effect data not found in archive : %1"), filename);
    }
    // 資材は「<ZIPのストレージ名>/<ZIP内パス>」として要求される。
    // KrkrFileInterface がこの形を ZIP 内から解決する。
    materialPath = TVPTtstrToU16(fullname + ttstr(TJS_W("/")));
  } else {
    ReadWholeStorage(fullname, filename, data);
    // エフェクト内の相対パス (テクスチャ/モデル等) の基準ディレクトリ
    materialPath = TVPTtstrToU16(TVPExtractStoragePath(fullname));
  }

  KrkrFileInterface *fileInterface = static_cast<KrkrFileInterface *>(
      device()->GetFileInterface().Get());
  if (zip && fileInterface) fileInterface->registerZip(zip);

  try {
    mEffect = Effekseer::Effect::Create(device()->GetManager(), data.data(),
                                        (int32_t)data.size(), (float)magnification,
                                        materialPath.c_str());
  } catch (...) {
    if (zip && fileInterface) fileInterface->unregisterZip(zip);
    throw;
  }
  // 資材は Effect::Create の中で読み終わっているので ZIP は閉じてよい。
  // ReloadResources のために参照だけ保持しておく。
  if (zip && fileInterface) fileInterface->unregisterZip(zip);

  if (mEffect == nullptr) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: failed to load effect : %1"), filename);
  }
  mZip = zip;
  mFilename = fullname;
  mMagnification = magnification;
  mGeneration = device()->GetGeneration();

  // ZIP に付属情報があれば読んでおく。動的パラメータの名前はそのまま取り込むので、
  // 読み込み側は何もしなくても setDynamicInputByName() が使える。
  if (mZip) {
    mMeta = readMeta(ttstr(TJS_W("effect.json")));
    setDynamicInputNames(MemberOf(mMeta, TJS_W("dynamicInputs")));
  }
}

tjs_error EffekseerEffect::load(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, EffekseerEffect *self) {
  if (numparams < 1) return TJS_E_BADPARAMCOUNT;
  if (!self) return TJS_E_NATIVECLASSCRASH;
  tjs_real magnification = 1.0;
  if (numparams >= 2 && param[1]->Type() != tvtVoid) {
    magnification = (tjs_real)*param[1];
  }
  ttstr entry;
  if (numparams >= 3 && param[2]->Type() != tvtVoid) {
    entry = ttstr(*param[2]);
  }
  self->doLoad(ttstr(*param[0]), magnification, entry);
  return TJS_S_OK;
}

tjs_int EffekseerEffect::getTermMin() {
  const Effekseer::EffectRef &effect = GetEffect();
  if (effect == nullptr) return 0;
  return (tjs_int)effect->CalculateTerm().TermMin;
}

tjs_int EffekseerEffect::getTermMax() {
  const Effekseer::EffectRef &effect = GetEffect();
  if (effect == nullptr) return 0;
  return (tjs_int)effect->CalculateTerm().TermMax;
}

void EffekseerEffect::unloadResources() {
  const Effekseer::EffectRef &effect = GetEffect();
  if (effect != nullptr) effect->UnloadResources();
}

void EffekseerEffect::reloadResources() {
  const Effekseer::EffectRef &effect = GetEffect();
  if (effect == nullptr) return;
  // .efkzip 由来なら資材解決のため読み込み中だけ ZIP を有効にする
  KrkrFileInterface *fileInterface =
      device() ? static_cast<KrkrFileInterface *>(device()->GetFileInterface().Get())
               : nullptr;
  if (mZip && fileInterface) fileInterface->registerZip(mZip);
  try {
    effect->ReloadResources();
  } catch (...) {
    if (mZip && fileInterface) fileInterface->unregisterZip(mZip);
    throw;
  }
  if (mZip && fileInterface) fileInterface->unregisterZip(mZip);
}

// ===========================================================================
// EffekseerPlayer
// ===========================================================================

EffekseerPlayer::EffekseerPlayer(tTJSVariant deviceObj)
    : mDeviceObj(deviceObj),
      mOwnEffect(nullptr),
      mHandle(-1),
      mPlaying(false),
      mRenderScale(1.0),
      mX(0.0), mY(0.0), mZ(0.0),
      mZoomX(1.0), mZoomY(1.0),
      mAngle(0.0), mRotX(0.0), mRotY(0.0),
      mSpeed(1.0),
      mColor(0xFFFFFFFF),
      mShown(true),
      mPaused(false) {
  EffekseerDevice *dev = ncbInstanceAdaptor<EffekseerDevice>::GetNativeInstance(
      mDeviceObj.AsObjectNoAddRef());
  if (!dev) {
    TVPThrowExceptionMessage(TJS_W("Invalid EffekseerDevice instance"));
  }
  mDeviceToken = dev->GetAliveToken();
}

EffekseerPlayer::~EffekseerPlayer() {
  stop();
  delete mOwnEffect;
  mOwnEffect = nullptr;
  mEffectObj.Clear();
  mDeviceToken.reset();
  mDeviceObj.Clear();
}

EffekseerEffect *EffekseerPlayer::currentEffectObject() {
  if (mOwnEffect) return mOwnEffect;
  if (mEffectObj.Type() == tvtObject) {
    return ncbInstanceAdaptor<EffekseerEffect>::GetNativeInstance(
        mEffectObj.AsObjectNoAddRef());
  }
  return nullptr;
}

Effekseer::EffectRef EffekseerPlayer::currentEffect() {
  EffekseerEffect *effect = currentEffectObject();
  return effect ? effect->GetEffect() : Effekseer::EffectRef();
}

bool EffekseerPlayer::isLoaded() { return currentEffect() != nullptr; }

void EffekseerPlayer::clear() {
  stop();
  delete mOwnEffect;
  mOwnEffect = nullptr;
  mEffectObj.Clear();
}

tjs_error EffekseerPlayer::load(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, EffekseerPlayer *self) {
  if (numparams < 1) return TJS_E_BADPARAMCOUNT;
  if (!self) return TJS_E_NATIVECLASSCRASH;
  tjs_real magnification = 1.0;
  if (numparams >= 2 && param[1]->Type() != tvtVoid) {
    magnification = (tjs_real)*param[1];
  }
  ttstr entry;
  if (numparams >= 3 && param[2]->Type() != tvtVoid) {
    entry = ttstr(*param[2]);
  }
  self->clear();
  // プレイヤー専用のエフェクトを内部生成する
  EffekseerEffect *effect = new EffekseerEffect(self->mDeviceObj);
  try {
    effect->doLoad(ttstr(*param[0]), magnification, entry);
  } catch (...) {
    delete effect;
    throw;
  }
  self->mOwnEffect = effect;
  return TJS_S_OK;
}

void EffekseerPlayer::loadEffect(tTJSVariant effect) {
  EffekseerEffect *instance = ncbInstanceAdaptor<EffekseerEffect>::GetNativeInstance(
      effect.AsObjectNoAddRef());
  if (!instance) {
    TVPThrowExceptionMessage(TJS_W("Invalid EffekseerEffect instance"));
  }
  clear();
  mEffectObj = effect;
}

tjs_error EffekseerPlayer::play(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, EffekseerPlayer *self) {
  if (!self) return TJS_E_NATIVECLASSCRASH;
  tjs_int startFrame = 0;
  if (numparams >= 1 && param[0]->Type() != tvtVoid) {
    startFrame = (tjs_int)*param[0];
  }

  Effekseer::EffectRef effect = self->currentEffect();
  if (effect == nullptr) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: effect is not loaded"));
  }
  const Effekseer::ManagerRef &manager = self->device()->GetManager();
  if (manager == nullptr) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: device is not ready"));
  }

  self->stop();

  Effekseer::Manager::PlayParameter playParam;
  playParam.Effect = effect;
  playParam.StartFrame = (int32_t)startFrame;
  self->mHandle = manager->Play(playParam);
  self->mPlaying = manager->Exists(self->mHandle);
  if (!self->mPlaying) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: failed to play effect (instance limit?)"));
  }

  // 保持しているパラメータを再適用する
  self->applyMatrix();
  manager->SetSpeed(self->mHandle, (float)self->mSpeed);
  manager->SetShown(self->mHandle, self->mShown);
  manager->SetPaused(self->mHandle, self->mPaused);
  manager->SetAllColor(self->mHandle,
                       Effekseer::Color((uint8_t)((self->mColor >> 16) & 0xFF),
                                        (uint8_t)((self->mColor >> 8) & 0xFF),
                                        (uint8_t)(self->mColor & 0xFF),
                                        (uint8_t)((self->mColor >> 24) & 0xFF)));
  return TJS_S_OK;
}

void EffekseerPlayer::stop() {
  if (device() && mPlaying) {
    const Effekseer::ManagerRef &manager = device()->GetManager();
    if (manager != nullptr) manager->StopEffect(mHandle);
  }
  mPlaying = false;
  mHandle = -1;
}

void EffekseerPlayer::stopRoot() {
  if (!device() || !mPlaying) return;
  const Effekseer::ManagerRef &manager = device()->GetManager();
  if (manager != nullptr) manager->StopRoot(mHandle);
}

bool EffekseerPlayer::isPlaying() {
  if (!device() || !mPlaying) return false;
  const Effekseer::ManagerRef &manager = device()->GetManager();
  if (manager == nullptr || !manager->Exists(mHandle)) {
    mPlaying = false;
    mHandle = -1;
  }
  return mPlaying;
}

void EffekseerPlayer::progress(tjs_real tick) {
  if (!isPlaying()) return;
  const Effekseer::ManagerRef &manager = device()->GetManager();
  const bool standalone = !device()->IsUpdating();
  if (standalone) manager->BeginUpdate();
  manager->UpdateHandle(mHandle, device()->TickToFrame(tick));
  if (standalone) manager->EndUpdate();
  isPlaying();  // 消滅していたら状態を落とす
}

void EffekseerPlayer::moveToFrame(tjs_real frame) {
  if (!isPlaying()) return;
  device()->GetManager()->UpdateHandleToMoveToFrame(mHandle, (float)frame);
  isPlaying();
}

void EffekseerPlayer::render() {
  if (!isPlaying()) return;
  // 行列などのパラメータは setter 時点で Effekseer 側へ反映済み。
  // 描画は更新済み(Flip 済み)のスナップショットに対して行われる。
  device()->GetManager()->DrawHandle(mHandle);
}

// --- 配置 -----------------------------------------------------------------

void EffekseerPlayer::applyMatrix() {
  if (!device() || !mPlaying) return;
  const Effekseer::ManagerRef &manager = device()->GetManager();
  if (manager == nullptr) return;

  // 内側の変換 (スクリーン座標系での 平行移動 * 回転 * 拡縮)
  const double rad = mAngle * 3.14159265358979323846 / 180.0;
  const double cs = std::cos(rad), sn = std::sin(rad);
  const double i11 = mZoomX * cs, i12 = -mZoomY * sn, i13 = mX;
  const double i21 = mZoomX * sn, i22 = mZoomY * cs, i23 = mY;

  // 外側の変換 (setRenderMatrix / setRenderScale)
  const double o11 = mMtx.m11 * mRenderScale, o12 = mMtx.m12 * mRenderScale;
  const double o21 = mMtx.m21 * mRenderScale, o22 = mMtx.m22 * mRenderScale;

  // 合成 (スクリーン座標系のアフィン変換)
  const double a11 = o11 * i11 + o12 * i21;
  const double a12 = o11 * i12 + o12 * i22;
  const double a13 = o11 * i13 + o12 * i23 + mMtx.m13;
  const double a21 = o21 * i11 + o22 * i21;
  const double a22 = o21 * i12 + o22 * i22;
  const double a23 = o21 * i13 + o22 * i23 + mMtx.m23;

  // Effekseer のワールド座標系 (Y上向き) へ変換する。
  // 画面中央原点の (x, y) <-> world(x, -y) なので、線形部は diag(1,-1) による
  // 共役変換となり行列式は保たれる (鏡像にはならない)。
  Effekseer::Matrix43 mat;
  mat.Value[0][0] = (float)a11;  mat.Value[0][1] = (float)-a21; mat.Value[0][2] = 0.0f;
  mat.Value[1][0] = (float)-a12; mat.Value[1][1] = (float)a22;  mat.Value[1][2] = 0.0f;
  mat.Value[2][0] = 0.0f;        mat.Value[2][1] = 0.0f;        mat.Value[2][2] = 1.0f;
  mat.Value[3][0] = (float)a13;  mat.Value[3][1] = (float)-a23; mat.Value[3][2] = (float)mZ;

  if (mRotX != 0.0 || mRotY != 0.0) {
    // X/Y 軸回転は Effekseer 側の回転行列を左から掛ける
    Effekseer::Matrix43 rot, composed;
    rot.RotationXYZ((float)(mRotX * 3.14159265358979323846 / 180.0),
                    (float)(mRotY * 3.14159265358979323846 / 180.0), 0.0f);
    Effekseer::Matrix43::Multiple(composed, rot, mat);
    mat = composed;
  }

  manager->SetMatrix(mHandle, mat);
}

void EffekseerPlayer::setRenderMatrix(float m11, float m12, float m13,
                                      float m21, float m22, float m23) {
  mMtx.set(m11, m12, m13, m21, m22, m23);
  applyMatrix();
}

void EffekseerPlayer::setRenderScale(tjs_real scale) {
  mRenderScale = scale;
  applyMatrix();
}

tTJSVariant EffekseerPlayer::getRenderMatrix() {
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();
  DictSet(obj, TJS_W("m11"), tTJSVariant((tjs_real)mMtx.m11));
  DictSet(obj, TJS_W("m12"), tTJSVariant((tjs_real)mMtx.m12));
  DictSet(obj, TJS_W("m13"), tTJSVariant((tjs_real)mMtx.m13));
  DictSet(obj, TJS_W("m21"), tTJSVariant((tjs_real)mMtx.m21));
  DictSet(obj, TJS_W("m22"), tTJSVariant((tjs_real)mMtx.m22));
  DictSet(obj, TJS_W("m23"), tTJSVariant((tjs_real)mMtx.m23));
  return DictResult(obj);
}

void EffekseerPlayer::setCoord(tjs_real x, tjs_real y) {
  mX = x; mY = y;
  applyMatrix();
}

void EffekseerPlayer::setLeft(tjs_real x) { mX = x; applyMatrix(); }
void EffekseerPlayer::setTop(tjs_real y) { mY = y; applyMatrix(); }
void EffekseerPlayer::setZ(tjs_real z) { mZ = z; applyMatrix(); }

tTJSVariant EffekseerPlayer::getCoord() {
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();
  DictSet(obj, TJS_W("x"), tTJSVariant(mX));
  DictSet(obj, TJS_W("y"), tTJSVariant(mY));
  DictSet(obj, TJS_W("z"), tTJSVariant(mZ));
  return DictResult(obj);
}

void EffekseerPlayer::setZoom(tjs_real zx, tjs_real zy) {
  mZoomX = zx; mZoomY = zy;
  applyMatrix();
}

void EffekseerPlayer::setZoomX(tjs_real v) { mZoomX = v; applyMatrix(); }
void EffekseerPlayer::setZoomY(tjs_real v) { mZoomY = v; applyMatrix(); }
void EffekseerPlayer::setAngleDeg(tjs_real deg) { mAngle = deg; applyMatrix(); }

tTJSVariant EffekseerPlayer::getZoom() {
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();
  DictSet(obj, TJS_W("x"), tTJSVariant(mZoomX));
  DictSet(obj, TJS_W("y"), tTJSVariant(mZoomY));
  return DictResult(obj);
}

void EffekseerPlayer::setAngleRad(tjs_real rad) {
  mAngle = rad * 180.0 / 3.14159265358979323846;
  applyMatrix();
}

tjs_real EffekseerPlayer::getAngleRad() const {
  return mAngle * 3.14159265358979323846 / 180.0;
}

void EffekseerPlayer::setRotate(tjs_real x, tjs_real y, tjs_real z) {
  mRotX = x; mRotY = y; mAngle = z;
  applyMatrix();
}

tTJSVariant EffekseerPlayer::getRotate() {
  iTJSDispatch2 *obj = CreateDict();
  if (!obj) return tTJSVariant();
  DictSet(obj, TJS_W("x"), tTJSVariant(mRotX));
  DictSet(obj, TJS_W("y"), tTJSVariant(mRotY));
  DictSet(obj, TJS_W("z"), tTJSVariant(mAngle));
  return DictResult(obj);
}

// --- 再生パラメータ -------------------------------------------------------

void EffekseerPlayer::setSpeed(tjs_real speed) {
  mSpeed = speed;
  if (isPlaying()) device()->GetManager()->SetSpeed(mHandle, (float)speed);
}

tjs_real EffekseerPlayer::getSpeed() {
  if (isPlaying()) return (tjs_real)device()->GetManager()->GetSpeed(mHandle);
  return mSpeed;
}

void EffekseerPlayer::setColor(tjs_uint32 argb) {
  mColor = argb;
  if (isPlaying()) {
    device()->GetManager()->SetAllColor(
        mHandle, Effekseer::Color((uint8_t)((argb >> 16) & 0xFF),
                                  (uint8_t)((argb >> 8) & 0xFF),
                                  (uint8_t)(argb & 0xFF),
                                  (uint8_t)((argb >> 24) & 0xFF)));
  }
}

void EffekseerPlayer::setPaused(bool state) {
  mPaused = state;
  if (isPlaying()) device()->GetManager()->SetPaused(mHandle, state);
}

bool EffekseerPlayer::getPaused() {
  if (isPlaying()) return device()->GetManager()->GetPaused(mHandle);
  return mPaused;
}

void EffekseerPlayer::setShown(bool state) {
  mShown = state;
  if (isPlaying()) device()->GetManager()->SetShown(mHandle, state);
}

bool EffekseerPlayer::getShown() {
  if (isPlaying()) return device()->GetManager()->GetShown(mHandle);
  return mShown;
}

void EffekseerPlayer::setSpawnDisabled(bool state) {
  if (isPlaying()) device()->GetManager()->SetSpawnDisabled(mHandle, state);
}

bool EffekseerPlayer::getSpawnDisabled() {
  if (isPlaying()) return device()->GetManager()->GetSpawnDisabled(mHandle);
  return false;
}

void EffekseerPlayer::setTargetLocation(tjs_real x, tjs_real y, tjs_real z) {
  if (isPlaying()) {
    // 配置と同じくスクリーン座標で受けてワールドへ変換する
    device()->GetManager()->SetTargetLocation(mHandle, (float)x, (float)-y, (float)z);
  }
}

void EffekseerPlayer::setRandomSeed(tjs_int seed) {
  if (isPlaying()) device()->GetManager()->SetRandomSeed(mHandle, (int32_t)seed);
}

void EffekseerPlayer::setLayer(tjs_int layer) {
  if (isPlaying()) device()->GetManager()->SetLayer(mHandle, (int32_t)layer);
}

tjs_int EffekseerPlayer::getLayer() {
  if (isPlaying()) return (tjs_int)device()->GetManager()->GetLayer(mHandle);
  return 0;
}

void EffekseerPlayer::setDynamicInput(tjs_int index, tjs_real value) {
  if (isPlaying()) {
    device()->GetManager()->SetDynamicInput(mHandle, (int32_t)index, (float)value);
  }
}

tjs_real EffekseerPlayer::getDynamicInput(tjs_int index) {
  if (isPlaying()) {
    return (tjs_real)device()->GetManager()->GetDynamicInput(mHandle, (int32_t)index);
  }
  return 0.0;
}

void EffekseerPlayer::setDynamicInputByName(ttstr name, tjs_real value) {
  EffekseerEffect *effect = currentEffectObject();
  const tjs_int index = effect ? effect->findDynamicInput(name) : -1;
  if (index < 0) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: unknown dynamic input : %1"), name);
  }
  setDynamicInput(index, value);
}

tjs_real EffekseerPlayer::getDynamicInputByName(ttstr name) {
  EffekseerEffect *effect = currentEffectObject();
  const tjs_int index = effect ? effect->findDynamicInput(name) : -1;
  if (index < 0) {
    TVPThrowExceptionMessage(TJS_W("Effekseer: unknown dynamic input : %1"), name);
  }
  return getDynamicInput(index);
}

tTJSVariant EffekseerPlayer::getMeta() {
  EffekseerEffect *effect = currentEffectObject();
  return effect ? effect->getMeta() : tTJSVariant();
}

tTJSVariant EffekseerPlayer::readMeta(ttstr name) {
  EffekseerEffect *effect = currentEffectObject();
  return effect ? effect->readMeta(name) : tTJSVariant();
}

tjs_int EffekseerPlayer::findDynamicInput(ttstr name) {
  EffekseerEffect *effect = currentEffectObject();
  return effect ? effect->findDynamicInput(name) : -1;
}

void EffekseerPlayer::sendTrigger(tjs_int index) {
  if (isPlaying()) device()->GetManager()->SendTrigger(mHandle, (int32_t)index);
}

tjs_int EffekseerPlayer::getInstanceCount() {
  if (isPlaying()) return (tjs_int)device()->GetManager()->GetInstanceCount(mHandle);
  return 0;
}

// ===========================================================================
// TJS への登録
// ===========================================================================

#define ENUM(n) Variant(#n, (int)n)

// 同梱コンポーネントのライセンスを本体収集機構へ登録
// (LicensesGen.cpp = licenses/manifest.json から生成)
extern void RegisterKrkrEffekseerLicenses();
NCB_PRE_REGIST_CALLBACK(RegisterKrkrEffekseerLicenses);

NCB_REGISTER_CLASS(EffekseerDevice) {
  ENUM(EffekseerProjectionOrthographic);
  ENUM(EffekseerProjectionPerspective);

  NCB_CONSTRUCTOR((tTJSVariant));

  NCB_METHOD(onBeginScene);
  NCB_METHOD(onEndScene);
  NCB_METHOD(update);
  NCB_METHOD(beginUpdate);
  NCB_METHOD(endUpdate);
  NCB_METHOD(onLostDevice);
  NCB_METHOD(onResetDevice);
  NCB_METHOD(stopAll);

  NCB_METHOD(setCapacity);
  NCB_PROPERTY_RO(instanceMax, getInstanceMax);
  NCB_PROPERTY_RO(squareMaxCount, getSquareMaxCount);
  NCB_PROPERTY(premultipliedAlpha, getPremultipliedAlpha, setPremultipliedAlpha);

  NCB_PROPERTY(projectionMode, getProjectionMode, setProjectionMode);
  NCB_METHOD(setPerspective);
  NCB_METHOD(setOrthographic);
  NCB_METHOD(setCamera);
  NCB_METHOD(resetCamera);

  NCB_PROPERTY(frameRate, getFrameRate, setFrameRate);
  NCB_PROPERTY(restorationOfStates, getRestorationOfStates, setRestorationOfStates);
  NCB_PROPERTY(verbose, getVerbose, setVerbose);
  NCB_PROPERTY(clearDepth, getClearDepth, setClearDepth);
  NCB_METHOD(getGLError);
  NCB_PROPERTY_RO(glState, getGLState);
  NCB_METHOD(probeFrameBuffer);

  NCB_PROPERTY_RO(surfaceWidth, getSurfaceWidth);
  NCB_PROPERTY_RO(surfaceHeight, getSurfaceHeight);
  NCB_PROPERTY_RO(totalInstanceCount, getTotalInstanceCount);
  NCB_PROPERTY_RO(drawCallCount, getDrawCallCount);
  NCB_PROPERTY_RO(drawVertexCount, getDrawVertexCount);
  NCB_PROPERTY_RO(deviceInfo, getDeviceInfo);
};

NCB_REGISTER_CLASS(EffekseerEffect) {
  NCB_CONSTRUCTOR((tTJSVariant));

  NCB_PROPERTY_RO(device, getDevice);

  RawCallback(TJS_W("load"), &Class::load, 0);
  NCB_METHOD(clear);
  NCB_METHOD(unloadResources);
  NCB_METHOD(reloadResources);

  NCB_PROPERTY_RO(loaded, isLoaded);
  NCB_PROPERTY_RO(filename, getFilename);
  NCB_PROPERTY_RO(magnification, getMagnification);
  NCB_PROPERTY_RO(meta, getMeta);
  NCB_METHOD(readMeta);
  NCB_METHOD(findDynamicInput);
  NCB_METHOD(setDynamicInputNames);
  NCB_METHOD(findDynamicInput);
  NCB_PROPERTY_RO(termMin, getTermMin);
  NCB_PROPERTY_RO(termMax, getTermMax);
};

NCB_REGISTER_CLASS(EffekseerPlayer) {
  NCB_CONSTRUCTOR((tTJSVariant));

  NCB_PROPERTY_RO(device, getDevice);
  NCB_PROPERTY_RO(effect, getEffect);

  RawCallback(TJS_W("load"), &Class::load, 0);
  NCB_METHOD(loadEffect);
  NCB_METHOD(clear);
  NCB_PROPERTY_RO(loaded, isLoaded);

  RawCallback(TJS_W("play"), &Class::play, 0);
  NCB_METHOD(stop);
  NCB_METHOD(stopRoot);
  NCB_METHOD(progress);
  NCB_METHOD(moveToFrame);
  NCB_METHOD(render);
  NCB_PROPERTY_RO(playing, isPlaying);

  NCB_METHOD(setRenderMatrix);
  NCB_METHOD(getRenderMatrix);
  NCB_METHOD(setRenderScale);
  NCB_METHOD(getRenderScale);
  NCB_PROPERTY(renderScale, getRenderScale, setRenderScale);

  NCB_METHOD(setCoord);
  NCB_METHOD(getCoord);
  NCB_PROPERTY(left, getLeft, setLeft);
  NCB_PROPERTY(top, getTop, setTop);
  NCB_PROPERTY(z, getZ, setZ);

  NCB_METHOD(setZoom);
  NCB_METHOD(getZoom);
  NCB_PROPERTY(zoomX, getZoomX, setZoomX);
  NCB_PROPERTY(zoomY, getZoomY, setZoomY);

  NCB_METHOD(setAngleDeg);
  NCB_METHOD(getAngleDeg);
  NCB_METHOD(setAngleRad);
  NCB_METHOD(getAngleRad);
  NCB_PROPERTY(angle, getAngleDeg, setAngleDeg);
  NCB_METHOD(setRotate);
  NCB_METHOD(getRotate);

  NCB_METHOD(setSpeed);
  NCB_METHOD(getSpeed);
  NCB_PROPERTY(speed, getSpeed, setSpeed);
  NCB_PROPERTY(color, getColor, setColor);
  NCB_PROPERTY(paused, getPaused, setPaused);
  NCB_PROPERTY(shown, getShown, setShown);
  NCB_PROPERTY(spawnDisabled, getSpawnDisabled, setSpawnDisabled);
  NCB_PROPERTY(layer, getLayer, setLayer);

  NCB_METHOD(setTargetLocation);
  NCB_METHOD(setRandomSeed);
  NCB_METHOD(setDynamicInput);
  NCB_METHOD(getDynamicInput);
  NCB_METHOD(setDynamicInputByName);
  NCB_METHOD(getDynamicInputByName);
  NCB_PROPERTY_RO(meta, getMeta);
  NCB_METHOD(readMeta);
  NCB_METHOD(findDynamicInput);
  NCB_METHOD(sendTrigger);

  NCB_PROPERTY_RO(instanceCount, getInstanceCount);
};
