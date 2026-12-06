#pragma once

#include <atomic>

namespace pixpeek::i18n {

inline std::atomic<bool>& EnglishFlag() noexcept {
    static std::atomic<bool> flag{ true };
    return flag;
}

inline bool IsEnglish() noexcept {
    return EnglishFlag().load(std::memory_order_relaxed);
}

inline void SetEnglish(bool en) noexcept {
    EnglishFlag().store(en, std::memory_order_relaxed);
}

inline const wchar_t* Tr(const wchar_t* ru, const wchar_t* en) noexcept {
    return IsEnglish() ? en : ru;
}

struct LocStr {
    const wchar_t* ru;
    const wchar_t* en;
    operator const wchar_t*() const noexcept { return Tr(ru, en); }
    const wchar_t* c_str() const noexcept { return Tr(ru, en); }
};

} // namespace pixpeek::i18n
