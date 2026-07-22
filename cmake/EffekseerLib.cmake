# Effekseer ランタイムを吉里吉里プラグイン用にビルドする定義
#
# 上流 (external/Effekseer) の CMakeLists は Tool / Examples / DirectX / Vulkan /
# LLGI / glslang まで巻き込むため使用しない。ここで必要な 3 ターゲットだけを組む。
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

set(EFK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/Effekseer/Dev/Cpp)
set(EFK_COMPAT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/compat)

if(NOT EXISTS ${EFK_DIR}/Effekseer/Effekseer.h)
    message(FATAL_ERROR
        "Effekseer のソースが見つかりません: ${EFK_DIR}\n"
        "  git submodule update --init --recursive external/Effekseer\n"
        "を実行してください。")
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
# まとめ用インターフェース
# --------------------------------------------------------------------
add_library(effekseer_runtime INTERFACE)
target_link_libraries(effekseer_runtime INTERFACE efk_renderer_gl)
