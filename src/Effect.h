#ifndef __KRKR_EFFEKSEER_CLASS__
#define __KRKR_EFFEKSEER_CLASS__

#include <Effekseer.h>
#include <EffekseerRendererGL.h>
#ifdef KRKREFFEKSEER_GPU
#include <EffekseerRendererSDLGPU.h>
#endif

#include <memory>
#include <string>

class EffekseerEffect;
class EffekseerPlayer;
class EffekseerZip;

// 投影モード
enum {
  EffekseerProjectionOrthographic = 0,  //< 平行投影 (2D配置向け・既定)
  EffekseerProjectionPerspective  = 1,  //< 透視投影 (奥行きによる拡縮あり)
};

/**
 * 画面配置用の 2D アフィン変換
 * 画面中央を原点とするピクセル座標 (X右 / Y下) で表現する。
 * M2Motion / Live2D プラグインと同じ流儀。
 *   X' = m11*x + m12*y + m13
 *   Y' = m21*x + m22*y + m23
 */
class EffekseerMatrix {
 public:
  EffekseerMatrix() : m11(1), m12(0), m13(0), m21(0), m22(1), m23(0) {}

  void set(float m11, float m12, float m13, float m21, float m22, float m23) {
    this->m11 = m11; this->m12 = m12; this->m13 = m13;
    this->m21 = m21; this->m22 = m22; this->m23 = m23;
  }

  float m11, m12, m13;
  float m21, m22, m23;
};

/**
 * 描画デバイス
 * OpenGL(ES) コンテキストごとに 1 つ生成する。
 * Effekseer のマネージャ (インスタンス管理) とレンダラを保持する。
 */
class EffekseerDevice {
  friend class EffekseerEffect;
  friend class EffekseerPlayer;

 public:
  /**
   * デバイス生存トークン。
   * EffekseerEffect / EffekseerPlayer はデバイスへの生ポインタではなくこれを持つ。
   * TJS 側で device を先に invalidate されても、中身が nullptr になるだけで
   * ぶら下がりポインタにはならない。
   */
  using AliveToken = std::shared_ptr<EffekseerDevice *>;

  EffekseerDevice(tTJSVariant glbase);
  ~EffekseerDevice();

  const AliveToken &GetAliveToken() const { return mAliveToken; }

  // --- フレーム処理 -------------------------------------------------
  void onBeginScene(tjs_int surfaceWidth, tjs_int surfaceHeight);
  void onEndScene();

  void update(tjs_real tick);   //< 全エフェクトをまとめて進行 (tick: ミリ秒)
  void beginUpdate();           //< プレイヤー個別進行の開始
  void endUpdate();             //< プレイヤー個別進行の終了

  void onLostDevice();
  void onResetDevice();

  // --- 容量設定 (エフェクト読み込み前に呼ぶこと) ---------------------
  void setCapacity(tjs_int instanceMax, tjs_int squareMaxCount);
  tjs_int getInstanceMax() const { return mInstanceMax; }
  tjs_int getSquareMaxCount() const { return mSquareMaxCount; }
  void setPremultipliedAlpha(bool state);
  bool getPremultipliedAlpha() const { return mPremultipliedAlpha; }

  // --- 投影・カメラ -------------------------------------------------
  void setProjectionMode(tjs_int mode);
  tjs_int getProjectionMode() const { return mProjectionMode; }
  void setPerspective(tjs_real fovDegree, tjs_real znear, tjs_real zfar);
  void setOrthographic(tjs_real znear, tjs_real zfar);
  void setCamera(tjs_real px, tjs_real py, tjs_real pz,
                 tjs_real tx, tjs_real ty, tjs_real tz);
  void resetCamera();

  // --- 各種設定 -----------------------------------------------------
  void setFrameRate(tjs_real fps);
  tjs_real getFrameRate() const { return mFrameRate; }
  void setRestorationOfStates(bool state);
  bool getRestorationOfStates() const { return mRestorationOfStates; }

  //! 資材のオープン結果や Effekseer の詳細ログを吉里吉里のログへ出す (既定 false)
  void setVerbose(bool state);
  bool getVerbose() const;

  //! 直近の GL エラーコードを取得する (読み出すとクリアされる。0 ならエラーなし)
  tjs_int getGLError();

  //! 現在の GL ステートを辞書で返す (描画されない原因の切り分け用)
  tTJSVariant getGLState();

  //! 現在のフレームバッファを実際に読み戻して内容を要約する (切り分け用)
  tTJSVariant probeFrameBuffer();

