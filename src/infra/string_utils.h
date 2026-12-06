#pragma once
#include <string>

namespace unst::strutil {

std::wstring Trim(const std::wstring& s);
std::wstring Lower(std::wstring s);
bool ContainsIgnoreCase(const std::wstring& haystack, const std::wstring& needle);

// "20260819" -> "2026/08/19"; returns empty string on any parse failure.
std::wstring FormatInstallDate(const std::wstring& raw);

// KB -> human readable ("22.4 MB", "1.99 GB"); unknown -> L"unknown".
std::wstring FormatSizeKB(uint32_t sizeKB);
std::wstring FormatSizeBytes(uint64_t bytes, bool known);

// Minimal JSON string escaping for CLI output.
std::wstring EscapeJson(const std::wstring& s);

// UTF-8 <-> UTF-16 conversions.
std::wstring Utf8ToWiden(const std::string& utf8);
std::string WidenToUtf8(const std::wstring& wide);

} // namespace unst::strutil
