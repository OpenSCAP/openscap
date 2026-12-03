#!/usr/bin/env bash

. $builddir/tests/test_common.sh

set -e -o pipefail

# Headless environments may not have a session bus to run the mock on.
if [ -z "${DBUS_SESSION_BUS_ADDRESS:-}" ]; then
    require "dbus-run-session" || exit 255
    exec dbus-run-session -- bash "$0" "$@"
fi

function test_probes_fwupdsecattr {

    probecheck "fwupdsecattr" || return 255

    local ret_val=0
    local DF="${srcdir}/test_probes_fwupdsecattr_mock.xml"
    local RF="$(make_temp_file /tmp results.xml)"
    local DBUS_MOCK_NAME="org.freedesktop.fwupd"
    local stderr=$(make_temp_file /tmp test_probes_fwupdsecattr_mock.err)
    echo "stderr file: $stderr"

    [ -f $RF ] && rm -f $RF

    init_dbus_mock $DBUS_MOCK_NAME
    $OSCAP oval eval --results $RF $DF 2>$stderr || true
    clean_dbus_mock $DBUS_MOCK_NAME

    if [ -f $RF ]; then
        verify_results "def" $DF $RF 1 && verify_results "tst" $DF $RF 1
        ret_val=$?
    else
        ret_val=1
    fi

    grep -iq "HSI key not found: org.fwupd.hsi.Kernel.InvalidOrNonExisting" $stderr || {
        ret_val=2
        echo "Expected warning 'HSI key not found: org.fwupd.hsi.Kernel.InvalidOrNonExisting' is missing!"
    }

    grep -iq "Unknown/invalid FwupdSecurityAttrResult value: 200" $stderr || {
        ret_val=2
        echo "Expected warning 'Unknown/invalid FwupdSecurityAttrResult value: 200' is missing!"
    }

    return $ret_val
}

test_probes_fwupdsecattr
