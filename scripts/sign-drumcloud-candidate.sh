#!/usr/bin/env bash
# Run from the pinned DrumCloud checkout, on a macOS GitHub runner.
set -euo pipefail

: "${MACOS_SIGNING_IDENTITY:?Missing Developer ID Application identity}"
: "${APPLE_ID:?Missing Apple ID}"
: "${APPLE_APP_SPECIFIC_PASSWORD:?Missing notarization credential}"
: "${APPLE_TEAM_ID:?Missing Apple team ID}"

source_sha="$(git rev-parse HEAD)"
expected_sha=446209635c825b823f1f54b62b026a22f47d12a1
[[ "$source_sha" == "$expected_sha" ]] || { echo "Unexpected DrumCloud source revision" >&2; exit 1; }
package="Fuimadane-DrumCloud-dev-${source_sha:0:7}-macOS-universal-signed"
stage="$RUNNER_TEMP/$package"
mkdir -p "$stage/CLAP" "$stage/VST3" "$stage/AU" dist
cp -RL bin/d_drumcloud.clap "$stage/CLAP/"
cp -RL bin/d_drumcloud.vst3 "$stage/VST3/"
cp -RL bin/d_drumcloud.component "$stage/AU/"
cp LICENSE.txt "$stage/"
printf '%s\n' "$source_sha" > "$stage/SOURCE_COMMIT.txt"
cat > "$stage/INSTALL.txt" <<'INSTALL'
DrumCloud final stability candidate — not an official stable release.

Copy each complete plugin bundle to the corresponding user folder:
CLAP/d_drumcloud.clap       ~/Library/Audio/Plug-Ins/CLAP/
VST3/d_drumcloud.vst3       ~/Library/Audio/Plug-Ins/VST3/
AU/d_drumcloud.component   ~/Library/Audio/Plug-Ins/Components/

Create the folders if needed, then restart/rescan your DAW.
Do not remove quarantine or disable Gatekeeper for this installation test.
This signed disk image uses a Developer ID Application certificate; it is not
an installer package. The contained plugins are signed and submitted to Apple
for notarization with the disk image. Please report your macOS, CPU, DAW,
plugin format and SOURCE_COMMIT.txt when reporting any issues.
INSTALL

for bundle in "$stage/CLAP/d_drumcloud.clap" "$stage/VST3/d_drumcloud.vst3" "$stage/AU/d_drumcloud.component"; do
    test -d "$bundle"
    executable=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$bundle/Contents/Info.plist")
    binary="$bundle/Contents/MacOS/$executable"
    test -x "$binary"
    architectures="$(lipo -archs "$binary")"
    echo "$architectures" | grep -qw x86_64
    echo "$architectures" | grep -qw arm64
    codesign --force --deep --options runtime --timestamp --sign "$MACOS_SIGNING_IDENTITY" "$bundle"
    codesign --verify --deep --strict --verbose=2 "$bundle"
done

# A signed DMG can use the existing Application identity. A signed .pkg would
# need a separate Developer ID Installer identity, which is not assumed here.
dmg="dist/$package.dmg"
hdiutil create -volname 'DrumCloud test candidate' -srcfolder "$stage" -format UDZO -ov "$dmg"
codesign --force --timestamp --sign "$MACOS_SIGNING_IDENTITY" "$dmg"
codesign --verify --strict --verbose=2 "$dmg"
xcrun notarytool submit "$dmg" --wait --output-format json \
    --apple-id "$APPLE_ID" --password "$APPLE_APP_SPECIFIC_PASSWORD" \
    --team-id "$APPLE_TEAM_ID" > dist/notarization.json
python3 - <<'PY'
import json
from pathlib import Path
result = json.loads(Path('dist/notarization.json').read_text())
print('Apple notarization status:', result.get('status', 'missing'))
if result.get('status') != 'Accepted':
    raise SystemExit('Apple did not accept the candidate; no signed artifact will be uploaded')
PY
xcrun stapler staple "$dmg"
xcrun stapler validate "$dmg"
spctl --assess --type open --context context:primary-signature --verbose=4 "$dmg"
shasum -a 256 "$dmg" > dist/SHA256SUMS.txt
