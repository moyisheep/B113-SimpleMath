#pragma once

namespace smm {

enum class Language { English = 0, Chinese = 1 };

// Every piece of interface text. The identifiers are generated from
// Strings.def, where each line also carries the English and Chinese text.
enum TextId {
#define SMM_TEXT(id, english, chinese) id,
#include "Strings.def"
#undef SMM_TEXT
    T_Count
};

void SetLanguage(Language language);
Language GetLanguage();
// Text in the current language. Never returns null.
const char* Text(TextId id);

} // namespace smm
