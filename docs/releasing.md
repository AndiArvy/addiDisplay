# Preparing a GitHub release

The initial source prerelease is **v0.7.3**. Windows is 0.7.3 and its compatible Android app is 0.7.2. The release body is in [v0.7.3.md](releases/v0.7.3.md).

## Publish the source prerelease

Create an empty GitHub repository for addiDisplay. In PowerShell, replace `OWNER` with the GitHub user or organization that owns it, then push `main` and the release tag.

```powershell
git remote add origin https://github.com/OWNER/addiDisplay.git
git push -u origin main
git push origin v0.7.3
```

In the repository, open **Releases > Draft a new release**, select `v0.7.3`, use **addiDisplay v0.7.3** as the title, and mark it as a prerelease. Paste the [release notes](releases/v0.7.3.md) into the description. GitHub generates the source archives from the tag. You can also attach the local source ZIP and `SHA256SUMS.txt` from `out/release/v0.7.3`. [GitHub release documentation](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository)

To recreate the optional source asset with its checksum from the tagged commit:

```powershell
$releaseDir = 'out/release/v0.7.3'
New-Item -ItemType Directory -Force $releaseDir | Out-Null
$sourceZip = Join-Path $releaseDir 'addiDisplay-v0.7.3-source.zip'
git archive --format=zip --prefix=addiDisplay-0.7.3/ --output=$sourceZip v0.7.3
if ($LASTEXITCODE -ne 0) { throw 'Source archive failed' }
$hash = (Get-FileHash -LiteralPath $sourceZip -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  addiDisplay-v0.7.3-source.zip" | Set-Content -Encoding ASCII (Join-Path $releaseDir 'SHA256SUMS.txt')
```

## Local development build

Follow the prerequisites in the [README](../README.md#build-from-source). `tools/build-apps.ps1` produces a Windows x64 ZIP containing the development drivers, the win-x64 controller and native host, and the debug-signed Android APK. The Windows controller uses the .NET 8 Desktop Runtime. `manifest.json` lists the versions and SHA-256 digest of each packaged file.

## Public Windows and Android downloads

Keep the source prerelease focused on source files while release signing is pending. Before publishing binaries for general installation, prepare Windows driver packages signed for the intended deployment and update the installer to consume them. The development installer trusts a local development certificate, and kernel signing policy can block the HID driver. Sign the Android release APK with a publisher-controlled key and keep that key for updates. Verify both signed builds on a clean Windows/Android setup, then generate and publish the final checksums. [Windows driver signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) · [Android signing](https://developer.android.com/studio/publish/app-signing)

Review HEVC patent coverage for the intended binary distribution. The app uses NVENC and Android MediaCodec for HEVC. The project and dependency copyright licenses do not settle codec patent coverage. [HEVC Advance FAQ](https://accessadvance.com/faq/#:~:text=We%20make%20software%20that%20is%20free)
