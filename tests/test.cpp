// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/core.hpp"
#include "../src/shift.hpp"
#include <cstdio>
using namespace core;

static int failed = 0, count = 0;
#define CHECK(x) (++count, (x) ? void() : (++failed, void(printf("line %d failed: %s\n", __LINE__, #x))))

int main() {
    CHECK(appSpeed({}, "kate").speed == 1 && appSpeed({}, "kate").key.empty());
    CHECK(appSpeed({{"brave-*", 2}, {"brave-browser", 3}}, "Brave-Browser").speed == 3);
    CHECK(appSpeed({{"*a*", 2}, {"brave-*", 3}}, "brave-x").key == "brave-*");
    CHECK(appSpeed({{"b*", 2}, {"*b", 3}}, "bb").key == "*b");
    CHECK(appSpeed({{"brave", 2}}, "brave-browser").key.empty());
    CHECK(matches("a*b*c", "aXXbYYbc") && !matches("a*b*c", "aXXbYY") && matches("*", "") && !matches("?", ""));
    CHECK(!matches("org.kde.*", "orgxkde.kate") && matches("ORG.kde.?ate", "org.kde.Kate"));
    CHECK(factor(1, .1) == .1 && factor(2, .15) == .3 && factor(.05, .02) == .01 && factor(10, 20) == 10);
    for (const char *p : {"", " ", "a\tb", "**", " a", "a=b"})
        CHECK(patternError(p));
    CHECK(!patternError("brave-*") && !patternError("EA SPORTS FC 26"));
    CHECK(parseConfig("app My Game=0.5\nseen My Game").apps.at("My Game") == .5);
    CHECK(steamWindow("steam steam://rungameid/3405690") == "steam_app_3405690" && steamWindow("steam %U").empty());

    CHECK(classify("/opt/x/chrome_100_percent.pak libgtk-3.so.0 libQt6Quick.so.6", "libgtk-3.so.0") == &chromium);
    CHECK(classify("libQt6Quick.so.6 libQt6Widgets.so.6", "..libQt6Widgets.so.6..") == &qtWidgets);
    CHECK(classify("", "libQt6Widgets.so.6 libQt6Quick.so.6") == &qtQuick);
    CHECK(classify("libgtk-3.so.0", "python") == &gtk && classify("libgtk-3.so.0 libQt6Core.so", "python") == nullptr);
    CHECK(byName("brave-browser") == &chromium && byName("thing") == &other);
    CHECK(classify("libmergedlo.so libvclplug_kf6lo.so libQt6Widgets.so.6", "") == &libreOffice && byName("libreoffice-calc") == &libreOffice);
    CHECK(classify("libgtk-4.so.1", "libgtk-4.so.1") == &gtk4 && classify("libgtk-4.so.1", "python") == &gtk4 && std::abs(ratioFor(2.5) - gtk4.ratio) < .001);
    CHECK(byName("org.mozilla.firefox") == &firefox && std::abs(ratioFor(11.4) - firefox.ratio) < .001);
    CHECK(classify("libvcllo.so libvclplug_gtk3lo.so libgtk-3.so.0", "") == &other && std::abs(ratioFor(5.04) - libreOffice.ratio) < .003);

    const Config c = parseConfig("master=1.5\napp brave-*=2\napp x=abc\napp y=-1\njunk\nseen kate\nseen \napp z=3");
    CHECK(c.master == 1.5 && c.apps.size() == 2 && c.apps.at("brave-*") == 2 && c.apps.at("z") == 3 && c.seen.size() == 1);
    CHECK(formatConfig(parseConfig(formatConfig(c))) == formatConfig(c));
    CHECK(c.matching && !parseConfig("matching=off").matching && !parseConfig(formatConfig(parseConfig("matching=off"))).matching);
    CHECK(!parseConfig("").master && !parseConfig("master=nan").master && !parseConfig("master=0").master);
    CHECK(quoted("a\"b\\\n") == "\"a\\\"b\\\\\\u000a\"");

    const char *d = "[Desktop Entry]\nName=Files\nName[hi]=\u092b\nName[pt_BR]=Arq\nIcon=f\n[Desktop Action x]\nName=New\nIcon=n\n";
    CHECK(parseDesktopEntry(d, "en_GB.UTF-8").name == "Files" && parseDesktopEntry(d, "hi_IN.UTF-8").name == "\u092b");
    CHECK(parseDesktopEntry(d, "pt_BR.UTF-8").name == "Arq" && parseDesktopEntry(d, "").icon == "f");
    CHECK(parseDesktopEntry("[Desktop Entry]\nNoDisplay=true\nName=x", "").hidden);
    const MenuEntry menu = parseDesktopEntry("[Desktop Entry]\nType=Application\nName=x\nExec=env A=b \"/opt/a b/c\" %U\nStartupWMClass=X\nOnlyShowIn=GNOME;KDE;", "");
    CHECK(menu.listed && !menu.hidden && menu.windowClass == "X" && programOf(menu.exec) == "/opt/a b/c" && programOf("kate -n") == "kate" && programOf("") == "");
    CHECK(!parseDesktopEntry("[Desktop Entry]\nName=x\nTerminal=true", "").listed && !parseDesktopEntry("[Desktop Entry]\nOnlyShowIn=GNOME;", "").listed);
    CHECK(linkedNames("").empty() && linkedNames(string("\x7f" "ELF\x02\x01", 6)).empty() && linkedNames("#!/bin/sh").empty());
    const Config m = parseConfig("gain a=12\nkind a=gtk\nkind b=junk\ngain c=x");
    CHECK(m.gains.size() == 1 && m.kinds.size() == 1 && formatConfig(parseConfig(formatConfig(m))) == formatConfig(m));
    CHECK(std::abs(ratioFor(12) - chromium.ratio) < .001 && std::abs(ratioFor(8.6) - gtk.ratio) < .001 && std::abs(ratioFor(5.4) - qtWidgets.ratio) < .003);

    // A page beside a sidebar that does not move.
    const int w = 600, h = 700;
    const auto picture = [&](int offset, bool blank) {
        std::vector<uint8_t> p(size_t(w * h * 4), 200);
        for (int y = 0; y < h && !blank; ++y)
            for (int x = 0; x < w; ++x) {
                const unsigned line = unsigned(x < 120 ? y : y + offset) / 9, v = (line * 2654435761u ^ unsigned(x / 30) * 40503u * (line + 7)) >> 13;
                for (int c = 0; c < 4; ++c)
                    p[size_t((y * w + x) * 4 + c)] = uint8_t(v);
            }
        return shift::reduce(p.data(), w, h, w * 4);
    };
    CHECK(shift::moved(picture(0, false), picture(73, false)) == 73 && shift::moved(picture(90, false), picture(20, false)) == -70);
    CHECK(shift::moved(picture(5, false), picture(5, false)) == 0);
    CHECK(!shift::moved(picture(0, true), picture(0, true)) && !shift::moved(picture(0, false), picture(5000, false)).value_or(0));
    printf("%d checks, %d failed\n", count, failed);
    return failed != 0;
}
