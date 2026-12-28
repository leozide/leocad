#!/bin/bash
# Run on a Linux desktop or under xvfb-run with unprivileged namespaces enabled.
set -euo pipefail
image=$(realpath "${1:?path to the LeoCAD AppImage}")
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

# Exercise the actual image payload from a different location without FUSE.
"$image" --appimage-extract >/dev/null
app="$work/Relocated AppDir"
mv squashfs-root "$app"
for file in "$root"/docs/python/*.py "$root"/docs/python/leocad.pyi; do
    cmp "$file" "$app/usr/share/leocad/examples/python/${file##*/}"
done

mkdir home poison
echo 'raise RuntimeError("used PYTHONPATH")' > poison/codeop.py
export XAUTHORITY="${XAUTHORITY:-$HOME/.Xauthority}"
export HOME="$work/home" PATH=/usr/bin:/bin
unset PYTHONHOME PYTHONPATH PYTHONUSERBASE PYTHONSTARTUP LD_LIBRARY_PATH LD_PRELOAD
unset QT_PLUGIN_PATH QTDIR QT_QPA_PLATFORM_PLUGIN_PATH XDG_CONFIG_HOME XDG_DATA_HOME

run() {
    local expected=$1 status=0 report="$work/result.json"
    shift
    rm -f "$report"
    timeout 90 unshare --user --map-root-user --net env "$@" \
        "$app/AppRun" -script "$root/tests/python_package.py" -- "$report" || status=$?
    if [ "$expected" = missing-zip ]; then
        # Python cannot start to write a report.
        test "$status" = 1
        test ! -e "$report"
        return
    fi
    test "$status" = 0
    cat "$report"
    echo
    jq -e --argjson expected "$expected" '.python_smoke == $expected' "$report" >/dev/null
    if [ "$expected" = false ]; then
        jq -er '.error' "$report" | grep -Fq "No module named '_dbm'"
    fi
}

run true
run true PYTHONHOME="$work/poison" PYTHONPATH="$work/poison" \
    PYTHONUSERBASE="$work/poison" PYTHONSTARTUP="$work/poison/codeop.py"

runtime="$app/usr/lib"
mv "$runtime/python3.13.zip" "$work/"
run missing-zip
mv "$work/python3.13.zip" "$runtime/"
mv "$runtime/python3.13/lib-dynload"/_dbm*.so "$work/"
run false
