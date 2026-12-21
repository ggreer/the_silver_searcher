#!/bin/bash
# Measure test coverage of ag by running the cram test suite against a
# gcov-instrumented build. Writes coverage.info and an HTML report to
# coverage-html/ (requires lcov and genhtml).

cd "$(dirname "$0")"

usage() {
    cat <<EOF
Usage: $0 [--big]

    Rebuilds ag with --coverage, runs the cram tests, and reports coverage.

    --big   Also run the slow tests in tests/big/.

    If you need to pass additional options to ./configure, put them in
    the CONFIGOPTS environment variable. Existing CFLAGS and LDFLAGS
    are preserved and appended to the coverage flags.

    WARNING: This script runs "make distclean" and "./configure" and
             leaves ag built with coverage instrumentation. To restore
             a normal build, run:
                 make distclean && ./configure && make
EOF
}

vrun() {
    echo "Running: $*"
    "$@"
}

die() {
    echo "Fatal: $*"
    exit 1
}

run_big=0
for opt in "$@"; do
    case "$opt" in
        -h|--help)
            usage
            exit 0
            ;;
        --big)
            run_big=1
            ;;
        *)
            echo "Unknown option: '$opt'"
            usage
            exit 1
            ;;
    esac
done

command -v cram >/dev/null || die "cram not found in PATH"
command -v lcov >/dev/null || die "lcov not found in PATH"
command -v genhtml >/dev/null || die "genhtml not found in PATH"

if [[ -n $CFLAGS ]]; then
    EXTRA_CFLAGS="$CFLAGS"
    unset CFLAGS
fi
if [[ -n $LDFLAGS ]]; then
    EXTRA_LDFLAGS="$LDFLAGS"
    unset LDFLAGS
fi

if [[ ! -e ./configure ]]; then
    echo "Warning: ./configure not found. Running autogen"
    vrun ./autogen.sh || die "autogen.sh failed"
fi

[[ -f Makefile ]] && vrun make distclean

vrun ./configure $CONFIGOPTS \
    CFLAGS="-O0 -g --coverage $EXTRA_CFLAGS" \
    LDFLAGS="--coverage $EXTRA_LDFLAGS" || die "configure failed"

vrun make || die "build failed"

# Counters accumulate across runs; start from zero.
rm -f src/*.gcda

status=0
vrun cram -v tests/*.t || status=$?
if [[ $run_big -eq 1 ]]; then
    vrun cram -v tests/big/*.t || status=$?
fi

if vrun lcov --capture --directory . --output-file coverage.info --ignore-errors mismatch; then
    vrun lcov --summary coverage.info
    vrun genhtml --output-directory coverage-html coverage.info || status=1
else
    status=1
fi

echo "To restore a normal build: make distclean && ./configure && make"
exit $status
