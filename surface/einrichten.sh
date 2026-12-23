#!/bin/bash
# Richtet das Surface unter Kubuntu 26.04 ein: Surface-Kernel (Stift und Touch) und Notizblatt.
# Braucht kein Internet. Aufruf im Ordner "Surface-Dateien":   bash einrichten.sh
cd "$(dirname "$(readlink -f "$0")")" || exit 1
if [ "$(id -u)" != 0 ]; then
  echo "Bitte dein Passwort eingeben (es erscheint nichts beim Tippen) und Enter drücken."
  exec sudo bash "$(readlink -f "$0")" "$@"
fi
fertig() { echo; echo "ABGEBROCHEN: $1"; exit 1; }

. /etc/os-release
[ "$VERSION_ID" = "26.04" ] || fertig "Das hier passt nur zu Kubuntu/Ubuntu 26.04, installiert ist $PRETTY_NAME."
if grep -qw casper /proc/cmdline; then
  fertig "Du bist noch im Probiermodus vom Stick. Erst Kubuntu installieren, neu starten, dann dieses Skript."
fi
if mokutil --sb-state 2>/dev/null | grep -qi "SecureBoot enabled"; then
  fertig "Secure Boot ist noch an, damit startet der Surface-Kernel nicht.
Surface ausschalten, Lauter-Taste halten und einschalten, Security -> Secure Boot -> Disabled.
Danach dieses Skript noch einmal starten."
fi

echo "== 1/3 Dateien prüfen"
sha256sum --quiet -c pruefsummen.txt || fertig "Eine Datei ist beschädigt. Den Ordner bitte neu auf den Stick kopieren."

echo "== 2/3 Installieren (dauert ein paar Minuten)"
T=$(mktemp -d); chmod 755 "$T"; trap 'rm -rf "$T"' EXIT
for d in pakete/*.deb; do
  p=$(dpkg-deb -f "$d" Package); v=$(dpkg-deb -f "$d" Version)
  alt=$(dpkg-query -W -f='${db:Status-Status} ${Version}' "$p" 2>/dev/null)
  # schon gleich neu oder neuer vorhanden: auslassen
  if [ "${alt%% *}" = installed ] && dpkg --compare-versions "${alt#* }" ge "$v"; then continue; fi
  cp "$d" "$T/"
done
if ls "$T"/*.deb >/dev/null 2>&1; then
  export DEBIAN_FRONTEND=noninteractive
  apt-get install -y --no-install-recommends "$T"/*.deb || fertig "Die Installation hat nicht geklappt. Mach ein Foto von den Zeilen darüber."
else
  echo "Alles schon installiert."
fi

echo "== 3/3 Updates für den Surface-Kernel einrichten"
install -m 644 linux-surface.gpg /usr/share/keyrings/linux-surface.gpg
echo "deb [arch=amd64 signed-by=/usr/share/keyrings/linux-surface.gpg] https://pkg.surfacelinux.com/debian release main" >/etc/apt/sources.list.d/linux-surface.list
# Startmenü 5 Sekunden zeigen und Windows darin anbieten, falls es noch da ist
mkdir -p /etc/default/grub.d
printf 'GRUB_TIMEOUT_STYLE=menu\nGRUB_TIMEOUT=5\nGRUB_DISABLE_OS_PROBER=false\n' >/etc/default/grub.d/surface.cfg
command -v update-grub >/dev/null && update-grub

K=$(ls /boot/vmlinuz-*surface* 2>/dev/null | tail -1)
[ -n "$K" ] || fertig "Der Surface-Kernel fehlt in /boot."
echo
echo "FERTIG. Installiert: ${K#/boot/vmlinuz-} und Notizblatt $(dpkg-query -W -f='${Version}' notizblatt)."
echo "Jetzt neu starten. Danach gehen Stift und Touch, und Notizblatt steht im Startmenü."
