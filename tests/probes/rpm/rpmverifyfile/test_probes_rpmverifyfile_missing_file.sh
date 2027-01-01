#!/usr/bin/env bash

# A file that is in the package but not on the disk must not match when another
# file is requested. Its result would be reported under the requested path.

. $builddir/tests/test_common.sh
. $srcdir/../rpm_common.sh

set -e -o pipefail

function prepare_package {
    rpmbuild --define "_buildhost testhost" --define "_tmppath ${RPMTEST}/tmp" --define "_topdir ${RPMBUILD}" -bb ${srcdir}/missing.spec
    # Only the database entry is needed, the file is created by hand.
    rpm -i --nosignature --justdb --nodeps --dbpath="${RPMTEST}${RPMDB_PATH}" ${RPMBUILD}/RPMS/noarch/missing-1.0-1.noarch.rpm
    mkdir -p ${RPMTEST}/etc
    echo "present" > ${RPMTEST}/etc/missing_test_present
}

function test_probes_rpmverifyfile_missing_file {
    probecheck "rpmverifyfile" || return 255

    DF="$srcdir/test_probes_rpmverifyfile_missing_file.xml"
    RF="$(mktemp results.XXXXXXX.xml)"

    $OSCAP oval eval --results $RF $DF

    result=$RF

    item='oval_results/results/system/oval_system_characteristics/system_data/lin-sys:rpmverifyfile_item'
    present='lin-sys:filepath[text()="/etc/missing_test_present"]'
    deleted='lin-sys:filepath[text()="/etc/missing_test_deleted"]'

    assert_exists 1 $item"[$present]"
    assert_exists 1 $item"[$present]/lin-sys:configuration_file[text()=\"false\"]"
    assert_exists 1 $item"[$present]/lin-sys:filedigest_differs[text()=\"pass\"]"

    assert_exists 1 $item"[$deleted]"
    assert_exists 1 $item"[$deleted]/lin-sys:configuration_file[text()=\"true\"]"
    assert_exists 1 $item"[$deleted]/lin-sys:filedigest_differs[text()=\"not performed\"]"

    rm -f $RF
}

test_init

rpm_prepare_offline
prepare_package

test_run "rpmverifyfile probe test with a missing file" test_probes_rpmverifyfile_missing_file

rpm_cleanup_offline

test_exit
