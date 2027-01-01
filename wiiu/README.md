# ProtaRPC plugin

Aroma plugin that tells a ProtaRPC server which game or homebrew is running.

## Building

You need devkitPPC and [wut](https://github.com/devkitPro/wut), plus these libraries:

- [WiiUPluginSystem](https://github.com/wiiu-env/WiiUPluginSystem)
- [libcurlwrapper](https://github.com/wiiu-env/libcurlwrapper), with the headers of curl 8.7.1
- [libnotifications](https://github.com/wiiu-env/libnotifications)
- [librpxloader](https://github.com/wiiu-env/librpxloader)
- [libwuhbutils](https://github.com/wiiu-env/libwuhbutils)
- [libmocha](https://github.com/wiiu-env/libmocha)

```
make SERVER_URL=https://rpc.protarium.online
```

Use the address of your own server if you host one. `SERVER_URL` has to be exactly the `SITE_URL` of the server. Run `make clean` before building for another address.
Add `DEBUG=1` for logging. The path of this folder must not contain spaces.

## What it sends

Every 30 seconds, while an app is open and the console is linked:

- for a game: its title ID, to `/api/updatePresence`;
- for homebrew: three lines with name, author and icon hash, to `/api/homebrew/presence`.

For Wii and GameCube games both requests also have the header `X-ProtaRPC-Mode: wii`. The console restarts in Wii mode, where no plugin
runs, so the server keeps the status until it hears from the console again, for at most 3 hours.

## System apps

Miiverse, the Friend List, the eShop, the browser and Download Management run in a process of their own, on top of the Wii U Menu or a
game, and no plugin code can send from there. The app below them sends the title ID of what is in front instead, every 30 seconds.

- `OSSendAppSwitchRequest` tells which process comes to the front. Notifications is a part of the HOME Menu, and is recognised by the
  package that the HOME Menu loads for it.
- In the background only core 2 goes on, so the thread that sends is created on that core.

## Updates

15 seconds after the Wii U Menu opens, once per start of the console, the plugin asks GitHub for the latest release. A newer one is
downloaded, and is used from the next start of the console.

- It is a release with a tag such as `v1.8.0`, equal to `PLUGIN_VERSION`, and a file with the name `ProtaRPC.wps`. A pre-release is not installed.
- The size and the SHA-256 that GitHub gives have to match. The plugin is only replaced once the new file is complete on the SD card.
- Only the plugin of the environment that is running is replaced. Without exactly one `ProtaRPC*.wps` in its folder nothing happens.
- A plugin for another server does not update itself, unless you build it with `make UPDATE_REPO=owner/name`.
- It can be turned off in the plugin's menu, which can also check at once.

## Signs of life from Wii games

`alive/alive.c` runs inside the Wii system software while a Wii game from the Wii U Menu is played, and tells the server every 30 seconds
that the console is still on. When that stops, the server ends the status after 1.5 to 2 minutes. The plugin sends the ID it uses in the header
`X-ProtaRPC-Alive`.

- The plugin puts it into a copy of the boot file on the RAM disk. Nothing on the console's storage changes, and it is gone after a restart.
- Files or a system version it does not know are left alone. The status then stays for at most 3 hours, as before.
- `alive/reload.c` does the same for Wii mode, for games that RiftWii or a USB loader starts. Every program there starts another IOS, so each
  one gives the code to the next. Nintendont in Wii mode is left alone.
- In Wii mode it also tells which homebrew app runs, by its folder in `apps` or its title ID, or that it is the Wii Menu. Games are
  recognised by the start of their interrupt code in memory. Of those that the Wii Menu starts the game ID is sent too.
- IOS 9 to 22, which old Virtual Console games use, have all their modules in one image, so the code is put in there. IOS 9 looks
  for the network settings in a place where a Wii U does not have them. It gets a copy of them in memory.
- Every request has the ID in `X-ProtaRPC-Alive`: nothing announces that Wii mode is about to start.
- It works together with [ProMote](https://github.com/yossariano/fakemote-wiiupro), which this method comes from.
- It also works in GameCube games: Nintendont keeps the network of the Wii system software running.
- The game can only use plain http, so this goes through a Protag server: `make PROTAG_HOST=...`, `tag.protarium.online` by default.
- It can be turned off in the plugin's menu.

`src/alive_bin.h` is made by `alive/build.sh`, which needs devkitARM and Python 3. To find out what goes wrong on a console, run it with
`LOG=1` and build the plugin with `ALIVE_LOG=1`: the plugin then writes what the last Wii game reported to `sd:/wiiu/protarpc-wii.txt`.

The icon of a `.wuhb` or an installed title that Nintendo does not know is uploaded once each time the app starts, to `/api/homebrew/icon`.
