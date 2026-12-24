#!/bin/sh
set -e

APP_PATH="$1"
APP_EXECUTABLE=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP_PATH/Contents/Info.plist")
IDENTITIES=$(/usr/bin/security find-identity -v -p codesigning 2>/dev/null)
IDENTITY="${LEOCAD_SIGNING_IDENTITY:-}"

if [ -z "$IDENTITY" ]; then
	IDENTITY_COUNT=$(printf '%s\n' "$IDENTITIES" | /usr/bin/awk '/^[[:space:]]*[0-9]+\)/ { Count++ } END { print Count + 0 }')

	if [ "$IDENTITY_COUNT" -eq 1 ]; then
		IDENTITY=$(printf '%s\n' "$IDENTITIES" | /usr/bin/sed -n 's/^[[:space:]]*[0-9][0-9]*) [0-9A-Fa-f]* "\(.*\)"$/\1/p')
	fi
fi

if [ -z "$IDENTITY" ] || ! printf '%s\n' "$IDENTITIES" | /usr/bin/grep -Fq "\"$IDENTITY\""; then
	printf '%s\n' "Skipping LeoCAD development signing because no matching code-signing identity is available. Set LEOCAD_SIGNING_IDENTITY to select one."
	exit 0
fi

for EXECUTABLE in "$APP_PATH"/Contents/MacOS/*; do
	if [ ! -f "$EXECUTABLE" ] || [ -L "$EXECUTABLE" ]; then
		continue
	fi

	if [ "$EXECUTABLE" = "$APP_PATH/Contents/MacOS/$APP_EXECUTABLE" ]; then
		continue
	fi

	if /usr/bin/file "$EXECUTABLE" | /usr/bin/grep -q 'Mach-O'; then
		/usr/bin/codesign --force --sign "$IDENTITY" --timestamp=none "$EXECUTABLE"
	else
		RESOURCE_DIRECTORY="$APP_PATH/Contents/Resources/LeoCADLocalFiles"
		RESOURCE_PATH="$RESOURCE_DIRECTORY/${EXECUTABLE##*/}"
		/bin/mkdir -p "$RESOURCE_DIRECTORY"

		if [ -e "$RESOURCE_PATH" ]; then
			if ! /usr/bin/cmp -s "$EXECUTABLE" "$RESOURCE_PATH"; then
				printf '%s\n' "Cannot move '$EXECUTABLE' into the signed app because '$RESOURCE_PATH' already exists with different contents."
				exit 1
			fi
			/bin/rm "$EXECUTABLE"
		else
			/bin/mv "$EXECUTABLE" "$RESOURCE_PATH"
		fi

		/bin/ln -s "../Resources/LeoCADLocalFiles/${EXECUTABLE##*/}" "$EXECUTABLE"
	fi
done

/usr/bin/codesign --force --sign "$IDENTITY" --timestamp=none "$APP_PATH"
/usr/bin/codesign --verify --deep --strict "$APP_PATH"
