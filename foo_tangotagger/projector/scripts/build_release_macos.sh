#!/usr/bin/env bash
#
# Builds the Tango Projector app for macOS, universal, and puts
# TangoProjector-<version>-macos.zip in dist/. The counterpart of
# build_release.ps1. The foobar2000 component is built by
# ../scripts/build_release_macos.sh.
#
# Signed with a Developer ID and notarized when the environment has either
#
#     NOTARY_PROFILE      a profile stored with `xcrun notarytool store-credentials`
#
# or all of
#
#     NOTARY_APPLE_ID, NOTARY_TEAM_ID, NOTARY_PASSWORD (an app-specific one)
#
# and otherwise signed ad hoc, for this Mac. With more than one "Developer ID
# Application" certificate in the keychain, CODESIGN_IDENTITY says which: its
# name or its SHA-1. The same variables as macos/tangomatcher/package.sh.

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
src="$root/macos_tangoprojector"
die() { echo "error: $*" >&2; exit 1; }

case "${1:-}" in
    "") ;;
    -h|--help) awk 'NR==1 {next} /^#/ {sub(/^# ?/, ""); print; next} {exit}' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) die "unknown option: $1" ;;
esac

# --- settings, before the build, so that a missing one fails at once ---------
notary=()
if [[ -n "${NOTARY_PROFILE:-}" ]]; then
    notary=(--keychain-profile "$NOTARY_PROFILE")
elif [[ -n "${NOTARY_APPLE_ID:-}" && -n "${NOTARY_TEAM_ID:-}" && -n "${NOTARY_PASSWORD:-}" ]]; then
    notary=(--apple-id "$NOTARY_APPLE_ID" --team-id "$NOTARY_TEAM_ID" --password "$NOTARY_PASSWORD")
elif [[ -n "${NOTARY_APPLE_ID:-}${NOTARY_TEAM_ID:-}${NOTARY_PASSWORD:-}" ]]; then
    die "NOTARY_APPLE_ID, NOTARY_TEAM_ID and NOTARY_PASSWORD are needed together"
fi

identity="-"
timestamp="--timestamp=none"
if [[ ${#notary[@]} -gt 0 ]]; then
    identity="${CODESIGN_IDENTITY:-}"
    timestamp="--timestamp"
    if [[ -z "$identity" ]]; then
        # Lines look like: 1) <SHA-1> "Developer ID Application: You (TEAMID)"
        all="$(security find-identity -v -p codesigning | grep 'Developer ID Application' || true)"
        [[ -n "$all" ]] || die "no Developer ID Application certificate in the keychain"
        [[ "$(wc -l <<< "$all")" -eq 1 ]] || die "several certificates; set CODESIGN_IDENTITY to one of
$all"
        identity="$(awk '{print $2}' <<< "$all")"
    fi
fi

# --- build -------------------------------------------------------------------
make -C "$src" -j2

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
app="$work/TangoProjector.app"      # a copy, as make knows nothing of the signature
ditto "$src/build/TangoProjector.app" "$app"
version="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")"

# --- sign --------------------------------------------------------------------
codesign --force --options runtime "$timestamp" --sign "$identity" "$app"
codesign --verify --strict "$app"

# --- notarize ----------------------------------------------------------------
if [[ ${#notary[@]} -gt 0 ]]; then
    echo "Notarizing; this can take some minutes"
    ditto -c -k --keepParent "$app" "$work/submit.zip"
    # A rejected one may exit with 0, so the answer is what counts.
    answer="$(xcrun notarytool submit "$work/submit.zip" "${notary[@]}" --wait 2>&1 | tee /dev/stderr)" || true
    if ! grep -q 'status: Accepted' <<< "$answer"; then
        id="$(awk '$1 == "id:" {print $2; exit}' <<< "$answer")"
        [[ -z "$id" ]] || xcrun notarytool log "$id" "${notary[@]}" >&2 || true
        die "not notarized"
    fi
    xcrun stapler staple "$app"
    spctl --assess --type exec -vv "$app"
fi

# --- package -----------------------------------------------------------------
mkdir -p "$root/dist"
zip="$root/dist/TangoProjector-$version-macos.zip"
rm -f "$zip"
ditto -c -k --keepParent "$app" "$zip"
echo
ls -l "$zip"
if [[ ${#notary[@]} -eq 0 ]]; then
    echo "NOT notarized: macOS blocks it on other computers. See --help."
fi
