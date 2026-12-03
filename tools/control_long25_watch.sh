#!/usr/bin/env bash
# Waits until the control run reaches the end step, then saves the numbered checkpoint closest to it (read only on the live folder).
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
LIVE="${LIVE:-$REPO/build/checkpoints_pulsar3}"; H="${H:-$REPO/build/h2h_long25}"
E="$(cat "$H/END")" || exit 1
while true; do
	ls -d "$H"/control_* >/dev/null 2>&1 && exit 0
	[ -e "$LIVE" ] || { sleep 60; continue; }
	after="$(ls -1 "$LIVE" | grep -E '^[0-9]+$' | sort -n | awk -v e="$E" '$1>=e' | head -n1)"
	if [ -n "$after" ]; then
		before="$(ls -1 "$LIVE" | grep -E '^[0-9]+$' | sort -n | awk -v e="$E" '$1<e' | tail -n1)"
		pick="$after"; [ -n "$before" ] && [ $((E - before)) -lt $((after - E)) ] && pick="$before"
		rm -rf "$H/.tmp_control"
		if cp -a "$LIVE/$pick" "$H/.tmp_control"; then mv "$H/.tmp_control" "$H/control_$pick"; echo "saved control_$pick for end $E"; exit 0; fi
	fi
	sleep 60
done
