# Updating this fork

"Check for updates" on the reader installs the latest release of
`zackbart/kaft-crosspoint`, never the original Kaft's. With no release published,
the check fails and changes nothing.

To move to a new Kaft version, or ship a change of our own:

1. Merge `upstream/theme` into a branch off `theme`. Keep our URL in
   `src/network/OtaUpdater.cpp`.
2. Set `[kaft] version` in `platformio.ini` higher than the version on the reader.
   The updater ignores equal or lower numbers, and a `-dev` build counts as its
   base version.
3. Start the desktop preview with a copy of a card that already has settings and
   books. Check that both survive.
4. Merge into `theme`, then build in a fresh worktree of that commit. It must have
   no `platformio.local.ini` and no `lib/EpdFont/builtinFonts/reading.local/`,
   because releases are public:
   `KAFT_RELEASE=1 pio run -e x4pro`
5. Confirm the private server address is not in `.pio/build/x4pro/firmware.bin`.
6. Copy that file to `kaft-<version>-x4pro.bin` and write the license notices with
   `python3 scripts/build_release_license.py --env x4pro --output LICENSE-x4pro`.
7. Publish both with `gh release create <version> --repo zackbart/kaft-crosspoint`.
   The tag has no `v` and matches the version exactly.

Keep old releases. A bad download or a file for another device is rejected before
the switch, but nothing switches back from a version that installs and then
crashes. Recover over USB by flashing the last good release (see
[Install](../README.md#install)). Books and settings stay on the memory card.

## Personal saved articles build

In the ignored `platformio.local.ini`, add these to the same `[kaft]`
`home_flags` line as `-DKAFT_HOME_SERVER`:

`-DKAFT_READER_CATALOG_ID=2 -DWOLFSSL_SHA512 -DWOLFSSL_SHA384`

Use the number at the end of the Saved articles catalog path on your own
CrossPoint Sync account. Set the server to its HTTPS origin without a trailing
slash.
Keep the login on the device. Use the regular board build without
`KAFT_RELEASE`. Keep this image private and separate from public releases.

These builds do not read GitHub releases. Settings > System > Check for
updates asks the home server instead, over a verified connection with the same
login as the articles, and offers any build with a higher version or a higher
number after `-dev.` (the commit count). To publish one, commit (new files too),
build, and run this from the fleet repository:

`services/reader/publish-firmware /path/to/kaft-crosspoint/.pio/build/<board>/firmware.bin`

It refuses builds with changes to tracked files and builds that are not newer
than the published one. If a build does not start, recover it over USB.
