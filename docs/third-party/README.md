# Wi-Fi pairing dependencies

- **QRCoder 1.8.1**, Windows QR generation, MIT: [upstream](https://github.com/Shane32/QRCoder), [license](QRCoder-LICENSE.txt).
- **ZXing Android Embedded 4.3.0**, Android camera scanner, Apache 2.0: [upstream](https://github.com/journeyapps/zxing-android-embedded), [license](ZXing-Embedded-LICENSE.txt).
- **ZXing Core 3.4.1**, barcode decoding used by the embedded scanner, Apache 2.0: [upstream](https://github.com/zxing/zxing), [license and attribution](ZXing-Core-LICENSE.txt).
- **AndroidX Core 1.15.0**, compatible receiver registration across Android versions, Apache 2.0: [upstream](https://developer.android.com/jetpack/androidx/releases/core#1.15.0). The Apache 2.0 terms are included with the scanner notices above.

These are unmodified library dependencies. Their transitive AndroidX artifacts retain their packaged notices. No third-party library is used for TLS; both platforms use their operating system/runtime TLS implementation.