  //! onBeginScene で深度バッファをクリアするか (既定 true)
  void setClearDepth(bool state) { mClearDepth = state; }
  bool getClearDepth() const { return mClearDepth; }

  // --- 情報参照 -----------------------------------------------------
  tjs_int getSurfaceWidth() const { return mSurfaceWidth; }
  tjs_int getSurfaceHeight() const { return mSurfaceHeight; }
  tjs_int getTotalInstanceCount();
  tjs_int getDrawCallCount();
  tjs_int getDrawVertexCount();
  tTJSVariant getDeviceInfo();

  void stopAll();

  // --- 内部用 -------------------------------------------------------
  const Effekseer::ManagerRef &GetManager() const { return mManager; }
  const EffekseerRenderer::RendererRef &GetRenderer() const { return mRenderer; }

  //! GPU モード (本体の SDL_GPU) で描いているか
  bool IsGpu() const { return mGpu; }
  const Effekseer::FileInterfaceRef &GetFileInterface() const { return mFileInterface; }

  //! setCapacity 等で内部を作り直すたびに増える。
  //! Effect / Player はこの値を覚えており、食い違ったら保持リソースを破棄する。
  tjs_uint32 GetGeneration() const { return mGeneration; }

  bool IsUpdating() const { return mUpdating; }

  //! ミリ秒を Effekseer のフレーム数 (60fps基準) へ変換
  float TickToFrame(tjs_real tick) const {
    return (float)(tick * mFrameRate / 1000.0);
  }

 private:
  void create();
  void destroy();
  void updateMatrices();
  void clearDepthBuffer();
  bool beginGpuScene();
  void endGpuScene();

  Effekseer::ManagerRef mManager;
  EffekseerRenderer::RendererRef mRenderer;       //< GL 版 / GPU 版の共通部分
  EffekseerRendererGL::RendererRef mGLRenderer;   //< GL 版のときだけ
  bool mGpu = false;                              //< GPU モード (SDL_GPU) で描く
#ifdef KRKREFFEKSEER_GPU
  EffekseerRendererSDLGPU::RendererRef mGpuRenderer;
  void *mGpuDepth = nullptr;                      //< SDL_GPUTexture* (自前の深度バッファ)
  tjs_uint32 mGpuDepthFormat = 0;                 //< SDL_GPUTextureFormat
  tjs_uint32 mGpuDepthW = 0, mGpuDepthH = 0;
  bool mGpuExternal = false;                      //< TVPGpuBeginExternal 中
#endif
  Effekseer::Backend::GraphicsDeviceRef mGraphicsDevice;
  Effekseer::FileInterfaceRef mFileInterface;

  tjs_int mSurfaceWidth;
  tjs_int mSurfaceHeight;
  tjs_int mInstanceMax;
  tjs_int mSquareMaxCount;
  bool mPremultipliedAlpha;

  tjs_int mProjectionMode;
  tjs_real mFov;      //< 透視投影の垂直画角(度)
  tjs_real mZNear;
  tjs_real mZFar;
  bool mCameraSpecified;
  tjs_real mCameraPos[3];
  tjs_real mCameraTarget[3];

  tjs_real mFrameRate;
  bool mRestorationOfStates;
  bool mClearDepth;
  bool mUpdating;
  bool mRendering;
  tjs_uint32 mGeneration;
  AliveToken mAliveToken;
};

/**
 * エフェクト素材
 * .efk / .efkefc を読み込んで保持する。複数の EffekseerPlayer で共有できる。
 * テクスチャ等の資材を持つためデバイス (GLコンテキスト) が必要。
 */
class EffekseerEffect {
  friend class EffekseerPlayer;

 public:
  EffekseerEffect(tTJSVariant device);
  virtual ~EffekseerEffect();

  tTJSVariant getDevice() const { return mDeviceObj; }

  //! load(filename [, magnification [, entry]])
  //! filename が .efkzip の場合は ZIP 内のエフェクトを読む
  //! (entry 省略時は ZIP 内の最初の .efkefc / .efk)
  static tjs_error load(tTJSVariant *result, tjs_int numparams,
                        tTJSVariant **param, EffekseerEffect *self);

  void clear();
  bool isLoaded();

  ttstr getFilename() const { return mFilename; }
  tjs_real getMagnification() const { return mMagnification; }

  //! エフェクトの想定再生長 (フレーム数)
  tjs_int getTermMin();
  tjs_int getTermMax();

