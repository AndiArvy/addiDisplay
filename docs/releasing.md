# Preparing a GitHub release

The [developer and support preview](releases/developer-links-preview.md) adds GitHub profile and Sponsors links in both apps. Its source tag is **v0.7.4-preview.2**. It pairs Windows 0.7.4 with Android 0.7.3. The [blue UI preview notes](releases/blue-ui-preview.md) cover the earlier `v0.7.4-preview.1` release.

## Publish the source prerelease

Base releases on the `main` branch of [AndiArvy/addiDisplay](https://github.com/AndiArvy/addiDisplay). The GitHub repository starts from a reviewed source snapshot. When working in a separate development repository, export the reviewed files and commit them in a checkout of the GitHub repository before creating a release tag.

In GitHub, open **Releases > Draft a new release**, select the tag for the reviewed public commit, paste the release notes, and mark it as a prerelease. GitHub generates the source archives from the selected tag. An optional source ZIP and checksum should come from that same commit. [GitHub release documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository)

From a Git checkout, set `$sourceRef` to the release tag or the exact commit you plan to tag. This example archives the developer and support preview.

```powershell
$sourceRef = 'v0.7.4-preview.2'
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

The GitHub prerelease also offers a prepared bundle and standalone APK for test systems. The [README installation steps](../README.md#download-and-install) cover both downloads. Verify the ZIP manifest, APK signature, and Windows self-test before attaching preview binaries.

## Public Windows and Android downloads

Before distributing binaries for general installation, prepare Windows driver packages signed for the intended deployment and update the installer to consume them. The development installer trusts a local development certificate, and kernel signing policy can block the HID driver. Sign the Android release APK with a publisher-controlled key and keep that key for updates. Verify both signed builds on a clean Windows/Android setup, then generate and publish the final checksums. [Windows driver signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) · [Android signing](https://developer.android.com/studio/publish/app-signing)

Review HEVC patent coverage for the intended binary distribution. The app uses NVENC and Android MediaCodec for HEVC. The project and dependency copyright licenses do not settle codec patent coverage. [HEVC Advance FAQ](https://accessadvance.com/faq/#:~:text=We%20make%20software%20that%20is%20free)
