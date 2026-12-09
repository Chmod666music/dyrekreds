#!/usr/bin/env bash
# Import the existing Developer ID identity into a temporary CI keychain.
set -euo pipefail
# OpenSSL 1.1 has no -legacy or -noenc flags. OpenSSL 3 uses its legacy
# provider for older P12 exports; -nodes works with both supported versions.
# macOS ships Bash 3.2, where empty arrays fail under set -u.
# Use a function rather than an optional array of flags.
read_signing_p12() {
    case "$(openssl version)" in
        "OpenSSL 3."*) openssl pkcs12 -legacy "$@" ;;
        *) openssl pkcs12 "$@" ;;
    esac
}
certificate="$RUNNER_TEMP/developer-id.p12"
rewrap_error="$RUNNER_TEMP/developer-id-rewrap.err"
leaf_certificate="$RUNNER_TEMP/developer-id-leaf.pem"
private_key="$RUNNER_TEMP/developer-id-key.pem"
clean_leaf_certificate="$RUNNER_TEMP/developer-id-leaf-clean.pem"
clean_private_key="$RUNNER_TEMP/developer-id-key-clean.pem"
keychain="$RUNNER_TEMP/drumcloud-signing.keychain-db"
if ! printf '%s' "$MACOS_CERTIFICATE_BASE64" | base64 --decode > "$certificate"; then
  echo "MACOS_CERTIFICATE_BASE64 is not valid base64." >&2
  exit 1
fi
test -s "$certificate" || { echo "MACOS_CERTIFICATE_BASE64 decoded to an empty file." >&2; exit 1; }
# Check the PKCS#12 MAC before creating a keychain.  This makes a
# mismatched export password or a wrong/corrupt P12 explicit without
# logging either secret.
if ! read_signing_p12 -in "$certificate" -passin env:MACOS_CERTIFICATE_PASSWORD -noout > /dev/null 2>&1; then
  echo "The decoded P12 cannot be opened with MACOS_CERTIFICATE_PASSWORD. Replace MACOS_CERTIFICATE_BASE64 and MACOS_CERTIFICATE_PASSWORD together from one fresh P12 export." >&2
  exit 1
fi
# security(1) rejects this P12's MAC even after OpenSSL has read its
# key material successfully. Avoid Security.framework's PKCS#12
# parser altogether: use OpenSSL only to extract the identity, then
# import clean PEM certificate and key files into the temporary
# keychain. Nothing is printed and all material stays in RUNNER_TEMP.
if ! read_signing_p12 -in "$certificate" -passin env:MACOS_CERTIFICATE_PASSWORD -clcerts -nokeys -out "$leaf_certificate" 2>"$rewrap_error" \
  || ! read_signing_p12 -in "$certificate" -passin env:MACOS_CERTIFICATE_PASSWORD -nocerts -nodes -out "$private_key" 2>>"$rewrap_error"; then
  echo "Could not extract the certificate material from the decoded P12." >&2
  openssl version >&2
  sed -n '1,20p' "$rewrap_error" >&2
  exit 1
fi
test -s "$leaf_certificate" || { echo "The decoded P12 does not contain a leaf certificate." >&2; exit 1; }
test -s "$private_key" || { echo "The decoded P12 does not contain a private key." >&2; exit 1; }
if ! openssl x509 -in "$leaf_certificate" -out "$clean_leaf_certificate" 2>>"$rewrap_error" \
  || ! openssl pkey -in "$private_key" -out "$clean_private_key" 2>>"$rewrap_error"; then
  echo "Could not convert the decoded P12 material to clean PEM files." >&2
  openssl version >&2
  sed -n '1,20p' "$rewrap_error" >&2
  exit 1
fi
security create-keychain -p "" "$keychain"
security set-keychain-settings -lut 21600 "$keychain"
security unlock-keychain -p "" "$keychain"
security import "$clean_leaf_certificate" -k "$keychain" -T /usr/bin/codesign
security import "$clean_private_key" -k "$keychain" -T /usr/bin/codesign
if ! security find-identity -v -p codesigning "$keychain" | grep -F -- "\"$MACOS_SIGNING_IDENTITY\"" > /dev/null; then
  echo "The imported P12 does not contain the MACOS_SIGNING_IDENTITY codesigning identity." >&2
  exit 1
fi
security list-keychain -d user -s "$keychain"
security set-key-partition-list -S apple-tool:,apple: -s -k "" "$keychain"
