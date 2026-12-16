#!/usr/bin/env bash

# Copyright 2018 Red Hat Inc., Durham, North Carolina.
# All Rights Reserved.
#
# OpenSCAP Test Suite
#
# Authors:
#      Jan Černý <jcerny@redhat.com>

. $builddir/tests/test_common.sh

set -e -o pipefail

function test_offline_mode_textfilecontent54 (
    work_dir="$(mktemp -d)" || return 1
    trap 'rm -rf "$work_dir"' EXIT
    temp_dir="$work_dir/root"
    host_dir="$work_dir/fixtures"
    image_dir="$temp_dir$host_dir"
    definitions="$work_dir/definitions.xml"
    result="$work_dir/results.xml"

    mkdir -p "$image_dir/zzz" "$host_dir/zzz"
    sed "s|/tmp|$host_dir|g" "$srcdir/test_offline_mode_textfilecontent54.xml" > "$definitions"

    if [ "$(uname -s)" = Linux ]; then
        mkdir -p "$temp_dir/data"
        echo "Hello from the inside" > "$temp_dir/data/bar.txt"
        ln -s /data/bar.txt "$image_dir/bar.txt"
        ln -s /data/missing "$image_dir/missing.filepath"
        ln -s loop.filepath "$image_dir/loop.filepath"
        echo "Bye from the inside" > "$image_dir/foo-data.txt"
        ln -s ../foo-data.txt "$image_dir/zzz/foo.txt"
    else
        echo "Hello from the inside" > "$image_dir/bar.txt"
        echo "Bye from the inside" > "$image_dir/zzz/foo.txt"
    fi
    echo "Hello from the outside" > "$host_dir/bar.txt"
    echo "Bye from the outside" > "$host_dir/zzz/foo.txt"

    # prepare file that is available only outside
    echo "I'm outside" > "$host_dir/only_outside.txt"

    # prepare pattern matching files
    echo "bar filepath pattern" > "$image_dir/bar.filepath"
    echo "foo filepath pattern" > "$image_dir/zzz/foo.filepath"

    echo "bar filename pattern" > "$image_dir/bar.filename"
    echo "foo filename pattern" > "$image_dir/zzz/foo.filename"

    if [[ "$(uname -s)" = Linux ]]; then
        set_offline_chroot_dir "$temp_dir"
    else
        set_chroot_offline_test_mode "$temp_dir"
    fi
    $OSCAP oval eval --results "$result" "$definitions"
    unset_chroot_offline_test_mode

    [[ -s "$result" ]]

    assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_data'

    tfc_item='/oval_results/results/system/oval_system_characteristics/system_data/ind-sys:textfilecontent_item'
    assert_exists 6 $tfc_item
    assert_exists 3 "$tfc_item/ind-sys:path[text()='$host_dir']"
    assert_exists 3 "$tfc_item/ind-sys:path[text()='$host_dir/zzz']"

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/bar.txt']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="bar.txt"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="Hello from the inside"]'

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/zzz/foo.txt']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="foo.txt"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="Bye from the inside"]'

    assert_exists 1 '/oval_results/results/system/definitions/definition[@definition_id="oval:x:def:3" and @result="true"]'

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/bar.filepath']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="bar.filepath"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="bar filepath pattern"]'

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/zzz/foo.filepath']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="foo.filepath"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="foo filepath pattern"]'

    assert_exists 1 '/oval_results/results/system/definitions/definition[@definition_id="oval:x:def:4" and @result="true"]'
    assert_exists 1 '/oval_results/results/system/definitions/definition[@definition_id="oval:x:def:5" and @result="true"]'

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/bar.filename']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="bar.filename"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="bar filename pattern"]'

    assert_exists 1 "$tfc_item/ind-sys:filepath[text()='$host_dir/zzz/foo.filename']"
    assert_exists 1 $tfc_item'/ind-sys:filename[text()="foo.filename"]'
    assert_exists 1 $tfc_item'/ind-sys:text[text()="foo filename pattern"]'

    assert_exists 1 '/oval_results/results/system/definitions/definition[@definition_id="oval:x:def:6" and @result="true"]'
    assert_exists 1 '/oval_results/results/system/definitions/definition[@definition_id="oval:x:def:7" and @result="true"]'

)

# Testing.

test_init "test_offline_mode_textfilecontent54.log"

test_run "test_offline_mode_textfilecontent54" test_offline_mode_textfilecontent54

test_exit
