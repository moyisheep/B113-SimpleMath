#include "Strings.h"

#include <cstddef>

namespace smm {
namespace {

struct Entry {
    const char* english;
    const char* chinese;
};

const Entry kTexts[] = {
#define SMM_TEXT(id, english, chinese) { english, chinese },
#include "Strings.def"
#undef SMM_TEXT
};

static_assert(sizeof(kTexts) / sizeof(kTexts[0]) == static_cast<std::size_t>(T_Count),
    "every text identifier needs an English and a Chinese string in Strings.def");

// The application sets this from the system locale before anything is drawn.
Language g_language = Language::English;

} // namespace

void SetLanguage(Language language) {
    g_language = language;
}

Language GetLanguage() {
    return g_language;
}

const char* Text(TextId id) {
    const int index = static_cast<int>(id);
    if (index < 0 || index >= static_cast<int>(T_Count)) return "";
    return g_language == Language::Chinese ? kTexts[index].chinese : kTexts[index].english;
}

} // namespace smm
