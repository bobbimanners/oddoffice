#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(./oddcal --path tests/fixture --timezone America/Toronto --date 2026-03-01 --agenda 31)
echo "$out" | grep -q '2026-03-01  09:00-10:00 Weekly meeting'
echo "$out" | grep -q '2026-03-08  09:00-10:00 Weekly meeting'
echo "$out" | grep -q '2026-03-29  09:00-10:00 Weekly meeting'
! echo "$out" | grep -q '2026-03-15.*Weekly meeting'
! echo "$out" | grep -q '2026-03-22.*Weekly meeting'
echo "$out" | grep -q '2026-03-23  13:00-14:00 Moved meeting'
echo "$out" | grep -q '2026-03-10  13:00-14:00 UTC lunch'
echo "$out" | grep -q '2026-03-31  All day Last weekday'
echo "$out" | grep -q '2026-03-19  All day Trip'
test "$(echo "$out" | grep -c 'Weekly meeting')" = 3
test "$(echo "$out" | grep -c 'Moved meeting')" = 1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cp -r tests/fixture/personal "$tmp/"
${CC:-cc} -std=gnu89 -Wall -Wextra -I. tests/test_engine.c cal.c -o "$tmp/test_engine"
"$tmp/test_engine" "$tmp"
echo "Calendar recurrence, mutation and round-trip tests passed."
./oddcal zones Newf | grep -q 'America/St_Johns'
./oddcal zones Ottawa | grep -q 'America/Toronto'
mkdir "$tmp/cli"
uid=$(./oddcal --path "$tmp/cli" --timezone America/Toronto new --title "CLI original" --start "2027-01-04T09:00" --tz America/St_Johns --location "A place" --notes "Description" --availability free --visibility private)
./oddcal --path "$tmp/cli" show "$uid" > "$tmp/show"
grep -q 'duration_seconds[[:space:]]0' "$tmp/show"
grep -q 'start_zone[[:space:]]America/St_Johns' "$tmp/show"
grep -q 'availability[[:space:]]TRANSPARENT' "$tmp/show"
grep -q 'visibility[[:space:]]PRIVATE' "$tmp/show"
test "$(./oddcal --path "$tmp/cli" edit "$uid" --title "CLI renamed")" = "$uid"
./oddcal --path "$tmp/cli" show "$uid" | grep -q 'title[[:space:]]CLI renamed'
./oddcal --path "$tmp/cli" edit "$uid" --start "2027-01-04T11:30" --end "2027-01-04T12:30" >/dev/null
./oddcal --path "$tmp/cli" show "$uid" | grep -q 'duration_seconds[[:space:]]3600'
./oddcal --path "$tmp/cli" --timezone America/Toronto list --from 2027-01-04 --days 1 --query renamed | grep -q "$uid"
! ./oddcal --path "$tmp/cli" --read-only delete "$uid" >/dev/null 2>&1
./oddcal --path "$tmp/cli" delete "$uid" >/dev/null
! ./oddcal --path "$tmp/cli" show "$uid" >/dev/null 2>&1
${CC:-cc} -std=gnu89 -Wall -Wextra -I. tests/test_layout.c layout.c -o "$tmp/test_layout"
"$tmp/test_layout"
echo "Timezone, CLI mutation, zero duration and overlapping layout tests passed."
