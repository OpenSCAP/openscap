#!/usr/bin/env bash

# Test the operators SCE passes for exported values: EQUALS, the XCCDF
# default, for a value without an operator attribute, the operator of a
# value that sets one, and the operator of a refine-value that sets one.

. "$builddir/tests/test_common.sh"

set -e -o pipefail

# $1: the operators the script prints, the rest: oscap xccdf eval arguments
function test_sce_default_operator {

	local expected="$1"
	shift
	local result
	result=$(mktemp)

	$OSCAP xccdf eval "$@" --results "$result" "${srcdir}/test_sce_default_operator.xccdf.xml"

	grep -o 'UNSET=[^<]*' "$result"
	grep -q "<check-import import-name=\"stdout\">$expected" "$result"

	rm "$result"
	return 0
}

# Testing.
test_init

test_run "SCE default operator" test_sce_default_operator UNSET=EQUALS,SET=NOT_EQUAL
test_run "SCE refine-value operator" test_sce_default_operator UNSET=GREATER,SET=NOT_EQUAL --profile xccdf_moc.elpmaxe.www_profile_refine_operator
test_run "SCE refine-value selector" test_sce_default_operator UNSET=EQUALS,SET=PATTERN_MATCH --profile xccdf_moc.elpmaxe.www_profile_refine_selector

test_exit
