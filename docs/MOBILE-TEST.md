# Phone test builds

A push to the `mobile-test` branch builds an Android APK (arm64), signs it with the test key, and
publishes it as a GitHub pre-release. The newest 5 builds stay.

## Install once

1. Install Obtainium (open source, GPL-3.0): https://github.com/ImranR98/Obtainium
2. In Obtainium, add `https://github.com/one-2/TranceTracker`.
3. Turn on "Include prereleases". Then add the app.

Obtainium then shows each new build as an update.

The app name is TranceTracker. Its package is `com.conanizer.pockettracker.debug`, so it installs beside
PocketTracker. Remove an older debug build first: it has another signing key.

## TABLETOP, the second app

TABLETOP is an app of its own (package `com.conanizer.pockettracker.tabletop.debug`). It installs beside
TranceTracker, with the same test key. Each release holds its APK inside `tabletop-test-N.zip`, so the
TranceTracker entry above needs no change.

1. In Obtainium, add `https://github.com/one-2/TranceTracker` a second time.
2. Turn on "Include prereleases" and "Include ZIP files".
3. Set "Filter links by regex" to `^tabletop-`. Then add the app.

Both apps open the same `.ptp` files. Give each app the same folder (PROJECT > LOAD). Do not edit one song
in both at the same time.

## Send a build

```sh
git push origin origin/preview:mobile-test
```

## The signing key

The repository secrets `TEST_KEYSTORE_B64` and `TEST_KEYSTORE_PASSWORD` hold it. It signs test builds
only. With a new key, each phone must remove the app and install it again.
