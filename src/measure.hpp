// SPDX-License-Identifier: GPL-3.0-or-later
// Measures how far an app scrolls, in pixels per unit of finger movement: sends
// a short, slow scroll to the window under the pointer and compares pictures of
// the window from before and after. The pictures stay in memory. KWin does not
// apply the touchpad speed to these scrolls, so the current speed is irrelevant.
#pragma once
#include "shift.hpp"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <ctime>
#include <functional>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace measure {
inline volatile std::sig_atomic_t cancelled = 0;

inline void wait(int ms) {
    timespec t{ms / 1000, ms % 1000 * 1000000L};
    nanosleep(&t, nullptr);
}

// Just enough of the Wayland protocol to send scrolls through KWin's fake input.
class Scroller {
public:
    Scroller() {
        const char *dir = getenv("XDG_RUNTIME_DIR"), *display = getenv("WAYLAND_DISPLAY");
        std::string path = display && *display ? display : "wayland-0";
        if (path[0] != '/')
            path = std::string(dir ? dir : "") + "/" + path;
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        if (path.size() >= sizeof a.sun_path)
            throw std::runtime_error("could not reach KWin");
        std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        const timeval limit{3, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        if (connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0)
            throw std::runtime_error("could not reach KWin");
        send(1, 1, {2}); // wl_display.get_registry
        send(1, 0, {3}); // wl_display.sync
        uint32_t global = 0;
        for (bool done = false; !done;) {
            uint32_t head[2];
            get(head, sizeof head);
            std::vector<uint32_t> body(std::max<uint32_t>(head[1] >> 16, 8) / 4 - 2);
            get(body.data(), body.size() * 4);
            if (head[0] == 3)
                done = true;
            else if (head[0] == 2 && (head[1] & 0xffff) == 0 && body.size() > 2
                     && std::string_view(reinterpret_cast<const char *>(&body[2]), std::min<size_t>(body[1], (body.size() - 2) * 4)).starts_with(interface))
                global = body[0];
        }
        if (!global)
            throw std::runtime_error("KWin does not allow it. Sign out and in again, then retry");
        std::vector<uint32_t> bind{global};
        text(bind, interface);
        bind.insert(bind.end(), {4, 4});
        send(2, 0, bind); // wl_registry.bind
        std::vector<uint32_t> who;
        text(who, "Touchpad Speed Control");
        text(who, "Measure how far an app scrolls");
        send(4, 0, who); // authenticate
    }
    ~Scroller() { close(fd); }
    Scroller(const Scroller &) = delete;
    Scroller &operator=(const Scroller &) = delete;

    void scroll(double units) {
        const int steps = std::max(1, int(std::lround(std::abs(units) * 2)));
        for (int i = 0; i < steps; ++i) {
            axis(units / steps);
            wait(16);
        }
        wait(200); // a pause before the fingers lift, so nothing glides on
        axis(0);
    }

private:
    static constexpr const char *interface = "org_kde_kwin_fake_input";
    int fd = -1;

    void axis(double v) { send(4, 3, {0, uint32_t(int32_t(std::lround(v * 256)))}); }
    static void text(std::vector<uint32_t> &to, const std::string &s) {
        const size_t at = to.size();
        to.push_back(uint32_t(s.size() + 1));
        to.resize(at + 1 + (s.size() + 4) / 4);
        std::memcpy(&to[at + 1], s.c_str(), s.size());
    }
    void send(uint32_t object, uint32_t opcode, std::vector<uint32_t> body) {
        body.insert(body.begin(), {object, uint32_t((body.size() + 2) * 4) << 16 | opcode});
        if (::send(fd, body.data(), body.size() * 4, MSG_NOSIGNAL) != ssize_t(body.size() * 4))
            throw std::runtime_error("KWin closed the connection");
    }
    void get(void *to, size_t n) {
        for (char *p = static_cast<char *>(to); n > 0;) {
            const ssize_t r = read(fd, p, n);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0)
                throw std::runtime_error("KWin did not answer");
            p += r, n -= size_t(r);
        }
    }
};

using Capture = std::function<shift::Picture()>;

// Finds a scroll that moves the content far enough, then confirms it: twice the
// scroll must move the content about twice as far.
inline double oneWay(const std::function<std::optional<int>(double)> &move, int direction) {
    constexpr int enough = 60; // whole lines at a time in some apps, so not too few
    double units = 3;
    int far = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto d = move(direction * units);
        if (d && std::abs(*d) >= enough) {
            far = *d;
            break;
        }
        units *= d && std::abs(*d) >= 6 ? std::clamp(std::ceil(1.3 * enough / std::abs(*d)), 2., 9.) : d ? 3 : 0.4;
        if (units > 200)
            break;
    }
    if (far == 0)
        throw std::runtime_error("the page did not scroll");
    const auto twice = move(direction * 2 * units);
    if (!twice || std::abs(*twice / (2. * far) - 1) > 0.3 || far * direction < 0)
        throw std::runtime_error("the measurements disagree");
    return (far + *twice) / (direction * 3 * units);
}

inline double run(const Capture &capture) {
    Scroller scroller;
    double total = 0;
    const auto move = [&](double units) {
        if (cancelled)
            throw std::runtime_error("it was interrupted");
        const auto before = capture();
        scroller.scroll(units);
        total += units;
        wait(700); // smooth scrolling in browsers
        const auto d = shift::moved(before, capture());
        if (d && *d == 0)
            total -= units; // already at the end, nothing to undo
        return d;
    };
    const auto undo = [&] {
        if (total != 0)
            scroller.scroll(-total);
        total = 0;
    };
    try {
        double gain;
        try {
            gain = oneWay(move, 1);
        } catch (const std::exception &) {
            if (cancelled)
                throw;
            undo();
            wait(700);
            gain = oneWay(move, -1); // for content already at its end
        }
        undo();
        return gain;
    } catch (...) {
        undo();
        throw;
    }
}
} // namespace measure
