#!/bin/sh
# Removes FastRevers: the service, the program and its icons. The users' settings and exceptions
# (~/.config/fastrevers) stay; delete that folder too if they are not needed.
set -eu
if [ "$(id -u)" != 0 ]; then
    for s in sudo pkexec doas; do
        if command -v $s >/dev/null 2>&1; then exec $s sh "$(cd "$(dirname "$0")" && pwd)/uninstall.sh"; fi
    done
    echo "Run as root: su -c 'sh $0'"
    exit 1
fi
if [ -d /run/systemd/system ]; then
    systemctl disable --now fastrevers.service >/dev/null 2>&1 || true
    rm -f /etc/systemd/system/fastrevers.service
    systemctl daemon-reload
fi
if [ -f /etc/init.d/fastrevers ]; then
    rc-service fastrevers stop >/dev/null 2>&1 || true
    rc-update del fastrevers default >/dev/null 2>&1 || true
    rm -f /etc/init.d/fastrevers
fi
for d in /var/service /etc/runit/runsvdir/default /service; do
    [ -L "$d/fastrevers" ] && rm -f "$d/fastrevers"
done
sleep 1
rm -rf /etc/sv/fastrevers /etc/runit/sv/fastrevers
pkill -x fastreversd 2>/dev/null || true
pkill -x fastrevers 2>/dev/null || true
rm -f /etc/xdg/autostart/fastrevers.desktop /usr/share/applications/fastrevers.desktop /etc/modules-load.d/fastrevers.conf
rm -f /usr/local/bin/fastrevers
for s in 16 24 32 48 128; do rm -f "/usr/share/icons/hicolor/${s}x${s}/apps/fastrevers.png"; done
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -f /usr/share/icons/hicolor 2>/dev/null || true
rm -rf /opt/fastrevers /var/cache/fastrevers
echo "FastRevers is removed. Settings and exceptions stay in ~/.config/fastrevers."
