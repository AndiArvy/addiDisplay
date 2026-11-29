# Preparing a GitHub release

The reviewed snapshot tagged **v0.7.3** has [its original release notes](releases/v0.7.3.md). The default branch adds the blue themes and Android settings changes, with separate [blue UI preview notes](releases/blue-ui-preview.md). Both snapshots identify their apps as Windows 0.7.3 and Android 0.7.2.

## Publish the source prerelease

A push of `main` includes its Git history. Some older snapshots contain local machine paths and private network addresses from testing. For a repository containing only the current source snapshot, start a new Git history from the reviewed source archive.

Create an empty GitHub repository for addiDisplay. To publish the existing history, replace `OWNER` with the GitHub user or organization that owns the repository and run these commands in PowerShell.

```powershell
git remote add origin https://github.com/OWNER/addiDisplay.git
git push -u origin main
```

In the repository, open **Releases > Draft a new release** and choose the snapshot to publish.

- **Blue UI source preview.** Create a new tag targeting the reviewed commit on `main` and use the [blue UI preview notes](releases/blue-ui-preview.md).
- **v0.7.3 source snapshot.** Push the existing tag with `git push origin v0.7.3`, select that tag in GitHub, and use the [v0.7.3 release notes](releases/v0.7.3.md).

Mark the release as a prerelease. GitHub generates the source archives from the selected tag. You can attach an additional source ZIP and checksum if they were made from the same commit. [GitHub release documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository)

To create the optional source asset and its checksum, set `$sourceRef` to the release tag or the exact commit you plan to tag. The example archives the existing `v0.7.3` snapshot.

```powershell
$sourceRef = 'v0.7.3'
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

## Public Windows and Android downloads

Keep the source prerelease focused on source files while release signing is pending. Before publishing binaries for general installation, prepare Windows driver packages signed for the intended deployment and update the installer to consume them. The development installer trusts a local development certificate, and kernel signing policy can block the HID driver. Sign the Android release APK with a publisher-controlled key and keep that key for updates. Verify both signed builds on a clean Windows/Android setup, then generate and publish the final checksums. [Windows driver signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) · [Android signing](https://developer.android.com/studio/publish/app-signing)

Review HEVC patent coverage for the intended binary distribution. The app uses NVENC and Android MediaCodec for HEVC. The project and dependency copyright licenses do not settle codec patent coverage. [HEVC Advance FAQ](https://accessadvance.com/faq/#:~:text=We%20make%20software%20that%20is%20free)
