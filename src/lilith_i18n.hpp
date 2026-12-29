// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lilith::i18n {

struct LocaleInfo {
    const char* code;
    const char* display_name;
};

const std::vector<LocaleInfo>& GetSupportedLocales();
void SetLanguage(std::string_view code);
const std::string& GetActiveLanguage();
const char* Tr(const char* english_key);

}  // namespace lilith::i18n
