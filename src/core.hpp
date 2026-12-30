// SPDX-License-Identifier: GPL-3.0-or-later
// Which speed an app gets. No D-Bus here, so the tests run anywhere.
//
//     speed sent to KWin = master x (the speed chosen for the app, or else its match)
//
// 1 is the app's own default speed. The match is what makes it scroll as far as
// other apps; with matching off it is 1. A chosen speed is used as it is.
// The app's own speed is relative: 1 means "the same as every other app".
#pragma once
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace core {
using std::string;
using std::string_view;
using Speeds = std::map<string, double, std::less<>>;

constexpr double masterMin = 0.05, masterMax = 10, speedMin = 0.02, speedMax = 20;

inline char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
inline bool isPattern(string_view key) { return key.find_first_of("*?") != key.npos; }

// * matches any run of characters and ? one character, ignoring case.
inline bool matches(string_view pattern, string_view text) {
    size_t p = 0, t = 0, star = string_view::npos, from = 0;
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            from = t;
        } else if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(text[t]))) {
            ++p, ++t;
        } else if (star != string_view::npos) {
            p = star + 1;
            t = ++from;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}

inline const char *patternError(string_view p) {
    if (p.find_first_not_of(" \t") == p.npos)
        return "Enter an app or a rule, for example brave-*";
    if (p.find_first_of("\t\r\n=") != p.npos || p.front() == ' ' || p.back() == ' ')
        return "Rules cannot contain =, or start or end with a space";
    if (p.find_first_not_of("*?") == p.npos)
        return "A rule needs at least one letter or digit besides wildcards";
    return nullptr;
}

struct Match {
    double speed = 1;
    string key; // empty when nothing is chosen
};

// The app itself first, then the most specific rule: most literal characters,
// then fewest *, then the longest. The map is sorted, so ties are stable.
inline Match appSpeed(const Speeds &speeds, string_view app) {
    const std::pair<const string, double> *best = nullptr;
    long bestRank[3] = {};
    for (const auto &entry : speeds) {
        const string &key = entry.first;
        if (!isPattern(key)) {
            if (key.size() == app.size() && matches(key, app))
                return {entry.second, key};
            continue;
        }
        if (!matches(key, app))
            continue;
        const long stars = std::count(key.begin(), key.end(), '*');
        const long marks = std::count(key.begin(), key.end(), '?');
        const long rank[3] = {long(key.size()) - stars - marks, -stars, long(key.size())};
        if (!best || std::lexicographical_compare(bestRank, bestRank + 3, rank, rank + 3)) {
            best = &entry;
            std::copy(rank, rank + 3, bestRank);
        }
    }
    return best ? Match{best->second, best->first} : Match{};
}

inline double factor(double master, double share) {
    return std::round(std::clamp(master * share, 0.01, 10.0) * 1e4) / 1e4;
}

// Every toolkit turns the same finger movement into a different distance. The
// ratio brings each one in line with Qt Quick apps. Measured on KWin 6.3.6, in
// pixels per unit of finger movement: Chromium 12 (the same at 1x, 1.5x and 2x
// display scale), Firefox 11.4 (the same at 1x, 2x and 3x), GTK 3 8.6, GTK 4 2.5
// (the same at 1x, 2x and 3x), Kate 5.4, LibreOffice 5.04 (the same at 1x, 1.5x
// and 2x, but twice that when zoomed to 200%), Qt Quick about 1. A slow scroll
// and a quick swipe need slightly different values, so these sit in between.
// LibreOffice drawn by GTK has not been measured.
struct Toolkit {
    const char *name;
    double ratio;
};
inline constexpr Toolkit chromium{"chromium", 0.1}, gtk{"gtk", 0.14}, gtk4{"gtk4", 0.48}, qtWidgets{"qtwidgets", 0.22}, qtQuick{"qtquick", 1},
    libreOffice{"libreoffice", 0.24}, firefox{"firefox", 0.105}, other{"other", 1};

inline bool has(string_view text, string_view part) { return text.find(part) != text.npos; }

