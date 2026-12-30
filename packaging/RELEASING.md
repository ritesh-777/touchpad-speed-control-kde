# Releasing

Change `VERSION`, commit, then tag it:

    git tag v0.2.0 && git push origin v0.2.0

GitHub Actions builds the `.tar.gz` that `install.sh` downloads and the `.deb`, and publishes the release. With the signing key below it also updates the apt repository. Fedora and Arch packages are not published yet: their files are in `packaging`, but no step builds them.

## Once, for Debian and Ubuntu

1. Make a signing key: `gpg --quick-gen-key "Touchpad Speed Control packages" ed25519 sign never` (leave the passphrase empty, since GitHub signs unattended).
2. Save its public half in the project: `gpg --armor --export "Touchpad Speed Control packages" > packaging/key.asc`, and commit it.
3. Add its private half as the repository secret `SIGNING_KEY`: `gpg --armor --export-secret-keys "Touchpad Speed Control packages" | gh secret set SIGNING_KEY -R ritesh-777/touchpad-speed-control-kde`
4. In the repository settings, set Pages > Source to GitHub Actions, and allow `v*` tags in the `github-pages` environment.

Keep a private backup of the key. If it is lost, users have to install the next version by hand.

## Once, for Fedora

1. Sign in at https://copr.fedorainfracloud.org with a Fedora account and make a project named `touchpad-speed-control-kde`. If your Fedora name is not `ritesh-777`, correct it in `README.md`, `packaging/copr.repo` and `packaging/touchpad-speed-control-kde.spec`.
2. Add a package with the source type SCM: the clone URL `https://github.com/ritesh-777/touchpad-speed-control-kde`, the build method `make srpm`, and automatic rebuilds on.
3. Copy the GitHub webhook address from the project's Settings > Integrations into the GitHub repository's Settings > Webhooks. Send only "Branch or tag creation" events, so that a tag starts a build and an ordinary commit does not.

COPR can only read the repository once it is public.

## Once, for Arch (optional)

1. Make an account at https://aur.archlinux.org and an SSH key only for it: `ssh-keygen -t ed25519 -N "" -f aur`. Add `aur.pub` to the account.
2. Add the private half as the repository secret `AUR_KEY`: `gh secret set AUR_KEY -R ritesh-777/touchpad-speed-control-kde < aur`

Without this secret the AUR step does nothing.
