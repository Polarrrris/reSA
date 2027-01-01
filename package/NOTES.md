New since v1.0-test1, both reported by ZLau92 and only to be seen above 30 pictures per second:

- The front wheel on the driver's side no longer wobbles while steering ([#2](https://github.com/Polarrrris/reSA/issues/2))
- The arrows over people and cars follow them smoothly, and bob smoothly ([#3](https://github.com/Polarrrris/reSA/issues/3))

GTA: San Andreas for Windows, Linux and the Steam Deck, ready to play. You need your own copy of the game: the image (`.iso` or `.chd`) of your American PlayStation 2 disc (SLUS-20946, version 3.00), or the files of the PC version 1.0, not the Definitive Edition. No game data is included.

1. Unpack the `windows` or the `linux` package.
2. **PlayStation 2:** copy the image into the folder `reSA`. **PC:** copy all files of the installed game into a folder `game` in there.
3. Start `play.exe` (Windows) or `play.sh` (Linux). With a disc, the first start makes the game's files from the image and needs 5.5 GB; then you can delete the image.

Needs a 64-bit PC with a Vulkan 1.3 driver, and Windows 10 or 11, or Linux with glibc 2.38 or newer (Ubuntu 24.04, Debian 13, SteamOS 3.7, or newer ones). To update, unpack the new version over the old one: game files, saves and settings stay.

For the R36S and other handhelds with PortMaster, see [reSA-PortMaster](https://github.com/Polarrrris/reSA-PortMaster).

Built from the source of this tag with `package/build.sh`.
