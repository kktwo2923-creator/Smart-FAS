#!/system/bin/sh
set -eu
M=/data/adb/modules/ktwo_smartfas
B=$M/bin/smartfas
state=/dev/ktwo_smartfas/state
[ -r "$state" ] || { echo 'No active worker record' >&2; exit 2; }
read -r token pid born rest < "$state"
case "$pid" in ''|*[!0-9]*)exit 2;; esac
[ "$pid" -gt 1 ] || exit 2
start() { sed 's/^.*) //' "/proc/$pid/stat" | awk '{print $20}'; }
[ "$(start)" = "$born" ] || { echo 'Stale PID generation' >&2; exit 2; }
link=$(readlink "/proc/$pid/exe")
file=$(sha256sum "$B"); running=$(sha256sum "/proc/$pid/exe")
printf 'pid=%s generation=%s\n%s\n%s\n' "$pid" "$born" "$file" "$running"
[ "$link" = "$B" ] && [ "${file%% *}" = "${running%% *}" ] && [ "$(start)" = "$born" ] || { echo 'Installed image is not the running worker' >&2; exit 3; }
[ "$("$B" --version)" = 'Smart FAS 0.11.0-preview11' ] || { echo 'Not P11' >&2; exit 4; }
"$B" config
"$B" status