// maps: the files the process has loaded. program: the bytes of its executable.
inline const Toolkit *classify(string_view maps, string_view program) {
    if (has(maps, "chrome_100_percent.pak") || has(maps, "libQt6WebEngineCore") || has(maps, "libcef.so"))
        return &chromium;
    if (has(maps, "libxul.so"))
        return &firefox;
    // It scrolls by its own rules, whichever toolkit draws its window.
    if (has(maps, "libvcllo.so") || has(maps, "libmergedlo.so"))
        return has(maps, "libvclplug_gtk") ? &other : &libreOffice;
    // What the program is linked to says more than what it has loaded: a
    // desktop theme can load Qt Quick into every Qt app.
    if (has(program, "libQt6Quick.so"))
        return &qtQuick;
    if (has(program, "libQt6Widgets.so") || has(program, "libQt5Widgets.so"))
        return &qtWidgets;
    // The maps cover scripts, whose interpreter is linked to neither.
    if (has(program, "libgtk-4.so") || (has(maps, "libgtk-4.so") && !has(maps, "libQt")))
        return &gtk4;
    if (has(program, "libgtk-3.so") || (has(maps, "libgtk-") && !has(maps, "libQt")))
        return &gtk;
    return nullptr;
}

// For a process that cannot be read.
inline const Toolkit *byName(string_view app) {
    for (string_view p : {"brave*", "google-chrome*", "chromium*", "microsoft-edge*", "vivaldi*"})
        if (matches(p, app))
            return &chromium;
    if (matches("libreoffice-*", app))
        return &libreOffice;
    return matches("firefox*", app) || matches("org.mozilla.firefox*", app) ? &firefox : &other;
}

inline const Toolkit *toolkitNamed(string_view name) {
    for (const Toolkit *t : {&chromium, &gtk, &gtk4, &qtWidgets, &qtQuick, &libreOffice, &firefox, &other})
        if (name == t->name)
            return t;
    return nullptr;
}

// From a measurement in pixels per unit of finger movement. 1.2 brings the
// measured apps to the ratios above.
inline double ratioFor(double gain) { return std::clamp(1.2 / gain, 0.02, 5.0); }

struct Config {
    std::optional<double> master;
    bool matching = true;
    Speeds apps;
    Speeds gains;                                // measured, pixels per unit
    std::map<string, string, std::less<>> kinds; // toolkit names, so a stopped app shows its speed too
    std::vector<string> seen;
};

inline string number(double v) {
    char b[32];
    snprintf(b, sizeof b, "%g", v);
    return b;
}

inline std::optional<double> toNumber(const string &s, double low, double high) {
    try {
        size_t used = 0;
        const double v = std::stod(s, &used);
        if (used == s.size() && v >= low && v <= high)
            return v;
    } catch (const std::exception &) {
    }
    return {};
}

// Lines of "master=1", "matching=off", "app NAME=1.5" and "gain NAME=12",
// "kind NAME=gtk" and "seen NAME". Bad lines are skipped.
inline Config parseConfig(string_view text) {
    Config c;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        const string line(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        const size_t eq = line.rfind('=');
        if (line.starts_with("seen ") && !patternError(line.substr(5))) {
            c.seen.push_back(line.substr(5));
        } else if (eq != line.npos && line.starts_with("app ")) {
            const string app = line.substr(4, eq - 4);
            const auto v = toNumber(line.substr(eq + 1), speedMin, speedMax);
            if (v && !patternError(app))
                c.apps[app] = *v;
        } else if (eq != line.npos && line.starts_with("gain ")) {
            if (const auto v = toNumber(line.substr(eq + 1), 0.05, 1000))
                c.gains[line.substr(5, eq - 5)] = *v;
        } else if (eq != line.npos && line.starts_with("kind ")) {
            if (toolkitNamed(line.substr(eq + 1)))
                c.kinds[line.substr(5, eq - 5)] = line.substr(eq + 1);
        } else if (line == "matching=off") {
            c.matching = false;
        } else if (line.starts_with("master=")) {
            c.master = toNumber(line.substr(7), masterMin, masterMax);
        }
    }
    return c;
}

inline string formatConfig(const Config &c) {
    string s = "master=" + number(c.master.value_or(1)) + "\n";
    if (!c.matching)
        s += "matching=off\n";
    for (const auto &[app, speed] : c.apps)
        s += "app " + app + "=" + number(speed) + "\n";
    for (const auto &[app, gain] : c.gains)
        s += "gain " + app + "=" + number(gain) + "\n";
    for (const auto &[app, kind] : c.kinds)
        s += "kind " + app + "=" + kind + "\n";
    for (const auto &app : c.seen)
        s += "seen " + app + "\n";
    return s;
}

