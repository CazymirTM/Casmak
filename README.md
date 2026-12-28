![Casmak](menu/assets/header.png)

# Casmak

An in-game menu for GTA VI story mode on a jailbroken PS5, by CeZeY22.

Casmak is built on [OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) v0.6.0 (the full menu) by
James St-Pierre and its contributors. They made the features of the menu. Casmak adds:

- its own name, banner and blue and white theme
- a repair for when a frame generation tool takes the menu off the controller
- a smooth super run, and repairs of effects such as Ghost Rider that did not end
- the whole menu on your phone: a page in any browser, and an Android app with shortcuts for your home screen
- more in `loader.log`, to tell why a menu does not open

**[Download the latest release](https://github.com/CazymirTM/Casmak/releases/latest)**

## What it runs on

| | |
|---|---|
| Game IDs | `PPSA01547`, `PPSA38500`, `PPSA29660` |
| Game versions | `01.002.001` (not `PPSA29660`), `01.003.001` and `01.003.002` |
| Other versions | only when the game inside is one of these; the menu checks this first and changes nothing if it is not |
| Tested by us | firmware 14.42, a copy that calls itself `01.003.002`, with FGNG from Kacper's ViceTuner fork |

Story mode only, never online. Back up your save first. Some pages have adult content.

## Use

1. Start the game. Load a frame generation tool before it, if you use one.
2. Send the ELF to port 9021 of the console.
3. Enter story mode and press **R3 + D-pad Right**.

Do not run it together with OpenLeonidaMenu. Nothing is installed: closing the game removes the menu.

| Button | What it does |
|---|---|
| R3 + D-pad Right | Open or close the menu |
| D-pad | Move, or change a value |
| Cross / Circle | Choose / go back |
| Triangle | Put the row in Quick access, on a hotkey, on the quick wheel or at the top of its page |
| R3 + R1 + your button | Use a hotkey |
| R3 | Search |

## On your phone

1. In the menu on the TV, open *Settings Menu* and switch on *Allow external apps*. The console shows an address, such as
   `http://192.168.1.50:8114`.
2. Open that address in the browser of a phone, tablet or PC on the same network. It has every page of the menu, a search
   and a remote for the menu on the TV.

On Android, you can install `CasmakControl.apk` from the [latest release](https://github.com/CazymirTM/Casmak/releases/latest)
instead. It finds the console by itself and can put any action or switch on your home screen, from its *Shortcuts* tab.
Android asks you to allow the installation, as the app is not from the Play Store. It needs Android 8 or newer.

On an iPhone, the *Shortcuts* tab of the page tells how to do the same with Apple's Shortcuts app.

Everyone on your network can use the menu while this is on. There is no password, so switch it off on a network that you
share.

## Files

Settings and the log are in `/data/casmak/` on the console. If the menu does not load, open an issue with
`/data/casmak/loader.log`, your firmware and your game version. Copy the log before you send the menu again.

## Build

This needs clang, make, Python 3 and the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk) in
`/opt/ps5-payload-sdk`, or wherever `PS5_PAYLOAD_SDK` points.

```sh
make release   # build/release/CasmakMenu-<version>-<commit>.elf
make test
```

The Android app needs a JDK (17 or newer) and the Android SDK with `platforms;android-36` and `build-tools`:

```sh
python3 app/build.py --sdk <Android SDK> --jdk <JDK> --key <keystore> --out build/release/CasmakControl.apk
```

SDK v0.50 does not know firmware 14.40 and 14.42, and a menu built with it ends there without a message. Use a newer
SDK: the releases here have the startup code of its commit `ca939c8`.

How the code works is in [base/docs](base/docs).

## License

[MIT](LICENSE). The copyright notice of OpenLeonidaMenu has to stay in every copy.

Not affiliated with Rockstar Games or Take-Two Interactive. Grand Theft Auto is their trademark.
