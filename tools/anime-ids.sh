#!/bin/bash
# Takes Fribb's anime-lists as they are now into native/data/anime-ids.json: the list the app ships with
# (native/src/mappings.h), verbatim, with GitHub's ETag for it and when it was taken. The TV checks
# Fribb for a newer one itself, so this is only the list a new install starts from. Run it when a build
# should start from a newer one; the visual check's anime pages are made from it.
# usage: tools/anime-ids.sh
set -euo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd); OUT="$REPO/native/data/anime-ids.json"; TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
URL=https://raw.githubusercontent.com/Fribb/anime-lists/master/anime-list-mini.json
curl -sSf --compressed -A "seimio/0.1" -D "$TMP/head" -o "$TMP/list" "$URL"
etag=$(tr -d '\r' < "$TMP/head" | sed -n 's/^[Ee][Tt][Aa][Gg]: *//p' | tail -1)
mkdir -p "$(dirname "$OUT")"
python3 -I - "$TMP/list" "$etag" "$OUT" <<'PY'
import json, sys, time
entries = json.load(open(sys.argv[1]))
assert isinstance(entries, list) and len(entries) > 20000, "not Fribb's list"
with open(sys.argv[3], "w") as out:
    # (the two first, as the app reads them before the rest)
    out.write('{"etag":%s,"listed":%d,"list":' % (json.dumps(sys.argv[2]), int(time.time() * 1000)))
    json.dump(entries, out, separators=(",", ":"))
    out.write("}\n")
print("%d entries, %s" % (len(entries), sys.argv[2]))
PY
