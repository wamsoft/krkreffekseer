# krkreffekseer — 吉里吉里Z 用 Effekseer プラグイン

[Effekseer](https://effekseer.github.io/) で作成したエフェクトプロジェクト
(`.efk` / `.efkefc`) を、吉里吉里Z (TJS) 上で再生・描画するプラグインです。
描画は吉里吉里側が用意した **OpenGL ES コンテキスト**に対して行います。

インターフェースは同ワークスペースの Live2D プラグイン (`krkrlive2d`) と同じ流儀の、
Device / 素材 / Player の 3 クラス構成です。

| クラス | 役割 |
|---|---|
| `EffekseerDevice` | GLコンテキストごとに 1 つ。フレームの更新と描画を挟む |
| `EffekseerEffect` | 読み込み済みのエフェクト素材。複数プレイヤーで共有可能 |
| `EffekseerPlayer` | エフェクト 1 インスタンスの再生・配置・描画 |

全 API・引数の詳細は **[`manual.tjs`](manual.tjs)** を参照してください。

### GL コンテキストの提供元 (oglbase)

`EffekseerDevice` のコンストラクタには **`oglbase`**（`GLGetProcAddress` を保持する
OpenGL コンテキストオブジェクト）を渡します。これには以下のいずれかを指定できます。

- **`krkrgles` プラグイン**の `GLESAdaptor`
- **`Window`**（本体組み込みの OpenGL 描画 = `OGLDrawDevice` を使う構成の場合）

実装は渡されたオブジェクトの **`GLGetProcAddress` プロパティ**を引くだけなので、
「そのプロパティを持っているオブジェクト」であれば何でも渡せます。
**`OGLDrawDevice` 自身はこのプロパティを持っていません**（持っているのは `Window`）。
threepp プラグインの `GLRenderer` に渡すものと同じ、と考えると分かりやすいです。

`EffekseerDevice` は生成時にカレントだった GL コンテキストに対して初期化されます。
`onBeginScene` / `onEndScene` / `render` も同じコンテキストで呼び出してください。

### SDL_GPU 版の本体で使う

本体が SDL_GPU 版 (`KRKRZ_CANVAS_GPU` のビルドで GPUDrawDevice を使う状態) のときは、GL を使わず
SDL_GPU で描きます。スクリプトは GL 版と同じで、`EffekseerDevice` には本体の `GLCompositor` などを
そのまま渡せます (SDL_GPU 版では `GLGetProcAddress` は見ません)。`onBeginScene` で本体のコマンドバッファと
今の Canvas の描画先 (`GLCompositor.capture` のコールバック中など) を借り、`onEndScene` で返します。
`deviceInfo.backend` が `"sdlgpu"` / `"gl"` のどちらで描いているかを返します。

- 描画部は Effekseer に足した SDL_GPU 版のレンダラ (`EffekseerRendererSDLGPU`。SDL3 と Effekseer だけに
  依存する) です。SDL3 を使う本体 (KRKRZ_VARIANT=SDL) の中でビルドすると既定で組み込まれ
  (`KRKREFFEKSEER_GPU`、Android / ブラウザ版は除く。macOS は Metal 用の MSL を描画部が持つ)、GL 版の本体でも同じ DLL が動きます
- 深度バッファはプラグインが自分で持ち、`clearDepth` が真ならシーンの最初にクリアします
- 本体の描画先は premultiplied α なので、`premultipliedAlpha` の設定によらず premultiplied で書き込みます
- GPU 版に無いもの: カスタムマテリアル (`.efkmat`)、GPU パーティクル、`getGLError` / `getGLState` /
  `probeFrameBuffer` (SDL_GPU 版では 0 / void)、家庭用ゲーム機の専用形式のシェーダー

## 使い方（概略）

```tjs
Plugins.link("krkreffekseer.dll");

// GLコンテキスト提供元 (krkrgles の GLESAdaptor / OGLDrawDevice 構成なら Window) を渡す
var dev = new EffekseerDevice(oglbase);

var player = new EffekseerPlayer(dev);
player.load("effect/laser.efk", 100);   // 第2引数は読み込み時拡大率
player.setCoord(0, 0);                  // 画面中央が原点 (X右 / Y下 / ピクセル)
player.play();

// --- 毎フレーム ---
player.progress(tick);                  // 更新 (tick はミリ秒)

dev.onBeginScene(screenWidth, screenHeight);
  player.render();
dev.onEndScene();
```

同じエフェクトを多数同時に出す場合は素材を共有します。

```tjs
var effect = new EffekseerEffect(dev);
effect.load("effect/hit.efk", 100);

var p = new EffekseerPlayer(dev);
p.loadEffect(effect);
```

### 素材の形式 (.efkzip)

Effekseer のエフェクトは「`.efkefc` 本体 + テクスチャ/モデル」と資材が複数ファイルに
分かれます。そのため一式を ZIP に固めた **`.efkzip`** をそのまま読み込めるようにして
あります（Live2D の `.l2d` と同じ考え方）。

```
laser.efkzip
  ├ laser.efkefc
  └ Texture/
      ├ LaserMain01.png
      └ ...
```

```tjs
player.load("laser.efkzip", 100);          // ZIP 内の最初の .efkefc を再生
player.load("pack.efkzip", 100, "b.efkefc"); // 中のファイルを明示指定
```

- ZIP 自体は吉里吉里のストレージ経由で開くので、XP3 アーカイブ内に置いても動きます。
- 資材は ZIP 内の相対パスで解決され、見つからなければファイル名だけでも探します
  （フォルダ構造を無視して固めた ZIP でも動く）。
- ZIP は**無圧縮か deflate** で作ってください（一般的なツールの既定のままで構いません）。
  bzip2 / LZMA / zstd などの圧縮方式と、パスワード付きの ZIP は読めません。
  読めない項目や壊れた項目があると、警告ログに名前が出ます。

簡単なエフェクトであれば、簡易パーティクルエディタ
[ParticleEdit](https://github.com/wamsoft/particleedit) でブラウザから作って
そのまま `.efkzip` として書き出せます（このプラグイン向けの座標系・形式で
出力され、後述の `effect.json` も自動で同梱されます）。作り込む場合は
Effekseer 公式エディタを使ってください。
#### 付属情報 (effect.json)

ZIP の中に `effect.json` を置いておくと、読み込み時に自動で解釈されて
`effect.meta` から辞書として触れます。

エフェクトのバイナリには**動的パラメータの名前が残りません**。入るのは既定値と
コンパイル済みのコードだけで、本来は番号でしか触れないため、名前で扱いたい場合は
名前と番号の対応を横に置いておく必要があります。

```json
{
  "dynamicInputs": [{ "index": 0, "name": "emitter.x" }, { "index": 1, "name": "emitter.y" }],
  "motions": [{ "name": "swing", "file": "motion/swing.json" }]
}
```

```tjs
player.setDynamicInputByName("emitter.x", 120);   // 対応は自動で入っている

var meta = effect.meta;                            // 中身をそのまま見たいとき
var path = effect.readMeta(meta.motions[0].file);  // ZIP 内の他の JSON も読める
```

意味づけがあるのは `dynamicInputs`（名前の対応表として取り込む）と `motions`
（付属ファイルの一覧）だけで、残りは解釈せずそのまま渡します。

#### 軌道の再生 (EffekseerMotion.tjs)

`motions` に並んでいる「軌道」（どのフレームでどこに居るか）を流すための TJS を
`data/EffekseerMotion.tjs` に置いてあります。プラグイン本体の機能ではないので、
持ち込み先へはこのファイルごと複製してください。

```tjs
Scripts.execStorage("EffekseerMotion.tjs");

var motion = loadEffekseerMotion(player, "swing");   // 名前省略で最初の 1 本
motion.play();

// 毎フレーム。player.progress() より前に呼ぶこと
motion.progress(tick);
player.progress(tick);
```

点と点の間は直線で埋めます。差し込み先の名前は `dynamicInputs` の中の
末尾が `.x` / `.y` のものを使います。
`effect.meta` を使うには `EffekseerEffect` を明示的に作って `player.loadEffect()` で
渡してください（`player.load()` が内部で作る素材には TJS の器がありません）。
`setDynamicInputByName()` はどちらの読み込み方でも使えます。

- `.efkefc` / `.efk` の直接指定も可能です。この場合はエフェクトファイルと同じ
  ディレクトリが基準になり、見つからなければ吉里吉里の自動検索パスへ問い合わせます。

### 座標系と拡大率

- 配置座標は**画面中央が原点**のピクセル座標（X 右 / Y 下）。Live2D
  プラグインと同じ流儀です。1280x720 なら左上が `(-640,-360)`、右下が `(640,360)`。
  吉里吉里のレイヤ座標から持ってくる場合は画面の半分を引いてください。
  Effekseer 内部は右手系 Y-up ですが、プラグインが対応付けるため、
  エディタで「上へ飛ぶ」ように作ったエフェクトは画面でも上へ飛びます。
- Effekseer のエフェクトは 3D のワールド単位で作られているため、そのままだと
  ピクセル座標では極端に小さくなります。`load()` の第2引数 `magnification` で
  読み込み時に一括拡大してください（実行時の `setZoom` とは役割が異なります）。
- 既定は平行投影。`setPerspective(fov, znear, zfar)` で透視投影に切り替えると
  奥行きによる拡縮がかかります（Z=0 の平面で 1 ワールド単位 = 1 ピクセル）。

### 更新と描画の順序

Effekseer は「更新したスナップショット」を描画します。そのため

1. 配置・パラメータの設定
2. `progress()` / `device.update()`
3. `onBeginScene()` → `render()` → `onEndScene()`

の順で呼びます。`play()` 直後は更新前なのでまだ描画されません。

### 描画先バッファについての注意

- **深度バッファ** — エフェクト側のノードで深度テスト(ZTest)が有効だと、描画先の
  深度値と比較されます。`krkrgles` の `capture()` はカラーとステンシルしかクリア
  しないため、深度が未初期化のままだとエフェクトが**一切表示されません**。
  本プラグインは `onBeginScene()` で深度を 1.0 に初期化します
  (`device.clearDepth = false` で抑止可)。
- **アルファ** — `krkrgles` の読み戻しではα値が保持されません。結果レイヤは
  `ltAdditive` (加算合成) で重ねてください。エフェクトは加算系の絵作りが多いため
  実用上もこれが自然です。

うまく表示されないときは `device.verbose = true` で資材の解決結果と Effekseer の
詳細ログが出ます。`device.getGLError()` で GL エラーも確認できます。

テクスチャやモデルのファイルはあるのに中身が読めないとき (壊れた画像や、Git LFS の実体を取らずに
clone してポインタのテキストのままの画像など) は、Effekseer はその素材抜きで黙って描きます
(粒子が四角い板になる等)。そのため `verbose` によらず
`[krkreffekseer] cannot load texture: <パス>` / `cannot load model: <パス>` を警告ログに出します。
ファイル自体が無いときは `resource not found` が出ます。

## ビルド

### 前提

- Visual Studio (MSVC, C++17) / CMake 3.16+ / Ninja
- [vcpkg](https://github.com/microsoft/vcpkg)（`VCPKG_ROOT` 環境変数を設定）
  - `vcpkg.json` のマニフェストで `zlib`（`.efkzip` 用）と
    `picojson`（`effect.json` 用）が自動導入されます
- 兄弟ディレクトリとして `../tp_stub` と `../ncbind`
  （`tp_stub` の位置は `-DTPSTUB_DIR=...` で変更可。`krkrz_zip.h` を含む版が必要）
- Effekseer 本体（configure 時に **FetchContent** で自動取得。submodule ではありません。取得元は
  本家に SDL_GPU 版の描画部を足した fork <https://github.com/wtnbgo/Effekseer> の `sdlgpu` ブランチ）

```sh
# 構成 (プリセットは CMakePresets.json 参照: x64-windows / x86-windows など)
# ここで Effekseer 本体が build/<preset>/_deps/effekseer-src へ自動取得されます
cmake --preset x64-windows

# ビルド
cmake --build build/x64-windows --config Release
```

Effekseer は固定コミットで取得し、ネストした 3rdParty submodule（glslang / LLGI /
imgui / libpng ...）は取得しません。ローカルのチェックアウトを使いたい場合は
`-DFETCHCONTENT_SOURCE_DIR_EFFEKSEER=<path>` を渡せば再取得はスキップされます。

`Makefile` 経由（`make` / `make prebuild` / `make build` / `make clean`）でも
ビルドできます。プリセットは OS から自動判定されます。

生成物: `build/<preset>/Release/krkreffekseer.dll`

> **32bit ビルドの注意** — `x86-windows` プリセットは
> `"architecture": { "strategy": "external" }` なので、CMake はツールチェインを
> 切り替えません。**x86 の開発者環境から** configure / build してください:
>
> ```bat
> call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x86
> cmake --preset x86-windows
> cmake --build build/x86-windows --config Release
> ```
>
> x64 環境のまま実行すると、`build/x86-windows` に **x64 の DLL** ができあがり、
> 吉里吉里Z (32bit) が「プラグインを読み込めません」で失敗します。

## 動作確認

`data/startup.tjs` がそのまま動くサンプルになっています。表示するエフェクトを取得してから、
`data/` を指定して本体を起動します。

```sh
python data/fetch_samples.py   # data/samples/ へ Laser01 の素材を取得 (約 28KB)
krkrz64 data
```

- プラグインは本体の通常の探索 (`data/` → exe のフォルダ → `plugin64/` や `plugin/`) で見つけます。
  krkrz_dev のビルドでは exe の隣の `plugin64/` に出るので、そのまま読めます
- 描画先は本体内蔵の `GLCompositor` を使います。GL 版の本体でも SDL_GPU 版の本体でも同じスクリプトで動き、
  Windows / Linux / macOS で共通です。`GLCompositor` の無い古い本体では `krkrgles.dll` の `GLESAdaptor` を使います
- エフェクトは Effekseer 同梱のサンプル `Laser01.efkefc` (とテクスチャ 3 枚) です。素材はリポジトリに入れず、
  `data/fetch_samples.py` (Python 3 の標準ライブラリのみ) が Effekseer の公式リポジトリ
  (<https://github.com/effekseer/Effekseer> の `Examples/Resources/`) から固定コミットで `data/samples/`
  (追跡しない) へ取ってきます。大きさと sha256 を照合します。素材のライセンスは Effekseer と同じ
  MIT License (Copyright (c) 2011 Effekseer Project) です
- `data/samples/` に無ければ、configure 済みのビルドツリー (`build/<プリセット>/_deps/effekseer-src`。
  プラグイン単体のビルドと krkrz_dev のビルドの両方) からも探します。別のファイルは `-efkfile=パス` で指定します
- SJIS 既定の古い本体では `-readencoding=UTF-8` を付けます (スクリプトは UTF-8)

矢印キーで移動、Z/X で拡縮、A/S で回転、Space で再生し直し、P で投影切り替え。

`-shot=out` を付けると 60 フレーム進めた結果を PNG に保存して終了します
（自動確認用）。

## GLES への差し替え

Effekseer の OpenGL レンダラは、Windows 向けビルドでは
**デスクトップ GL (`<GL/gl.h>` + `opengl32.dll` + `wglGetProcAddress`)** を前提に
しています。一方、吉里吉里プラグインとして与えられるのは ANGLE 経由の
**OpenGL ES 3 コンテキスト**であり、`opengl32` の関数を呼んではいけません。

本プロジェクトは **Effekseer 本体のソースには一切手を入れず**、ビルド時の
差し替えだけで GLES 上に載せています（`cmake/EffekseerLib.cmake`）。

1. **GL ヘッダのすり替え** — `compat/` をインクルードパス先頭に置き、
   `<GLES3/gl3.h>` と `<GL/gl.h>` を glad の GLES ローダヘッダへ解決させる。
   これにより全 GL 関数呼び出しが glad の関数ポインタ経由になる。
2. **`wglGetProcAddress` の差し替え** — `compat/EffekseerGLHook.h` を `/FI`
   で強制インクルードし、マクロで `TVPEffekseerGLGetProcAddress()` へ振り替える。
   実体（`src/GLHook.cpp`）は吉里吉里側から受け取った `GLGetProcAddress` を呼ぶ。
   GLES に存在しない名前は `OES` / `EXT` などの接尾辞つきでも探す
   （例: `glMapBuffer` → `glMapBufferOES`）。
3. **`__EFFEKSEER_RENDERER_GLES3__` の定義** — `glDrawBuffer()` などデスクトップ
   GL 専用の呼び出しを Effekseer 側の既存ガードで除外させる。

結果として、生成される DLL は `opengl32.dll` / `libGLESv2.dll` / `libEGL.dll` の
いずれもインポートしません（依存は `KERNEL32.dll` のみ）。

### 同梱物への独自変更

- `glad/include/KHR/khrplatform.h` — 32bit Windows で `khronos_ssize_t` を
  `ptrdiff_t` に合わせる。Effekseer 側の `typedef ptrdiff_t GLsizeiptr;` と
  二重 typedef になった際の型不一致(C2371)を避けるため。
- `glad/src/gles2.c` — `libGLESv2` を自前で開くスタンドアロンローダ
  (`gladLoaderLoadGLES2`) を `GLAD_NO_STANDALONE_LOADER` で無効化。
  ホストが張った GL コンテキストへ相乗りする用途では呼んではいけないため。

いずれもファイル内にコメントを残しています。

## ファイル構成

```
CMakeLists.txt            プラグイン本体のビルド定義
cmake/EffekseerLib.cmake  Effekseer ランタイム(コア/共通/GL/SDL_GPU)のビルド定義
compat/                   GL ヘッダと wglGetProcAddress のすり替え
glad/                     GLES ローダ (ホストの getProcAddress で解決)
src/Effect.{h,cpp}        EffekseerDevice / EffekseerEffect / EffekseerPlayer
src/EffectFile.{h,cpp}    吉里吉里ストレージ用 FileInterface (XP3 / .efkzip 対応)
src/EffectZip.{h,cpp}     .efkzip (資材一式 ZIP) の読み出し
src/GLHook.{h,cpp}        glad ロードと getProcAddress フック
manual.tjs                API リファレンス
data/startup.tjs          そのまま実行できる動作確認サンプル
data/fetch_samples.py     動作確認サンプルが表示するエフェクト素材を data/samples/ へ取得
```

## ライセンス

- **Effekseer** — MIT License。本家 <https://github.com/effekseer/Effekseer> (取得元は fork)
  の `LICENSE`（FetchContent 取得後は `build/<preset>/_deps/effekseer-src/LICENSE`）を参照。
  ランタイムを静的リンクして配布する場合は同ライセンス表記が必要です。
- **glad** — 生成コードは Public Domain / WTFPL / CC0、
  同梱の `KHR/khrplatform.h` は Khronos のライセンスに従います。
- **吉里吉里Z / tp_stub / ncbind** — 各配布元のライセンスに従います。
- **本プラグイン (krkreffekseer) のソース** — **PUBLIC DOMAIN** として扱います。
  自由に利用・改変・再配布して構いません（無保証）。ただし静的リンクする
  Effekseer 本体等については上記のとおり各権利者のライセンスに従う必要があります。
