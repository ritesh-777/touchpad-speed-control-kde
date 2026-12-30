// SPDX-License-Identifier: GPL-3.0-or-later
// Makes touchpad scrolling feel the same in every app on KDE Plasma (Wayland).
#include "core.hpp"
#include "measure.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <systemd/sd-event.h>
#include <unistd.h>

namespace fs = std::filesystem;
using core::string;
using core::string_view;

static const char *const usage =
    R"(Makes touchpad scrolling feel the same in every app on KDE Plasma (Wayland).

  touchpad-speed-control-kde                   show the current state
  touchpad-speed-control-kde master 1.2        speed of every app
  touchpad-speed-control-kde matching off      every app at its own default speed
  touchpad-speed-control-kde app brave-browser 0.3   this app at 30% of its own default speed
  touchpad-speed-control-kde app 'brave-*' 0.3       the same for every app matching a rule
  touchpad-speed-control-kde measure brave-browser   measure how far it scrolls, to match it
  touchpad-speed-control-kde app brave-browser reset)";

static constexpr const char *NAME = "io.github.ritesh777.TouchpadSpeedControl", *PATH = "/TouchpadSpeedControl";
static constexpr const char *KWIN = "org.kde.KWin", *INPUT = "/org/kde/KWin/InputDevice";
static constexpr const char *MANAGER = "org.kde.KWin.InputDeviceManager", *DEVICE = "org.kde.KWin.InputDevice";
static constexpr const char *SCRIPTING = "org.kde.kwin.Scripting";

// Plasma reads this to learn which arguments a method takes.
static const char *const interfaceXml = R"(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node><interface name="io.github.ritesh777.TouchpadSpeedControl">
<method name="PointerOver"><arg name="app" type="s" direction="in"/><arg name="pid" type="i" direction="in"/><arg name="window" type="s" direction="in"/><arg name="listed" type="b" direction="in"/></method>
<method name="GetState"><arg name="json" type="s" direction="out"/></method>
<method name="WaitState"><arg name="serial" type="i" direction="in"/><arg name="json" type="s" direction="out"/></method>
<method name="Describe"><arg name="text" type="s" direction="out"/></method>
<method name="SetMaster"><arg name="speed" type="d" direction="in"/></method>
<method name="SetMatching"><arg name="on" type="b" direction="in"/></method>
<method name="SetAppSpeed"><arg name="app" type="s" direction="in"/><arg name="speed" type="d" direction="in"/></method>
<method name="Measure"><arg name="app" type="s" direction="in"/></method>
<method name="ResetApp"><arg name="app" type="s" direction="in"/></method>
</interface></node>)";

struct BusError : std::runtime_error {
    string name;
    BusError(const sd_bus_error &e, int r)
        : std::runtime_error(e.message ? e.message : strerror(-r)), name(e.name ? e.name : "") {}
};
struct Error {
    sd_bus_error e = SD_BUS_ERROR_NULL;
    ~Error() { sd_bus_error_free(&e); }
    int check(int r) const { return r < 0 ? throw BusError(e, r) : r; }
};
struct Unref {
    void operator()(sd_bus_message *m) const { sd_bus_message_unref(m); }
};
using Message = std::unique_ptr<sd_bus_message, Unref>;

static sd_bus *bus;

template <class... A>
static Message call(const char *dest, const char *path, const char *iface, const char *member, const char *types, A... args) {
    Error e;
    sd_bus_message *reply = nullptr;
    e.check(sd_bus_call_method(bus, dest, path, iface, member, &e.e, &reply, types, args...));
    return Message(reply);
}

static double readFactor(const string &pad) {
    Error e;
    double v = 1;
    e.check(sd_bus_get_property_trivial(bus, KWIN, pad.c_str(), DEVICE, "scrollFactor", &e.e, 'd', &v));
    return v;
}
static void writeFactor(const string &pad, double v) {
    Error e;
    e.check(sd_bus_set_property(bus, KWIN, pad.c_str(), DEVICE, "scrollFactor", &e.e, "d", v));
}
static std::vector<string> touchpads() {
    Error e;
    char **names = nullptr;
    const int r = sd_bus_get_property_strv(bus, KWIN, INPUT, MANAGER, "devicesSysNames", &e.e, &names);
    if (r < 0 && e.e.name && strstr(e.e.name, "UnknownObject"))
        return {}; // KWin without input devices of its own
    e.check(r);
    std::vector<string> pads;
    for (char **n = names; n && *n; ++n) {
        const string path = string(INPUT) + "/" + *n;
        Error e2;
        int touchpad = 0;
        if (sd_bus_get_property_trivial(bus, KWIN, path.c_str(), DEVICE, "touchpad", &e2.e, 'b', &touchpad) >= 0 && touchpad)
            pads.push_back(path);
        free(*n);
    }
    free(names);
    return pads;
}

