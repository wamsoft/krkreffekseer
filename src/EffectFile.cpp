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
#include "EffectZip.h"
#include "utils.hpp"

namespace {

/**
 * メモリ上へ展開済みのデータを Effekseer::FileReader として見せるアダプタ
 * (.efkzip から取り出した資材用)
 */
class MemoryFileReader : public Effekseer::FileReader {
 public:
  explicit MemoryFileReader(std::vector<tjs_uint8> &&data)
      : mData(std::move(data)), mPosition(0) {}

  size_t Read(void *buffer, size_t size) override {
    const size_t rest = mData.size() - mPosition;
    const size_t len = size < rest ? size : rest;
    if (len > 0) {
      memcpy(buffer, mData.data() + mPosition, len);
      mPosition += len;
    }
    return len;
  }

  void Seek(int position) override {
    if (position < 0) position = 0;
    mPosition = (size_t)position < mData.size() ? (size_t)position : mData.size();
  }

  int GetPosition() const override { return (int)mPosition; }
  size_t GetLength() const override { return mData.size(); }

 private:
  std::vector<tjs_uint8> mData;
  size_t mPosition;
};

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

namespace {

//! 存在しないファイルの問い合わせは通常運転なので例外は握りつぶして開く
iTJSBinaryStream *TryCreateStream(const ttstr &name) {
  try {
    return TVPCreateStream(name, TJS_BS_READ);
  } catch (...) {
    return nullptr;
  }
}

}  // namespace

void KrkrFileInterface::registerZip(const std::shared_ptr<EffekseerZip> &zip) {
  if (zip && zip->isOpened()) mZips.push_back(zip);
}

void KrkrFileInterface::unregisterZip(const std::shared_ptr<EffekseerZip> &zip) {
  for (auto it = mZips.begin(); it != mZips.end(); ++it) {
    if (*it == zip) {
      mZips.erase(it);
      return;
    }
  }
}

/**
 * 登録中の .efkzip から資材を取り出す。
 * 要求パスは materialPath ("<zipのストレージ名>/") が前置されているので、
 * その部分を取り除いた残りが ZIP 内のパスになる。
 * 見つからない場合はファイル名だけでも探す (ZIP 内のフォルダ構造を無視した配置対応)。
 */
Effekseer::FileReaderRef KrkrFileInterface::tryOpenFromZip(const ttstr &name) {
  for (auto &zip : mZips) {
    const ttstr &prefix = zip->getStorage();
    const tjs_int plen = prefix.GetLen();
    if (name.GetLen() <= plen + 1) continue;
    if (memcmp(name.c_str(), prefix.c_str(), plen * sizeof(tjs_char)) != 0) continue;
    if (name.c_str()[plen] != TJS_W('/')) continue;

    const ttstr inner(name.c_str() + plen + 1);
    std::string entry;
    if (!TVPUtf16ToUtf8(entry, inner.c_str())) continue;

    std::vector<tjs_uint8> data;
    bool ok = zip->read(entry, data);
    if (!ok) {
      // フォルダ構造を無視して固めてある場合に備えてファイル名だけでも試す
      std::string base;
      if (TVPUtf16ToUtf8(base, TVPExtractStorageName(inner).c_str()) && base != entry) {
        ok = zip->read(base, data);
      }
    }
    if (ok) {
      if (Verbose) {
        TVPAddLog(ttstr(TJS_W("[krkreffekseer] open ")) + name +
                  ttstr(TJS_W(" -> zip ok")));
      }
      // MakeRefPtr は引数を forward しないので直接構築する (move で渡すため)
      return Effekseer::FileReaderRef(new MemoryFileReader(std::move(data)));
    }
  }
  return nullptr;
}

Effekseer::FileReaderRef KrkrFileInterface::TryOpenRead(const char16_t *path) {
  if (path == nullptr) return nullptr;
  ttstr name = TVPU16ToTtstr(path);
  if (name.IsEmpty()) return nullptr;

  // .efkzip 内の資材を優先して解決する
  if (!mZips.empty()) {
    Effekseer::FileReaderRef reader = tryOpenFromZip(name);
    if (reader != nullptr) return reader;
  }

  iTJSBinaryStream *stream = TryCreateStream(name);

  if (!stream) {
    // エフェクトファイルは資材を「自分からの相対パス」で参照するが、
    // XP3 へパックするとディレクトリ構造が畳まれることがある。
    // その場合はファイル名だけで吉里吉里の自動検索パスへ問い合わせ直す。
    const ttstr base = TVPExtractStorageName(name);
    if (!base.IsEmpty() && base != name) {
      stream = TryCreateStream(base);
      if (stream && Verbose) {
        TVPAddLog(ttstr(TJS_W("[krkreffekseer] open ")) + name +
                  ttstr(TJS_W(" -> fallback ")) + base);
      }
    }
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