  //! テクスチャ等を破棄/再読込する
  void unloadResources();
  void reloadResources();

  /**
   * .efkzip に同梱された付属情報 (effect.json)
   *
   * エフェクトのバイナリには「動的パラメータの名前」が残らない。入るのは
   * 既定値とコンパイル済みのコードだけで、番号でしか触れない。そこで名前と
   * 番号の対応や、同梱した軌道の一覧を JSON で持たせておく約束にしてある。
   * .efkzip を読んだ時点で自動的に解釈し、辞書として持つ (無ければ void)。
   *
   * 決まっているのは effect.json という名前と、次の 2 つの意味づけだけ:
   *   dynamicInputs … [ %[ name:"emitter.x", index:0 ], ... ]
   *                   setDynamicInputByName() の対応表として自動で取り込む
   *   motions       … [ %[ name:"...", file:"motion/....json", ... ], ... ]
   * 残りは解釈せずそのまま渡すので、組み込み側で好きに使える。
   */
  tTJSVariant getMeta() const { return mMeta; }

  /**
   * .efkzip 内の JSON ファイルを読んで辞書 / 配列として返す
   * @param name ZIP 内のパス ("motion/swing.json" など)
   * @return 解釈できなければ void
   */
  tTJSVariant readMeta(ttstr name);

  /**
   * 動的パラメータの名前と入力番号の対応を差し替える
   *
   * .efkzip なら effect.json から自動で入るので、普通は呼ばなくてよい。
   * .efk / .efkefc を直接読んだ場合や、名前を付け替えたい場合に使う。
   *
   * 受け付ける形は 2 通り:
   *   配列 … 要素が %[ name:"emitter.x", index:0 ] の辞書、または名前の文字列
   *          (文字列だけなら並び順がそのまま入力番号になる)
   *   辞書 … %[ "emitter.x" => 0 ] のように名前から番号を引ける形
   * void を渡すと登録を消す。
   */
  void setDynamicInputNames(tTJSVariant names);

  //! 登録した対応から入力番号を引く。見つからなければ -1
  tjs_int findDynamicInput(ttstr name) const;

 protected:
  void doLoad(const ttstr &filename, tjs_real magnification,
              const ttstr &entry = ttstr());
  const Effekseer::EffectRef &GetEffect();

  //! デバイスは先に破棄されうるので毎回トークン越しに参照する
  EffekseerDevice *device() const {
    return mDeviceToken ? *mDeviceToken : nullptr;
  }

  tTJSVariant mDeviceObj;
  EffekseerDevice::AliveToken mDeviceToken;
  Effekseer::EffectRef mEffect;
  //! .efkzip から読んだ場合のアーカイブ (reloadResources 用に保持)
  std::shared_ptr<EffekseerZip> mZip;
  ttstr mFilename;
  tjs_real mMagnification;
  tjs_uint32 mGeneration;

  //! effect.json (.efkzip のとき自動で読む)
  tTJSVariant mMeta;
  //! 配列で登録された名前と入力番号の対応
  std::vector<std::pair<ttstr, tjs_int>> mDynamicInputNames;
  //! 辞書で登録された場合は引くときにそのまま参照する
  tTJSVariant mDynamicInputDict;
};

/**
 * 再生用プレイヤー
 * エフェクト 1 インスタンスの再生・配置・描画を担当する。
 */
class EffekseerPlayer {
 public:
  EffekseerPlayer(tTJSVariant device);
  virtual ~EffekseerPlayer();

  tTJSVariant getDevice() const { return mDeviceObj; }
  tTJSVariant getEffect() const { return mEffectObj; }

  // --- 読み込み -----------------------------------------------------
  //! load(filename [, magnification]) : 自前でエフェクトを読み込む
  static tjs_error load(tTJSVariant *result, tjs_int numparams,
                        tTJSVariant **param, EffekseerPlayer *self);
  //! 読み込み済みの EffekseerEffect を割り当てる
  void loadEffect(tTJSVariant effect);
  void clear();
  bool isLoaded();

  // --- 再生制御 -----------------------------------------------------
  //! play([startFrame])
  static tjs_error play(tTJSVariant *result, tjs_int numparams,
                        tTJSVariant **param, EffekseerPlayer *self);
  void stop();      //< 即時停止
  void stopRoot();  //< 新規生成のみ停止し、残ったパーティクルは自然消滅させる
  bool isPlaying();

