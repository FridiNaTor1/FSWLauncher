#!/usr/bin/env bash
# publish_release.sh [--with-macos]: the last step of the Release workflow. Puts the packages (work/) together in release/,
# checks them, writes manifest and checksums and, with PUBLISH=true, publishes the GitHub release.
# Mac machines can be hard to get: the release goes out without the Mac's package, and once that one is built the same step
# with --with-macos adds it and renews manifest, checksums and text.
# Environment: VERSION COMMIT DATE TAG PUBLISH, to publish also GH_TOKEN GITHUB_REPOSITORY GITHUB_REF_TYPE GITHUB_SHA
set -euo pipefail
macos=; [ "${1:-}" = --with-macos ] && macos=1
mkdir release
cp work/linux/FSWLauncher-Linux-x86_64.AppImage work/windows/FSWLauncher-Windows-x64-Portable.zip \
   work/vita-*/*.vpk work/android/FSWLauncher-Android.apk work/quest/FSWLauncher-Quest.apk release/
chmod +x release/*.AppImage  # (an artifact keeps no permissions; check_contents.py unpacks it with itself)
# (the Vita build's own .sha256 must agree with the files that are published)
(cd work/vita-FSWPORT01 && sha256sum -c FSWPORT01.vpk.sha256) && (cd work/vita-FSWPORT02 && sha256sum -c FSWPORT02.vpk.sha256)
require=(--require linux-appimage --require windows-portable --require vita-vpk --require vita-th-vpk --require android-apk --require quest-apk)
python3 tools/release/release_info.py notes --version "$VERSION" --commit "$COMMIT" --date "$DATE" > NOTES.md
if [ -n "$macos" ]; then
  cp work/macos/FSWLauncher-macOS-arm64.zip release/
  require+=(--require macos-arm64)
else
  sed -i '/^| macOS .*`FSWLauncher-macOS-arm64.zip`/s/.*/| macOS 15+ (Apple Silicon) | follows here as soon as it is built |/' NOTES.md
fi
# (once more, as they are published; the Vita's and the Mac's come from their own workflows)
published=(); [ "$PUBLISH" = true ] && published=(--published)
python3 tools/release/check_contents.py "${published[@]}" release/FSWLauncher-* release/*.vpk
python3 tools/release/release_info.py notes --changes-only --version "$VERSION" > CHANGES.md
python3 tools/release/release_manifest.py release --version "$VERSION" --commit "$COMMIT" --notes-file CHANGES.md "${require[@]}"
ls -l release
cat release/SHA256SUMS
[ "$PUBLISH" = true ] || { echo "nothing is published"; exit 0; }
if gh release view "$TAG" --repo "$GITHUB_REPOSITORY" > /dev/null 2>&1; then
  files=(release/*)
  # (the others are out already; a rebuilt one would differ from what players have)
  [ -n "$macos" ] && files=(release/FSWLauncher-macOS-arm64.zip release/FSWLauncher-macOS-arm64.zip.sha256 release/SHA256SUMS release/FSWLauncher-update.json)
  gh release upload "$TAG" "${files[@]}" --clobber --repo "$GITHUB_REPOSITORY"
  gh release edit "$TAG" --notes-file NOTES.md --title "FSW Launcher $VERSION" --draft=false --latest --repo "$GITHUB_REPOSITORY"
else
  if [ "$GITHUB_REF_TYPE" = tag ]; then where=--verify-tag; else where="--target=$GITHUB_SHA"; fi
  gh release create "$TAG" release/* "$where" --title "FSW Launcher $VERSION" --notes-file NOTES.md --latest \
    --repo "$GITHUB_REPOSITORY"
fi
gh release view "$TAG" --repo "$GITHUB_REPOSITORY" --json tagName,isDraft,assets \
  --jq '"\(.tagName): draft \(.isDraft), assets: \([.assets[].name] | join(", "))"'
