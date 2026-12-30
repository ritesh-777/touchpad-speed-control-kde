#!/bin/bash
# Installs a built release on a clean system with KDE as a normal user, a .tar.gz
# through install.sh and a .deb or .rpm with the system's own tool:
# clean-system.sh <image> <file>. Needs docker.
set -euo pipefail

if [ "$1" != inside ]; then
    cd "$(dirname "$(readlink -f "$0")")/.."
    case $1 in
    debian*) setup='export DEBIAN_FRONTEND=noninteractive; apt-get update -q && apt-get install -yq --no-install-recommends systemd systemd-sysv dbus-user-session libpam-systemd sudo curl expect kwin-wayland plasma-workspace systemsettings' ;;
    fedora*) setup='dnf install -yq --setopt=install_weak_deps=0 systemd systemd-pam util-linux sudo curl expect kwin plasma-workspace plasma-systemsettings' ;;
    arch*) setup='pacman -Syu --noconfirm --needed sudo curl expect kwin plasma-workspace systemsettings' ;;
    esac
    id=$(docker run -d "$1" sleep infinity)
    docker exec "$id" bash -c "$setup" >setup.log 2>&1 || { tail -30 setup.log; exit 1; }
    docker commit "$id" clean-kde >/dev/null; docker rm -f "$id" >/dev/null
    id=$(docker run -d --privileged --cgroupns=private --tmpfs /run --tmpfs /tmp -v "$PWD:/src:ro" -v "$(readlink -f "$2"):/release/${2##*/}:ro" clean-kde /usr/lib/systemd/systemd)
    trap 'docker rm -f "$id" >/dev/null' EXIT
    timeout 400 docker exec "$id" bash /src/tests/clean-system.sh inside
    exit
fi

if [ "$(id -u)" = 0 ]; then
    for _ in $(seq 60); do systemctl is-active -q dbus.socket systemd-logind && break; sleep 1; done
    # The release may not be public yet: hand over the built file for that one address.
    printf '#!/bin/bash\ncase $* in *releases/latest*) cp /release/*.tar.gz "${@: -1}";; *) exec /usr/bin/curl "$@";; esac\n' > /usr/local/bin/curl
    chmod 755 /usr/local/bin/curl
    useradd -m tester; echo tester:test | chpasswd; echo 'tester ALL=(ALL) ALL' > /etc/sudoers.d/tester
    loginctl enable-linger tester
    id=$(id -u tester)
    for _ in $(seq 20); do [ -S "/run/user/$id/bus" ] && break; sleep 1; done
    [ -S "/run/user/$id/bus" ] || { systemctl status "user@$id" "user-runtime-dir@$id" --no-pager; journalctl -b --no-pager | tail -40; echo "FAILED: no user session"; exit 1; }
    cd /home/tester
    exec runuser -u tester -- env HOME=/home/tester PATH="/usr/local/bin:$PATH" XDG_RUNTIME_DIR="/run/user/$id" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$id/bus" bash /src/tests/clean-system.sh inside
fi

N=touchpad-speed-control-kde P=plasma/kcms/systemsettings/kcm_touchpadspeedcontrol.so
ok() { echo "ok: $*"; }
no() { echo "FAILED: $*"; systemctl --user status $N --no-pager 2>&1 | tail -15; exit 1; }
# Runs a command on a terminal and types the password when asked. Prints "asked" then.
typed() {
    COMMAND=$1 timeout -k 2 120 expect -c '
        set timeout 60
        spawn bash -c $env(COMMAND)
        expect {
            -re {assword[^\n]*: ?$} { send "test\r"; puts "\n<asked>"; exp_continue }
            timeout { puts "\nNothing happened for a minute."; exit 9 }
            eof
        }
        exit [lindex [wait] 3]' </dev/null
}
. /etc/os-release; echo "== $PRETTY_NAME, $(kwin_wayland --version 2>/dev/null)"

systemd-run --user -q --unit=test-kwin -E KWIN_COMPOSE=Q -E LIBGL_ALWAYS_SOFTWARE=1 kwin_wayland --virtual --no-lockscreen --socket wayland-test
for _ in $(seq 30); do [ -S "$XDG_RUNTIME_DIR/wayland-test" ] && break; sleep 1; done
[ -S "$XDG_RUNTIME_DIR/wayland-test" ] || no "KWin did not start"

file=$(echo /release/*)
case $file in
*.deb) add="sudo apt-get install -y $file" remove="sudo apt-get remove -y $N" ;;
*.rpm) add="sudo dnf install -y $file" remove="sudo dnf remove -y $N" ;;
*) add='cat /src/install.sh | bash' remove="$HOME/.local/share/$N/uninstall.sh" ;;
esac
out=$(typed "$add") || { echo "$out"; no "install"; }
echo "$out" | tail -25; [[ $out == *"<asked>"* ]] && ok "installed, password asked" || no "no password was asked"
if [[ $file != *.tar.gz ]]; then # a package starts at the next login
    systemctl --user daemon-reload; systemctl --user is-enabled $N || no "it will not start at login"
    systemctl --user start $N
fi
sleep 2; systemctl --user is-active -q $N && ok "service runs" || no "service"
PATH="$HOME/.local/bin:$PATH" $N | grep "Master speed" && ok "service answers" || no "no answer"
page=$(ls /usr/lib/*-linux-gnu/qt6/plugins/$P /usr/lib64/qt6/plugins/$P /usr/lib/qt6/plugins/$P 2>/dev/null | head -1) || true; [ -f "$page" ] && ok "page is at $page" || no "page"

# Opening the page makes System Settings call the service.
stdbuf -oL busctl --user monitor io.github.ritesh777.TouchpadSpeedControl >bus.log 2>/dev/null & monitor=$!
sleep 1; QT_FORCE_STDERR_LOGGING=1 LC_ALL=C.UTF-8 WAYLAND_DISPLAY=wayland-test QT_QPA_PLATFORM=wayland QT_QUICK_BACKEND=software timeout -k 2 15 systemsettings kcm_touchpadspeedcontrol >page.log 2>&1 || true
kill $monitor; grep -q "Member=WaitState" bus.log && ok "System Settings opened the page" || { cat page.log bus.log; no "the page did not open"; }
! grep -E 'kcm_touchpadspeedcontrol.*(Error|not |undefined)' page.log || no "errors on the page"

if [[ $file == *.tar.gz ]]; then
    out=$(typed "$add") || { echo "$out"; no "update"; }
    [[ $out != *"<asked>"* ]] && systemctl --user is-active -q $N && ok "ran again without a password" || no "second run"
else
    out=$(bash /src/install.sh 2>&1) && no "install.sh installed a second copy"
    [[ $out == *"as a package"* ]] && ok "install.sh leaves the package alone" || { echo "$out"; no "install.sh"; }
fi
typed "$remove" || no "uninstall"; sleep 1
[ ! -e "$page" ] && [ ! -e ~/.local/share/$N ] && [ ! -e /usr/lib/$N ] && ! systemctl --user is-active -q $N && ok "uninstalled" || no "something is left"
