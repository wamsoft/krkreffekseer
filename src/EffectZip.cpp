/**
 * ZIP ファイル参照 (.efkzip)
 *
 * minizip-ng の I/O コールバックを吉里吉里の iTJSBinaryStream へつなぐことで、
 * XP3 アーカイブ内に置かれた ZIP もそのまま開けるようにしている。
 * 構造は ../live2d の zipinfo.cpp に準ずる。
 */
#include "EffectZip.h"

#include <minizip-ng/ioapi.h>
#include <minizip-ng/unzip.h>

#include <algorithm>

#include "utils.hpp"

namespace {

//! iTJSBinaryStream は GetPosition() の実体を tp_stub が持たないので自前で数える
struct ZipStream {
  iTJSBinaryStream *stream;
  tjs_uint64 pos;
};

voidpf ZCALLBACK zip_open(voidpf /*opaque*/, const void *filename, int /*mode*/) {
  const ttstr *name = reinterpret_cast<const ttstr *>(filename);
  iTJSBinaryStream *stream = nullptr;
  try {
    stream = TVPCreateStream(*name, TJS_BS_READ);
  } catch (...) {
    stream = nullptr;
  }
  if (!stream) return nullptr;
  ZipStream *zs = new ZipStream();
  zs->stream = stream;
  zs->pos = 0;
  return zs;
}

uLong ZCALLBACK zip_read(voidpf /*opaque*/, voidpf stream, void *buf, uLong size) {
  ZipStream *zs = reinterpret_cast<ZipStream *>(stream);
  if (!zs) return 0;
  const tjs_uint readed = zs->stream->Read(buf, (tjs_uint)size);
  zs->pos += readed;
  return (uLong)readed;
}

uLong ZCALLBACK zip_write(voidpf, voidpf, const void *, uLong) { return 0; }

ZPOS64_T ZCALLBACK zip_tell(voidpf /*opaque*/, voidpf stream) {
  ZipStream *zs = reinterpret_cast<ZipStream *>(stream);
  return zs ? (ZPOS64_T)zs->pos : (ZPOS64_T)-1;
}

long ZCALLBACK zip_seek(voidpf /*opaque*/, voidpf stream, ZPOS64_T offset, int origin) {
  ZipStream *zs = reinterpret_cast<ZipStream *>(stream);
  if (!zs) return -1;
  // ZLIB_FILEFUNC_SEEK_* と TJS_BS_SEEK_* は値が一致している
  zs->pos = zs->stream->Seek((tjs_int64)offset, origin);
  return 0;
}

int ZCALLBACK zip_close(voidpf /*opaque*/, voidpf stream) {
  ZipStream *zs = reinterpret_cast<ZipStream *>(stream);
  if (!zs) return EOF;
  if (zs->stream) zs->stream->Destruct();
  delete zs;
  return 0;
}

int ZCALLBACK zip_error(voidpf /*opaque*/, voidpf stream) {
  return stream ? 0 : EOF;
}

std::string ToLower(const std::string &s) {
  std::string r(s);
  std::transform(r.begin(), r.end(), r.begin(),
                 [](unsigned char c) { return (char)tolower(c); });
  return r;
}

}  // namespace

// ---------------------------------------------------------------------------

EffekseerZip::EffekseerZip() : mZipFile(nullptr) {}

EffekseerZip::~EffekseerZip() { close(); }

bool EffekseerZip::IsZip(const void *buffer, size_t size) {
  const unsigned char *p = reinterpret_cast<const unsigned char *>(buffer);
  return size > 4 && p[0] == 0x50 && p[1] == 0x4B && p[2] == 0x03 && p[3] == 0x04;
}

bool EffekseerZip::HasZipExtension(const ttstr &storage) {
  std::string name;
  if (!TVPUtf16ToUtf8(name, storage.c_str())) return false;
  name = ToLower(name);
  const std::string ext(".efkzip");
  return name.size() >= ext.size() &&
         name.compare(name.size() - ext.size(), ext.size(), ext) == 0;
}

bool EffekseerZip::open(const ttstr &storage) {
  close();

  zlib_filefunc64_def zlibfunc = {
      zip_open, zip_read, zip_write, zip_tell, zip_seek, zip_close, zip_error, nullptr,
  };
  // filename には ttstr のポインタをそのまま渡す (zip_open で受け取る)
  mZipFile = unzOpen2_64(reinterpret_cast<const void *>(&storage), &zlibfunc);
  if (mZipFile == nullptr) return false;
  mStorage = storage;
  return true;
}

void EffekseerZip::close() {
  if (mZipFile) {
    unzClose((unzFile)mZipFile);
    mZipFile = nullptr;
  }
  mStorage = ttstr();
}

bool EffekseerZip::exists(const std::string &name) {
  if (!mZipFile) return false;
  return unzLocateFile((unzFile)mZipFile, name.c_str(), 2) == UNZ_OK;
}

bool EffekseerZip::read(const std::string &name, std::vector<tjs_uint8> &out) {
  out.clear();
  if (!mZipFile) return false;
  unzFile uf = (unzFile)mZipFile;
  if (unzLocateFile(uf, name.c_str(), 2) != UNZ_OK) return false;
  if (unzOpenCurrentFile(uf) != UNZ_OK) return false;

  bool result = false;
  unz_file_info info;
  char inzip[1024];
  if (unzGetCurrentFileInfo(uf, &info, inzip, sizeof(inzip), nullptr, 0, nullptr, 0) == UNZ_OK) {
    out.resize((size_t)info.uncompressed_size);
    size_t rest = out.size();
    tjs_uint8 *p = out.data();
    result = true;
    while (rest > 0) {
      const int readed = unzReadCurrentFile(uf, p, (unsigned)rest);
      if (readed <= 0) {
        // 壊れているか読み切れなかった
        out.clear();
        result = false;
        break;
      }
      rest -= (size_t)readed;
      p += readed;
    }
  }
  unzCloseCurrentFile(uf);
  return result;
}

std::string EffekseerZip::findByExtension(const char *ext) {
  if (!mZipFile || !ext) return std::string();
  unzFile uf = (unzFile)mZipFile;
  const std::string want = ToLower(ext);

  if (unzGoToFirstFile(uf) != UNZ_OK) return std::string();
  do {
    char inzip[1024];
    unz_file_info info;
    if (unzGetCurrentFileInfo(uf, &info, inzip, sizeof(inzip), nullptr, 0, nullptr, 0) == UNZ_OK) {
      const std::string name(inzip);
      const std::string lower = ToLower(name);
      if (lower.size() >= want.size() &&
          lower.compare(lower.size() - want.size(), want.size(), want) == 0) {
        return name;
      }
    }
  } while (unzGoToNextFile(uf) == UNZ_OK);
  return std::string();
}
