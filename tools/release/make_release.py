"""Packs build/SC4VolumetricClouds-<version>.zip for the players. Build and test first."""
import pathlib, re, zipfile
R = pathlib.Path(__file__).resolve().parents[2]
version = re.search(r'SC4VC_VERSION "([\w.]+)"', (R / "src/Version.h").read_text()).group(1)
README = f"""SC4 Volumetric Clouds {version}
Real volumetric clouds for SimCity 4 Deluxe.

NEEDS
  SimCity 4 Deluxe 1.1.641 (the digital version, Steam or GOG)
  SCD3D11 0.5.0 or newer: https://github.com/caspervg/scd3d11/releases

INSTALL
  1. Close the game.
  2. Copy SC4VolumetricClouds.dll and SC4VolumetricClouds.dat into the Plugins folder
     inside the game's own folder. Not into a subfolder.
  3. Start the game and open a city. The cloud button at the top right opens the settings.

REMOVE
  Delete both files and SC4VolumetricClouds.ini. Saved cities are not touched.

SLOW?
  Choose low quality in the menu.

PROBLEMS
  Please attach Logs\\SC4VolumetricClouds.log from the game's folder.
  https://github.com/AnaBi0S/SC4-VolumetricClouds/issues

SOURCE CODE AND LICENCE
  LGPL-2.1-or-later, see LICENSE.txt and THIRD_PARTY.txt.
  https://github.com/AnaBi0S/SC4-VolumetricClouds
"""
crlf = lambda s: s.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")
out = R / "build" / f"SC4VolumetricClouds-{version}.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for n in ("SC4VolumetricClouds.dll", "SC4VolumetricClouds.dat"): z.write(R / "build" / n, n)
    z.writestr("README.txt", crlf(README))
    z.writestr("LICENSE.txt", crlf((R / "LICENSE").read_text("utf-8")))
    z.writestr("THIRD_PARTY.txt", crlf((R / "THIRD_PARTY.md").read_text("utf-8")))
print(out.name, out.stat().st_size)
