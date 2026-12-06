#include "infra/enrich_cache.h"

#include <windows.h>

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

#include "infra/settings.h"

namespace unst {

namespace {

constexpr int64_t kTtlSeconds = 7 * 24 * 60 * 60;

std::string Narrow(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, nullptr, 0,
                                        nullptr, nullptr);
    std::string out(n > 0 ? n - 1 : 0, '\0');
    if (n > 0) {
        ::WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, out.data(), n,
                              nullptr, nullptr);
    }
    return out;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) {
        ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    }
    return out;
}

std::string EscapeXml(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 4);
    for (char c : in) {
        switch (c) {
        case '&':  out += "&amp;"; break;
        case '<':  out += "&lt;"; break;
        case '>':  out += "&gt;"; break;
        case '"':  out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default:   out.push_back(c);
        }
    }
    return out;
}

std::string UnescapeXml(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        if (in[i] == '&') {
            const auto semi = in.find(';', i);
            if (semi != std::string::npos) {
                const std::string entity = in.substr(i, semi - i + 1);
                if (entity == "&amp;")       { out.push_back('&'); }
                else if (entity == "&lt;")   { out.push_back('<'); }
                else if (entity == "&gt;")   { out.push_back('>'); }
                else if (entity == "&quot;") { out.push_back('"'); }
                else if (entity == "&apos;") { out.push_back('\''); }
                else                         { out += entity; }
                i = semi + 1;
                continue;
            }
        }
        out.push_back(in[i++]);
    }
    return out;
}

int64_t NowUnix() {
    return static_cast<int64_t>(::_time64(nullptr));
}

// Extracts an attribute string from one "<Entry ...>" tag string.
std::string Attr(const std::string& tag, const std::string& name) {
    const std::string key = name + "=\"";
    const auto a = tag.find(key);
    if (a == std::string::npos) return {};
    const auto start = a + key.size();
    const auto end = tag.find('"', start);
    if (end == std::string::npos) return {};
    return UnescapeXml(tag.substr(start, end - start));
}

int64_t AttrInt64(const std::string& tag, const std::string& name,
                  int64_t def = 0) {
    const std::string v = Attr(tag, name);
    if (v.empty()) return def;
    try { return static_cast<int64_t>(std::stoll(v)); } catch (...) { return def; }
}

} // namespace

// static
std::wstring EnrichCache::CachePath() {
    return SettingsStore::ConfigDir() + L"\\cache.xml";
}

// static
EnrichCache EnrichCache::Load() {
    EnrichCache cache;
    std::ifstream f(CachePath(), std::ios::binary);
    if (!f) return cache;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string xml = ss.str();

    size_t pos = 0;
    for (;;) {
        const auto open = xml.find("<Entry ", pos);
        if (open == std::string::npos) break;
        const auto close = xml.find("/>", open);
        if (close == std::string::npos) break;
        const std::string tag = xml.substr(open, close - open);

        EnrichCacheEntry e;
        e.id = Widen(Attr(tag, "id"));
        if (e.id.empty()) { pos = close + 2; continue; }
        e.location = Widen(Attr(tag, "location"));
        e.iconPath = Widen(Attr(tag, "iconPath"));
        e.iconIndex = static_cast<int>(AttrInt64(tag, "iconIndex"));
        e.sizeBytes = static_cast<uint64_t>(AttrInt64(tag, "sizeBytes"));
        e.sizeKnown = AttrInt64(tag, "sizeKnown") != 0;
        e.locationMtime = static_cast<uint64_t>(
            AttrInt64(tag, "locationMtime"));
        e.updatedAt = AttrInt64(tag, "updatedAt");
        e.iconAt = AttrInt64(tag, "iconAt");
        cache.entries_.emplace(e.id, std::move(e));

        pos = close + 2;
    }
    return cache;
}

void EnrichCache::Save() const {
    std::ostringstream xml;
    xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<UnstEnrichCache version=\"1\" entries=\"" << entries_.size()
        << "\">\n";
    for (const auto& [id, e] : entries_) {
        xml << "  <Entry"
            << " id=\"" << EscapeXml(Narrow(e.id)) << '"'
            << " location=\"" << EscapeXml(Narrow(e.location)) << '"'
            << " iconPath=\"" << EscapeXml(Narrow(e.iconPath)) << '"'
            << " iconIndex=\"" << e.iconIndex << '"'
            << " sizeBytes=\"" << e.sizeBytes << '"'
            << " sizeKnown=\"" << (e.sizeKnown ? 1 : 0) << '"'
            << " locationMtime=\"" << e.locationMtime << '"'
            << " updatedAt=\"" << e.updatedAt << '"'
            << " iconAt=\"" << e.iconAt << '"'
            << "/>\n";
    }
    xml << "</UnstEnrichCache>\n";

    const std::wstring path = CachePath();
    const std::wstring tmp = path + L".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << xml.str();
    out.close();
    ::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool EnrichCache::Has(const std::wstring& id) const {
    return entries_.find(id) != entries_.end();
}

const EnrichCacheEntry* EnrichCache::Get(const std::wstring& id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

void EnrichCache::Put(const EnrichCacheEntry& entry) {
    entries_[entry.id] = entry;
}

void EnrichCache::Remove(const std::wstring& id) {
    entries_.erase(id);
}

// static
bool EnrichCache::IsFresh(const EnrichCacheEntry& e, int64_t nowUnix) {
    if (e.updatedAt <= 0 || nowUnix - e.updatedAt > kTtlSeconds) return false;
    if (!e.location.empty() && e.locationMtime != 0) {
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (::GetFileAttributesExW(e.location.c_str(),
                                   GetFileExInfoStandard, &fad)) {
            ULARGE_INTEGER mtime;
            mtime.LowPart = fad.ftLastWriteTime.dwLowDateTime;
            mtime.HighPart = fad.ftLastWriteTime.dwHighDateTime;
            if (static_cast<uint64_t>(mtime.QuadPart) != e.locationMtime) {
                return false;  // directory changed since last measurement
            }
        }
    }
    return true;
}

} // namespace unst
