# ProtaRPC

Shows what you are playing on your Wii U on Discord, without a PC in between. Works for games **and homebrew**.

| What is running | What Discord shows |
| --- | --- |
| Game known by Nintendo | Name, publisher and icon from Nintendo's server |
| `.wuhb` from the SD card | Name, author and icon from the `.wuhb` |
| `.rpx` from the SD card | The file name |
| Installed homebrew | Name, author and icon stored on the console |
| Miiverse, Nintendo eShop, Mii Maker, Wii U Chat, System Settings and most other system apps | Name, icon and what you do there |
| Wii U Menu and the remaining system apps | Wii U Menu |
| Wii and GameCube games on the Wii U Menu | Name and icon, until you are back in the Wii U Menu or turn the console off |
| Homebrew apps and the Wii Menu in Wii mode on a Wii U | Name and icon, until you turn the console off |
| Games that the Wii Menu starts in Wii mode on a Wii U, such as Virtual Console | Name and icon, until you turn the console off |
| Discs and games started with RiftWii, USB Loader GX or WiiFlow, on a Wii or in Wii mode | Name and icon, if you also use [Protag](https://tag.protarium.online) with the same Discord account |

- [`wiiu/`](wiiu/README.md): the Aroma plugin
- [`web/`](web/README.md): the website and server

## Using it

1. Download `ProtaRPC.wps` from the [latest release](https://github.com/Protarium-Network/ProtaRPC/releases/latest). Copy it to `sd:/wiiu/environments/aroma/plugins` and restart the console. Later versions install themselves, unless you turn that off in the plugin menu.
2. Sign in with Discord on https://rpc.protarium.online, or on the website of your own server.
3. On the Wii U, open the plugin menu (L + D-Pad down + Minus), go to **ProtaRPC > Account** and press A on **Link this console**.
4. Enter the symbols you see on the website.

Remove other plugins that send your Wii U status to Discord, otherwise both of them do it.

A plugin works with one server only, because the address is built in. To use your own server, set up [`web/`](web/README.md) and
build [`wiiu/`](wiiu/README.md) for its address.

## License

[MIT](LICENSE), except `wiiu/alive` and the files in `wiiu/src` that say so: those are [GPL-2.0-or-later](wiiu/alive/LICENSE), and so is the built plugin.
