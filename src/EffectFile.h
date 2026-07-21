#ifndef __KRKR_EFFEKSEER_FILE_H__
#define __KRKR_EFFEKSEER_FILE_H__

#include <Effekseer.h>

#include <memory>
#include <vector>

class EffekseerZip;

/**
 * 吉里吉里のストレージ (XP3 アーカイブ含む) から資材を開く FileInterface
 *
 * .efkzip (エフェクト一式を固めた ZIP) が登録されていると、
 * 「<zipのストレージ名>/<zip内パス>」形式の要求を ZIP 内から解決する。
 * Effekseer には materialPath として「<zipのストレージ名>/」を渡すので、
 * エフェクトが参照する相対パスがそのままこの形になる。
 *
 * 実装は EffectFile.cpp
 */
class KrkrFileInterface : public Effekseer::FileInterface {
 public:
  //! true にすると資材のオープン結果をすべてログへ出す (EffekseerDevice.verbose)
  static bool Verbose;

  Effekseer::FileReaderRef OpenRead(const char16_t *path) override;
  Effekseer::FileReaderRef TryOpenRead(const char16_t *path) override;
  Effekseer::FileWriterRef OpenWrite(const char16_t *path) override;

  //! 資材解決に使う ZIP を登録する (エフェクト読み込み中のみ有効にする)
  void registerZip(const std::shared_ptr<EffekseerZip> &zip);
  void unregisterZip(const std::shared_ptr<EffekseerZip> &zip);

 private:
  //! 登録中の ZIP から資材を取り出す (見つからなければ nullptr)
  Effekseer::FileReaderRef tryOpenFromZip(const ttstr &name);

  //! 登録中の ZIP。同時に複数のエフェクトを読むことがあるので配列で持つ
  std::vector<std::shared_ptr<EffekseerZip>> mZips;
};

#endif  // __KRKR_EFFEKSEER_FILE_H__
