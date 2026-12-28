#!/bin/bash
# Run from the checkout with a freshly linked universal application.
set -euo pipefail
app=${1:?path to LeoCAD.app}
image=${2:?output DMG}
contents="$app/Contents"
identity=${LEOCAD_SIGNING_IDENTITY:--}
args=(--target macos-universal --destination "$contents")
cp docs/README.md "$contents/Resources/README.md"
python3 tools/python/stage_python.py "${args[@]}"
macdeployqt "$app" -no-strip
python3 tools/python/audit_package.py "${args[@]}"
mv "$contents/.leocad-python-stage.json" "$app.python.json"

# The pinned library already uses @rpath, and _dbm has only system imports.
# The audit rejects any unresolved install name on either slice before signing.
sign() {
    codesign --force --sign "$identity" "$1"
}
for item in "$contents"/Resources/python/python3.13/lib-dynload/*.so \
            "$contents"/Frameworks/*.dylib "$contents"/PlugIns/*/*.dylib \
            "$contents"/Frameworks/*.framework "$contents"/MacOS/povray; do
    sign "$item"
done
sign "$app"
codesign --verify --deep --strict "$app"
hdiutil create -fs HFS+ -format UDZO -volname LeoCAD -srcfolder "$app" "$image"
