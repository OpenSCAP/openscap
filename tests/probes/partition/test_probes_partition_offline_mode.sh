#!/usr/bin/env bash

. $builddir/tests/test_common.sh

set -e -o pipefail

function test_probes_partition {
    local root=$1
    local expected=$2

    local ret_val=0;
    local DF="${srcdir}/test_probes_partition.xml"
    local RF="test_probes_partition_offline_mode.results.xml"
    echo "result file: $RF"
    local stderr
    stderr=$(mktemp "$expected.err.XXXXXX")
    echo "stderr file: $stderr"

    rm -f "$RF"
    set_offline_chroot_dir "$root"
    $OSCAP oval eval --results "$RF" "$DF" 2>"$stderr"
    set_offline_chroot_dir ""

    [[ -f "$RF" ]]

    result="$RF"
    assert_exists 1 "/oval_results/results/system/tests/test[@result=\"$expected\"][@test_id=\"oval:1:tst:1\"]"

    if [[ "$expected" == "true" ]]; then
        verify_results "def" "$DF" "$RF" 3
        verify_results "tst" "$DF" "$RF" 3
    fi

    grep -Ei "(W: |E: )" "$stderr" && ret_val=1 && echo "There is an error and/or a warning in the output!"
    rm "$stderr"

    return $ret_val
}

if [[ "${1:-}" == "--mounted-proc" ]]; then
    tmpdir=$2
    test_run "Probe partition offline with procfs" 'test_probes_partition "$tmpdir" true'
    exit
fi

probecheck "partition" || exit 0

tmpdir=$(mktemp -t -d "test_offline_mode_partition.XXXXXX")
trap 'rm -rf -- "$tmpdir"' EXIT
test_run "Probe partition offline without procfs" 'test_probes_partition "$tmpdir" false'

mkdir "$tmpdir/proc"
# The probe requires real procfs. Check mount support separately so a
# failure in the evaluation cannot be mistaken for an unavailable namespace.
unshare_args=(--map-root-user --mount --pid --fork "--mount-proc=$tmpdir/proc")
if unshare "${unshare_args[@]}" true; then
    unshare "${unshare_args[@]}" "$BASH" "$0" --mounted-proc "$tmpdir"
else
    echo "SKIPPED: Probe partition offline with procfs (cannot mount procfs in a private namespace)." >&2
fi
