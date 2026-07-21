#ifndef __KRKR_EFFEKSEER_FILE_H__
#define __KRKR_EFFEKSEER_FILE_H__

#include <Effekseer.h>

/**
 * 吉里吉里のストレージ (XP3 アーカイブ含む) から資材を開く FileInterface
 * 実装は EffectFile.cpp
 */
class KrkrFileInterface : public Effekseer::FileInterface {
 public:
  //! true にすると資材のオープン結果をすべてログへ出す (EffekseerDevice.verbose)
  static bool Verbose;

  Effekseer::FileReaderRef OpenRead(const char16_t *path) override;
  Effekseer::FileReaderRef TryOpenRead(const char16_t *path) override;
  Effekseer::FileWriterRef OpenWrite(const char16_t *path) override;
};

#endif  // __KRKR_EFFEKSEER_FILE_H__