static string env(const char *name) {
    const char *v = getenv(name);
    return v ? v : "";
}
static fs::path userDir(const char *variable, const char *fallback) {
    const string v = env(variable);
    return v.empty() ? fs::path(env("HOME")) / fallback : fs::path(v);
}
static string readFile(const fs::path &p) {
    string s;
    const int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return s;
    char b[16384];
    for (ssize_t n; (n = read(fd, b, sizeof b)) > 0;)
        s.append(b, size_t(n));
    close(fd);
    return s;
}

static fs::path configFile() { return userDir("XDG_CONFIG_HOME", ".config") / "touchpad-speed-control-kde.conf"; }
// Exists while KWin may hold an app's speed instead of the user's own.
static fs::path marker() { return userDir("XDG_STATE_HOME", ".local/state") / "touchpad-speed-control-kde-running"; }

static void save(const core::Config &c) {
    const fs::path file = configFile(), next = file.string() + ".new";
    std::error_code ignored;
    fs::create_directories(file.parent_path(), ignored);
    const string text = core::formatConfig(c);
    FILE *f = fopen(next.c_str(), "we");
    const bool written = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    if ((f && fclose(f) != 0) || !written || rename(next.c_str(), file.c_str()) != 0)
        fprintf(stderr, "Could not save %s: %s\n", file.c_str(), strerror(errno));
}

// Back to one speed for everything. Keeps the marker if KWin has already gone.
static void restore() {
    if (access(marker().c_str(), F_OK) != 0)
        return;
    const double master = core::parseConfig(readFile(configFile())).master.value_or(1);
    for (const string &pad : touchpads())
        writeFactor(pad, master);
    unlink(marker().c_str());
}

static const core::Toolkit *detect(const string &app, int pid) {
    if (pid > 0) {
        const string proc = "/proc/" + std::to_string(pid);
        const string maps = readFile(proc + "/maps");
        const int fd = open((proc + "/exe").c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st;
        const core::Toolkit *found = nullptr;
        if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0) {
            const size_t size = size_t(st.st_size);
            void *p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) {
                found = core::classify(maps, {static_cast<const char *>(p), size});
                munmap(p, size);
            }
        }
        if (fd >= 0)
            close(fd);
        if (found)
            return found;
    }
    return core::byName(app);
}

// Where .desktop files are, the more important places first.
static std::vector<string> menuDirs() {
    string dirs = env("XDG_DATA_DIRS");
    dirs = userDir("XDG_DATA_HOME", ".local/share").string() + ":" + (dirs.empty() ? "/usr/local/share:/usr/share" : dirs) + ":";
    std::vector<string> found;
    for (size_t from = 0, to; (to = dirs.find(':', from)) != dirs.npos; from = to + 1)
        if (to > from)
            found.push_back(dirs.substr(from, to - from) + "/applications/");
    return found;
}

static string locale() {
    for (const char *v : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const string l = env(v); !l.empty())
            return l;
    return "";
}

// "wine-Programs-Game" can also be Game.desktop in the folder wine/Programs.
static string readMenuFile(const string &dir, const string &name) {
    string text = readFile(dir + name + ".desktop");
    std::error_code none;
    for (size_t dash = name.find('-'); text.empty() && dash != name.npos; dash = name.find('-', dash + 1))
        if (const string sub = dir + name.substr(0, dash) + "/"; dash > 0 && fs::is_directory(sub, none))
            text = readMenuFile(sub, name.substr(dash + 1));
    return text;
}

// With `any`, also an app that the menu does not show.
static std::optional<core::MenuEntry> menuEntry(const string &app, bool any = false) {
    string small = app;
    std::transform(small.begin(), small.end(), small.begin(), core::lower);
    if (app.empty() || app.find('/') != app.npos)
        return {};
    for (const string &name : {app, small})
        for (const string &dir : menuDirs()) {
            const string text = readMenuFile(dir, name);
            if (text.empty())
                continue;
            const auto e = core::parseDesktopEntry(text, locale());
            return (e.hidden && !any) || e.name.empty() ? std::nullopt : std::optional(e);
        }
    return {};
}

static fs::path findProgram(const string &name) {
    std::error_code none;
    if (name.starts_with('/'))
        return fs::canonical(name, none);
    const string path = env("PATH") + ":/usr/local/bin:/usr/bin:/usr/games:";
    for (size_t from = 0, to; !name.empty() && (to = path.find(':', from)) != path.npos; from = to + 1)
        if (const string p = path.substr(from, to - from) + "/" + name; to > from && access(p.c_str(), X_OK) == 0)
            return fs::canonical(p, none);
    return {};
}

