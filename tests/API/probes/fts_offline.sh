#!/usr/bin/env bash

. "$builddir/tests/test_common.sh"

set -e -o pipefail

if [[ -n "${CUSTOM_OSCAP+x}" ]] || [[ "$(uname -s)" != Linux ]]; then
	exit 255
fi

tmpdir=$(make_temp_dir /tmp fts_offline)
trap 'rm -rf "$tmpdir"' EXIT
ROOT="$tmpdir/ftsroot"

mkdir -p "$ROOT/walk" "$ROOT/target"
touch "$ROOT/target/entry"
ln -s /target "$ROOT/walk/absolute"
ln -s .. "$ROOT/target/cycle"
OVAL_FTS_TEST_ROOT="$ROOT" ./oval_fts_list \
	"equals" "/walk" "equals" "entry" '' '' \
	"-1" "symlinks and directories" "down" "all" > "$tmpdir/oval_fts_list.out"
diff -u - "$tmpdir/oval_fts_list.out" <<< '/walk/absolute/entry'

deep_path="$ROOT/deep"
for ((level = 0; level < 40; level++)); do
	deep_path="$deep_path/dir"
done
mkdir -p "$deep_path"
touch "$deep_path/entry"

status=0
(
	ulimit -n 32 || exit 1
	OVAL_FTS_TEST_ROOT="$ROOT" ./oval_fts_list \
		"equals" "/deep" "equals" "entry" '' '' \
		"-1" "directories" "down" "all"
) || status=$?
if [[ "$status" -ne 2 ]]; then
	echo "Expected an offline traversal error when directory descriptors run out." >&2
	exit 1
fi
