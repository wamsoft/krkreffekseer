# Effekseer ランタイムを吉里吉里プラグイン用にビルドする定義
#
# Effekseer 本体は FetchContent で取得する (下記 FetchContent_Declare)。
# 上流の CMakeLists は Tool / Examples / DirectX / Vulkan / LLGI / glslang まで
# 巻き込むため使用しない。ここで必要な 3 ターゲットだけを組む。
#
#   efk_core           … Effekseer 本体 (グラフィクスAPI非依存)
#   efk_renderer_common… 共通レンダラ (テクスチャ/モデルローダ含む)
#   efk_renderer_gl    … OpenGL レンダラ + GLSL マテリアルコンパイラ
#
# GLES 対応の要点:
#   Effekseer の GL レンダラは Windows では「デスクトップGL + wglGetProcAddress」
#   としてビルドされる。吉里吉里が用意するのは ANGLE 経由の OpenGL ES3 コンテキスト
#   なので、そのままでは opengl32.dll を掴んでしまい動作しない。
#   本プロジェクトは Effekseer 本体には一切手を入れず、以下 2 点の差し替えで対応する:
#
#     1. インクルードパス先頭に compat/ を置き、<GL/gl.h> を glad の GLES ヘッダへ
#        すり替える (compat/GL/gl.h)。全 GL 関数呼び出しが glad の関数ポインタ経由になる。
#     2. compat/EffekseerGLHook.h を強制インクルード (/FI) し、wglGetProcAddress を
#        ホスト(吉里吉里/ANGLE)から渡された getProcAddress へマクロで差し替える。
#
#   詳細は README.md「GLES への差し替え」を参照。

# --------------------------------------------------------------------
# Effekseer 本体の取得 (FetchContent)
# --------------------------------------------------------------------
# 以前は external/Effekseer の git submodule だったが、Effekseer は
# 3rdParty (glslang / LLGI / imgui / libpng ...) を大量のネスト submodule で
# 抱えており、`--init --recursive` すると使わない依存まで丸ごと取得してしまう。
# ここでは本体リポジトリだけを固定コミットで取得し (GIT_SUBMODULES "" で
# ネスト submodule は一切初期化しない)、必要な数ソースだけを下でビルドする。
# 上流のビルドに必要な flatbuffers はリポジトリに直接同梱されている
# (submodule ではない) ため、これで揃う。
#
# 取得元は本家に SDL_GPU 版の描画部 (Dev/Cpp/EffekseerRendererSDLGPU) を足した fork の sdlgpu ブランチ
# (本家へ出すまでの間。本家のコミットを土台にしているので GL 版の描画部は本家と同じ)。
#
# ローカルのチェックアウトを使いたい場合は configure 時に
#   -DFETCHCONTENT_SOURCE_DIR_EFFEKSEER=<path>
# を渡せば、そのツリーがそのまま使われ再取得は走らない。
include(FetchContent)
FetchContent_Declare(effekseer
    GIT_REPOSITORY https://github.com/wtnbgo/Effekseer.git
    GIT_TAG        0b19cc0a9f67df3645db8fc32913c9611f3f0349   # sdlgpu
    GIT_SUBMODULES ""                          # ネスト submodule は取得しない
    GIT_SHALLOW    FALSE                        # 特定コミット指定なので shallow 不可
    # 上流ルートの CMakeLists.txt を add_subdirectory させないため、
    # CMakeLists を持たないソースディレクトリを SOURCE_SUBDIR に指定する。
    # これで MakeAvailable は「取得のみ」になる (Tool/DX/Vulkan/LLGI を巻き込まない)。
    SOURCE_SUBDIR  Dev/Cpp/Effekseer/Effekseer
)
FetchContent_MakeAvailable(effekseer)

set(EFK_DIR ${effekseer_SOURCE_DIR}/Dev/Cpp)
set(EFK_COMPAT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/compat)

if(NOT EXISTS ${EFK_DIR}/Effekseer/Effekseer.h)
    message(FATAL_ERROR
        "Effekseer のソースが取得できていません: ${EFK_DIR}\n"
        "FetchContent の取得に失敗している可能性があります。build ディレクトリを"
        "削除して再 configure するか、ネットワーク接続を確認してください。")
endif()

