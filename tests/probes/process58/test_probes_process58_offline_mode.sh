#!/usr/bin/env bash

set -e -o pipefail

. $builddir/tests/test_common.sh

function test_probes_process58_offline_mode {
    local VALID=$1
    local scenario=$2

    probecheck "process58" || return 255

    local DF="test_probes_process58_offline_mode.xml"
    local RF="test_probes_process58_offline_mode.results.${scenario}.xml"
    echo "result file: $RF"
    local stderr=$(mktemp $1.err.XXXXXX)
    echo "stderr file: $stderr"

    [ -f $RF ] && rm -f $RF
    ${srcdir}/test_probes_process58_offline_mode.xml.sh $VALID > $DF

    tmpdir=$(mktemp -t -d "test_offline_mode_process58.XXXXXX")
    trap 'rm -rf "$tmpdir"' EXIT

    if [[ "${VALID}" == "true" ]]; then
        # PID 1 also exists in the scanner's namespace.
        local proc="$tmpdir/proc/1"
        mkdir -p "$proc/attr/selinux"
        printf '%s\n' 'cpu 0 0 0 0' 'btime 1700000000' > "$tmpdir/proc/stat"
        printf '%s\0' '/sbin/offline-test-init' > "$proc/cmdline"
        printf 'Name:\tfixture\nUid:\t123\t456\t456\t456\n' > "$proc/status"
        local tty=0 policy=
        case "$scenario" in
            complete)
                policy=1
                # CAP_NET_BIND_SERVICE, CAP_AUDIT_READ, and an unrecognized high bit.
                printf 'CapEff:\t8000004000000400\n' >> "$proc/status"
                printf 'fixture_u:fixture_r:offline_process_t:s0\n' > "$proc/attr/selinux/current"
                printf 'fixture_u:fixture_r:wrong_source_t:s0\n' > "$proc/attr/current"
                ;;
            malformed)
                tty=34816
                policy=1bad
                printf 'CapEff:\t1badhex\n' >> "$proc/status"
                printf 'not an SELinux label\n' > "$proc/attr/current"
                ;;
            zero)
                policy=0
                printf 'CapEff:\t0000000000000000\n' >> "$proc/status"
                printf 'fixture_u:fixture_r:offline_legacy_t:s0\0' > "$proc/attr/current"
                ;;
        esac
        # End at starttime for the missing-data case; otherwise include field 41.
        printf '1 (fixture) S 0 1 1 %s -1 0 0 0 0 0 0 0 0 0 20 0 1 0 100' "$tty" > "$proc/stat"
        if [[ -n "$policy" ]]; then
            printf ' 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 %s 0' "$policy" >> "$proc/stat"
        fi
        printf '\n' >> "$proc/stat"
    fi

    set_offline_chroot_dir "$tmpdir"

    $OSCAP oval eval --results $RF $DF 2>$stderr

    set_offline_chroot_dir ""

    local result="$RF"
    local item='/oval_results/results/system/oval_system_characteristics/system_data/unix-sys:process58_item'
    assert_exists 1 "/oval_results/results/system/definitions/definition[@result='$VALID']"
    assert_exists 1 "/oval_results/results/system/tests/test[@result='$VALID']"

    if [[ "$VALID" == "true" ]]; then
        assert_exists 1 "$item/unix-sys:ruid[text()='123']"
        assert_exists 1 "$item/unix-sys:user_id[text()='456']"
        case "$scenario" in
            complete)
                assert_exists 1 "$item/unix-sys:scheduling_class[text()='FF']"
                assert_exists 1 "$item/unix-sys:tty[text()='?']"
                assert_exists 2 "$item/unix-sys:posix_capability"
                assert_exists 1 "$item/unix-sys:posix_capability[text()='CAP_NET_BIND_SERVICE']"
                assert_exists 1 "$item/unix-sys:posix_capability[text()='CAP_AUDIT_READ']"
                if grep -q '^#define SELINUX_FOUND' "$builddir/config.h"; then
                    assert_exists 1 "$item/unix-sys:selinux_domain_label[text()='offline_process_t']"
                fi
                ;;
            zero)
                assert_exists 1 "$item/unix-sys:scheduling_class[text()='TS']"
                assert_exists 1 "$item/unix-sys:posix_capability[@status='does not exist']"
                if grep -q '^#define SELINUX_FOUND' "$builddir/config.h"; then
                    assert_exists 1 "$item/unix-sys:selinux_domain_label[text()='offline_legacy_t']"
                fi
                ;;
            missing|malformed)
                assert_exists 1 "$item/unix-sys:scheduling_class[@status='not collected']"
                assert_exists 1 "$item/unix-sys:posix_capability[@status='not collected']"
                assert_exists 1 "$item/unix-sys:selinux_domain_label[@status='not collected']"
                if [[ "$scenario" == "malformed" ]]; then
                    assert_exists 1 "$item/unix-sys:tty[@status='not collected']"
                fi
                ;;
        esac
    else
        assert_exists 0 "$item"
    fi

    if grep -Ei "(W: |E: )" "$stderr"; then
        return 1
    fi
    rm "$stderr"
}

test_run "Collect process metadata from the offline root" test_probes_process58_offline_mode true complete
test_run "Handle missing offline process metadata" test_probes_process58_offline_mode true missing
test_run "Handle malformed offline process metadata" test_probes_process58_offline_mode true malformed
test_run "Handle an offline process without capabilities" test_probes_process58_offline_mode true zero
test_run "Handle an offline root without process data" test_probes_process58_offline_mode false empty
