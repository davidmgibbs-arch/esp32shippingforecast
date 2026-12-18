#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cc -std=gnu11 -I"$root/main" "$root/tests/feed_test.c" -lexpat -o feed
./feed
cc -std=gnu11 -DCATALOG_HOST_TEST -I"$root/main" -I"$root/tests" "$root/main/catalog.c" "$root/tests/catalog_test.c" -lz -o catalog
./catalog
cc -std=gnu11 -I"$root/main" "$root/main/mp4.c" "$root/tests/mp4_test.c" -o mp4
ffmpeg -loglevel error -f lavfi -i sine=frequency=440:duration=1 -c:a aac -movflags +faststart fast.m4a
ffmpeg -loglevel error -i fast.m4a -c copy tail.m4a
head -c -11 fast.m4a > truncated.m4a
./mp4 fast.m4a 1
./mp4 tail.m4a 0
./mp4 truncated.m4a 0
printf 'not an audio file' > invalid.m4a
./mp4 invalid.m4a 0
node --check "$root/sd/www/app.js"
echo 'PASS JavaScript syntax'
node "$root/tests/control_test.js"
