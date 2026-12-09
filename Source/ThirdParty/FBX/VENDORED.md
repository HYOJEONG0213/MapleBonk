# Autodesk FBX SDK

- Version: 2020.3.11, Windows VS2022 x64
- Source: Autodesk FBX SDK 2020.3.11 installer
  (https://aps.autodesk.com/developer/overview/fbx-sdk)
- License: original Autodesk License.rtf retained here

The repository keeps only the SDK headers. The Autodesk license allows
shipping a built application with `libfbxsdk.dll`, but not redistributing the
SDK itself, so `lib/` is ignored by git.

`SlnGenerator.bat` fills in `lib/x64/{debug,release}/libfbxsdk.{lib,dll}`:

1. If the files are already here, nothing happens.
2. Otherwise it copies them from `FBX_SDK_ROOT`, or from
   `C:\Program Files\Autodesk\FBX\FBX SDK\2020.3.11`.
3. If the SDK is not installed, it offers to download Autodesk's official
   installer, checks its Autodesk signature, and runs it. You accept the
   license in the installer yourself.

The editor uses Debug files for Debug and Release files for Release/Shipping.
Runtime/Game do not link this SDK. Static libraries and samples are not used.

Builds that ship `libfbxsdk.dll` must show the Autodesk FBX copyright notice
required by section 1.1.5 of License.rtf (About box or documentation).
