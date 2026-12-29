#!/bin/bash
# Test a signed DMG without a host Python. Use --both on Apple Silicon with Rosetta.
set -euo pipefail
image=${1:?path to the LeoCAD DMG}
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
mount="$work/mount"
app="$mount/LeoCAD.app"
mounted=false
cleanup() {
    if "$mounted"; then hdiutil detach "$mount"; fi
    rm -rf "$work"
}
trap cleanup EXIT
hdiutil attach -readonly -nobrowse -mountpoint "$mount" "$image"
mounted=true
codesign --verify --deep --strict "$app"
for file in "$root"/docs/python/*.py "$root"/docs/python/leocad.pyi; do
    cmp "$file" "$app/Contents/Resources/examples/python/${file##*/}"
done

cd "$work"
mkdir home poison
echo 'raise RuntimeError("used PYTHONPATH")' > poison/codeop.py
export HOME="$work/home" CFFIXED_USER_HOME="$work/home" PATH=/usr/bin:/bin:/usr/sbin:/sbin
unset PYTHONHOME PYTHONPATH PYTHONUSERBASE PYTHONSTARTUP DYLD_LIBRARY_PATH
unset QT_PLUGIN_PATH QTDIR QT_QPA_PLATFORM_PLUGIN_PATH

run() {
    local expected=$1 status=0
    shift
    local report="$work/result.json"
    rm -f "$report"
    sandbox-exec -p '(version 1)(allow default)(deny network*)(deny file-read* (subpath "/Library/Frameworks/Python.framework") (subpath "/usr/local") (subpath "/opt/homebrew"))' \
        "$@" "$app/Contents/MacOS/LeoCAD" -script "$root/tests/python_package.py" -- "$report" || status=$?
    if [ "$expected" = missing-zip ]; then
        # The interpreter cannot start to write a report.
        test "$status" = 1
        test ! -e "$report"
        return
    fi
    test "$status" = 0
    cat "$report"
    echo
    test "$(plutil -extract python_smoke raw "$report")" = "$expected"
    if [ "$expected" = false ]; then
        plutil -extract error raw "$report" | grep -Fq "No module named '_dbm'"
    fi
}

arches=("$(uname -m)")
if [ "${2:-}" = --both ]; then arches=(arm64 x86_64); fi
for arch in "${arches[@]}"; do
    echo "Testing $arch"
    run true arch "-$arch"
    run true env PYTHONHOME="$work/poison" PYTHONPATH="$work/poison" \
        PYTHONUSERBASE="$work/poison" PYTHONSTARTUP="$work/poison/codeop.py" arch "-$arch"
done

# Damage only a disposable copy of the mounted application.
ditto "$app" "$work/Damaged.app"
app="$work/Damaged.app"
runtime="$app/Contents/Resources/python"
mv "$runtime/python3.13.zip" "$work/"
run missing-zip
mv "$work/python3.13.zip" "$runtime/"
mv "$runtime/python3.13/lib-dynload"/_dbm*.so "$work/"
run false
