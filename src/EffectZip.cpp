/**
 * ZIP ファイル参照 (.efkzip)
 *
 * 読み出しは tp_stub の krkrz_zip.h (zlib だけの zip 読み込み)。iTJSBinaryStream 経由で
 * 開くので、XP3 アーカイブ内に置かれた ZIP もそのまま読める。
 */
#include "EffectZip.h"

#include <algorithm>

#include "utils.hpp"

namespace {

std::string ToLower(const std::string &s) {
  std::string r(s);
  std::transform(r.begin(), r.end(), r.begin(),
                 [](unsigned char c) { return (char)tolower(c); });
  return r;
}

}  // namespace

// ---------------------------------------------------------------------------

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
  mStorage = ttstr();
  if (!mZip.open(storage)) return false;
  mStorage = storage;
  return true;
}

void EffekseerZip::close() {
  mZip.close();
  mStorage = ttstr();
}

bool EffekseerZip::exists(const std::string &name) { return mZip.find(name) != nullptr; }

bool EffekseerZip::read(const std::string &name, std::vector<tjs_uint8> &out) {
  out.clear();
  const krkrz_zip::Entry *entry = mZip.find(name);
  if (!entry) return false;
  const krkrz_zip::Result result = mZip.extract(*entry, out);
  if (result == krkrz_zip::RESULT_OK) return true;

  tjs_string entryName;
  TVPUtf8ToUtf16(entryName, entry->name);
  const ttstr path = mStorage + ttstr(TJS_W("/")) + ttstr(entryName.c_str());
  if (result == krkrz_zip::RESULT_UNSUPPORTED) {
    TVPAddImportantLog(ttstr(TJS_W("[krkreffekseer] unsupported zip entry (method ")) +
                       ttstr((tjs_int)entry->method) +
                       ((entry->flags & 1) ? TJS_W(", encrypted): ") : TJS_W("): ")) + path);
  } else {
    TVPAddImportantLog(ttstr(TJS_W("[krkreffekseer] broken zip entry: ")) + path);
  }
  return false;
}

std::string EffekseerZip::findByExtension(const char *ext) {
  if (!ext) return std::string();
  const std::string want = ToLower(ext);
  for (const krkrz_zip::Entry &entry : mZip.list()) {
    const std::string lower = ToLower(entry.name);
    if (lower.size() >= want.size() &&
        lower.compare(lower.size() - want.size(), want.size(), want) == 0) {
      return entry.name;
    }
  }
  return std::string();
}
