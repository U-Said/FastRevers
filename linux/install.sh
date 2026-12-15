#!/bin/sh
# FastRevers for Linux: installs or updates FastRevers. Run it from the unpacked archive:  sh install.sh
# Asks for the administrator password (sudo, or a window via pkexec): the system service has to be installed.
#   sh install.sh             install, or update in place
#   sh install.sh --update    the same, without questions (used by the automatic update)
set -eu

PREFIX=/opt/fastrevers
HERE=$(cd "$(dirname "$0")" && pwd)
UPDATE=0
[ "${1:-}" = "--update" ] && UPDATE=1

say() { printf '%s\n' "$*"; }
ru() { case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in ru*|uk*|be*|kk*) return 0 ;; esac; return 1; }
msg() { if ru; then say "$1"; else say "$2"; fi; }

# --- not root yet: ask for the rights, then start the helper for this user
if [ "$(id -u)" != 0 ]; then
    msg "FastRevers ставит системную службу — нужен пароль администратора." \
        "FastRevers installs a system service: the administrator password is needed."
    if command -v sudo >/dev/null 2>&1; then
        sudo sh "$HERE/install.sh" "$@"
    elif command -v pkexec >/dev/null 2>&1; then
        pkexec sh "$HERE/install.sh" "$@"
    elif command -v doas >/dev/null 2>&1; then
        doas sh "$HERE/install.sh" "$@"
    else
        msg "Нет sudo, pkexec и doas: запустите от root:  su -c 'sh $HERE/install.sh'" \
            "No sudo, pkexec or doas: run as root:  su -c 'sh $HERE/install.sh'"
        exit 1
    fi
    # this user's helper: started here when run from the user's desktop session (not over ssh)
    if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
        pkill -x -u "$(id -u)" fastrevers 2>/dev/null || true
        (setsid "$PREFIX/fastrevers" >/dev/null 2>&1 &) || true
        msg "Готово: FastRevers работает. Значок — в области уведомлений." \
            "Done: FastRevers is running. Its icon is in the notification area."
    else
        msg "Готово. Значок FastRevers появится при следующем входе в систему." \
            "Done. The FastRevers icon starts at the next login."
    fi
    exit 0
fi

ARCH=$(uname -m)
case "$ARCH" in x86_64|amd64) WANT=x64 ;; aarch64|arm64) WANT=arm64 ;; *) WANT=$ARCH ;; esac
if [ -f "$HERE/ARCH" ] && [ "$(cat "$HERE/ARCH")" != "$WANT" ]; then
    msg "Этот архив для $(cat "$HERE/ARCH"), а компьютер — $ARCH. Скачайте FastRevers-Linux-$WANT.tar.gz." \
        "This archive is for $(cat "$HERE/ARCH") and this computer is $ARCH. Download FastRevers-Linux-$WANT.tar.gz."
    exit 1
fi

# --- the helpers running now: remember their sessions to start the new version in them
HELPERS=""
for p in $(pgrep -x fastrevers 2>/dev/null || true); do
    [ -r "/proc/$p/environ" ] || continue
    HELPERS="$HELPERS $p:$(stat -c %u "/proc/$p")"
    tr '\0' '\n' < "/proc/$p/environ" | grep -E '^(DISPLAY|WAYLAND_DISPLAY|XAUTHORITY|DBUS_SESSION_BUS_ADDRESS|XDG_RUNTIME_DIR|XDG_CURRENT_DESKTOP|XDG_SESSION_TYPE|XDG_CONFIG_HOME|HOME|LANG|LC_ALL|LC_MESSAGES|PATH|SWAYSOCK|HYPRLAND_INSTANCE_SIGNATURE)=' \
        > "/run/fastrevers-env-$p" 2>/dev/null || true
done

# --- files: the build for this system's C library (musl: Alpine and others; glibc: the rest)
LIBC=glibc
if ls /lib/ld-musl-* >/dev/null 2>&1 && [ -d "$HERE/bin/musl" ]; then LIBC=musl; fi
mkdir -p "$PREFIX"
for f in fastreversd fastrevers; do
    install -m 0755 "$HERE/bin/$LIBC/$f" "$PREFIX/$f.new"
    mv -f "$PREFIX/$f.new" "$PREFIX/$f"
done
install -m 0755 "$HERE/fastrevers-update" "$PREFIX/fastrevers-update"
if ! "$PREFIX/fastreversd" --version >/dev/null 2>&1; then
    msg "FastRevers не запускается в этой системе ($LIBC). Напишите на support@fastrevers.com." \
        "FastRevers does not run on this system ($LIBC). Please write to support@fastrevers.com."
    exit 1
