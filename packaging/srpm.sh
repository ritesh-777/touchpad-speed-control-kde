#!/bin/bash
# Makes the source rpm that COPR builds from: srpm.sh <output folder>
set -euo pipefail
OUT=$(readlink -f "$1"); cd "$(dirname "$(readlink -f "$0")")/.."
V=$(cat VERSION); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
sed -e "s/@VERSION@/$V/" -e '/@STOP@/{r packaging/stop.sh' -e 'd}' packaging/touchpad-speed-control-kde.spec > "$W/touchpad-speed-control-kde.spec"
tar -czf "$W/touchpad-speed-control-kde-$V.tar.gz" --exclude=.git --exclude=./dist --exclude=./site --exclude=./touchpad-speed-control-kde --exclude=./tests/run --transform "s#^\.#touchpad-speed-control-kde-$V#" .
if [ "${SPEC_ONLY:-}" ]; then cp "$W"/* "$OUT/"; exit; fi
rpmbuild -bs --define "_sourcedir $W" --define "_srcrpmdir $OUT" "$W/touchpad-speed-control-kde.spec"
