# glad (OpenGL ES 3.x ローダ)
#
# 吉里吉里側 (gles.dll / ANGLE) から渡される getProcAddress でエントリポイントを
# 解決するために使う。プラグイン DLL は自前の関数ポインタ表を持つ必要があるため、
# ホスト側が glad を使っていても改めてロードする。
#
# include/KHR/khrplatform.h は 32bit Windows 向けに独自変更を入れている
# (Effekseer 側の GLsizeiptr typedef と衝突させないため)。ファイル内コメント参照。

# ターゲット名は effekseer_glad とする。吉里吉里本体 (krkrz_dev) に組み込んで
# ビルドする場合、他プラグイン (motiondriver 等) が別設定の glad ターゲットを
# 先に定義しており、同名だと CMake がターゲット名衝突でエラーになるため。
set(LIB_NAME effekseer_glad)

add_library(${LIB_NAME} STATIC
  src/gles2.c
)

target_include_directories(${LIB_NAME}
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# libGLESv2 を自前で開くスタンドアロンローダを無効化する (src/gles2.c のコメント参照)
target_compile_definitions(${LIB_NAME} PRIVATE GLAD_NO_STANDALONE_LOADER)