fi
install -m 0755 "$HERE/install.sh" "$PREFIX/install.sh"
install -m 0755 "$HERE/uninstall.sh" "$PREFIX/uninstall.sh"
for f in VERSION ARCH LICENSE README.txt; do
    [ -f "$HERE/$f" ] && install -m 0644 "$HERE/$f" "$PREFIX/$f"
done
ln -sf "$PREFIX/fastrevers" /usr/local/bin/fastrevers 2>/dev/null || true

for s in 16 24 32 48 128; do
    [ -f "$HERE/icons/fr-$s.png" ] || continue
    mkdir -p "/usr/share/icons/hicolor/${s}x${s}/apps"
    install -m 0644 "$HERE/icons/fr-$s.png" "/usr/share/icons/hicolor/${s}x${s}/apps/fastrevers.png"
done
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -f /usr/share/icons/hicolor 2>/dev/null || true
mkdir -p /etc/xdg/autostart /usr/share/applications
install -m 0644 "$HERE/fastrevers.desktop" /etc/xdg/autostart/fastrevers.desktop
install -m 0644 "$HERE/fastrevers.desktop" /usr/share/applications/fastrevers.desktop

# --- the virtual keyboard (uinput) at every start
mkdir -p /etc/modules-load.d
echo uinput > /etc/modules-load.d/fastrevers.conf
modprobe uinput 2>/dev/null || true

# --- the service, for the init system in use
if [ -d /run/systemd/system ]; then
    install -m 0644 "$HERE/fastrevers.service" /etc/systemd/system/fastrevers.service
    systemctl daemon-reload
    systemctl enable fastrevers.service >/dev/null 2>&1
    systemctl restart fastrevers.service
    INIT=systemd
elif command -v openrc-run >/dev/null 2>&1 || [ -x /sbin/openrc-run ]; then
    install -m 0755 "$HERE/openrc/fastrevers" /etc/init.d/fastrevers
    rc-update add fastrevers default >/dev/null 2>&1 || true
    rc-service fastrevers restart >/dev/null 2>&1 || rc-service fastrevers start
    INIT=openrc
elif command -v sv >/dev/null 2>&1 && { [ -d /etc/sv ] || [ -d /etc/runit/sv ]; }; then
    SV=/etc/sv; [ -d /etc/runit/sv ] && SV=/etc/runit/sv
    mkdir -p "$SV/fastrevers"
    install -m 0755 "$HERE/runit/run" "$SV/fastrevers/run"
    for d in /var/service /etc/runit/runsvdir/default /service; do
        if [ -d "$d" ]; then ln -sfn "$SV/fastrevers" "$d/fastrevers"; break; fi
    done
    sleep 1
    sv restart fastrevers >/dev/null 2>&1 || true
    INIT=runit
else
    INIT=none
    msg "Не найден systemd, OpenRC или runit. Добавьте в автозапуск системы от root: $PREFIX/fastreversd" \
        "No systemd, OpenRC or runit found. Start this as root at boot: $PREFIX/fastreversd"
    pkill -x fastreversd 2>/dev/null || true
    (setsid "$PREFIX/fastreversd" >/dev/null 2>&1 &)
fi

# --- start the new helper in each session that had the old one
for h in $HELPERS; do
    p=${h%%:*}; u=${h#*:}
    kill "$p" 2>/dev/null || true
    envf="/run/fastrevers-env-$p"
    [ -s "$envf" ] || continue
    user=$(getent passwd "$u" | cut -d: -f1)
    if [ -n "$user" ]; then
        set --
        while IFS= read -r line; do set -- "$@" "$line"; done < "$envf"
        runuser -u "$user" -- env -i "$@" setsid "$PREFIX/fastrevers" >/dev/null 2>&1 &
    fi
    rm -f "$envf"
done

msg "FastRevers $(cat "$PREFIX/VERSION" 2>/dev/null) установлен (служба: $INIT)." \
    "FastRevers $(cat "$PREFIX/VERSION" 2>/dev/null) is installed (service: $INIT)."
[ "$UPDATE" = 1 ] || [ -n "${SUDO_USER:-}${PKEXEC_UID:-}${DOAS_USER:-}" ] || \
    msg "Войдите в систему заново, чтобы запустился значок FastRevers." \
        "Log out and in again to start the FastRevers icon."
exit 0
