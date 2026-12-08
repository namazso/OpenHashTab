# Copyright 2019-2025 namazso <admin@namazso.eu>
# This file is part of OpenHashTab.
#
# OpenHashTab is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# OpenHashTab is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.

#Requires -Version 7.4

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true

function Add-Signature {
    param ([string[]] $Path)

    if ($Env:AUTHENTICODE_SIGN) {
        foreach ($File in Resolve-Path $Path) {
            & $Env:AUTHENTICODE_SIGN $File.Path
        }
    }
}

$Platforms = "x86", "x64", "ARM64"

Push-Location $PSScriptRoot
try {
    foreach ($Platform in $Platforms) {
        cmake --preset $Platform
        cmake --build --preset $Platform
        Add-Signature "build\$Platform\bin\*.dll", "build\$Platform\bin\*.exe"
    }

    foreach ($Platform in $Platforms) {
        foreach ($Scope in "User", "Machine") {
            $Msi = "build\installer\OpenHashTab_${Scope}_$Platform.msi"
            wix build Setup\Package.wxs `
                -arch $Platform `
                -ext WixToolset.UI.wixext `
                -ext WixToolset.Util.wixext `
                -d "InstallerScope=per$Scope" `
                -d "BuildDirectory=build\$Platform\bin" `
                -d "BuildDirectory32=build\x86\bin" `
                -o $Msi
            wix msi validate -sice ICE61 $Msi
            Add-Signature $Msi
        }
    }
} finally {
    Pop-Location
}
