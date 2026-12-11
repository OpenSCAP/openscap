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

	local root="$work_dir/root"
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

test_run "test_offline_mode_system_info_offline" test_offline_mode_system_info_offline
