# Releasing

Change `VERSION`, commit, then tag it:

    git tag v0.2.0 && git push origin v0.2.0

GitHub Actions builds the `.tar.gz` that `install.sh` downloads, the `.deb` and the `.rpm`, installs them on clean systems, and publishes the release. With the signing key below it also updates the apt repository. The AUR is not set up yet; the steps are below.

## Once, for Debian and Ubuntu

1. Make a signing key: `gpg --quick-gen-key "Touchpad Speed Control packages" ed25519 sign never` (leave the passphrase empty, since GitHub signs unattended).
2. Save its public half in the project: `gpg --armor --export "Touchpad Speed Control packages" > packaging/key.asc`, and commit it.
3. Add its private half as the repository secret `SIGNING_KEY`: `gpg --armor --export-secret-keys "Touchpad Speed Control packages" | gh secret set SIGNING_KEY -R ritesh-777/touchpad-speed-control-kde`
4. In the repository settings, set Pages > Source to GitHub Actions, and allow `v*` tags in the `github-pages` environment.

Keep a private backup of the key. If it is lost, users have to install the next version by hand.

## Once, for Arch (optional)

1. Make an account at https://aur.archlinux.org and an SSH key only for it: `ssh-keygen -t ed25519 -N "" -f aur`. Add `aur.pub` to the account.
2. Add the private half as the repository secret `AUR_KEY`: `gh secret set AUR_KEY -R ritesh-777/touchpad-speed-control-kde < aur`

Then run `packaging/aur/publish.sh` from a GitHub Actions job after each release.
