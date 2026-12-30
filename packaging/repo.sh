#!/bin/bash
# Turns dist/ into the update repository in site/, signed with the key in gpg.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
mkdir -p site/deb
cp dist/*.deb site/deb/; cp packaging/key.asc site/
( cd site/deb
  apt-ftparchive packages . > Packages; gzip -k9f Packages
  apt-ftparchive -o APT::FTPArchive::Release::Origin=touchpad-speed-control-kde release . > ../Release.new; mv ../Release.new Release
  gpg --batch --yes --clearsign -o InRelease Release )
