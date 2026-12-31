#!/bin/bash
# Local and AppVeyor AppImage builds use the same fresh AppDir.
set -euo pipefail
VERSION=$(git rev-parse --short HEAD)
export VERSION
python3 tools/setup/prepare_libraries.py
python3 tools/python/prepare_python.py --target linux-x86_64
mkdir -p build/appimage
work=$(mktemp -d "$PWD/build/appimage/package.XXXXXXXX")
app="$work/AppDir"
(
    cd "$work"
    qmake "$OLDPWD/leocad.pro" INSTALL_PREFIX=/usr CONFIG+=python CONFIG+=python_package
    make -j"${JOBS:-4}"
    make install INSTALL_ROOT="$app"
)
mkdir -p "$app/usr/share/leocad"
cp library.bin shadow.bin "$app/usr/share/leocad/"
cp common/leocad.desktop "$app/"
cp tools/icon/256x256/apps/leocad.png "$app/"
args=(--target linux-x86_64 --destination "$app")
python3 tools/python/stage_python.py "${args[@]}"
patchelf --set-rpath '$ORIGIN/../lib' "$app/usr/bin/leocad"

curl -fL https://github.com/probonopd/linuxdeployqt/releases/download/continuous/linuxdeployqt-continuous-x86_64.AppImage -o "$work/deploy"
chmod +x "$work/deploy"
unset QTDIR QT_PLUGIN_PATH LD_LIBRARY_PATH
(cd "$work" && ./deploy --appimage-extract >/dev/null)
export PATH="$work/squashfs-root/usr/bin:$PATH"
"$work/squashfs-root/AppRun" "$app/usr/share/applications/leocad.desktop" -bundle-non-qt-libs
install -m 755 tools/setup/AppRun "$app/AppRun"
# Restore the exact pinned runtime after deployment tools strip or patch ELF files.
python3 tools/python/stage_python.py "${args[@]}"
patchelf --set-rpath '$ORIGIN/../lib' "$app/usr/bin/leocad"
python3 tools/python/audit_package.py "${args[@]}"
mv "$app/.leocad-python-stage.json" "$work/python.json"
appimagetool "$app" "LeoCAD-Linux-$VERSION-x86_64.AppImage"
