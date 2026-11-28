#!/bin/sh
# I1545 (Pi offload plan C2): `library export-catalogue` writes the source<TAB>path<TAB>title<TAB>author TSV that
# tools/pi pi_routes.py build-catalogue reads. Prints `export_catalogue_checks=<n>`; fails unless all checks pass.
# usage: export_catalogue.sh <selecta-cli> <catalogue.tsv> <workdir>
set -u
cli=$1
cat=$2
work=$3
TAB=$(printf '\t')
fail=0
n=0
rm -rf "$work"
mkdir -p "$work"

check() { # name, want, got
    if [ "$2" = "$3" ]; then n=$((n + 1)); else echo "RED[I1545]: $1: want '$2' got '$3'"; fail=1; fi
}

"$cli" userdata --catalogue "$cat" --db "$work/all.db" > /dev/null
out=$("$cli" library export-catalogue --db "$work/all.db" --out "$work/all.tsv" 2>&1)
check all_rows "catalogue_rows=5 catalogue_file=$work/all.tsv" "$out"
check all_lines 5 "$(wc -l < "$work/all.tsv" | tr -d ' ')"
check four_fields 5 "$(awk -F "$TAB" 'NF == 4' "$work/all.tsv" | wc -l | tr -d ' ')"
check purple_row "modland${TAB}modland:p/purple.xm${TAB}purple haze${TAB}purple" \
    "$(grep 'purple.xm' "$work/all.tsv")"
out=$("$cli" library export-catalogue --db "$work/all.db" --out "$work/modland.tsv" modland 2>&1)
check source_rows 3 "$(printf '%s\n' "$out" | sed -n 's/^catalogue_rows=\([0-9]*\) .*/\1/p')"
check source_only 3 "$(grep -c "^modland${TAB}" "$work/modland.tsv")"
"$cli" library export-catalogue --db "$work/missing.db" --out "$work/x.tsv" > /dev/null 2>&1
check missing_db_fails 1 "$?"

# A Latin-1 title (lone 0xfc) must leave the exporter as valid UTF-8 (u-umlaut, c3 bc).
# trusted_schema=1: the songs UPDATE trigger writes song_fts, which a sqlite3 shell built with trusted_schema off refuses.
sqlite3 -cmd 'PRAGMA trusted_schema=1' "$work/all.db" "UPDATE songs SET name = CAST(x'6dfc6c6c6572' AS TEXT) WHERE path = 'modland:p/purple.xm'" || { echo "latin1 seed failed"; exit 1; }
"$cli" library export-catalogue --db "$work/all.db" --out "$work/l1.tsv" > /dev/null
check latin1_utf8 "6dc3bc6c6c6572" "$(printf %s "$(grep 'purple.xm' "$work/l1.tsv" | cut -f3)" | od -An -tx1 | tr -d ' \n')"
check valid_utf8 0 "$(iconv -f UTF-8 -t UTF-8 "$work/l1.tsv" > /dev/null 2>&1; echo $?)"

[ "$fail" = 0 ] || exit 1
echo "export_catalogue_checks=$n"
