#!/bin/bash
# Run by GitHub Actions on Arch: builds the package once, then pushes it to the AUR.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"; V=$(cat ../../VERSION); N=touchpad-speed-control-kde
export GIT_SSH_COMMAND="ssh -i $HOME/.ssh/id -o StrictHostKeyChecking=accept-new"
git clone "ssh://aur@aur.archlinux.org/$N.git" "$HOME/aur"
SUM=$(curl -fsSL "https://github.com/ritesh-777/$N/archive/refs/tags/v$V.tar.gz" | sha256sum | cut -d' ' -f1)
sed -e "s/@VERSION@/$V/" -e "s/@SHA256@/$SUM/" PKGBUILD > "$HOME/aur/PKGBUILD"
cp $N.install "$HOME/aur/"; cd "$HOME/aur"
makepkg --nodeps --noconfirm
makepkg --printsrcinfo > .SRCINFO
git add PKGBUILD .SRCINFO $N.install
git -c user.name=ritesh-777 -c user.email=ritesh-777@users.noreply.github.com commit -m "Version $V"
git push origin HEAD:master