// What an app that has not been opened yet is built with, or nullptr.
static const core::Toolkit *guess(const string &app, const core::MenuEntry &entry) {
    if (const auto *t = core::byName(app); t != &core::other)
        return t;
    const fs::path program = findProgram(core::programOf(entry.exec));
    if (program.empty())
        return nullptr;
    string beside; // stands in for the files it will have loaded
    for (const char *file : {"chrome_100_percent.pak", "libcef.so", "libxul.so"})
        if (access((program.parent_path() / file).c_str(), F_OK) == 0)
            beside += string(file) + " ";
    const core::Toolkit *found = nullptr;
    const int fd = open(program.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
        void *p = mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
        if (p != MAP_FAILED) {
            found = core::classify(beside, core::linkedNames({static_cast<const char *>(p), size_t(st.st_size)}));
            munmap(p, size_t(st.st_size));
        }
    }
    if (fd >= 0)
        close(fd);
    return found;
}

class Service {
public:
    core::Config config = core::parseConfig(readFile(configFile()));
    sd_event *loop = nullptr;

    void kwinAppeared() {
        try {
            pads = touchpads();
            // Without the marker the last stop was clean, so KWin holds the user's own speed.
            if (!pads.empty() && (!config.master || access(marker().c_str(), F_OK) != 0))
                config.master = std::clamp(readFactor(pads[0]), core::masterMin, core::masterMax);
            config.master = config.master.value_or(1);
            save(config);
            std::error_code ignored;
            fs::create_directories(marker().parent_path(), ignored);
            if (const int fd = open(marker().c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600); fd >= 0)
                close(fd);
            sent = 0;
            apply();
            const string script = (fs::read_symlink("/proc/self/exe").parent_path() / "kwin/main.js").string();
            call(KWIN, "/Scripting", SCRIPTING, "unloadScript", "s", NAME);
            call(KWIN, "/Scripting", SCRIPTING, "loadScript", "ss", script.c_str(), NAME);
            call(KWIN, "/Scripting", SCRIPTING, "start", "");
        } catch (const std::exception &e) {
            fprintf(stderr, "KWin is not ready: %s\n", e.what());
            sd_event_add_time_relative(loop, nullptr, CLOCK_MONOTONIC, 2000000, 0,
                [](sd_event_source *, uint64_t, void *self) { static_cast<Service *>(self)->kwinAppeared(); return 0; }, this);
        }
    }

    void devicesChanged() {
        try {
            pads = touchpads();
            sent = 0;
            ++serial;
            apply();
        } catch (const std::exception &e) {
            fprintf(stderr, "Could not list touchpads: %s\n", e.what());
        }
    }

    void stop() {
        try {
            adoptOutsideChange();
            call(KWIN, "/Scripting", SCRIPTING, "unloadScript", "s", NAME);
            restore();
        } catch (const std::exception &e) {
            fprintf(stderr, "KWin has gone, the speed is restored at the next start: %s\n", e.what());
        }
    }

    int handle(sd_bus_message *m) {
        const int before = serial;
        const int r = answer(m);
        if (serial != before)
            tell();
        return r;
    }

private:
    int answer(sd_bus_message *m) {
        const auto is = [m](const char *member) { return sd_bus_message_is_method_call(m, NAME, member) > 0; };
        const auto invalid = [m](const char *why) { return sd_bus_reply_method_errorf(m, "io.github.ritesh777.TouchpadSpeedControl.Invalid", "%s", why); };
        try {
            const char *app = "";
            double speed = 0;
            if (is("PointerOver")) {
                int pid = 0;
                const char *window = "";
                int listed = 0;
                if (sd_bus_message_read(m, "sisb", &app, &pid, &window, &listed) < 0)
                    return invalid("Expected an app, a process, a window and whether to list it");
                pointerOver(app, pid, window, listed);
                return sd_bus_reply_method_return(m, "");
            }
            if (is("GetState")) {
                adoptOutsideChange();
                return sd_bus_reply_method_return(m, "s", state().c_str());
            }
            // The state once it differs from the one with this serial, so an open
            // settings window shows changes at once without asking repeatedly.
            if (is("WaitState")) {
                int known = 0;
                if (sd_bus_message_read(m, "i", &known) < 0)
                    return invalid("Expected a serial");
                adoptOutsideChange();
                if (known == 0)
                    rescan(); // a settings window has just opened
                if (known != serial)
                    return sd_bus_reply_method_return(m, "s", state().c_str());
                const string_view sender = sd_bus_message_get_sender(m);
                std::erase_if(waiting, [&](const Message &w) { return sd_bus_message_get_sender(w.get()) == sender; });
                if (waiting.size() >= 16)
                    waiting.erase(waiting.begin());
                waiting.emplace_back(sd_bus_message_ref(m));
                return 1;
            }
            if (is("SetMaster")) {
                if (sd_bus_message_read(m, "d", &speed) < 0 || !(speed >= core::masterMin && speed <= core::masterMax))
                    return invalid("The master speed must be between 0.05 and 10");
                config.master = speed;
            } else if (is("SetMatching")) {
                int matching = 1;
                if (sd_bus_message_read(m, "b", &matching) < 0)
                    return invalid("Expected true or false");
                adoptOutsideChange();
                config.matching = matching;
            } else if (is("SetAppSpeed")) {
                if (sd_bus_message_read(m, "sd", &app, &speed) < 0)
                    return invalid("Expected an app and a speed");
                if (const char *why = core::patternError(app))
                    return invalid(why);
                if (!(speed >= core::speedMin && speed <= core::speedMax))
                    return invalid("An app's speed must be between 0.02 and 20");
                adoptOutsideChange();
                config.apps[app] = speed;
                if (this->app(app).entry && !isSeen(app))
                    config.seen.push_back(app);
            } else if (is("ResetApp")) {
                if (sd_bus_message_read(m, "s", &app) < 0)
                    return invalid("Expected an app");
                adoptOutsideChange();
                config.apps.erase(app);
                config.gains.erase(app);
            } else if (is("Measure")) {
                if (sd_bus_message_read(m, "s", &app) < 0 || core::patternError(app) || core::isPattern(app))
                    return invalid("Expected an app");
                arm(app);
            } else {
                return 0;
            }
            for (auto &[id, a] : known)
                a.match.reset();
            ++serial;
            save(config);
            apply();
            return sd_bus_reply_method_return(m, "");
        } catch (const std::exception &e) {
            fprintf(stderr, "%s failed: %s\n", sd_bus_message_get_member(m), e.what());
            sent = 0;
            return sd_bus_reply_method_errorf(m, "io.github.ritesh777.TouchpadSpeedControl.Failed", "%s", e.what());
        }
    }

