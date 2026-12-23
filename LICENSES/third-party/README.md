# Third-party notices

The Windows bundle includes this document and the linked notices under `LICENSES/third-party`. On Android, open **Settings > About > Software licenses** to read the bundled license texts.

## Windows

- **QRCoder 1.8.1** generates pairing QR codes under the MIT License. [Upstream](https://github.com/Shane32/QRCoder) · [License](QRCoder-LICENSE.txt)
- QRCoder also resolves [System.Drawing.Common 6.0.0](https://www.nuget.org/packages/System.Drawing.Common/6.0.0) and [Microsoft.Win32.SystemEvents 6.0.0](https://www.nuget.org/packages/Microsoft.Win32.SystemEvents/6.0.0). Both declare the [MIT license](https://github.com/dotnet/runtime/blob/v6.0.0/LICENSE.TXT). The Windows host uses the separately installed .NET Desktop Runtime.
- **NVIDIA NVENC API header** from `nv-codec-headers` n13.0.19.0 is downloaded by the build and supplies the native encoder's API declarations. [Pinned header](https://github.com/FFmpeg/nv-codec-headers/blob/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h) · [License](NVIDIA-NVENC-LICENSE.txt)

## Linux

The [Linux notices](linux.md) cover dependencies used in local builds and the licenses and source for earlier Linux releases.

## Android

- **ZXing Android Embedded 4.3.0** supplies the camera scanner under Apache 2.0. [Upstream](https://github.com/journeyapps/zxing-android-embedded) · [License](ZXing-Embedded-LICENSE.txt)
- **ZXing Core 3.4.1** decodes QR codes. Copyright ZXing authors. [Upstream](https://github.com/zxing/zxing) · [License and attribution](ZXing-Core-LICENSE.txt)
- **AndroidX Core 1.15.0** and the transitive AndroidX Annotation, Arch Core, Collection, Concurrent Futures, Interpolator, Lifecycle, ProfileInstaller, Startup, Tracing, and VersionedParcelable libraries are provided by the Android Open Source Project under Apache 2.0. [AndroidX](https://developer.android.com/jetpack/androidx) · [Apache 2.0 text](ZXing-Embedded-LICENSE.txt)
- **Kotlin standard library 2.1.20**, **JetBrains Annotations 13.0**, and **kotlinx.coroutines 1.6.4** are provided under Apache 2.0. [Kotlin](https://github.com/JetBrains/kotlin/tree/v2.1.20/license) · [JetBrains Annotations](https://github.com/JetBrains/java-annotations) · [Coroutines](https://github.com/Kotlin/kotlinx.coroutines/tree/1.6.4) · [Apache 2.0 text](ZXing-Embedded-LICENSE.txt)
- **Guava ListenableFuture 1.0** is pulled in by AndroidX Concurrent Futures under Apache 2.0. [Guava](https://github.com/google/guava) · [Apache 2.0 text](ZXing-Embedded-LICENSE.txt)

The root LICENSE covers original addiDisplay material. Each third-party component retains its own license.
