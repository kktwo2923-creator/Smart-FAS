#!/system/bin/sh
MODDIR=${0%/*}
BIN="$MODDIR/bin/smartfas"
[ -x "$BIN" ] || exit 1
# Keep the manager boot hook nonblocking. Each worker holds an exclusive flock.
(
  # Retire only a verified earlier module generation. A normal worker,
  # an ambiguous lock, or unconfirmed changes must prevent a second writer.
  [ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ] || exit 0
  "$BIN" handover || exit 0
  while [ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ] && [ -x "$BIN" ]; do
    "$BIN" run
    rc=$?
    case "$rc" in 0|2|3) break;; esac
    # Crash: run again; new process recovers same-boot owned values first.
    sleep 2
  done
) </dev/null >/dev/null 2>&1 &
exit 0