    // What is known about an app, so nothing is looked up twice.
    struct App {
        int pid = -1;
        const core::Toolkit *toolkit = &core::other;
        std::optional<core::Match> match;
        std::optional<core::MenuEntry> entry;
        std::optional<core::MenuEntry> opened; // not in the menu, but its window was used
        bool sure = false; // the toolkit was seen in the running app, now or earlier
    };
    std::map<string, App> known;
    // The apps in the menu. They are read when a settings window wants the
    // list, and again only after something was installed or removed.
    std::vector<string> installed;
    std::map<string, string> windowClasses; // for windows not named like their .desktop file
    bool scanned = false;
    std::set<string> watched;
    sd_event_source *settle = nullptr;
    std::vector<string> pads;
    double sent = 0; // 0: not known
    string now, last;
    int serial = 1; // goes up with every change the settings show
    std::vector<Message> waiting;

    bool isSeen(const string &id) const { return std::find(config.seen.begin(), config.seen.end(), id) != config.seen.end(); }
    static string lowered(string s) {
        std::transform(s.begin(), s.end(), s.begin(), core::lower);
        return s;
    }
    App &app(const string &id) {
        const auto [it, added] = known.try_emplace(id);
        if (added) {
            it->second.entry = menuEntry(id);
            if (!it->second.entry && isSeen(id))
                it->second.opened = menuEntry(id, true);
            const auto kind = config.kinds.find(id);
            it->second.sure = kind != config.kinds.end();
            it->second.toolkit = it->second.sure ? core::toolkitNamed(kind->second) : nullptr;
            if (it->second.toolkit == &core::other)
                it->second.toolkit = nullptr; // a newer version may know it
            if (!it->second.toolkit)
                it->second.toolkit = it->second.entry ? guess(id, *it->second.entry) : nullptr;
            if (!it->second.toolkit)
                it->second.toolkit = core::byName(id);
        }
        if (!it->second.match)
            it->second.match = core::appSpeed(config.apps, id);
        return it->second;
    }

    void scan() {
        if (scanned)
            return;
        scanned = true;
        installed.clear();
        windowClasses.clear();
        std::set<string> met;
        for (const string &dir : menuDirs()) {
            watch(dir);
            std::error_code none, unknown;
            for (fs::recursive_directory_iterator f(dir, none), end; !none && f != end; f.increment(none)) {
                if (f->is_directory(unknown)) {
                    watch(f->path().string());
                    continue;
                }
                string file = f->path().lexically_relative(dir).string();
                std::replace(file.begin(), file.end(), '/', '-');
                if (!file.ends_with(".desktop") || !met.insert(file).second)
                    continue; // a more important folder has it, perhaps to hide it
                const auto e = core::parseDesktopEntry(readFile(f->path()), locale());
                const string id = file.substr(0, file.size() - 8);
                if (e.hidden || !e.listed || e.name.empty() || core::patternError(id) || core::isPattern(id) || (!e.tryExec.empty() && findProgram(e.tryExec).empty()))
                    continue;
                installed.push_back(id);
                for (const string &name : {e.windowClass, core::steamWindow(e.exec)})
                    if (!name.empty())
                        windowClasses.try_emplace(lowered(name), id);
            }
        }
    }

