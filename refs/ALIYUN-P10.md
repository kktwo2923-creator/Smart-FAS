# Android ARM64 Release build (2026-12-18)

Use Windows PowerShell from the source root: `./tools/rebuild-ndk.ps1 -Sdk C:/Android/sdk -Jdk C:/jdk17 -Output C:/build/new-p10`. NDK 27.2.12479018, build-tools 35.0.0, platform android-36, JDK 17. Android target API 30. The NDK ships a Windows Python interpreter. Existing CMake + musl instructions are an alternative build, not the toolchain used here.

Build A/B: identical stripped AArch64 binary and D8 output from two separate extractions of the 108-file input. DEX was compiled from source, not reused. The server used QEMU ARM64 offline with no disks or network for the native test matrix (26 test binaries + production --help, twice, normal and UB traps for tests) and six CLI cases. No daemon control, real games, root installation, or OTA. Logs are separate. The pre-build COMPLETION.md was not a source input for compilation and is omitted by tools/package.py.
