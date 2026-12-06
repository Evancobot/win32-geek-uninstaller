#include "infra/string_utils.h"

#include <windows.h>

#include <cwchar>
#include <cwctype>

namespace unst::strutil {

std::wstring Trim(const std::wstring& s) {
    const auto first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    const auto last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

bool ContainsIgnoreCase(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty()) return true;
    return Lower(haystack).find(Lower(needle)) != std::wstring::npos;
}

std::wstring FormatInstallDate(const std::wstring& rawIn) {
    const auto raw = Trim(rawIn);
    if (raw.size() != 8) return {};
    for (wchar_t c : raw) {
        if (c < L'0' || c > L'9') return {};
    }
    int year = 0, month = 0, day = 0;
    if (std::swscanf(raw.c_str(), L"%4d%2d%2d", &year, &month, &day) != 3) return {};
    if (month < 1 || month > 12 || day < 1 || day > 31) return {};
    wchar_t buf[16] = {};
    std::swprintf(buf, 16, L"%04d/%02d/%02d", year, month, day);
    return buf;
}

std::wstring FormatSizeKB(uint32_t sizeKB) {
    if (sizeKB == 0 || sizeKB == 0xFFFFFFFFu) return L"unknown";
    return FormatSizeBytes(static_cast<uint64_t>(sizeKB) * 1024ull, true);
}

std::wstring FormatSizeBytes(uint64_t bytes, bool known) {
    if (!known || bytes == 0) return L"unknown";
    static const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    wchar_t buf[32] = {};
    const int decimals = (unit == 0) ? 0 : (value < 10.0 ? 2 : value < 100.0 ? 1 : 0);
    std::swprintf(buf, 32, L"%.*f %ls", decimals, value, units[unit]);
    return buf;
}

std::wstring EscapeJson(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t c : s) {
        switch (c) {
        case L'"':  out += L"\\\""; break;
        case L'\\': out += L"\\\\"; break;
        case L'\n': out += L"\\n"; break;
        case L'\r': out += L"\\r"; break;
        case L'\t': out += L"\\t"; break;
        default:
            if (c < 0x20) {
                wchar_t buf[8] = {};
                std::swprintf(buf, 8, L"\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out += c;
            }
        }
    }
    return out;
}

std::wstring Utf8ToWiden(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int len = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring wide(len, L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                          static_cast<int>(utf8.size()), wide.data(), len);
    return wide;
}

std::string WidenToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int len = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, nullptr, nullptr);
    std::string utf8(len, '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                          static_cast<int>(wide.size()), utf8.data(), len,
                          nullptr, nullptr);
    return utf8;
}

} // namespace unst::strutil