    void watch(const string &dir) {
        if (watched.contains(dir))
            return;
        if (sd_event_add_inotify(loop, nullptr, dir.c_str(), IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ONLYDIR,
                [](sd_event_source *, const inotify_event *, void *self) { static_cast<Service *>(self)->menuChanged(); return 0; }, this) < 0)
            return; // not there yet; looked for again at the next scan
        watched.insert(dir);
    }

    // Packages write many files, so this waits until they are done.
    void menuChanged() {
        settle = sd_event_source_disable_unref(settle);
        settle = after(500, [](sd_event_source *, uint64_t, void *self) {
            static_cast<Service *>(self)->rescan();
            static_cast<Service *>(self)->tell();
            return 0;
        });
    }
    void rescan() {
        scanned = false;
        ++serial;
        std::erase_if(known, [this](const auto &k) { return k.first != now && !k.second.sure; });
        for (auto &[id, a] : known) {
            a.entry = menuEntry(id);
            if (a.opened && isSeen(id))
                a.opened = menuEntry(id, true);
        }
    }

    // How fast the app scrolls at master speed 1, relative to its own default.
    double share(const string &id, const App &a) const {
        if (!a.match->key.empty())
            return a.match->speed;
        if (!config.matching)
            return 1;
        const auto gain = config.gains.find(id);
        return gain != config.gains.end() ? core::ratioFor(gain->second) : a.toolkit->ratio;
    }

    // The speed slider in the system settings moves the master speed.
    void adoptOutsideChange() {
        if (sent == 0 || pads.empty())
            return;
        const double v = readFactor(pads[0]);
        if (std::abs(v - sent) > 1e-6) {
            const App &a = app(now);
            config.master = std::clamp(std::round(v / share(now, a) * 1000) / 1000, core::masterMin, core::masterMax);
            ++serial;
            save(config);
            sent = v;
        }
    }

    void apply() {
        const App &a = app(now);
        const double want = core::factor(config.master.value_or(1), share(now, a));
        if (want == sent)
            return;
        for (const string &pad : pads)
            writeFactor(pad, want);
        sent = want;
    }

    void pointerOver(string id, int pid, const string &handle, bool listed) {
        if (!id.empty() && !app(id).entry) {
            scan();
            if (const auto c = windowClasses.find(lowered(id)); c != windowClasses.end())
                id = c->second;
        }
        window = handle;
        adoptOutsideChange();
        if (known.size() > 2000)
            known.clear();
        App &a = app(id);
        if (a.pid != pid) {
            a.pid = pid;
            a.sure = true;
            a.toolkit = detect(id, pid);
        }
        now = id;
        apply();
        if (stage == Stage::Waiting && id == target)
            startSoon();
        else if (stage == Stage::Running && handle != measured)
            kill(child, SIGTERM);
        if (!a.entry && !a.opened) {
            if (!listed || id.empty() || core::patternError(id) || core::isPattern(id))
                return; // a panel or the like
            a.opened = menuEntry(id, true);
            if (!a.opened) {
                a.opened.emplace(); // no entry at all: listed until the next sign-in
                a.opened->name = id;
            }
        }
        if (last != id)
            ++serial;
        last = id;
        // Remembered while its entry exists, so removing the app removes it here.
        if (!isSeen(id) && !core::patternError(id) && (a.entry || menuEntry(id, true))) {
            config.seen.push_back(id);
            save(config);
        }
        if (auto &kind = config.kinds[id]; kind != a.toolkit->name) {
            kind = a.toolkit->name;
            ++serial;
            save(config);
        }
    }

    // Measuring: armed for an app, it starts once the pointer rests on that
    // app's window, and runs in a process of its own so scrolling goes on.
    enum class Stage { Idle, Waiting, Running } stage = Stage::Idle;
    string window, target, measured, output;
    pid_t child = 0;
    sd_event_source *rest = nullptr, *limit = nullptr, *pipeEnd = nullptr;

