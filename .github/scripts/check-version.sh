#!/usr/bin/env bash
# Checks the version stamped into the built macOS bundles. $1 is the tag, empty for a dev build.
set -euo pipefail

tag="${1:-}"
want=0.1.0
want_au=256   # 0.1.0
if [ -n "$tag" ]; then
  want="${tag#v}"
  IFS=. read -r year month day revision <<< "$want"
  want_au=$(( (year << 16) + (month << 8) + day * 8 + ${revision:-0} ))
fi
failed=0

check() {   # what got expected
  echo "$1 = $2"
  if [ "$2" != "$3" ]; then echo "  expected $3"; failed=1; fi
}
plist() { /usr/libexec/PlistBuddy -c "Print :$2" "$1/Contents/Info.plist"; }

for target in "FractalArp|Fractal Arp" "FractalArpMidi|Fractal Arp MIDI"; do
  dir="${target%|*}"
  name="${target#*|}"
  release="build/${dir}_artefacts/Release"
  bundles=("$release/VST3/$name.vst3" "$release/AU/$name.component")
  if [ "$dir" = FractalArp ]; then bundles+=("$release/Standalone/$name.app"); fi
  for bundle in "${bundles[@]}"; do
    check "$bundle CFBundleShortVersionString" "$(plist "$bundle" CFBundleShortVersionString)" "$want"
    check "$bundle CFBundleVersion" "$(plist "$bundle" CFBundleVersion)" "$want"
  done
  check "$name AU version" "$(plist "$release/AU/$name.component" AudioComponents:0:version)" "$want_au"

  json="$release/VST3/$name.vst3/Contents/Resources/moduleinfo.json"
  versions="$(sed -nE 's/.*"Version": *"([^"]*)".*/\1/p' "$json")"
  [ -n "$versions" ] || { echo "no Version in $json"; failed=1; }
  while read -r got; do check "$name moduleinfo Version" "$got" "$want"; done <<< "$versions"
done
exit $failed
