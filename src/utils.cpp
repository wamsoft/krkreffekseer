#include "utils.hpp"

bool TVPUtf8ToUtf16( tjs_string& out, const char *in ) {
	tjs_int len = TVPUtf8ToWideCharString( in, NULL );
	if( len < 0 ) return false;
	tjs_char* buf = new tjs_char[len];
	if( buf ) {
		try {
			len = TVPUtf8ToWideCharString( in, buf );
			if( len > 0 ) out.assign( buf, len );
			delete[] buf;
		} catch(...) {
			delete[] buf;
			throw;
		}
	}
	return len > 0;
}

bool TVPUtf8ToUtf16( tjs_string& out, const std::string& in ) {
	return TVPUtf8ToUtf16(out, in.c_str());
}

bool TVPUtf16ToUtf8( std::string& out, const tjs_char *in ) {
	tjs_int len = TVPWideCharToUtf8String( in, NULL );
	if( len < 0 ) return false;
	char* buf = new char[len];
	if( buf ) {
		try {
			len = TVPWideCharToUtf8String( in, buf );
			if( len > 0 ) out.assign( buf, len );
			delete[] buf;
		} catch(...) {
			delete[] buf;
			throw;
		}
	}
	return len > 0;
}

bool TVPUtf16ToUtf8( std::string& out, const tjs_string& in ) {
	return TVPUtf16ToUtf8(out, in.c_str());
}

static_assert(sizeof(tjs_char) == sizeof(char16_t),
              "tjs_char is expected to be a 16bit code unit (UTF-16)");

std::u16string TVPTtstrToU16( const tjs_char *in ) {
	std::u16string out;
	if (in) {
		for (const tjs_char *p = in; *p; p++) out.push_back((char16_t)*p);
	}
	return out;
}

std::u16string TVPTtstrToU16( const ttstr &in ) {
	return TVPTtstrToU16(in.c_str());
}

ttstr TVPU16ToTtstr( const char16_t *in ) {
	if (!in) return ttstr();
	tjs_string tmp;
	for (const char16_t *p = in; *p; p++) tmp.push_back((tjs_char)*p);
	return ttstr(tmp.c_str());
}