    sd_event_source *after(uint64_t ms, sd_event_time_handler_t f) {
        sd_event_source *s = nullptr;
        sd_event_add_time_relative(loop, &s, CLOCK_MONOTONIC, ms * 1000, 0, f, this);
        return s;
    }
    string nameOf(const string &id) {
        const App &a = app(id);
        return a.entry ? a.entry->name : a.opened ? a.opened->name : id;
    }
    void idle() {
        rest = sd_event_source_disable_unref(rest);
        limit = sd_event_source_disable_unref(limit);
        pipeEnd = sd_event_source_disable_unref(pipeEnd);
        stage = Stage::Idle;
        target.clear();
        ++serial;
    }
    void arm(const string &id) {
        if (stage == Stage::Running)
            throw std::runtime_error("Another app is being measured");
        const bool again = stage == Stage::Waiting && target == id;
        idle();
        if (again)
            return; // the button works as a switch
        stage = Stage::Waiting;
        target = id;
        limit = after(60000, [](sd_event_source *, uint64_t, void *self) {
            auto *s = static_cast<Service *>(self);
            if (s->stage == Stage::Waiting) {
                const string name = s->nameOf(s->target);
                s->idle();
                s->tell();
                notify("Could not measure " + name, "The pointer did not rest on it within 1 minute. Its speed has not changed.");
            }
            return 0;
        });
        if (now == id)
            startSoon();
    }
    void startSoon() {
        rest = sd_event_source_disable_unref(rest);
        rest = after(1500, [](sd_event_source *, uint64_t, void *self) {
            static_cast<Service *>(self)->startMeasuring();
            return 0;
        });
    }
    void startMeasuring() {
        int fd[2];
        if (stage != Stage::Waiting || now != target || window.empty() || pipe2(fd, O_CLOEXEC) != 0)
            return;
        const string self = fs::read_symlink("/proc/self/exe").string();
        child = fork();
        if (child == 0) {
            sigset_t none;
            sigemptyset(&none);
            sigprocmask(SIG_SETMASK, &none, nullptr);
            dup2(fd[1], STDOUT_FILENO);
            execl(self.c_str(), self.c_str(), "measure-window", window.c_str(), nullptr);
            _exit(1);
        }
        close(fd[1]);
        if (child < 0) {
            close(fd[0]);
            return;
        }
        stage = Stage::Running;
        measured = window;
        output.clear();
        ++serial;
        sd_event_add_io(loop, &pipeEnd, fd[0], EPOLLIN, [](sd_event_source *, int from, uint32_t, void *self) {
            char b[256];
            const ssize_t n = read(from, b, sizeof b);
            if (n > 0)
                static_cast<Service *>(self)->output.append(b, size_t(n));
            else
                static_cast<Service *>(self)->finishMeasuring();
            return 0;
        }, this);
        sd_event_source_set_io_fd_own(pipeEnd, 1);
        tell();
    }
    void finishMeasuring() {
        waitpid(child, nullptr, 0);
        const string id = target;
        const string name = nameOf(id);
        idle();
        try {
            adoptOutsideChange();
            if (const auto gain = core::toNumber(output, 0.05, 1000)) {
                config.gains[id] = *gain;
                config.apps.erase(id); // the match replaces a speed set by hand
                for (auto &[key, known] : known)
                    known.match.reset();
                save(config);
                apply();
                notify(name + " is matched", config.matching ? "It now scrolls as far as your other apps." : "Turn on Match apps automatically to use it.");
            } else {
                if (output.empty())
                    output = "It stopped unexpectedly";
                fprintf(stderr, "Could not measure %s: %s\n", id.c_str(), output.c_str());
                notify("Could not measure " + name, output + ". Open a long page, scroll to its middle and try again.");
            }
        } catch (const std::exception &e) {
            fprintf(stderr, "Measuring %s failed: %s\n", id.c_str(), e.what());
            sent = 0;
        }
        tell();
    }
    static void notify(const string &title, const string &text) {
        try {
            call("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify", "susssasa{sv}i",
                "Touchpad Speed Control", 0u, "input-touchpad", title.c_str(), text.c_str(), 0, 0, 6000);
        } catch (const std::exception &) {
        }
    }

    // Answers the settings windows that wait for a change.
    void tell() {
        if (waiting.empty())
            return;
        const string s = state();
        for (const Message &w : waiting)
            sd_bus_reply_method_return(w.get(), "s", s.c_str());
        waiting.clear();
    }