# --------------------------------------------------------------------
# efk_core : Effekseer 本体
# --------------------------------------------------------------------
file(GLOB_RECURSE EFK_CORE_SOURCES ${EFK_DIR}/Effekseer/Effekseer/*.cpp)

add_library(efk_core STATIC ${EFK_CORE_SOURCES})
target_include_directories(efk_core PUBLIC ${EFK_DIR}/Effekseer)
target_include_directories(efk_core PRIVATE ${EFK_DIR}/3rdParty/flatbuffers/include)
target_compile_features(efk_core PUBLIC cxx_std_17)

# ネットワーク(Effekseer Editor からの実行時プレビュー)は無効。
# __EFFEKSEER_NETWORK_ENABLED__ を定義しないことで Server/Client は空実装になる。

# --------------------------------------------------------------------
# efk_renderer_common : グラフィクスAPI共通のレンダラ基盤
# --------------------------------------------------------------------
file(GLOB EFK_COMMON_SOURCES ${EFK_DIR}/EffekseerRendererCommon/EffekseerRendererCommon/*.cpp)

add_library(efk_renderer_common STATIC ${EFK_COMMON_SOURCES})
target_include_directories(efk_renderer_common PUBLIC ${EFK_DIR}/EffekseerRendererCommon)
target_link_libraries(efk_renderer_common PUBLIC efk_core)

# --------------------------------------------------------------------
# efk_renderer_gl : OpenGL(ES) レンダラ
# --------------------------------------------------------------------
file(GLOB EFK_GL_SOURCES ${EFK_DIR}/EffekseerRendererGL/EffekseerRendererGL/*.cpp)
list(APPEND EFK_GL_SOURCES
    ${EFK_DIR}/EffekseerMaterialCompiler/OpenGL/EffekseerMaterialCompilerGL.cpp
    ${EFK_DIR}/EffekseerMaterialCompiler/GLSLGenerator/ShaderGenerator.cpp
    ${EFK_DIR}/EffekseerMaterialCompiler/Common/ShaderGeneratorCommon.cpp)

add_library(efk_renderer_gl STATIC ${EFK_GL_SOURCES})
target_include_directories(efk_renderer_gl PUBLIC
    ${EFK_DIR}/EffekseerRendererGL
    ${EFK_COMPAT_DIR})           # <GLES3/gl3.h> / <GL/gl.h> を glad GLES へすり替える
target_link_libraries(efk_renderer_gl PUBLIC efk_renderer_common effekseer_glad)

# GLES3 ターゲットとしてビルドする。
#  - デスクトップ GL 専用の呼び出し (glDrawBuffer 等) が除外される
#  - インクルードが <GLES3/gl3.h> になる → compat/GLES3/gl3.h が受ける
# なお関数ポインタの解決自体は _WIN32 分岐 (wglGetProcAddress) が優先されるため、
# 上の /FI フックで吉里吉里側の getProcAddress へ流れる。
# 本プラグイン側のソースも同じヘッダを見るので PUBLIC で伝播させる。
target_compile_definitions(efk_renderer_gl PUBLIC __EFFEKSEER_RENDERER_GLES3__)

# wglGetProcAddress の差し替え。GLExtension.cpp の GET_PROC マクロ群に効かせる。
if(MSVC)
    target_compile_options(efk_renderer_gl PRIVATE /FI${EFK_COMPAT_DIR}/EffekseerGLHook.h)
else()
    target_compile_options(efk_renderer_gl PRIVATE -include ${EFK_COMPAT_DIR}/EffekseerGLHook.h)
endif()

if(MSVC)
    # Effekseer 側が <GL/gl.h> 由来の定数を再定義する箇所があり C4005 が出る。
    # (値は同じで実害がないため抑止する)
    target_compile_options(efk_renderer_gl PRIVATE /wd4005)
    # 関数ポインタ型キャスト (getProcAddress の戻り値) に対する警告
    target_compile_options(efk_renderer_gl PRIVATE /wd4191)
endif()

# --------------------------------------------------------------------
# efk_renderer_sdlgpu : SDL_GPU (SDL3) レンダラ (GPU モード用)
# --------------------------------------------------------------------
# 上流にはまだ無いレンダラで、取得元のツリーに
# Dev/Cpp/EffekseerRendererSDLGPU がある場合だけ組む。SDL3 と Effekseer だけに依存する。
# 本体と同じ SDL3 (SDL3::SDL3) をリンクする。
if(KRKREFFEKSEER_GPU AND NOT EXISTS ${EFK_DIR}/EffekseerRendererSDLGPU/EffekseerRendererSDLGPU.h)
    message(WARNING
        "取得した Effekseer に SDL_GPU レンダラが無いので GPU 版を外します: "
        "${EFK_DIR}/EffekseerRendererSDLGPU")
    set(KRKREFFEKSEER_GPU OFF)
endif()
if(KRKREFFEKSEER_GPU)
    file(GLOB EFK_SDLGPU_SOURCES ${EFK_DIR}/EffekseerRendererSDLGPU/EffekseerRendererSDLGPU/*.cpp)
    add_library(efk_renderer_sdlgpu STATIC ${EFK_SDLGPU_SOURCES})
    target_include_directories(efk_renderer_sdlgpu PUBLIC ${EFK_DIR}/EffekseerRendererSDLGPU)
    target_link_libraries(efk_renderer_sdlgpu PUBLIC efk_renderer_common SDL3::SDL3)
endif()

# --------------------------------------------------------------------
# まとめ用インターフェース
# --------------------------------------------------------------------
add_library(effekseer_runtime INTERFACE)
target_link_libraries(effekseer_runtime INTERFACE efk_renderer_gl)
if(KRKREFFEKSEER_GPU)
    target_link_libraries(effekseer_runtime INTERFACE efk_renderer_sdlgpu)
    target_compile_definitions(effekseer_runtime INTERFACE KRKREFFEKSEER_GPU)
endif()
