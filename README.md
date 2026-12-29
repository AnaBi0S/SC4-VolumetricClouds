# SC4 Volumetric Clouds

Real volumetric clouds for SimCity 4 Deluxe, instead of the flat cloud sprites of the game.

![Clouds over a city](docs/city.jpg)

- Clouds have volume, light and shade, and hang **in the world**: they stay in place when you turn, tilt or scroll the camera.
- Seven kinds, from cumulus to cirrus, each at its own height. The sky changes by itself, or stays as you choose.
- Wind carries them across the city, gusts bend and tear them.
- They cast shadows, follow the game's light by day and night, and fade under the mouse cursor and when you zoom in.
- If you like, whole clouds also appear on the region map after saving a city (off by default).
- Buildings cover them correctly, and the interface is always on top.
- A menu inside the game, in English or Russian. Changes show at once.

![The seven kinds of clouds on the test stand](docs/kinds.jpg)

![The menu, drawn from its layout; the game uses its own fonts](docs/menu.png)

![Whole clouds on the region map](docs/region.jpg)

**Tested on one PC so far** (RTX 3060 Ti, Windows 11, 2560x1440), in play sessions of several hours. There the clouds take about
2 to 3 ms of graphics card time per frame at medium quality. At high quality it was 4 to 5 ms most of the time and up to 11 ms.
If the game gets slower, choose low quality in the menu. Other graphics cards still need testing: reports are welcome.

## Requirements

- SimCity 4 Deluxe, version **1.1.641** (Steam, GOG). With any other version the mod does nothing.
- [SCD3D11](https://github.com/caspervg/scd3d11) 0.5.0 or newer.

The clouds work with the usual camera of the game and with a freely turned and tilted one.

## Installation

Download the zip from [Releases](https://github.com/AnaBi0S/SC4-VolumetricClouds/releases), close the game and put both files into the `Plugins` folder in the game's own folder, not into a subfolder:

- `SC4VolumetricClouds.dll`
- `SC4VolumetricClouds.dat` (the menu; without it the clouds still work)

To remove the mod, delete them and `SC4VolumetricClouds.ini`. Saved cities are not touched.

## Settings

Click the cloud button at the top right of the city view. Point at a setting to read what it does. The settings are kept in `SC4VolumetricClouds.ini` beside the DLL,
which the mod makes at the first start. Every value there has a description, and the file can be edited while the game runs.

On screens higher than 1024 pixels the game itself leaves out a part of the ground or water in the region map picture of large cities. That is an old bug of the game, not of the clouds; the
[Region Thumbnail Fix](https://github.com/memo33/sc4-thumbnail-fix-dll) by memo repairs it and works together with this mod.

If something is wrong, look into `Logs/SC4VolumetricClouds.log` in the game's folder. Please attach it to a bug report.

## Building

Needs Windows, Visual Studio 2022 with the C++ desktop tools, and Python 3 in `PATH`.

```
git clone https://github.com/AnaBi0S/SC4-VolumetricClouds
cd SC4-VolumetricClouds
git submodule update --init
src\build.cmd
tests\run.cmd
python tests\check_menu.py
```

The files appear in `build`.

The compiled shader is in the repository. After a change of `shaders/SC4VolumetricClouds.hlsl` run `tools\bake\build.cmd`,
then `src\build.cmd`.

| Folder | What is in it |
|---|---|
| `src` | the plugin: renderer, wind and sky, settings, menu |
| `shaders` | the clouds themselves |
| `tools/bake` | compiles the shader into a header |
| `tools/stand` | draws the clouds outside the game, for pictures and timings |
| `tools/menu` | makes the `.dat` with the windows of the menu |
| `tests` | tests that run without the game |

## Licence

[LGPL-2.1-or-later](LICENSE). Other people's parts are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
Made with the help of Claude Code.
