/**
 * 吉里吉里のストレージ機構を Effekseer へつなぐファイルインターフェース
 *
 * Effekseer はエフェクト本体 (.efk) から参照されるテクスチャ / モデル /
 * マテリアル / カーブを、エフェクトファイルからの相対パスで開きにくる。
 * ここを吉里吉里の TVPCreateStream 経由にすることで、XP3 アーカイブ内の
 * 資材もそのまま参照できるようになる。
 */
#include <ncbind.hpp>

#include <Effekseer.h>

#include "EffectFile.h"
#include "utils.hpp"

namespace {

/**
 * iTJSBinaryStream を Effekseer::FileReader として見せるアダプタ
 */
class KrkrFileReader : public Effekseer::FileReader {
 public:
  KrkrFileReader(iTJSBinaryStream *stream)
      : mStream(stream), mLength(0), mPosition(0) {
    if (mStream) {
      mLength = (size_t)mStream->GetSize();
    }
  }

  ~KrkrFileReader() override {
    if (mStream) {
      mStream->Destruct();
      mStream = nullptr;
    }
  }

  size_t Read(void *buffer, size_t size) override {
    if (!mStream) return 0;
    const size_t readed = (size_t)mStream->Read(buffer, (tjs_uint)size);
    mPosition += readed;
    return readed;
  }

  void Seek(int position) override {
    if (!mStream) return;
    mStream->Seek((tjs_int64)position, TJS_BS_SEEK_SET);
    mPosition = (size_t)position;
  }

  // iTJSBinaryStream::GetPosition は tp_stub に実体が無いので自前で数える
  int GetPosition() const override { return (int)mPosition; }

  size_t GetLength() const override { return mLength; }

 private:
  iTJSBinaryStream *mStream;
  size_t mLength;
  size_t mPosition;
};

}  // namespace

Effekseer::FileReaderRef KrkrFileInterface::OpenRead(const char16_t *path) {
  Effekseer::FileReaderRef reader = TryOpenRead(path);
  if (reader == nullptr) {
    // Effekseer 側はここで失敗しても致命的な扱いをしないが、
    // 資材の取りこぼしは原因が分かりにくいのでログへ残す。
    TVPAddLog(ttstr(TJS_W("[krkreffekseer] resource not found: ")) +
              TVPU16ToTtstr(path));
  }
  return reader;
}

bool KrkrFileInterface::Verbose = false;

Effekseer::FileReaderRef KrkrFileInterface::TryOpenRead(const char16_t *path) {
  if (path == nullptr) return nullptr;
  ttstr name = TVPU16ToTtstr(path);
  if (name.IsEmpty()) return nullptr;

  iTJSBinaryStream *stream = nullptr;
  try {
    stream = TVPCreateStream(name, TJS_BS_READ);
  } catch (...) {
    // 存在しないファイルの問い合わせは通常運転なので例外は握りつぶす
    stream = nullptr;
  }
  if (Verbose) {
    TVPAddLog(ttstr(TJS_W("[krkreffekseer] open ")) + name +
              (stream ? ttstr(TJS_W(" -> ok")) : ttstr(TJS_W(" -> FAILED"))));
  }
  if (!stream) return nullptr;

  return Effekseer::MakeRefPtr<KrkrFileReader>(stream);
}

Effekseer::FileWriterRef KrkrFileInterface::OpenWrite(const char16_t *path) {
  // 書き出しは使用しない
  return nullptr;
}
