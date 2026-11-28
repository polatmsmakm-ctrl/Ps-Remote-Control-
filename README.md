# PS Remote Control

Play your PS5 (or PS4) on your Windows PC. Sign in with your PlayStation Network account, link your
console once with the PIN it shows, then press **Play**.

> Not made by, affiliated with or endorsed by Sony Interactive Entertainment. PlayStation, PS4 and
> PS5 are trademarks of their owner.

![Your consoles](docs/home.png)

| Sign in | Link with the PIN | Settings |
|---|---|---|
| ![Sign in](docs/welcome.png) | ![Link](docs/link.png) | ![Settings](docs/settings.png) |

## Download

Get **PSRemoteControl-Windows.zip** from the
[latest release](https://github.com/polatmsmakm-ctrl/Ps-Remote-Control-/releases/tag/latest), unzip it
anywhere and run `PSRemoteControl.exe`. Nothing is installed.

The app is not signed, so Windows may say *"Windows protected your PC"* the first time. Click
**More info**, then **Run anyway**.

## First time

**On the console**
1. Settings > System > Remote Play > turn on **Enable Remote Play**.
2. To wake it from the PC: Settings > System > Power Saving > Features Available in Rest Mode >
   turn on **Stay Connected to the Internet** and **Enable Turning On PS5 from Network**.

**In the app**
1. **Sign in with PlayStation Network.** Sony's own sign-in page opens in your browser. Use the
   account that is signed in on the console. Your password goes only to Sony.
2. When you have signed in, the browser shows a blank page whose address starts with
   `remoteplay.dl.playstation.net/remoteplay/redirect`. Copy that address (Ctrl+L, then Ctrl+C).
   The app notices it on the clipboard and finishes on its own. You can also paste it into the box.
3. Your console appears under **Your consoles** (the PC and the console must be on the same
   network). Press **Link with PIN**.
4. On the console: Settings > System > Remote Play > **Link Device**. Type the 8 digits it shows.
5. Press **Play**. If the console is asleep, the button says **Wake up and play**.

The app keeps only your account ID (a number Sony uses to tell accounts apart), never your password
or a login token.

## Quality

Settings > **Stream quality**:

| Choice | When |
|---|---|
| **1080p - 60 fps** (default) | Cable or fast Wi-Fi, 5 GHz |
| **720p - 60 fps** | Weaker Wi-Fi, or if the picture stutters |

**Bitrate:** Automatic streams 1080p at 25 Mbit/s. On a cable or strong 5 GHz Wi-Fi you can raise it to 30-40; if the picture stutters, lower it.

H.265 (on by default for PS5) gives a better picture for the same amount of data. The graphics card
decodes the video when it can; the processor takes over when it cannot.

## Controls

Any controller Windows knows works: DualSense (touchpad, motion, adaptive triggers and rumble
included), DualShock 4, Xbox and others. Plug it in with a cable or pair it over Bluetooth.

**Menu during a stream:** `Esc`, or hold **Create + Options** for a second. **F11:** fullscreen.

No controller? The keyboard works:

| Console | Key | Console | Key |
|---|---|---|---|
| Left stick | W A S D | Cross | K or Space |
| Right stick | Arrow keys | Circle | L |
| D-pad | T F G H | Square | J |
| L1 / R1 | Q / E | Triangle | I |
| L2 / R2 | 1 / 3 | Options | Enter |
| L3 / R3 | X / C | Create | Backspace |
| Touchpad click | Tab | PS button | Home or P |

## When something goes wrong

- **Console not listed:** check that both are on the same router. Find the console's address under
  Settings > Network > Connection Status and type it into **Add by address**.
- **Linking fails:** the PIN changes every few minutes, so use the one on screen now. The account you
  signed in with must be the one signed in on the console.
- **Error messages** have a **Details** section with the last lines of the log. The full log is
  `log.txt` in the folder opened from Settings > About (`%APPDATA%\PSRemoteControl\PS Remote Control\`).

## Playing away from home

Discovery works only on the home network. Over a VPN to your home network (for example Tailscale or
your router's own VPN), type the console's home address into **Add by address**. Playing over the
internet without a VPN (Sony's relay) is not built in yet.

## Building it yourself

On Windows with [MSYS2](https://www.msys2.org) (UCRT64 shell):

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,ffmpeg,SDL2,opus,openssl,json-c,miniupnpc,libevent,protobuf,python,python-protobuf} git zip
git clone --recurse-submodules https://github.com/polatmsmakm-ctrl/Ps-Remote-Control-.git
cd Ps-Remote-Control-
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target nightlink
./build/PSRemoteControl.exe
```

On Linux the same works with the distribution's `-dev` packages (SDL2, FFmpeg, Opus, OpenSSL,
json-c, miniupnpc, libevent, protobuf). Every push builds the Windows zip on GitHub
(`.github/workflows/build-windows.yml`) and puts it on the `latest` release.

`PSRemoteControl --selftest` runs the checks that need no console.
`PSRemoteControl --demo home --shot home.bmp` renders a screen with made-up consoles
(`welcome`, `signin`, `home`, `link`, `settings`, `menu`).

## How it is put together

| File | What it does |
|---|---|
| `src/brand.h` | The name and tagline: rebrand here |
| `src/theme.*` | Colours, fonts, the drawn logo, buttons |
| `src/app.*` | The screens and the flow between them |
| `src/psn_login.*` | PSN sign-in: Sony's page in the browser, then the account ID |
| `src/consoles.*` | Finding consoles, linking with the PIN, waking them |
| `src/stream.*` | A session: video (GPU or CPU), audio, input to the console |
| `src/input.*` | Controllers and keyboard, rumble, triggers, light bar |
| `src/config.*` | Settings and linked consoles (`config.json`) |

The Remote Play protocol itself (the encrypted connection to the console) is the library from
[chiaki-ng](https://github.com/streetpea/chiaki-ng), included as a submodule in `third_party/`.

## Licence

AGPL-3.0, the same as chiaki-ng's library, which this app is built on (see `LICENSE`). If you give
the app to anyone, give them the source too. This repository being public covers that.
