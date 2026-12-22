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

function test_offline_mode_system_info_offline (
	local work_dir
	work_dir="$(mktemp -d)" || return 1
	trap 'rm -rf "$work_dir"' EXIT

	local root="$(cd "$work_dir" && pwd -P)/root"
	result="$work_dir/results.xml"
	mkdir -p "$root/etc" "$root/usr/lib"
	printf '%s\n' 'NAME="Test Linux"' 'VERSION="1.0"' > "$root/usr/lib/os-release"
	ln -s ../usr/lib/os-release "$root/etc/os-release"

	case $(uname) in
		FreeBSD)
			printf '%s\n' 'hostname="offline-test-host"' > "$root/etc/rc.conf"
			;;
		*)
			printf '%s\n' 'offline-test-host' > "$root/etc/hostname"
			;;
	esac

	set_chroot_offline_test_mode "$root"

	$OSCAP oval eval --results "$result" "$srcdir/test_probes_system_info.oval.xml"

	unset_chroot_offline_test_mode

	[ -s "$result" ]

	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info'
	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info/os_name[text()="Test Linux"]'
	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info/os_version[text()="1.0"]'
	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info/architecture[text()="Unknown"]'
	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info/primary_host_name[text()="offline-test-host"]'

	assert_exists 1 '/oval_results/results/system/oval_system_characteristics/system_info/interfaces'
	# Getting network interfaces information from the guest is not implemented,
	# check if there are no interfaces from the host
	assert_exists 0 '/oval_results/results/system/oval_system_characteristics/system_info/interfaces/interface'
)

function test_invalid_offline_root (
	local work_dir
	work_dir="$(mktemp -d)" || return 1
	trap 'rm -rf "$work_dir"' EXIT
	cd "$work_dir"

	local base root
	base="$(pwd -P)"
	mkdir root
	ln -s root link
	touch file

	for root in "" root "$base/link" "$base/root/." "$base/root/" "$base/missing" "$base/file"; do
		if OSCAP_PROBE_ROOT="$root" $OSCAP oval eval --results "$base/results.xml" \
			"$srcdir/test_probes_system_info.oval.xml" > "$base/output" 2>&1; then
			echo "Unexpected success with OSCAP_PROBE_ROOT='$root'"
			return 1
		fi
		grep -F "Cannot use OSCAP_PROBE_ROOT '$root'" "$base/output"
		[ ! -e "$base/results.xml" ]
	done
)

test_run "test_offline_mode_system_info_offline" test_offline_mode_system_info_offline
test_run "reject invalid OSCAP_PROBE_ROOT paths" test_invalid_offline_root
