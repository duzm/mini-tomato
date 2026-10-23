#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "settings.h"
#include <shlobj.h>
#include <map>
#include <limits>
#include <vector>
#include <cstdlib>
#include <cstdio>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace tomato {
namespace {
// A bounded JSON reader: validate the entire document before accepting settings.
// Unknown fields, arrays and scalar values are accepted for forward compatibility.
struct Value {
    enum Type { Other, Integer, Object } type = Other;
    int integer = 0;
    std::map<std::string, Value> object;
};
class Reader {
    const std::string& s; size_t p = 0;
    void Space() { while (p < s.size() && (s[p]==' ' || s[p]=='\n' || s[p]=='\r' || s[p]=='\t')) ++p; }
    bool Take(char c) { Space(); if (p < s.size() && s[p] == c) { ++p; return true; } return false; }
    bool String(std::string& out) {
        if (!Take('"')) return false;
        while (p < s.size()) {
            unsigned char c = s[p++];
            if (c == '"') return true;
            if (c < 32) return false;
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (p == s.size()) return false;
            c = s[p++];
            if (c == 'u') {
                unsigned code = 0;
                for (int i=0; i<4; ++i) {
                    if (p == s.size()) return false;
                    char h = s[p++]; int n = h >= '0' && h <= '9' ? h-'0' : h >= 'a' && h <= 'f' ? h-'a'+10 : h >= 'A' && h <= 'F' ? h-'A'+10 : -1;
                    if (n < 0) return false;
                    code = code*16+n;
                }
                if (code < 128) out += static_cast<char>(code); else out += '?';
            } else {
                switch (c) {
                case '"': case '\\': case '/': out += static_cast<char>(c); break;
                case 'b': out += '\b'; break; case 'f': out += '\f'; break;
                case 'n': out += '\n'; break; case 'r': out += '\r'; break; case 't': out += '\t'; break;
                default: return false;
                }
            }
        }
        return false;
    }
    bool Read(Value& v, int depth) {
        if (depth > 32) return false;
        Space(); if (p == s.size()) return false;
        if (Take('{')) {
            v.type = Value::Object;
            if (Take('}')) return true;
            do {
                std::string key; Value child;
                if (!String(key) || !Take(':') || !Read(child, depth+1)) return false;
                v.object[key] = std::move(child);
                if (Take('}')) return true;
            } while (Take(','));
            return false;
        }
        if (Take('[')) {
            if (Take(']')) return true;
            do { Value child; if (!Read(child, depth+1)) return false; if (Take(']')) return true; } while (Take(','));
            return false;
        }
        if (s[p] == '"') { std::string ignored; return String(ignored); }
        for (const char* literal : {"true", "false", "null"}) {
            size_t n = std::char_traits<char>::length(literal);
            if (s.compare(p, n, literal) == 0) { p += n; return true; }
        }
        size_t start = p;
        if (s[p] == '-') ++p;
        if (p == s.size() || s[p] < '0' || s[p] > '9') return false;
        if (s[p] == '0') ++p;
        else while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
        bool integral = true;
        if (p < s.size() && s[p] == '.') {
            integral = false; ++p; size_t begin = p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            if (begin == p) return false;
        }
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            integral = false; ++p;
            if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
            size_t begin = p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
            if (begin == p) return false;
        }
        if (integral) {
            std::string number = s.substr(start, p-start);
            // Bound length before conversion, including pathological huge integers.
            if (number.size() <= 11) {
                auto n = _strtoi64(number.c_str(), nullptr, 10);
                if (n >= INT_MIN && n <= INT_MAX) { v.type = Value::Integer; v.integer = static_cast<int>(n); }
            }
        }
        return true;
    }
public:
    explicit Reader(const std::string& input): s(input) {}
    bool Document(Value& v) { if (!Read(v, 0)) return false; Space(); return p == s.size(); }
};
const Value* Field(const Value& v, const char* key) {
    auto it = v.object.find(key); return it == v.object.end() ? nullptr : &it->second;
}
int Minutes(const Value& v, const char* key, int fallback) {
    auto n = Field(v, key); return n && n->type == Value::Integer && n->integer > 0 && n->integer <= 999 ? n->integer : fallback;
}
int Bounded(const Value& v, const char* key, int low, int high, int fallback) {
    auto n = Field(v,key);
    return n && n->type==Value::Integer && n->integer>=low && n->integer<=high ? n->integer : fallback;
}
Position Point(const Value& v, const char* key) {
    auto point = Field(v, key); if (!point || point->type != Value::Object) return {};
    auto x = Field(*point, "x"), y = Field(*point, "y");
    if (!x || !y || x->type != Value::Integer || y->type != Value::Integer) return {};
    return { x->integer, y->integer, true };
}
}
Settings ParseSettings(const std::string& json) {
    Settings result; Value root;
    if (!Reader(json).Document(root) || root.type != Value::Object) return result;
    result.focusMinutes = Minutes(root, "focus_minutes", 25);
    result.breakMinutes = Minutes(root, "break_minutes", 5);
    result.floatScale = Bounded(root,"float_scale",50,200,100);
    result.floatOpacity = Bounded(root,"float_opacity",40,100,75);
    result.root = Point(root, "root_position"); result.floating = Point(root, "float_position");
    return result;
}
std::string SerializeSettings(const Settings& s) {
    std::string text = "{\n  \"focus_minutes\": " + std::to_string(s.focusMinutes) + ",\n  \"break_minutes\": " + std::to_string(s.breakMinutes);
    text += ",\n  \"float_scale\": " + std::to_string(s.floatScale) + ",\n  \"float_opacity\": " + std::to_string(s.floatOpacity);
    auto point = [&](const char* key, Position p) { if (p.saved) text += ",\n  \"" + std::string(key) + "\": {\"x\": " + std::to_string(p.x) + ", \"y\": " + std::to_string(p.y) + "}"; };
    point("root_position", s.root); point("float_position", s.floating);
    return text + "\n}\n";
}
std::wstring SettingsPath() {
    PWSTR base = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &base))) return {};
    std::wstring path(base); CoTaskMemFree(base);
    path += L"\\MiniTomato"; CreateDirectoryW(path.c_str(), nullptr);
    return path + L"\\settings.json";
}
Settings LoadSettings(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    DWORD size = GetFileSize(file, nullptr), read = 0;
    std::string content;
    if (size <= 65536) { content.resize(size); if (!ReadFile(file, content.data(), size, &read, nullptr) || read != size) content.clear(); }
    CloseHandle(file); return ParseSettings(content);
}
bool SaveSettings(const std::wstring& path, const Settings& s) {
    if (path.empty()) return false;
    auto text = SerializeSettings(s); auto temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
    ok = FlushFileBuffers(file) && ok; CloseHandle(file);
    if (ok) ok = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    if (!ok) DeleteFileW(temp.c_str());
    return ok;
}
}