    string state() {
        struct Row { string id, name, icon, from; double speed; bool own, rule; const char *how; };
        const double master = config.master.value_or(1);
        std::vector<Row> rows, rules;
        scan();
        std::vector<string> ids = config.seen;
        for (const string &id : installed)
            if (std::find(ids.begin(), ids.end(), id) == ids.end())
                ids.push_back(id);
        for (const auto &[id, a] : known)
            if (a.opened && std::find(ids.begin(), ids.end(), id) == ids.end())
                ids.push_back(id);
        for (const auto &[key, speed] : config.apps) {
            if (core::isPattern(key))
                rules.push_back({key, key, "view-filter", "", core::factor(master, speed), true, true, "rule"});
            else if (std::find(ids.begin(), ids.end(), key) == ids.end())
                ids.push_back(key);
        }
        for (const string &id : ids) {
            const App &a = app(id);
            const bool own = !a.match->key.empty() && !core::isPattern(a.match->key);
            const char *how = !a.match->key.empty() ? "chosen" : !config.matching ? "" : config.gains.contains(id) ? "measured"
                : a.toolkit == &core::other && !a.sure ? "new" : a.toolkit == &core::qtQuick ? "same" : a.toolkit == &core::other ? "unknown" : "matched";
            // Without an entry it is gone, or was only ever named on the command line.
            const auto &entry = a.entry ? a.entry : a.opened;
            if (entry || (own && !isSeen(id)))
                rows.push_back({id, entry ? entry->name : id, entry ? entry->icon : "", own ? "" : a.match->key, core::factor(master, share(id, a)), own || config.gains.contains(id), false, how});
        }
        // The order does not depend on speeds, so no row moves while its buttons are used.
        std::sort(rows.begin(), rows.end(), [this](const Row &a, const Row &b) {
            if ((a.id == last) != (b.id == last))
                return a.id == last;
            const int c = strcasecmp(a.name.c_str(), b.name.c_str());
            return c != 0 ? c < 0 : a.id < b.id;
        });
        rows.insert(rows.end(), rules.begin(), rules.end());

        using core::number;
        const auto yes = [](bool b) { return b ? "true" : "false"; };
        string s = "{\"serial\":" + std::to_string(serial) + ",\"master\":" + number(config.master.value_or(1)) + ",\"matching\":" + yes(config.matching) + ",\"touchpads\":" + std::to_string(pads.size()) + ",\"list\":[";
        for (const Row &r : rows) {
            if (&r != &rows[0])
                s += ',';
            s += "{\"id\":" + core::quoted(r.id) + ",\"name\":" + core::quoted(r.name) + ",\"icon\":" + core::quoted(r.icon) + ",\"speed\":" + number(r.speed)
                + ",\"own\":" + yes(r.own) + ",\"from\":" + core::quoted(r.from) + ",\"how\":" + core::quoted(r.how) + ",\"rule\":" + yes(r.rule) + ",\"last\":" + yes(r.id == last && !r.rule) + "}";
        }
        const App &a = app(now);
        s += "],\"measuring\":" + core::quoted(target) + ",\"running\":" + yes(stage == Stage::Running) + ",\"now\":{\"app\":" + core::quoted(now) + ",\"toolkit\":" + core::quoted(a.toolkit->name) + ",\"factor\":" + number(sent) + "}}";
        summary = "Master speed: " + number(config.master.value_or(1)) + "\nMatch apps automatically: " + (config.matching ? "on" : "off") + "\nUnder the pointer: " + (now.empty() ? "nothing" : now) + " (" + a.toolkit->name
            + "), " + (a.match->key.empty() ? "" : "chosen by '" + a.match->key + "', ") + "speed " + number(sent);
        for (const auto &[key, speed] : config.apps)
            summary += "\n  " + key + ": " + number(speed);
        return s;
    }

public:
    string summary;
    const string &describe() {
        adoptOutsideChange();
        state();
        return summary;
    }
};

