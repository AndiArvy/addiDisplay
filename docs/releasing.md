# Preparing a GitHub release

The [current combined preview](releases/v0.7.6-preview.3.md) distributes all three applications. The [combined 0.7.6 Preview 2](releases/v0.7.6-preview.2.md) used one tag, **v0.7.6-preview.2**, for the Windows ZIP, Ubuntu archive, Android APK and shared checksum file. The previous releases were withdrawn. Their notes retain the component versions and test coverage. For future packages, verify that the root LICENSE and third-party notices are included, with the GPL text in LICENSES on Windows and Android and in COPYING on Linux.

## Publish a combined preview

1. Verify the final Windows ZIP payload against its manifest and compare its APK byte for byte with the standalone download. Check the APK signer against the previous preview. Extract the Linux archive, run the host and check that its bundled installation guide names the same archive and dependencies as the tagged guide.
2. Generate `SHA256SUMS.txt` from the three final downloads. Match their names against the README download links and the release notes. Keep generated packages under `out/release/`.
3. Push the reviewed documentation and tag. Create a draft prerelease at that tag, attach all four files and use the matching file from `docs/releases/` as the release body. Verify the draft asset names, sizes and hashes before publishing. Confirm the public release is marked as a prerelease and the downloads match their checksums.

## Publish a Linux-only prerelease

The Linux host has its own tag and archive. Run the Linux build and tests on Ubuntu 22.04 x86-64 and prepare the archive with the matching tag. [Linux 0.7.6 preview 3](releases/v0.7.6-linux-preview.3.md) · [Linux build and tests](linux-usb.md#build-on-ubuntu-2204)

```sh
bash tools/package-linux.sh v0.7.6-linux-preview.3 build/linux/linux/addiDisplay-linux
```

Confirm that the README download links, the filename under `docs/releases/`, and the release tag agree. Tag the tested commit on `main` and push the tag. The [Linux release workflow](../.github/workflows/linux-preview-release.yml) builds from that commit in an Ubuntu 22.04 container, tests the extracted binary and checksum, and publishes a prerelease after checking the uploaded assets. The archive and checksum are the only uploaded assets. GitHub supplies the tagged source archives.

## Publish the Windows and Android prerelease

Base releases on the `main` branch of [AndiArvy/addiDisplay](https://github.com/AndiArvy/addiDisplay). When releasing from a separate development history, commit the reviewed source snapshot as a descendant of the current GitHub `main` tip. Keep local briefs, unreviewed logs, caches, and signing key material outside that snapshot. Tag the same commit and push both refs without rewriting GitHub history.

Create a GitHub draft using the pushed tag and the matching notes in `docs/releases/`. Mark it as a prerelease. Attach the Windows ZIP, the standalone copy of its Android APK, and `SHA256SUMS.txt`. Check the uploaded asset digests before publishing. GitHub generates its source archives from the selected tag. [GitHub release documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository)

For an optional source ZIP, set `$sourceRef` to the release tag or the exact commit you plan to tag. Keep its checksum separate from the binary download checksums.

```powershell
$sourceRef = 'v0.7.6-preview'
$sourceCommit = git rev-parse --verify "$sourceRef^{commit}"
if ($LASTEXITCODE -ne 0) { throw 'Invalid source revision' }
$shortCommit = $sourceCommit.Substring(0, 7)
$releaseDir = "out/release/$shortCommit"
New-Item -ItemType Directory -Force $releaseDir | Out-Null
$archiveName = "addiDisplay-$shortCommit-source.zip"
$sourceZip = Join-Path $releaseDir $archiveName
git archive --format=zip --prefix="addiDisplay-$shortCommit/" --output=$sourceZip $sourceCommit
if ($LASTEXITCODE -ne 0) { throw 'Source archive failed' }
$hash = (Get-FileHash -LiteralPath $sourceZip -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $archiveName" | Set-Content -Encoding ASCII (Join-Path $releaseDir 'SHA256SUMS.txt')
```

## Local development build

Follow the prerequisites in the [README](../README.md#build-from-source). `tools/build-apps.ps1` produces a Windows x64 ZIP containing the development drivers, the win-x64 controller and native host, and the debug-signed Android APK. The Windows controller uses the .NET 8 Desktop Runtime. `manifest.json` lists the versions and SHA-256 digest of each packaged file.

For preview binaries, build from the same tree as the public tag. Pass the exact revision to `tools/build-apps.ps1 -SourceRevision <commit>` to record it in the Windows assembly and bundle manifest. Use `-DestinationDirectory` and `-ArchivePath` to build a separate candidate when a local controller is running.

Before uploading, verify the Windows app with `addiDisplay.exe --self-test`, all ZIP payload hashes against `manifest.json`, all three driver catalogs, and the Android APK signature. The standalone APK must match the APK inside the ZIP. Generate `SHA256SUMS.txt` from those two final files. The [README installation steps](../README.md#download-and-install) cover both downloads.

## Public Windows and Android downloads

Before distributing binaries for general installation, prepare Windows driver packages signed for the intended deployment and update the installer to consume them. The development installer trusts a local development certificate, and kernel signing policy can block the HID driver. Sign the Android release APK with a publisher-controlled key and keep that key for updates. Verify both signed builds on a clean Windows/Android setup, then generate and publish the final checksums. [Windows driver signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) · [Android signing](https://developer.android.com/studio/publish/app-signing)

Review HEVC patent coverage for the intended binary distribution. The app uses NVENC and Android MediaCodec for HEVC. The project and dependency copyright licenses do not settle codec patent coverage. [HEVC Advance FAQ](https://accessadvance.com/faq/#:~:text=We%20make%20software%20that%20is%20free)
