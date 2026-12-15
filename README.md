# BSOffline

BSOffline is a Scotland2 mod for Beat Saber `1.45.3_30054`. It gives each optional remote catalog request 250 ms to complete. Unity still handles retries, TLS validation, and cached content. A retry or redirect can extend the total wait.

The mod checks the exact IL2CPP build ID before loading its hook. It applies the timeout to the catalog JSON and hash requests.

The startup health and safety screen dismisses automatically using the game's built-in dismissal path with a zero-second timer.

The startup age-category request uses the game's existing timeout fallback immediately if the request is pending. This applies even when the headset is connected to Wi-Fi without internet access. Other `TimeSpan.FromSeconds` callers keep their original durations.

## Install

Import `OfflineCatalog.qmod` into QuestPatcher or ModsBeforeFriday on an existing Scotland2 installation of Beat Saber `1.45.3_30054`. The QMOD declares Flamingo as a dependency. To disable the mod, uninstall it from the mod manager or remove `libOfflineCatalog.so` from `Modloader/early_mods` before the next launch.

## Build on Windows

Use PowerShell 7, Android NDK `28.2.13676358`, and the ARM64 `libflamingo.so` from the Flamingo 1.2.1 QMOD.

~~~powershell
.\Build.ps1 -Ndk 'C:\path\to\Android\Sdk\ndk\28.2.13676358' `
    -FlamingoLibrary 'C:\path\to\libflamingo.so'
~~~

The script writes `OfflineCatalog.qmod` next to the source. Use `-Output` to build to another path. [Flamingo 1.2.1 release](https://github.com/QuestPackageManager/Flamingo/releases/tag/v1.2.1)

## Third-party code

`capi.h` comes from Flamingo 1.2.1. See [Flamingo-LICENSE.txt](Flamingo-LICENSE.txt) for its license.
