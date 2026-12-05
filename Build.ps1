param(
    [Parameter(Mandatory)] [string] $Ndk,
    [Parameter(Mandatory)] [string] $FlamingoLibrary,
    [string] $Output = (Join-Path $PSScriptRoot 'OfflineCatalog.qmod')
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$llvm = Join-Path (Resolve-Path -LiteralPath $Ndk).Path 'toolchains/llvm/prebuilt/windows-x86_64/bin'
$flamingo = (Resolve-Path -LiteralPath $FlamingoLibrary).Path
$library = Join-Path $PSScriptRoot 'libOfflineCatalog.so'
& "$llvm/aarch64-linux-android32-clang++.cmd" -shared -std=c++20 -fPIC -fvisibility=hidden -fno-exceptions -fno-rtti -O2 -static-libstdc++ -Wall -Wextra -Werror '-Wl,--no-undefined' '-Wl,-soname,libOfflineCatalog.so' '-Wl,-z,max-page-size=16384' "$PSScriptRoot/main.cpp" $flamingo -llog -ldl -o $library
& "$llvm/llvm-strip.exe" --strip-unneeded $library

Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($Output, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($name in 'mod.json', 'libOfflineCatalog.so') {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive, (Join-Path $PSScriptRoot $name), $name
        ) | Out-Null
    }
} finally { $archive.Dispose() }
