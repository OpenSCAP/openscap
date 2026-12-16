#!/usr/bin/env bash

set -e -o pipefail

. "$builddir/tests/test_common.sh"

function test_probes_selinuxboolean_offline_mode {
    local root=$1
    local expected=$2

    local ret_val=0
    local DF="${srcdir}/test_probes_selinuxboolean_offline_mode.xml"
    local RF="test_probes_selinuxboolean_offline_mode.results.xml"
    local stderr
    stderr=$(mktemp "$expected.err.XXXXXX")
    echo "stderr file: $stderr"

    rm -f "$RF"
    set_offline_chroot_dir "$root"
    $OSCAP oval eval --results "$RF" "$DF" 2>"$stderr"
    set_offline_chroot_dir ""

    result="$RF"
    assert_exists 1 "/oval_results/results/system/tests/test[@result=\"$expected\"][@test_id=\"oval:1:tst:1\"]"

    if [[ "$expected" == "true" ]]; then
        verify_results "def" "$DF" "$RF" 1
        verify_results "tst" "$DF" "$RF" 1
    fi

    if grep -Ei "(W: |E: )" "$stderr"; then
        echo "There is an error and/or a warning in the output!"
        ret_val=1
    fi
    rm "$stderr"

    return $ret_val
}

if [[ "${1:-}" == "--mount-selinuxfs" ]]; then
    tmpdir=$2
    mount --bind /sys/fs/selinux "$tmpdir/sys/fs/selinux"
    test_run "SELinux boolean probe offline with selinuxfs" 'test_probes_selinuxboolean_offline_mode "$tmpdir" true'
    exit
fi

probecheck "selinuxboolean" || exit 0

tmpdir=$(mktemp -t -d "test_offline_mode_selinuxboolean.XXXXXX")
trap 'rm -rf -- "$tmpdir"' EXIT
test_run "SELinux boolean probe offline without selinuxfs" 'test_probes_selinuxboolean_offline_mode "$tmpdir" false'

if ! selinuxenabled; then
    echo "SKIPPED: SELinux boolean probe offline with selinuxfs (SELinux is disabled)." >&2
    exit 0
fi

mkdir -p "$tmpdir/sys/fs/selinux"
# Check mount support separately so a probe failure cannot be mistaken for a skip.
unshare_args=(--map-root-user --mount)
if unshare "${unshare_args[@]}" mount --bind /sys/fs/selinux "$tmpdir/sys/fs/selinux"; then
    unshare "${unshare_args[@]}" "$BASH" "$0" --mount-selinuxfs "$tmpdir"
else
    echo "SKIPPED: SELinux boolean probe offline with selinuxfs (cannot bind-mount selinuxfs in a private namespace)." >&2
fi
