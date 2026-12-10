#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/bin/smartfas"
[ -x "$BIN" ] || exit 0
"$BIN" mode off >/dev/null || exit 1
# Never kill a name match or purge an unresolved journal. KSU normally places
# the remove marker before uninstall; running sessions self-release on next poll.
i=0
while [ "$i" -lt 10 ]; do
  "$BIN" recover >/dev/null 2>&1 && exit 0
  i=$((i+1)); sleep 1
done
exit 1
