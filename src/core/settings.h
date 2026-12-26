#pragma once

#include <windows.h>

namespace roi {

enum class Language {
    ZhCn,
    EnUs,
};

inline constexpr wchar_t kDefaultSettingsRegPath[] = L"Software\\RealmOfInk_LockHP_Trainer";
inline constexpr wchar_t kLanguageValueName[] = L"Language";

Language DetectSystemDefaultLanguage();

Language LoadLanguagePreference(const wchar_t* regSubKey = kDefaultSettingsRegPath,
                                Language fallbackLanguage = DetectSystemDefaultLanguage());

bool SaveLanguagePreference(Language lang, const wchar_t* regSubKey = kDefaultSettingsRegPath);

}  // namespace roi
