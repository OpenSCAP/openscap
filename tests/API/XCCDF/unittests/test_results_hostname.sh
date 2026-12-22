#!/usr/bin/env bash
. $builddir/tests/test_common.sh

set -e
set -o pipefail

result=$(mktemp)
tmpdir=$(mktemp -d)

export OSCAP_PROBE_ROOT="$tmpdir"

mkdir -p "$tmpdir/etc"
echo "hostname_defined_in_etc_hostname" > "$tmpdir/etc/hostname"
$OSCAP xccdf eval --results "$result" "$srcdir/test_single_rule.ds.xml" || ret=$?
assert_exists 1 '/Benchmark/TestResult/target[text()="hostname_defined_in_etc_hostname"]'
assert_exists 0 '/Benchmark/TestResult/target[text()="hostname_defined_in_proc_sys_kernel"]'

rm -rf "$tmpdir/etc/hostname"
mkdir -p "$tmpdir/proc/sys/kernel/"
echo "hostname_defined_in_proc_sys_kernel" > "$tmpdir/proc/sys/kernel/hostname"
$OSCAP xccdf eval --results "$result" "$srcdir/test_single_rule.ds.xml" || ret=$?
assert_exists 0 '/Benchmark/TestResult/target[text()="hostname_defined_in_etc_hostname"]'
assert_exists 1 '/Benchmark/TestResult/target[text()="hostname_defined_in_proc_sys_kernel"]'

if [[ "$(uname -s)" = Linux ]]; then
	# A symlink that points outside of the scan root must not be followed,
	# otherwise the host file content ends up in the <target> element.
	secret=$(mktemp)
	echo "hostname_defined_on_the_host" > "$secret"

	rm -f "$tmpdir/proc/sys/kernel/hostname"
	ln -s "$secret" "$tmpdir/etc/hostname"
	$OSCAP xccdf eval --results "$result" "$srcdir/test_single_rule.ds.xml" || ret=$?
	assert_exists 0 '/Benchmark/TestResult/target[text()="hostname_defined_on_the_host"]'

	# The same applies to the /proc/sys/kernel/hostname fallback.
	rm -f "$tmpdir/etc/hostname"
	ln -s "$secret" "$tmpdir/proc/sys/kernel/hostname"
	$OSCAP xccdf eval --results "$result" "$srcdir/test_single_rule.ds.xml" || ret=$?
	assert_exists 0 '/Benchmark/TestResult/target[text()="hostname_defined_on_the_host"]'

	# Symlinks that stay within the scan root are still resolved.
	rm -f "$tmpdir/proc/sys/kernel/hostname"
	echo "hostname_behind_a_symlink" > "$tmpdir/etc/hostname.real"
	ln -s hostname.real "$tmpdir/etc/hostname"
	$OSCAP xccdf eval --results "$result" "$srcdir/test_single_rule.ds.xml" || ret=$?
	assert_exists 1 '/Benchmark/TestResult/target[text()="hostname_behind_a_symlink"]'

	rm -f "$secret"
fi

rm -f "$result"
rm -rf "$tmpdir"
