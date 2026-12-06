#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace unst::reg {

// RAII wrapper around a WOW64-explicit registry key.
class RegKey {
public:
    RegKey() = default;
    ~RegKey();
    RegKey(const RegKey&) = delete;
    RegKey& operator=(const RegKey&) = delete;
    RegKey(RegKey&& other) noexcept;
    RegKey& operator=(RegKey&& other) noexcept;

    // wowFlags: KEY_WOW64_64KEY / KEY_WOW64_32KEY / 0 (HKCU, default view).
    bool Open(HKEY root, const std::wstring& subKey, REGSAM wowFlags, bool writable = false);
    bool IsOpen() const { return hKey_ != nullptr; }

    // Enumerates immediate subkey names.
    std::vector<std::wstring> SubKeys() const;

    bool ReadString(const std::wstring& valueName, std::wstring& out) const;
    bool ReadUInt32(const std::wstring& valueName, uint32_t& out) const;
    bool ReadFlag(const std::wstring& valueName) const; // DWORD == 1

    HKEY Handle() const { return hKey_; }

private:
    HKEY hKey_ = nullptr;
};

// Opens a child key relative to an open parent; returns false on failure.
bool OpenChild(HKEY parent, const std::wstring& subKey, REGSAM wowFlags, HKEY& out);

} // namespace unst::reg
