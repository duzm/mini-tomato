#pragma once
#include <windows.h>
#include <string>

namespace tomato {
struct Position { int x = 0, y = 0; bool saved = false; };
struct Settings {
    int focusMinutes = 25, breakMinutes = 5;
    int floatScale = 100, floatOpacity = 75;
    Position root, floating;
};
Settings ParseSettings(const std::string& json);
std::string SerializeSettings(const Settings& settings);
std::wstring SettingsPath();
Settings LoadSettings(const std::wstring& path);
bool SaveSettings(const std::wstring& path, const Settings& settings);
}
