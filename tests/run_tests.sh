#!/bin/sh
#
# run_tests.sh - End-to-end tests for bore
#
# Usage: ./tests/run_tests.sh [path-to-bore]
#

set -e

# Find bore binary
BORE="${1:-./bore}"
if [ ! -x "$BORE" ]; then
    echo "ERROR: bore binary not found at '$BORE'"
    echo "Build with 'make' first, or pass path: $0 /path/to/bore"
    exit 2
fi

# Test fixtures directory (relative to where bore is run)
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
FIXTURES="$SCRIPT_DIR/fixtures"

# Counters
TESTS_RUN=0
TESTS_PASSED=0
TESTS_FAILED=0

# Colors (if terminal)
if [ -t 1 ]; then
    GREEN='\033[0;32m'
    RED='\033[0;31m'
    YELLOW='\033[0;33m'
    NC='\033[0m'
else
    GREEN=''
    RED=''
    YELLOW=''
    NC=''
fi

pass() {
    TESTS_PASSED=$((TESTS_PASSED + 1))
    printf "  ${GREEN}PASS${NC} %s\n" "$1"
}

fail() {
    TESTS_FAILED=$((TESTS_FAILED + 1))
    printf "  ${RED}FAIL${NC} %s\n" "$1"
    if [ -n "$2" ]; then
        printf "       %s\n" "$2"
    fi
}

run_test() {
    TESTS_RUN=$((TESTS_RUN + 1))
}

# ============================================================================
# 1. Basic Search
# ============================================================================
echo "Basic search tests:"

