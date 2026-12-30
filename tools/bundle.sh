#!/bin/sh
# Stage a standalone local build with only the Cocoa platform and style plugins.
set -eu
build=${1:-.build/release}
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
    -executable="$dest/tls/libqsecuretransportbackend.dylib" -executable="$dest/platforms/libqcocoa.dylib" -executable="$dest/styles/libqmacstyle.dylib" -codesign=-
codesign --force --deep -s - "$app"
codesign --verify --deep --strict "$app"
echo "$app"
