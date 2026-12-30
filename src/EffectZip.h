#ifndef __KRKR_EFFEKSEER_ZIP_H__
#define __KRKR_EFFEKSEER_ZIP_H__

#include <ncbind.hpp>
#include <krkrz_zip.h>

#include <string>
#include <vector>

/**
 * ZIP ファイル参照クラス
 *
 * Effekseer のエフェクトは「.efkefc + テクスチャ/モデル」の複数ファイル構成に
 * なるため、Live2D の .l2d と同じく一式を ZIP にまとめて扱えるようにする
 * (拡張子 .efkzip)。ZIP 自体の読み出しは吉里吉里のストレージ経由なので、
 * XP3 アーカイブの中に置かれた .efkzip もそのまま開ける。
 *
 * 読めるのは無圧縮か deflate の ZIP (一般的なツールの既定)。
 */
class EffekseerZip {
 public:
  //! 先頭 4 バイトが ZIP のシグネチャ (PK\x03\x04) か
  static bool IsZip(const void *buffer, size_t size);

  //! 拡張子から ZIP 扱いすべきかを判定する
  static bool HasZipExtension(const ttstr &storage);

  /**
   * ZIP を開く
   * @param storage 吉里吉里のストレージ名 (正規化済みであること)
   * @return 成功したら true
   */
  bool open(const ttstr &storage);

  void close();

  bool isOpened() const { return mZip.isOpened(); }

  //! 開いている ZIP のストレージ名
  const ttstr &getStorage() const { return mStorage; }

  //! ZIP 内にファイルが存在するか (ASCII の大文字小文字は区別しない)
  bool exists(const std::string &name);

  /**
   * ZIP 内のファイルをメモリへ展開する
   * @param name ZIP 内のパス
   * @param out  展開先
   * @return 成功したら true。項目があっても読めないとき (壊れている・対応外の圧縮方式) は
   *         理由をログに出して false
   */
  bool read(const std::string &name, std::vector<tjs_uint8> &out);

  /**
   * 指定拡張子を持つ最初のエントリ名を返す
   * @param ext ".efkefc" のようにドット込みの小文字拡張子
   * @return 見つからなければ空文字列
   */
  std::string findByExtension(const char *ext);

 private:
  ttstr mStorage;
  krkrz_zip::Reader mZip;
};

#endif  // __KRKR_EFFEKSEER_ZIP_H__