# 1.1 Exact term match returns exit 0
run_test
OUTPUT=$("$BORE" -e "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "create_user"; then
    pass "exact match returns exit 0 with output"
else
    fail "exact match returns exit 0 with output" "rc=$RC"
fi

# 1.2 No match returns exit 1
run_test
"$BORE" -e "nonexistent_symbol_xyz" "$FIXTURES/sample.c" >/dev/null 2>&1 && RC=$? || RC=$?
if [ $RC -eq 1 ]; then
    pass "no match returns exit 1"
else
    fail "no match returns exit 1" "rc=$RC"
fi

# 1.3 Search in single file
run_test
OUTPUT=$("$BORE" -e "delete_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
LINES=$(echo "$OUTPUT" | wc -l | tr -d ' ')
if [ $RC -eq 0 ] && [ "$LINES" -ge 2 ]; then
    pass "search in single file finds multiple matches"
else
    fail "search in single file finds multiple matches" "rc=$RC lines=$LINES"
fi

# 1.4 Search in directory finds files recursively
run_test
OUTPUT=$("$BORE" -e -l "create_user" "$FIXTURES/" 2>&1) && RC=$? || RC=$?
FILE_COUNT=$(echo "$OUTPUT" | wc -l | tr -d ' ')
if [ $RC -eq 0 ] && [ "$FILE_COUNT" -ge 3 ]; then
    pass "directory search finds matches across files"
else
    fail "directory search finds matches across files" "rc=$RC files=$FILE_COUNT"
fi

# 1.5 Recursive search finds files in subdirectories
run_test
OUTPUT=$("$BORE" -e "fetch_data" "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "multi/"; then
    pass "recursive search finds files in subdirectories"
else
    fail "recursive search finds files in subdirectories" "rc=$RC"
fi

# 1.6 Case insensitive search
run_test
OUTPUT=$("$BORE" -e -i "CREATE_USER" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "create_user"; then
    pass "case insensitive search (-i)"
else
    fail "case insensitive search (-i)" "rc=$RC"
fi

# 1.7 Invert match (note: -v with scoring threshold means inverted lines
# get low scores; test that it at least doesn't crash)
run_test
"$BORE" -e -v "create_user" "$FIXTURES/sample.c" >/dev/null 2>&1 && RC=$? || RC=$?
if [ $RC -eq 0 ] || [ $RC -eq 1 ]; then
    pass "invert match (-v) doesn't crash"
else
    fail "invert match (-v) doesn't crash" "rc=$RC"
fi

# 1.8 Exact mode disables expansion
run_test
OUTPUT=$("$BORE" -e "retrieve" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 1 ]; then
    pass "exact mode (-e) disables expansion for 'retrieve'"
else
    fail "exact mode (-e) disables expansion for 'retrieve'" "rc=$RC"
fi

# 1.9 Search returns line numbers by default
run_test
OUTPUT=$("$BORE" -e "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if echo "$OUTPUT" | grep -qE '^[0-9]+:'; then
    pass "output includes line numbers by default"
else
    fail "output includes line numbers by default"
fi

# 1.10 Multi-term query (semantic mode splits identifiers)
run_test
OUTPUT=$("$BORE" "validate user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "validate_user"; then
    pass "multi-term query matches compound identifiers"
else
    fail "multi-term query matches compound identifiers" "rc=$RC"
fi

# ============================================================================
# 2. Semantic Expansion
# ============================================================================
echo ""
echo "Semantic expansion tests:"

# 2.1 "retrieve" finds lines containing "Retrieve" (via synonym expansion)
run_test
OUTPUT=$("$BORE" "retrieve" "$FIXTURES/sample.py" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ]; then
    pass "semantic search for 'retrieve' finds matches"
else
    fail "semantic search for 'retrieve' finds matches" "rc=$RC"
fi

# 2.2 Exact mode suppresses expansion
run_test
"$BORE" -e "retrieve" "$FIXTURES/sample.c" >/dev/null 2>&1 && RC=$? || RC=$?
if [ $RC -eq 1 ]; then
    pass "exact mode suppresses synonym expansion"
else
    fail "exact mode suppresses synonym expansion" "rc=$RC"
fi

# 2.3 Semantic search works across directory
run_test
OUTPUT=$("$BORE" "retrieve" "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ]; then
    pass "semantic search works across directory"
else
    fail "semantic search works across directory" "rc=$RC"
fi

# ============================================================================
# 3. Output Flags
# ============================================================================
echo ""
echo "Output flag tests:"

# 3.1 -c count only: outputs numbers
run_test
OUTPUT=$("$BORE" -e -c "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qE '^[0-9]+$'; then
    pass "-c outputs count only"
else
    fail "-c outputs count only" "output='$OUTPUT'"
fi

# 3.2 -l files only: outputs filenames
run_test
OUTPUT=$("$BORE" -e -l "create_user" "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "sample\.c"; then
    pass "-l outputs filenames"
else
    fail "-l outputs filenames" "output='$OUTPUT'"
fi

# 3.3 -q quiet: no output, just exit code
run_test
OUTPUT=$("$BORE" -e -q "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && [ -z "$OUTPUT" ]; then
    pass "-q produces no output on match"
else
    fail "-q produces no output on match" "rc=$RC output='$OUTPUT'"
fi

# 3.4 -q quiet no match: exit 1
run_test
OUTPUT=$("$BORE" -e -q "nonexistent_xyz" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 1 ] && [ -z "$OUTPUT" ]; then
    pass "-q produces no output on no match"
else
    fail "-q produces no output on no match" "rc=$RC output='$OUTPUT'"
fi

# 3.5 -h no filename prefix (single file)
run_test
OUTPUT=$("$BORE" -e -h "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && ! echo "$OUTPUT" | grep -q "sample\.c"; then
    pass "-h suppresses filename prefix"
else
    fail "-h suppresses filename prefix"
fi

# 3.6 -H always filename prefix
run_test
OUTPUT=$("$BORE" -e -H "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "sample\.c:"; then
    pass "-H always shows filename prefix"
else
    fail "-H always shows filename prefix"
fi

# 3.7 -A context lines after
run_test
OUTPUT=$("$BORE" -e -A 1 "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qE '^[0-9]+-'; then
    pass "-A shows context lines after match"
else
    fail "-A shows context lines after match"
fi

# 3.8 --version prints version string
run_test
OUTPUT=$("$BORE" --version 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qE '^bore [0-9]+\.[0-9]+\.[0-9]+'; then
    pass "--version prints version string"
else
    fail "--version prints version string" "output='$OUTPUT'"
fi

# ============================================================================
# 4. Code Analysis
# ============================================================================
echo ""
echo "Code analysis tests:"

# 4.1 --def finds only definitions
run_test
OUTPUT=$("$BORE" -e --def "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ]; then
    # Definition line should be present
    if echo "$OUTPUT" | grep -q "struct User \*create_user"; then
        pass "--def finds function definition in C"
    else
        fail "--def finds function definition in C" "output='$OUTPUT'"
    fi
else
    fail "--def finds function definition in C" "rc=$RC"
fi

# 4.2 --ref finds only references
run_test
OUTPUT=$("$BORE" -e --ref "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ]; then
    # Should find the call but not the definition line
    if echo "$OUTPUT" | grep -q "return create_user"; then
        pass "--ref finds function references in C"
    else
        fail "--ref finds function references in C" "output='$OUTPUT'"
    fi
else
    fail "--ref finds function references in C" "rc=$RC"
fi

# 4.3 --scope shows enclosing function context
run_test
OUTPUT=$("$BORE" -e --scope "validate_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qE '\[.*\]:'; then
    pass "--scope shows enclosing function context"
else
    fail "--scope shows enclosing function context" "output='$OUTPUT'"
fi

# 4.4 --def works for Python
run_test
OUTPUT=$("$BORE" -e --def "create_user" "$FIXTURES/sample.py" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "def create_user"; then
    pass "--def finds function definition in Python"
else
    fail "--def finds function definition in Python" "rc=$RC output='$OUTPUT'"
fi

# 4.5 --def works for Go
run_test
OUTPUT=$("$BORE" -e --def "CreateUser" "$FIXTURES/sample.go" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ]; then
    pass "--def finds function definition in Go"
else
    fail "--def finds function definition in Go" "rc=$RC"
fi

# 4.6 --def works for Rust
run_test
OUTPUT=$("$BORE" -e --def "create_user" "$FIXTURES/sample.rs" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "fn create_user"; then
    pass "--def finds function definition in Rust"
else
    fail "--def finds function definition in Rust" "rc=$RC"
fi

# ============================================================================
# 5. Symbol Graph
# ============================================================================
echo ""
echo "Symbol graph tests:"

# 5.1 --build creates .bore/ directory with index
run_test
rm -rf "$FIXTURES/.bore"
OUTPUT=$("$BORE" --build "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && [ -d "$FIXTURES/.bore" ] && echo "$OUTPUT" | grep -q "Index built"; then
    pass "--build creates index"
else
    fail "--build creates index" "rc=$RC"
fi

# 5.2 --callers finds callers
run_test
OUTPUT=$("$BORE" --callers=create_user "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "Callers of"; then
    pass "--callers finds callers"
else
    fail "--callers finds callers" "rc=$RC"
fi

# 5.3 --calls finds callees
run_test
OUTPUT=$("$BORE" --calls=main "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "calls:"; then
    pass "--calls finds callees"
else
    fail "--calls finds callees" "rc=$RC"
fi

# 5.4 --imports shows import dependencies
run_test
OUTPUT=$("$BORE" --imports "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "json\|os\|fmt"; then
    pass "--imports shows import dependencies"
else
    fail "--imports shows import dependencies" "rc=$RC"
fi

# 5.5 --imported-by finds importers
run_test
OUTPUT=$("$BORE" --imported-by=json "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "is imported by"; then
    pass "--imported-by finds importers"
else
    fail "--imported-by finds importers" "rc=$RC"
fi

# 5.5 --hierarchy shows structure
run_test
OUTPUT=$("$BORE" --hierarchy "$FIXTURES/" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -q "class\|struct\|def\|func"; then
    pass "--hierarchy shows module structure"
else
    fail "--hierarchy shows module structure" "rc=$RC"
fi

# 5.6 Error when no index exists
run_test
TMPDIR_TEST=$(mktemp -d)
OUTPUT=$("$BORE" --callers=foo "$TMPDIR_TEST" 2>&1) && RC=$? || RC=$?
rm -rf "$TMPDIR_TEST"
if [ $RC -eq 2 ]; then
    pass "error when no index exists"
else
    fail "error when no index exists" "rc=$RC"
fi

# ============================================================================
# 6. Data Flow
# ============================================================================
echo ""
echo "Data flow tests:"

# 6.1 --from traces data sources
run_test
OUTPUT=$("$BORE" --from=input@"$FIXTURES/tainted.c":33 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qi "flow\|source"; then
    pass "--from traces data sources"
else
    fail "--from traces data sources" "rc=$RC output='$OUTPUT'"
fi

# 6.2 --taint finds taint paths
run_test
OUTPUT=$("$BORE" --taint "$FIXTURES/tainted.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qi "taint"; then
    pass "--taint finds taint paths"
else
    fail "--taint finds taint paths" "rc=$RC"
fi

# 6.3 --from with bad format gives error
run_test
OUTPUT=$("$BORE" --from=badformat 2>&1) && RC=$? || RC=$?
if [ $RC -eq 2 ]; then
    pass "--from with bad format gives error"
else
    fail "--from with bad format gives error" "rc=$RC"
fi

# ============================================================================
# 7. Edge Cases
# ============================================================================
echo ""
echo "Edge case tests:"

# 7.1 Empty file doesn't crash
run_test
"$BORE" -e "test" "$FIXTURES/empty.txt" >/dev/null 2>&1 && RC=$? || RC=$?
if [ $RC -eq 1 ]; then
    pass "empty file doesn't crash (returns no match)"
else
    fail "empty file doesn't crash" "rc=$RC"
fi

# 7.2 Non-existent path returns error/warning
run_test
OUTPUT=$("$BORE" -e "test" /nonexistent/path/xyz 2>&1) && RC=$? || RC=$?
if [ $RC -ne 0 ]; then
    pass "non-existent path returns non-zero exit"
else
    fail "non-existent path returns non-zero exit" "rc=$RC"
fi

# 7.3 Missing pattern shows error
run_test
OUTPUT=$("$BORE" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 2 ] && echo "$OUTPUT" | grep -qi "missing\|pattern\|usage"; then
    pass "missing pattern shows error"
else
    fail "missing pattern shows error" "rc=$RC"
fi

# 7.4 Search for term in multiple languages (semantic splits identifiers)
run_test
OUTPUT=$("$BORE" -l "validate" "$FIXTURES/" 2>&1) && RC=$? || RC=$?
FILE_COUNT=$(echo "$OUTPUT" | wc -l | tr -d ' ')
if [ $RC -eq 0 ] && [ "$FILE_COUNT" -ge 4 ]; then
    pass "search finds matches across multiple languages"
else
    fail "search finds matches across multiple languages" "rc=$RC files=$FILE_COUNT"
fi

# 7.5 Context with -C flag
run_test
OUTPUT=$("$BORE" -e -C 2 "create_user" "$FIXTURES/sample.c" 2>&1) && RC=$? || RC=$?
if [ $RC -eq 0 ] && echo "$OUTPUT" | grep -qE '^[0-9]+-'; then
    pass "-C shows context before and after"
else
    fail "-C shows context before and after"
fi

# ============================================================================
# Cleanup
# ============================================================================
rm -rf "$FIXTURES/.bore"

# ============================================================================
# Summary
# ============================================================================
echo ""
echo "================================"
printf "Results: ${GREEN}%d passed${NC}, ${RED}%d failed${NC}, %d total\n" \
    "$TESTS_PASSED" "$TESTS_FAILED" "$TESTS_RUN"
echo "================================"

if [ "$TESTS_FAILED" -gt 0 ]; then
    exit 1
fi
exit 0
