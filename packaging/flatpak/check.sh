#!/bin/bash
# On a computer without any store set up: install the app, open it on X11 and on a Wayland desktop, and see the real window.
# Then the same for the .deb.    bash packaging/flatpak/check.sh APP.flatpak [NATIVE.deb]     (for a clean test machine, not for your own computer)
f=$(realpath "$1"); deb=${2:+$(realpath "$2")}; id=org.studio87.SupurrSaw
fail() { echo "::error::$*"; exit 1; }
if [ -z "$IN_BUS" ]; then
  sudo apt-get update -q; sudo apt-get install -yq flatpak xvfb x11-utils weston dbus-user-session dbus-x11 imagemagick >/dev/null || fail "tools"
  sudo sysctl -w kernel.apparmor_restrict_unprivileged_userns=0 || true
  export IN_BUS=1 XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
  sudo mkdir -p "$XDG_RUNTIME_DIR"; sudo chown "$(id -u)" "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
  exec dbus-run-session -- bash "$0" "$f" "$deb"
fi
Xvfb :77 -screen 0 1400x1000x24 & sleep 2; export DISPLAY=:77 LIBGL_ALWAYS_SOFTWARE=1
dbus-update-activation-environment DISPLAY XDG_RUNTIME_DIR      # what every desktop does at login
[ -z "$(flatpak remotes --columns=name)" ] || fail "this computer already has a store, the test would prove nothing"
# the page has tens of thousands of colours, the empty or the "needs WebKit" window under 1000
look() { for i in $(seq 1 12); do sleep 5; import -window root "$1.png"; c=$(identify -format %k "$1.png"); [ "$c" -gt 15000 ] && { echo "$1: window is complete ($c colours, $((i*5)) s)"; return 0; }; done
  xwininfo -root -tree | grep -i supurr; cat "$1.log"; fail "$1: no complete window ($c colours): $(tail -n 3 "$1.log" | tr '\n' ' ')"; }
flatpak install --user -y --noninteractive "$f" > i.log 2>&1 || { cat i.log; fail "install: $(tail -n 3 i.log | tr '\n' ' ')"; }
flatpak list --user --columns=application,branch,origin
flatpak run $id > x11.log 2>&1 & look x11; flatpak kill $id; sleep 2
weston --backend=headless --socket=wl-test > w.log 2>&1 & sleep 3
WAYLAND_DISPLAY=wl-test XDG_SESSION_TYPE=wayland flatpak run $id > wayland.log 2>&1 & look wayland; flatpak kill $id; sleep 2
if [ -n "$deb" ]; then
  sudo apt-get install -yq "$deb" >/dev/null || fail "the .deb does not install"
  [ -e /usr/lib/x86_64-linux-gnu/libwebkit2gtk-4.1.so ] && fail "developer files are here, the test would prove nothing"
  supurrsaw > deb.log 2>&1 & look deb; pkill -x supurrsaw; test -d /usr/lib/vst3/SupurrSaw.vst3 || fail "no plugin in the .deb"
fi
echo "::notice::clean computer: installed without a store, complete window on X11 and on Wayland${deb:+, and from the .deb}"; exit 0
