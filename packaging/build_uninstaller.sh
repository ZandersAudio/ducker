#!/usr/bin/env bash
#
# Build the macOS uninstaller for Ducker: a package that installs nothing
# and runs uninstall.sh, so users remove Ducker the way they installed it,
# by double-clicking a .pkg. macOS Installer has no uninstall mode of its own.
#
# It removes the VST3, AU, AAX and standalone app the installer put in place, any
# copies of the plug-ins in a user's own ~/Library/Audio/Plug-Ins, and the
# installer's receipts. Settings and presets are kept.
#
# Usage:
#   packaging/build_uninstaller.sh
#
# Environment overrides:
#   BUILD_DIR      build tree                (default: <repo>/build)
#   VERSION        uninstaller version       (default: parsed from CMakeLists.txt)
#   OUTPUT         output .pkg path          (default: <BUILD_DIR>/installer/Ducker-macOS-v<VERSION>-Uninstaller.pkg)
#   SIGN_IDENTITY  "Developer ID Installer: Name (TEAMID)" to sign the .pkg
#                  (leave unset for an unsigned build)
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"

PRODUCT="Ducker"
PKG_ID="com.zandersaudio.ducker.uninstaller"

if [[ -z "${VERSION:-}" ]]; then
  VERSION="$(grep -Eo 'project\(Ducker VERSION [0-9]+\.[0-9]+\.[0-9]+' \
    "$REPO_ROOT/CMakeLists.txt" | grep -Eo '[0-9]+\.[0-9]+\.[0-9]+' | head -1)"
fi
[[ -n "$VERSION" ]] || { echo "error: could not determine VERSION" >&2; exit 1; }

OUTPUT="${OUTPUT:-$BUILD_DIR/installer/Ducker-macOS-v${VERSION}-Uninstaller.pkg}"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/ducker-uninstaller.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/scripts" "$WORK/components" "$WORK/resources" "$(dirname "$OUTPUT")"
rm -f "$OUTPUT"

cp "$SCRIPT_DIR/uninstall.sh" "$WORK/scripts/postinstall"
chmod 755 "$WORK/scripts/postinstall"

# No payload, so Installer leaves no receipt for the uninstaller itself.
pkgbuild --nopayload --scripts "$WORK/scripts" \
  --identifier "$PKG_ID" --version "$VERSION" \
  "$WORK/components/Ducker-Uninstall.pkg"

cat > "$WORK/resources/welcome.html" <<HTML
<html><body style="font-family: -apple-system, Helvetica, sans-serif; font-size: 13px;">
<p>This removes <b>$PRODUCT</b> from this Mac:</p>
<ul>
  <li>the VST3 plug-in in /Library/Audio/Plug-Ins/VST3</li>
  <li>the Audio Unit in /Library/Audio/Plug-Ins/Components</li>
  <li>the AAX plug-in for Pro Tools in /Library/Application Support/Avid/Audio/Plug-Ins</li>
  <li>the standalone app in /Applications</li>
  <li>any copies of the plug-ins in a user's own Library/Audio/Plug-Ins folder</li>
</ul>
<p>Your settings and presets are kept. Quit your DAW and the $PRODUCT app before you continue.</p>
</body></html>
HTML

cat > "$WORK/resources/conclusion.html" <<HTML
<html><body style="font-family: -apple-system, Helvetica, sans-serif; font-size: 13px;">
<p><b>$PRODUCT has been removed.</b> Open your DAW again, or rescan its plug-ins, so it forgets $PRODUCT.</p>
</body></html>
HTML

cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Uninstall $PRODUCT</title>
    <organization>com.zandersaudio</organization>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="true" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <choices-outline>
        <line choice="uninstall"/>
    </choices-outline>
    <choice id="uninstall" title="Uninstall $PRODUCT">
        <pkg-ref id="$PKG_ID"/>
    </choice>
    <pkg-ref id="$PKG_ID" version="$VERSION">Ducker-Uninstall.pkg</pkg-ref>
</installer-gui-script>
XML

if [[ -n "${SIGN_IDENTITY:-}" ]]; then
  productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" \
    --package-path "$WORK/components" --sign "$SIGN_IDENTITY" "$OUTPUT"
else
  productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" \
    --package-path "$WORK/components" "$OUTPUT"
fi

echo "Built uninstaller: $OUTPUT"