  void progress(tjs_real tick);       //< tick(ミリ秒)ぶん進行
  void moveToFrame(tjs_real frame);   //< 指定フレームへ移動 (低速)

  void render();                      //< 描画 (GLコンテキスト上で実行すること)

  // --- 画面配置 (画面中央原点 / X右・Y下 / ピクセル) -------------------
  // 配置系の setter は Effekseer 側インスタンスへ即座に反映する。
  // (Effekseer は更新処理の中で行列を各パーティクルへ配るので、
  //  progress / update より前に設定されている必要がある)
  void setRenderMatrix(float m11, float m12, float m13,
                       float m21, float m22, float m23);
  tTJSVariant getRenderMatrix();
  void setRenderScale(tjs_real scale);
  tjs_real getRenderScale() const { return mRenderScale; }

  void setCoord(tjs_real x, tjs_real y);
  tTJSVariant getCoord();
  void setLeft(tjs_real x);
  tjs_real getLeft() const { return mX; }
  void setTop(tjs_real y);
  tjs_real getTop() const { return mY; }
  void setZ(tjs_real z);
  tjs_real getZ() const { return mZ; }

  void setZoom(tjs_real zx, tjs_real zy);
  tTJSVariant getZoom();
  void setZoomX(tjs_real v);
  tjs_real getZoomX() const { return mZoomX; }
  void setZoomY(tjs_real v);
  tjs_real getZoomY() const { return mZoomY; }

  void setAngleDeg(tjs_real deg);
  tjs_real getAngleDeg() const { return mAngle; }
  void setAngleRad(tjs_real rad);
  tjs_real getAngleRad() const;

  //! 3軸回転(度)。Z は setAngleDeg と同じ画面内回転に対応する。
  void setRotate(tjs_real x, tjs_real y, tjs_real z);
  tTJSVariant getRotate();

  // --- 再生パラメータ -----------------------------------------------
  void setSpeed(tjs_real speed);
  tjs_real getSpeed();
  void setColor(tjs_uint32 argb);
  tjs_uint32 getColor() const { return mColor; }
  void setPaused(bool state);
  bool getPaused();
  void setShown(bool state);
  bool getShown();
  void setSpawnDisabled(bool state);
  bool getSpawnDisabled();
  void setTargetLocation(tjs_real x, tjs_real y, tjs_real z);
  void setRandomSeed(tjs_int seed);
  void setLayer(tjs_int layer);
  tjs_int getLayer();

  //! エフェクト内の「動的パラメータ」(Effekseer エディタの Dynamic Input)
  void setDynamicInput(tjs_int index, tjs_real value);
  tjs_real getDynamicInput(tjs_int index);
  //! 同上を名前で。対応は .efkzip の effect.json から自動で入る
  void setDynamicInputByName(ttstr name, tjs_real value);
  tjs_real getDynamicInputByName(ttstr name);

  //! 再生している素材の付属情報。player.load() で読んだ場合も触れるよう橋渡しする
  tTJSVariant getMeta();
  tTJSVariant readMeta(ttstr name);
  //! 名前を差し込めるかどうかの確認用。知らない名前なら -1
  tjs_int findDynamicInput(ttstr name);
  //! エフェクト内のトリガー送出
  void sendTrigger(tjs_int index);

  tjs_int getInstanceCount();

 private:
  void applyMatrix();
  Effekseer::EffectRef currentEffect();
  //! 名前の対応表を引くために、素材オブジェクトそのものが要る
  EffekseerEffect *currentEffectObject();

  //! デバイスは先に破棄されうるので毎回トークン越しに参照する
  EffekseerDevice *device() const {
    return mDeviceToken ? *mDeviceToken : nullptr;
  }

  tTJSVariant mDeviceObj;
  EffekseerDevice::AliveToken mDeviceToken;

  tTJSVariant mEffectObj;   //< 共有 EffekseerEffect (loadEffect 指定時)
  EffekseerEffect *mOwnEffect;  //< load() で自前生成したエフェクト

  Effekseer::Handle mHandle;
  bool mPlaying;

  EffekseerMatrix mMtx;
  tjs_real mRenderScale;
  tjs_real mX, mY, mZ;
  tjs_real mZoomX, mZoomY;
  tjs_real mAngle;       //< 画面内回転(度)
  tjs_real mRotX, mRotY; //< 追加の3軸回転(度)
  tjs_real mSpeed;
  tjs_uint32 mColor;
  bool mShown;
  bool mPaused;
};

#endif  // __KRKR_EFFEKSEER_CLASS__
