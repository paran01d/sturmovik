#!/usr/bin/env bash
# The setup screen (--setup): what it shows, locks and saves (headless, scripted keys).
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
T="$(mktemp -d)"
trap 'chmod -R u+w "$T"; rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = 0 ]; then echo "$1 ok"; else echo "$1 FAIL"; fail=1; fi; }
go() { timeout -s KILL 30 "$BIN" --data "$ROOT/su25" --headless --setup --settings "$T/s.ini" "$@" 2>/dev/null; }
state() { grep -E "^  $1 +$2 " >/dev/null; } # reads the mod list
changed() { diff "$T/orig.ini" "$T/s.ini" | grep '^>'; }
"$BIN" --data "$ROOT/su25" --headless --settings "$T/s.ini" --list-mods >/dev/null 2>&1
cp "$T/s.ini" "$T/orig.ini"
go --keys Down,Down,Enter,Home,Enter | state cinematic on; check toggle_on $?
[ "$(changed)" = "> cinematic = on" ]; check saves_one_line $?
cp "$T/orig.ini" "$T/s.ini"; go --keys Down,Down,Enter,Esc >/dev/null; cmp -s "$T/orig.ini" "$T/s.ini"; check esc_saves_nothing $?
go --keys Enter >/dev/null; cmp -s "$T/orig.ini" "$T/s.ini"; check no_change_no_write $?
go --keys End,Up,Enter,Home,Enter | state key_help off; check original_game $?
go --keys End,Enter,Home,Enter | state key_help on; check default_mods $?
cp "$T/orig.ini" "$T/s.ini"; go --keys End,Up,Up,Enter,Home,Enter >/dev/null
[ "$(changed)" = "> show_at_startup = on" ]; check show_at_startup $?
cp "$T/orig.ini" "$T/s.ini"; go --mod cinematic --keys Down,Down,Enter,Home,Enter | state cinematic on; check locked $?
cmp -s "$T/orig.ini" "$T/s.ini"; check locked_not_saved $?
printf '; hi\r\n[mods]\r\ncinematic = off   ; note\r\nCinematic=off\r\n\r\n[sound]\r\nhardware = auto' > "$T/s.ini"
printf '; hi\r\n[mods]\r\ncinematic = off   ; note\r\nCinematic= on\r\nsave_text = on\r\n\r\n[sound]\r\nhardware = auto' > "$T/want.ini"
go --keys Down,Down,Enter,Down,Enter,Home,Enter >/dev/null; cmp -s "$T/want.ini" "$T/s.ini"; check keeps_the_rest $?
printf '[sound]\nhardware = auto' > "$T/s.ini"; printf '[sound]\nhardware = auto\n\n[mods]\ncinematic = on\n' > "$T/want.ini"
go --keys Down,Down,Enter,Home,Enter >/dev/null; cmp -s "$T/want.ini" "$T/s.ini"; check adds_section $?
if [ "$(id -u)" != 0 ] && [ -z "${WIN_EXE:-}" ]; then
    cp "$T/orig.ini" "$T/s.ini"; chmod 555 "$T"
    go --keys Down,Down,Enter,Home,Enter,Enter | state cinematic on; check read_only_plays $?
    cmp -s "$T/orig.ini" "$T/s.ini"; check read_only_untouched $?
    chmod 755 "$T"
fi
exit $fail
