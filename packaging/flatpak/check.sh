#!/bin/bash
# On a computer without any store set up: install the app, open it on X11 and on a Wayland desktop, and see the real window.
# Then the same for the .deb.    bash packaging/flatpak/check.sh APP.flatpak [NATIVE.deb]     (for a clean test machine, not for your own computer)
f=$(realpath "$1"); deb=${2:+$(realpath "$2")}; id=org.studio87.SupurrSaw; here=$(cd "$(dirname "$0")" && pwd)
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
why() {      # what a person needs to find the cause
  echo "::warning::processes: $(ps axww -o args | grep -iE 'webkit|supurr|subprocess|bwrap|dbus-proxy' | grep -v grep | cut -c1-140 | tr '\n' '|' | head -c 900)"
  echo "::warning::windows: $(xwininfo -root -tree | grep -E '[0-9]+x[0-9]+' | sed 's/  */ /g' | cut -c1-110 | tr '\n' '|' | head -c 800)"
  echo "::warning::app log: $(tail -n 8 $HOME/.var/app/$id/config/Studio\ 87/SupurrSaw/logs/supurrsaw.log 2>/dev/null | tr '\n' '|' | head -c 700)"
  echo "::warning::inside: $(flatpak run --command=sh $id -c 'ls /usr/lib/x86_64-linux-gnu | grep -E "^lib(webkit2gtk|javascriptcoregtk|soup|gtk-3|glib-2)" | tr "\n" " "; ls /usr/libexec | grep -i webkit; ldd /usr/lib/x86_64-linux-gnu/libwebkit2gtk-4.1.so.0 | grep "not found"' 2>&1 | tr '\n' '|' | head -c 700)"
  echo "::warning::probe: $(flatpak run --command=python3 $id - < "$here/webkit_probe.py" 2>&1 | tr '\n' '|' | head -c 800)"
  echo "::warning::kernel: $(sudo dmesg | grep -iE 'segfault|trap|denied|apparmor' | tail -n 4 | cut -c1-220 | tr '\n' '|')"
  for v in "WEBKIT_DISABLE_COMPOSITING_MODE=1" "WEBKIT_DISABLE_DMABUF_RENDERER=1" "WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1" "GDK_BACKEND=x11" "NO_AT_BRIDGE=1"; do
    flatpak kill $id; sleep 1; G_MESSAGES_DEBUG=all flatpak run --env=$v $id > v.log 2>&1 &
    seen=""; for t in $(seq 40); do ps axww -o args | grep -v grep | grep -q "gtkwebkitfork-child" && seen="$seen."; ps axww -o args | grep -v grep | grep -q "WebKitWebProcess" && seen="${seen}W"; sleep 0.25; done
    import -window root v.png; echo "::warning::with $v: $(identify -format %k v.png) colours, page process $seen, $(grep -v '^ALSA\|dbind\|^$' v.log | tail -n 4 | cut -c1-200 | tr '\n' '|')"
  done
}
# the page has tens of thousands of colours, the empty or the "needs WebKit" window under 1000
look() { for i in $(seq 1 12); do sleep 5; import -window root "$1.png"; c=$(identify -format %k "$1.png"); [ "$c" -gt 15000 ] && { echo "$1: window is complete ($c colours, $((i*5)) s)"; return 0; }; done
  why; cat "$1.log"; fail "$1: no complete window ($c colours): $(tail -n 3 "$1.log" | tr '\n' ' ')"; }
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
