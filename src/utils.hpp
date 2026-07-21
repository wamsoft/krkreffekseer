#pragma once

#include "ncbind.hpp"
#include <string>
#include <vector>

extern bool TVPUtf8ToUtf16( tjs_string& out, const char *in );
extern bool TVPUtf8ToUtf16( tjs_string& out, const std::string& in );
extern bool TVPUtf16ToUtf8( std::string& out, const tjs_char *in );
extern bool TVPUtf16ToUtf8( std::string& out, const tjs_string& in );

// Effekseer はパス文字列に char16_t を使う。
// 吉里吉里の tjs_char は Windows では 16bit なのでコード単位を詰め替えるだけでよい。
extern std::u16string TVPTtstrToU16( const tjs_char *in );
extern std::u16string TVPTtstrToU16( const ttstr &in );
extern ttstr          TVPU16ToTtstr( const char16_t *in );
