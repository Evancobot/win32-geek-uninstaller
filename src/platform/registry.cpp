#include "platform/registry.h"

namespace unst::reg {

RegKey::~RegKey() {
    if (hKey_) ::RegCloseKey(hKey_);
}

RegKey::RegKey(RegKey&& other) noexcept : hKey_(other.hKey_) {
    other.hKey_ = nullptr;
}

RegKey& RegKey::operator=(RegKey&& other) noexcept {
    if (this != &other) {
        if (hKey_) ::RegCloseKey(hKey_);
        hKey_ = other.hKey_;
        other.hKey_ = nullptr;
    }
    return *this;
}

bool RegKey::Open(HKEY root, const std::wstring& subKey, REGSAM wowFlags, bool writable) {
    if (hKey_) {
        ::RegCloseKey(hKey_);
        hKey_ = nullptr;
    }
    REGSAM access = (writable ? KEY_SET_VALUE : KEY_READ) | wowFlags;
    return ::RegOpenKeyExW(root, subKey.c_str(), 0, access, &hKey_) == ERROR_SUCCESS;
}

std::vector<std::wstring> RegKey::SubKeys() const {
    std::vector<std::wstring> result;
    if (!hKey_) return result;

    DWORD subKeys = 0;
    if (::RegQueryInfoKeyW(hKey_, nullptr, nullptr, nullptr, &subKeys, nullptr,
                           nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return result;
    }
    result.reserve(subKeys);

    DWORD capacity = MAX_PATH;
    std::wstring name(capacity, L'\0');
    for (DWORD i = 0; i < subKeys; ++i) {
        DWORD len = capacity;
        LSTATUS rc = ::RegEnumKeyExW(hKey_, i, name.data(), &len, nullptr,
                                     nullptr, nullptr, nullptr);
        if (rc == ERROR_MORE_DATA) {
            capacity = len + 1;
            name.resize(capacity);
            len = capacity;
            rc = ::RegEnumKeyExW(hKey_, i, name.data(), &len, nullptr,
                                 nullptr, nullptr, nullptr);
        }
        if (rc == ERROR_SUCCESS) {
            result.emplace_back(name.data(), len);
        }
    }
    return result;
}

bool RegKey::ReadString(const std::wstring& valueName, std::wstring& out) const {
    if (!hKey_) return false;
    DWORD type = 0;
    DWORD bytes = 0;
    LSTATUS rc = ::RegQueryValueExW(hKey_, valueName.c_str(), nullptr, &type,
                                    nullptr, &bytes);
    if (rc != ERROR_SUCCESS || bytes == 0) return false;
    if (type != REG_SZ && type != REG_EXPAND_SZ) return false;

    std::wstring buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    DWORD size = bytes;
    rc = ::RegQueryValueExW(hKey_, valueName.c_str(), nullptr, nullptr,
                            reinterpret_cast<LPBYTE>(buffer.data()), &size);
    if (rc != ERROR_SUCCESS) return false;
    const auto chars = size / sizeof(wchar_t);
    buffer.resize(chars);
    while (!buffer.empty() && buffer.back() == L'\0') buffer.pop_back();
    out = std::move(buffer);
    return true;
}

bool RegKey::ReadUInt32(const std::wstring& valueName, uint32_t& out) const {
    if (!hKey_) return false;
    DWORD type = 0;
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS rc = ::RegQueryValueExW(hKey_, valueName.c_str(), nullptr, &type,
                                          reinterpret_cast<LPBYTE>(&value), &size);
    if (rc != ERROR_SUCCESS || type != REG_DWORD) return false;
    out = value;
    return true;
}

bool RegKey::ReadFlag(const std::wstring& valueName) const {
    uint32_t value = 0;
    return ReadUInt32(valueName, value) && value == 1;
}

bool OpenChild(HKEY parent, const std::wstring& subKey, REGSAM wowFlags, HKEY& out) {
    return ::RegOpenKeyExW(parent, subKey.c_str(), 0, KEY_READ | wowFlags, &out)
           == ERROR_SUCCESS;
}

} // namespace unst::reg