static int serve() {
    Service service;
    sd_event *loop = nullptr;
    sd_event_default(&loop);
    service.loop = loop;
    sigset_t signals;
    sigemptyset(&signals);
    for (const int s : {SIGTERM, SIGINT, SIGHUP})
        sigaddset(&signals, s);
    sigprocmask(SIG_BLOCK, &signals, nullptr);
    for (const int s : {SIGTERM, SIGINT, SIGHUP})
        // Here and not after the loop, because sd-bus closes the connection when the loop ends.
        sd_event_add_signal(loop, nullptr, s, [](sd_event_source *, const signalfd_siginfo *, void *self) {
            auto *service = static_cast<Service *>(self);
            service->stop();
            return sd_event_exit(service->loop, 0);
        }, &service);

    Error e;
    const auto on = [&service](sd_bus_message_handler_t f, const char *rule) { sd_bus_add_match(bus, nullptr, rule, f, &service); };
    sd_bus_add_object(bus, nullptr, PATH,
        [](sd_bus_message *m, void *self, sd_bus_error *) {
            auto *s = static_cast<Service *>(self);
            if (sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect") > 0)
                return sd_bus_reply_method_return(m, "s", interfaceXml);
            if (sd_bus_message_is_method_call(m, NAME, "Describe") > 0) {
                try {
                    return sd_bus_reply_method_return(m, "s", s->describe().c_str());
                } catch (const std::exception &x) {
                    return sd_bus_reply_method_errorf(m, "io.github.ritesh777.TouchpadSpeedControl.Failed", "%s", x.what());
                }
            }
            return s->handle(m);
        }, &service);
    if (const int r = sd_bus_request_name(bus, NAME, 0); r < 0) {
        fprintf(stderr, "%s\n", r == -EEXIST ? "Already running" : strerror(-r));
        return 1;
    }
    on([](sd_bus_message *m, void *self, sd_bus_error *) {
        const char *name, *before, *after;
        if (sd_bus_message_read(m, "sss", &name, &before, &after) >= 0 && *after)
            static_cast<Service *>(self)->kwinAppeared();
        return 0;
    }, "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='org.kde.KWin'");
    const auto devices = [](sd_bus_message *, void *self, sd_bus_error *) { static_cast<Service *>(self)->devicesChanged(); return 0; };
    on(devices, "type='signal',sender='org.kde.KWin',interface='org.kde.KWin.InputDeviceManager',member='deviceAdded'");
    on(devices, "type='signal',sender='org.kde.KWin',interface='org.kde.KWin.InputDeviceManager',member='deviceRemoved'");

    int up = 0;
    const Message r = call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner", "s", KWIN);
    if (sd_bus_message_read(r.get(), "b", &up) >= 0 && up)
        service.kwinAppeared();
    e.check(sd_bus_attach_event(bus, loop, 0));
    sd_event_loop(loop);
    return 0;
}

// Prints pixels per unit of finger movement, or what went wrong.
static int measureWindow(const string &window) {
    signal(SIGTERM, [](int) { measure::cancelled = 1; });
    try {
        const double gain = measure::run([&] {
            int fd[2];
            if (pipe2(fd, O_CLOEXEC) != 0)
                throw std::runtime_error("no pipe");
            Message reply;
            try {
                reply = call(KWIN, "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2", "CaptureWindow", "sa{sv}h", window.c_str(), 2,
                    "include-shadow", "b", 0, "native-resolution", "b", 0, fd[1]);
            } catch (...) {
                close(fd[0]), close(fd[1]);
                throw;
            }
            close(fd[1]);
            std::map<string, uint32_t> info;
            sd_bus_message_enter_container(reply.get(), 'a', "{sv}");
            while (sd_bus_message_enter_container(reply.get(), 'e', "sv") > 0) {
                const char *key = "", *type = "";
                char kind = 0;
                sd_bus_message_read(reply.get(), "s", &key);
                sd_bus_message_peek_type(reply.get(), &kind, &type);
                if (type && !strcmp(type, "u"))
                    sd_bus_message_read(reply.get(), "v", "u", &info[key]);
                else
                    sd_bus_message_skip(reply.get(), "v");
                sd_bus_message_exit_container(reply.get());
            }
            std::vector<uint8_t> pixels;
            uint8_t b[65536];
            for (ssize_t n; (n = read(fd[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR);)
                if (n > 0)
                    pixels.insert(pixels.end(), b, b + n);
            close(fd[0]);
            const uint32_t w = info["width"], h = info["height"], stride = info["stride"];
            // QImage formats 4 to 6 and 16 to 18 have three colours of 8 bits and a fourth byte.
            const uint32_t format = info["format"];
            if (!w || !h || stride < w * 4 || pixels.size() < size_t(stride) * h || !((format >= 4 && format <= 6) || (format >= 16 && format <= 18)))
                throw std::runtime_error("the picture could not be read");
            return shift::reduce(pixels.data(), int(w), int(h), int(stride));
        });
        if (gain < 0.05)
            throw std::runtime_error("the page did not scroll");
        printf("%g", gain);
        return 0;
    } catch (const std::exception &e) {
        printf("%c%s", toupper(e.what()[0]), e.what() + 1);
        return 1;
    }
}

int main(int argc, char **argv) {
    const std::vector<string> a(argv + 1, argv + argc);
    try {
        Error e;
        e.check(sd_bus_open_user(&bus));
        const auto me = [](const char *member, const char *types, auto... args) { return call(NAME, PATH, NAME, member, types, args...); };
        const auto speed = [](const string &s) {
            const auto v = core::toNumber(s, -1e9, 1e9);
            return v ? *v : throw std::runtime_error("Give the speed as a number, for example 1.2");
        };
        if (a == std::vector<string>{"serve"})
            return serve();
        if (a == std::vector<string>{"restore"})
            return restore(), 0;
        if (a.size() == 2 && a[0] == "measure-window")
            return measureWindow(a[1]);
        if (a.size() == 2 && a[0] == "master")
            me("SetMaster", "d", speed(a[1]));
        else if (a.size() == 2 && a[0] == "matching" && (a[1] == "on" || a[1] == "off"))
            me("SetMatching", "b", int(a[1] == "on"));
        else if (a.size() == 2 && a[0] == "measure") {
            me("Measure", "s", a[1].c_str());
            puts("Now rest the pointer on a long page in that app and leave the touchpad alone for a few seconds.");
            return 0;
        } else if (a.size() == 3 && a[0] == "app" && a[2] == "reset")
            me("ResetApp", "s", a[1].c_str());
        else if (a.size() == 3 && a[0] == "app")
            me("SetAppSpeed", "sd", a[1].c_str(), speed(a[2]));
        else if (!a.empty())
            return puts(usage), 2;
        const char *text = "";
        const Message reply = me("Describe", "");
        sd_bus_message_read(reply.get(), "s", &text);
        puts(text);
        return 0;
    } catch (const BusError &x) {
        fprintf(stderr, "%s\n", x.name.find("ServiceUnknown") != string::npos ? "Touchpad Speed Control is not running." : x.what());
    } catch (const std::exception &x) {
        fprintf(stderr, "%s\n", x.what());
    }
    return 1;
}
