# OpenHashTab

[![License](https://img.shields.io/github/license/namazso/OpenHashTab)](COPYING) [![Downloads](https://img.shields.io/github/downloads/namazso/OpenHashTab/total)](https://github.com/namazso/OpenHashTab/releases/latest) [![GitHub Version](https://img.shields.io/github/v/release/namazso/OpenHashTab)](https://github.com/namazso/OpenHashTab/releases/latest) [![Chocolatey Version](https://img.shields.io/chocolatey/v/openhashtab)](https://chocolatey.org/packages/openhashtab/) ![Commits since release](https://img.shields.io/github/commits-since/namazso/OpenHashTab/latest/master)

## About

OpenHashTab is a shell extension for conveniently calculating and checking file hashes from file properties.

## Features

* Support for 51 algorithms, see **Algorithms**
* High performance hash calculation
* Native Windows looks
* High DPI screen support
* Long path support
* Check hashes against VirusTotal with a button
* Hash checking against a checksum file, see **Checksum files** for what is supported
* Hash export to file or clipboard (Supported: \*sum output, corz .hash, SFV)
* Optional context menu option for faster access
* File associations and standalone mode

## System requirements

* Windows 7 or later (x86 / x64 / ARM64)

## Usage

Most of the actions should be obvious. Some not-so-obvious features are listed here:

* You can select multiple files or folders, all files will be hashed, directories traversed
* Junctions and symbolic links are not followed when a folder is traversed, only when they are selected themselves
* Double click hash to copy it
* Double click name or algorithm to copy the line in checksum file format
* Right click for popup menu: copy hash, copy filename, copy line, copy all
* The summary button next to the status text shows how many files matched, mismatched, had nothing to check against or failed
* Columns sort lexicographically, except the hash column which sorts by match type
* Selecting the tab on a checksum file will interpret it as such and hash the files listed in it.
* If a hashed file has a checksum file with same filename plus one of the recognized checksum file extensions and the option for it is enabled, the file hash is checked against it.
* A file that several hashes are listed for matches if, for every algorithm they are of, one of them is right. The hashes that match are marked even when the file as a whole does not.

### Advanced features

#### Override Windows language selection

Add a string value named `LanguageOverride` to `HKEY_CURRENT_USER\SOFTWARE\OpenHashTab` (create if it does not exist) with your preferred [language name](https://learn.microsoft.com/en-us/windows/win32/intl/language-names), for example `en-US`

#### Disable VirusTotal button for all users on a machine

Add a `DWORD` named `ForceDisableVT` to `HKEY_LOCAL_MACHINE\SOFTWARE\OpenHashTab` (create if it does not exist) with a nonzero value

## Checksum files

Checksum files are automatically recognized. These are understood:

* The output of `md5sum`, `sha256sum` and the tools that write the same, like `b2sum`, `b3sum`, `xxhsum`, `rhash`, `md5deep` and 7-Zip, also with escaped names
* The tagged lines of the BSD tools `md5`, `sha256` and so on, of `md5sum --tag` and of `openssl dgst`
* SFV, and other lists with the name before the hash, like those `rhash` writes for several algorithms
* corz .hash
* Files with nothing but the hash in them
* The output of `Get-FileHash`, as a list (`Format-List`), as CSV (`Export-Csv`), or as the table that PowerShell prints by default. In the table, a path that does not fit is cut off or, with `-Wrap`, broken into lines. The hash of such a path is only checked if the checksum file is next to its file.
* The output of `certutil -hashfile`, `7z h`, `gpg --print-md`, `hashdeep` and `fciv`
* ed2k and magnet links
* Lines of `Name: value` as the checksum dialog of 7-Zip and HashMyFiles have them, and tables or CSV files that name their columns in a header

Hashes may be hex, base64 or base32. The file may be UTF-8, UTF-16, or in the code page of the system, and it may be signed in clear text with PGP or with signify.

Untagged hashes use the algorithm from the file extension (such as `.sha256`) if the length matches; otherwise they match any algorithm of that length.

In a file that has the extension of a checksum file, lines that are not understood are skipped. Any other file is only taken for a checksum file if all of it is one. A file of more than 32 MB is not taken for a checksum file.

## Algorithms

* CRC32, CRC64 (xz), cksum (POSIX)
* Adler-32, Fletcher (32 and 64 bit)
* xxHash (XXH32, XXH64)
* xxHash3 (64 and 128 bit variants)
* MD2, MD4, MD5
* RipeMD160
* BLAKE2 (BLAKE2b, BLAKE2s, BLAKE2bp, BLAKE2sp)
* SHA-0, SHA-1
* SHA-2 (SHA-224, SHA-256, SHA-384, SHA-512)
* SHA-3 (SHA3-224, SHA3-256, SHA3-384, SHA3-512)
* BLAKE3 (256 bit, 512 bit)
* KangarooTwelve (264 bit, 256 bit, 512 bit)
* Streebog (GOST R 34.11-12) (256 bit, 512 bit)
* SM3
* Tiger
* Whirlpool
* Snefru (128 bit, 256 bit)
* HAVAL (128 bit with 3 passes, 256 bit with 3 and 5 passes)
* Skein (256 bit, 512 bit, 1024 bit)
* MDC-2
* eD2k (both variants)
* BitTorrent v2 (pieces root)
* QuickXorHash (OneDrive)

## Download

[Latest release](https://github.com/namazso/OpenHashTab/releases/latest)

[Latest development build](https://nightly.link/namazso/OpenHashTab/workflows/ci/master/installers.zip)

[Development builds](https://github.com/namazso/OpenHashTab/actions?query=branch%3Amaster)

## Screenshot

![Screenshot](https://github.com/user-attachments/assets/59389358-9ef1-4ae6-a117-0f5e5a30e089) ![Algorithms](https://github.com/user-attachments/assets/d4d9cfc2-38c5-4046-ba5d-37b2834d786f)

## Building

Requirements:

* Visual Studio 2022 or later with the MSVC build tools for x86, x64 and ARM64, and the Windows SDK
* LLVM 23, CMake 3.31 or later, Ninja and NASM on `PATH`
* For the installers: PowerShell 7.4 or later and WiX Toolset 7 with its UI and Util extensions.

The [CI workflow](.github/workflows/ci.yml) has the exact versions and the commands that install them.

Each architecture has a CMake preset (`x86`, `x64`, `ARM64`). They work from any shell, a developer command prompt is not needed:

    cmake --preset x64
    cmake --build --preset x64

[build_all.ps1](build_all.ps1) builds all three architectures and packages them into the installers in `build\installer`.

## Relationship to HashTab

HashTab was a similar purpose proprietary software. While this software has been inspired by it, I was never a user of HashTab and this software contains no code or resources related to it.

## License

All original code in this repo is licensed under the following license, unless explicitly stated otherwise in the file:

    Copyright 2019-2025 namazso <admin@namazso.eu>
    OpenHashTab - File hashing shell extension

    OpenHashTab is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    OpenHashTab is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.

This software also contains or uses code from various other sources, for a complete list see [InstallerLicense.rtf](Setup/InstallerLicense.rtf)
