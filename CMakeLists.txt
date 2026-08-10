cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_compile_options("$<$<AND:$<C_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:C>>:/utf-8>")
    add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")
    add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:__cplusplus>")
    project(dummy)
endif()

set(TPSTUB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../tp_stub CACHE PATH "Path to tp_stub directory")
include(${TPSTUB_DIR}/krkrz.cmake)

# GLES ローダ (ホストの getProcAddress でエントリポイントを解決する)
add_subdirectory(glad)

# Effekseer ランタイム (FetchContent で取得したソースからビルド)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/EffekseerLib.cmake)

# .efkzip (エフェクト一式を固めた ZIP) の読み出しに使用
find_package(minizip-ng CONFIG REQUIRED)

# .efkzip に同梱された付属情報 (effect.json) の読み出しに使用。
# ヘッダだけのライブラリで CMake の設定ファイルを持たないので、
# 新しい吉里吉里本体 (krkrz_dev) と同じくインクルードパスだけを引く。
find_path(PICOJSON_INCLUDE_DIRS "picojson/picojson.h" REQUIRED)

krkrz_plugin(krkreffekseer
    NCBIND
    SOURCES
        src/Effect.h
        src/Effect.cpp
        src/LicensesGen.cpp
        src/EffectFile.h
        src/EffectFile.cpp
        src/EffectZip.h
        src/EffectZip.cpp
        src/GLHook.h
        src/GLHook.cpp
        src/utils.cpp
    INCLUDES
        # <GL/gl.h> を glad GLES へすり替えるシムと GLHook の宣言
        ${CMAKE_CURRENT_SOURCE_DIR}/compat
        ${PICOJSON_INCLUDE_DIRS}
    LIBRARIES
        effekseer_runtime
        effekseer_glad
        MINIZIP::minizip-ng
)
