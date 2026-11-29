set -euo pipefail

BUILD_DIR="${1:-build}"

if [ ! -d "$BUILD_DIR" ]; then
    echo "error: build directory '$BUILD_DIR' not found." >&2
    echo "       run: cmake -S . -B $BUILD_DIR -DBUILD_TESTING=ON -DENABLE_COVERAGE=ON && cmake --build $BUILD_DIR" >&2
    exit 1
fi

echo "==> Running tests in $BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure

GCOV_TOOL=""
if [ "$(uname)" = "Darwin" ]; then
    GCOV_TOOL="$(command -v gcov-16 || command -v gcov-15 || command -v gcov-14 || true)"
    if [ -n "$GCOV_TOOL" ]; then
        echo "==> macOS: using gcov tool: $GCOV_TOOL"
    else
        echo "warning: on macOS but no versioned gcov (gcov-14/15/16) found; lcov will use the default." >&2
    fi
fi

LCOV_BASE=(lcov --capture --directory "$BUILD_DIR")
if [ -n "$GCOV_TOOL" ]; then
    LCOV_BASE+=(--gcov-tool "$GCOV_TOOL")
fi

echo "==> Capturing coverage"
"${LCOV_BASE[@]}" \
    --output-file coverage.info \
    --ignore-errors mismatch,inconsistent

echo "==> Filtering out system / third-party / test sources"
lcov --remove coverage.info \
    '/usr/*' \
    '/opt/*' \
    '/Library/*' \
    '*/_deps/*' \
    '*/tests/*' \
    '*/test/*' \
    '*/sqlite-amalgamation-*/*' \
    '*/src/main.cpp' \
    '*/src/http/*' \
    '*/src/db/*' \
    '*/src/repositories/*' \
    '*/src/domain/*' \
    --output-file coverage_filtered.info \
    --ignore-errors unused



echo "==> Coverage summary"
lcov --list coverage_filtered.info

echo
echo "Done."
echo "  Raw report:      coverage.info"
echo "  Filtered report: coverage_filtered.info"
echo "  HTML (optional): genhtml coverage_filtered.info -o coverage_html && open coverage_html/index.html" 