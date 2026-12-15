#!/usr/bin/env bash

. $builddir/tests/test_common.sh

function test_probes_selinuxsecuritycontext_offline_mode {
    local VALID=$1

    # if the user doesn't have SELinux enabled we will skip the test
    selinuxenabled || return 255

    probecheck "selinuxboolean" || return 255

    local ret_val=0;
    local DF="${srcdir}/test_probes_selinuxsecuritycontext.xml"
    local RF="test_probes_selinuxsecuritycontext_offline_mode.results.xml"
    local stderr=$(mktemp $1.err.XXXXXX)
    echo "stderr file: $stderr"

    [ -f $RF ] && rm -f $RF

    tmpdir=$(mktemp -t -d "test_offline_mode_selinuxsecuritycontext.XXXXXX")

    if [[ "${VALID}" == "true" ]]; then
        ln -s /dev $tmpdir
    fi

    set_chroot_offline_test_mode "$tmpdir"

    $OSCAP oval eval --results $RF $DF 2>$stderr

    unset_chroot_offline_test_mode

    [ -f $RF ]

    result="$RF"

    if [[ "${VALID}" == "true" ]]; then
        assert_exists 1 '/oval_results/results/system/tests/test[@result="true"][@test_id="oval:1:tst:1"]'
        verify_results "def" $DF $RF 1 && verify_results "tst" $DF $RF 1
    else
        assert_exists 1 '/oval_results/results/system/tests/test[@result="false"][@test_id="oval:1:tst:1"]'
    fi

    grep -Ei "(W: |E: )" $stderr && ret_val=1 && echo "There is an error and/or a warning in the output!"
    rm $stderr

    rm -rf ${tmpdir}

    return $ret_val
}

function test_offline_process_context (
    set -e
    probecheck "selinuxsecuritycontext" || return 255

    tmpdir=$(mktemp -d)
    trap 'rm -rf "$tmpdir"' EXIT
    local definitions="$srcdir/process_offline.oval.xml"
    local result="$tmpdir/results.xml"
    local item='/oval_results/results/system/oval_system_characteristics/system_data/lin-sys:selinuxsecuritycontext_item'

    mkdir -p "$tmpdir/proc/1/attr/selinux"
    printf 'offline_u:offline_r:offline_init_t:s0:c0.c3\n' > "$tmpdir/proc/1/attr/selinux/current"
    set_offline_chroot_dir "$tmpdir"
    $OSCAP oval eval --results "$result" "$definitions"
    assert_exists 1 "$item[lin-sys:pid=1 and lin-sys:user='offline_u' and lin-sys:role='offline_r' and lin-sys:type='offline_init_t']"
    assert_exists 1 "$item/lin-sys:low_category[text()='c0.c3']"
    assert_exists 1 '/oval_results/results/system/definitions/definition[@result="true"]'

    rm "$tmpdir/proc/1/attr/selinux/current"
    $OSCAP oval eval --results "$result" "$definitions"
    assert_exists 1 "$item[lin-sys:pid=1 and @status='not collected']"
    assert_exists 1 '/oval_results/results/system/definitions/definition[@result="unknown"]'
)

test_run "Basic selinuxsecuritycontext probe test for offline mode"                  test_probes_selinuxsecuritycontext_offline_mode "true"
test_run "Basic selinuxsecuritycontext probe test for offline mode (invalid prefix)" test_probes_selinuxsecuritycontext_offline_mode "false"
test_run "Collect SELinux context for an offline PID" test_offline_process_context
test_exit
