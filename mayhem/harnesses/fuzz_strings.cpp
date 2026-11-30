// Fuzz the text helpers that every GM/chat command passes through
// (common/strings.cpp). Byte 0 selects the entry point; the rest is the
// player-supplied text. Delimiters/search strings are always compile-time constants at upstream's
// call sites (and Split/GetBetween/Replace loop forever on an empty one by design of their
// contract), so the harness picks them from a fixed table by byte 1 instead of from free input.
#include "common/strings.h"

#include <cstdint>
#include <cstring>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	if (size < 1) {
		return 0;
	}
	const uint8_t sel = data[0];
	static const char *const kDelims[] = {",", " ", "|", "^", ":", "\x12", "-", "<>", "\n", "\"", "%T", "_"};
	const size_t nd = sizeof(kDelims) / sizeof(kDelims[0]);
	const uint8_t d = size > 1 ? data[1] : 0;
	const std::string b = kDelims[d % nd];
	const std::string b2 = kDelims[(d / nd) % nd];
	std::string a = size > 2 ? std::string(reinterpret_cast<const char *>(data + 2), size - 2) : std::string();

	switch (sel % 16) {
	case 0: (void)Strings::TimeToSeconds(a); break;
	case 1: (void)Strings::Split(a, b); break;
	case 2: (void)Strings::GetBetween(a, b, b2); break;
	case 3: (void)Strings::Commify(a); break;
	case 4: (void)Strings::Slugify(a, b); break;
	case 5: (void)Strings::IsValidJson(a); break;
	case 6:
		(void)Strings::ToInt(a); (void)Strings::ToBigInt(a); (void)Strings::ToUnsignedInt(a);
		(void)Strings::ToUnsignedBigInt(a); (void)Strings::ToFloat(a);
		(void)Strings::IsNumber(a); (void)Strings::IsFloat(a); (void)Strings::ToBool(a);
		break;
	case 7: (void)Strings::Escape(a); break;
	case 8: (void)Strings::Replace(a, b, "x"); break;
	case 9: {
		std::string account, loginserver;
		ParseAccountString(a, account, loginserver);
		break;
	}
	case 10: (void)SanitizeWorldServerName(a); break;
	case 11: (void)FormatName(a); break;
	case 12: {
		auto words = Strings::Split(a, ' ');
		(void)Strings::Wrap(words, b);
		(void)Strings::Join(words, b);
		break;
	}
	case 13: (void)Strings::SearchDelim(a, b); (void)Strings::Split(a, ','); break;
	case 14: {
		std::string t = a;
		Strings::Trim(t);
		(void)Strings::UcFirst(t); (void)Strings::RemoveNumbers(t);
		break;
	}
	case 15: (void)hextoi(a.c_str()); (void)hextoi64(a.c_str()); (void)atobool(a.c_str()); break;
	}
	return 0;
}
