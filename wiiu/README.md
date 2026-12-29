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

The icon of a `.wuhb` or an installed title that Nintendo does not know is uploaded once each time the app starts, to `/api/homebrew/icon`.
