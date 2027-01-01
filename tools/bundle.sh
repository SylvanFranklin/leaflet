#!/bin/sh
# Stage a standalone local build with only the Cocoa platform and style plugins.
set -eu
build=${1:-.build/release}
# Keep the local identity across updates without putting a certificate in source control.
identity=${LEAFLET_SIGNING_IDENTITY:-$(git config --local --get leaflet.signingIdentity 2>/dev/null || true)}
identity=${identity:--}
stage=$(mktemp -d "$build/stage.XXXXXX")
app="$stage/Leaflet.app"
ditto "$build/Leaflet.app" "$app"
plugins=$(qtpaths --plugin-dir)
dest="$app/Contents/PlugIns"
for file in platforms/libqcocoa.dylib styles/libqmacstyle.dylib tls/libqsecuretransportbackend.dylib; do
    mkdir -p "$dest/$(dirname "$file")"
    cp "$plugins/$file" "$dest/$file"
    chmod u+w "$dest/$file"
done
printf '[Paths]\nPlugins = PlugIns\n' > "$app/Contents/Resources/qt.conf"
macdeployqt "$app" -no-plugins -no-strip -always-overwrite \
    -executable="$dest/tls/libqsecuretransportbackend.dylib" -executable="$dest/platforms/libqcocoa.dylib" -executable="$dest/styles/libqmacstyle.dylib" -codesign="$identity"
codesign --force -s "$identity" "$app"
codesign --verify --deep --strict "$app"
echo "$app"