inline string quoted(string_view s) {
    string r = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            r += '\\';
            r += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            r += b;
        } else {
            r += c;
        }
    }
    return r + "\"";
}

struct MenuEntry {
    string name, icon, exec, tryExec, windowClass;
    bool hidden = false;
    bool listed = true; // has windows of its own on KDE
};

// A list like "GNOME;KDE;".
inline bool listHas(string_view list, string_view item) {
    for (size_t from = 0; from < list.size();) {
        const size_t end = std::min(list.find(';', from), list.size());
        if (list.substr(from, end - from) == item)
            return true;
        from = end + 1;
    }
    return false;
}

// The program an Exec line starts: "env A=b /opt/x/y %U" gives "/opt/x/y".
inline string programOf(string_view exec) {
    while (true) {
        exec.remove_prefix(std::min(exec.find_first_not_of(' '), exec.size()));
        const bool quote = exec.starts_with('"');
        if (quote)
            exec.remove_prefix(1);
        const size_t end = std::min(exec.find(quote ? '"' : ' '), exec.size());
        const string_view word = exec.substr(0, end);
        if (word.empty() || (word != "env" && word != "/usr/bin/env" && !has(word, "=")))
            return string(word);
        exec.remove_prefix(std::min(end + 1, exec.size()));
    }
}

// The names of the libraries a 64-bit ELF program is linked to, among others.
// Much less to search than the whole program.
inline string_view linkedNames(string_view elf) {
    const auto at = [elf](uint64_t offset, auto v) {
        if (offset <= elf.size() && elf.size() - offset >= sizeof v)
            std::memcpy(&v, elf.data() + offset, sizeof v);
        return v;
    };
    if (!elf.starts_with("\x7f" "ELF\x02\x01"))
        return {};
    const uint64_t table = at(40, uint64_t(0)), size = at(58, uint16_t(0)), count = at(60, uint16_t(0));
    for (uint64_t i = 0; i < count; ++i) {
        const uint64_t section = table + i * size;
        if (at(section + 4, uint32_t(0)) != 6) // SHT_DYNAMIC
            continue;
        const uint64_t names = table + at(section + 40, uint32_t(0)) * size; // sh_link
        const uint64_t from = at(names + 24, uint64_t(0)), length = at(names + 32, uint64_t(0));
        return from < elf.size() ? elf.substr(from, length) : string_view();
    }
    return {};
}

// The parts of a .desktop file the settings show. locale is like "hi_IN.UTF-8".
inline MenuEntry parseDesktopEntry(string_view text, string_view locale) {
    const string full(locale.substr(0, locale.find_first_of(".@")));
    const string language = full.substr(0, full.find('_'));
    MenuEntry e;
    int rank = -1;
    bool inside = false;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        const string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.starts_with("[")) {
            if (inside)
                break;
            inside = line.starts_with("[Desktop Entry]");
            continue;
        }
        const size_t eq = line.find('=');
        if (!inside || eq == line.npos)
            continue;
        const string_view key = line.substr(0, eq), value = line.substr(eq + 1);
        const int r = key == "Name" ? 0 : key == "Name[" + language + "]" ? 1 : key == "Name[" + full + "]" ? 2 : -1;
        if (r > rank) {
            rank = r;
            e.name = value;
        } else if (key == "Icon") {
            e.icon = value;
        } else if (key == "NoDisplay" || key == "Hidden") {
            e.hidden |= value == "true";
        } else if (key == "Exec") {
            e.exec = value;
        } else if (key == "TryExec") {
            e.tryExec = value;
        } else if (key == "StartupWMClass") {
            e.windowClass = value;
        } else if ((key == "Terminal" && value == "true") || (key == "Type" && value != "Application")
                   || (key == "OnlyShowIn" && !listHas(value, "KDE")) || (key == "NotShowIn" && listHas(value, "KDE"))) {
            e.listed = false;
        }
    }
    return e;
}

// The name Steam gives a game's window, from the command that starts it.
inline string steamWindow(string_view exec) {
    constexpr string_view link = "steam://rungameid/";
    const size_t at = exec.find(link);
    if (at == exec.npos)
        return {};
    exec.remove_prefix(at + link.size());
    const string_view number = exec.substr(0, exec.find_first_not_of("0123456789"));
    return number.empty() ? string() : "steam_app_" + string(number);
}
} // namespace core
