"""Makes build/SC4VolumetricClouds.dat (windows of the menu and the button's picture) and src/generated/MenuIds.h.
The windows use pictures and fonts that every SimCity 4 has. Texts are set by the DLL."""
import math, pathlib, struct, sys, zlib
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "scripts"))
import dbpf

GROUP, BUTTON_WINDOW, MENU_WINDOW, ICON = 0x5D1C0A40, 0x5D1C0A41, 0x5D1C0A42, 0x5D1C0A43
KINDS = ["Cumulus", "Stratocumulus", "Altocumulus", "Cirrus", "Stratus", "Altostratus", "Cirrocumulus"]
SLIDERS = ["Clouds", "Wind", "Gusts", "Shape change", "Density", "Raggedness", "Softness", "Sunlight", "Sky light", "Shadow"]
ID = dict(Title=0x5D1C1000, CloseX=0x5D1C1001, Close=0x5D1C1002, Defaults=0x5D1C1003, SkyHeader=0x5D1C1010, OftenHeader=0x5D1C1011,
          QualityHeader=0x5D1C1012, SkyRadio=0x5D1C1100, SkyLabel=0x5D1C1180, OftenSlider=0x5D1C1200, OftenValue=0x5D1C1280,
          Slider=0x5D1C1300, SliderValue=0x5D1C1380, SliderLabel=0x5D1C1400, QualityRadio=0x5D1C1500, QualityLabel=0x5D1C1580,
          EnabledCheck=0x5D1C1600, EnabledLabel=0x5D1C1601, MeltCheck=0x5D1C1602, MeltLabel=0x5D1C1603, RegionCheck=0x5D1C1604, RegionLabel=0x5D1C1605,
          Version=0x5D1C1020, Author=0x5D1C1021, Help=0x5D1C1022, MenuButton=0x5D1C1700)

def flags(pbuff="no", alpha="no", focus="yes", ignore="no", move="yes"):
    return (f"winflag_visible=yes winflag_enabled=yes winflag_moveable={move} winflag_sizeable=no winflag_sortable=no winflag_pbuff={pbuff} "
            f"winflag_pbufftrans=yes winflag_pbufferase=yes winflag_pbuffvid=no winflag_alphablend={alpha} winflag_acceptfocus={focus} "
            f"winflag_mousetrans=no winflag_ignoremouse={ignore}")
def area(x, y, w, h): return f"area=({x},{y},{x + w},{y + h})"
def window(ident, x, y, w, h, image, fill, move):
    pic = f"image={image} blttype=edge" if image else "blttype=normal"
    return (f"<LEGACY clsid=GZWinGen iid=IGZWinGen id=0x{ident:08x} {area(x, y, w, h)} fillcolor=(0,0,0) {flags(alpha='yes', move=move)} {pic} userdata=0 "
            f"moveable={move} sizeable=no defaultkeys=no closevisible=no gobackvisible=no minmaxvisible=no closedisabled=no gobackdisabled=no "
            f"minmaxdisabled=no titlebar=no fill={fill} outline=no paint=yes sidebar=no gutters=(64,64) >")
def text(ident, x, y, w, h, caption, font="GenBodyMedium", align="leftcenter"):
    return (f'   <LEGACY clsid=GZWinText iid=IGZWinText id=0x{ident:08x} {area(x, y, w, h)} fillcolor=(0,0,0) caption="{caption}" {flags(ignore="yes")} '
            f"font={font} align={align} notify=no wrapped=no opaque=no forecolor=(63,73,103) bkgcolor=(63,73,103) gutters=(2,0) textoffsets=(0,0) >")
def button(ident, x, y, w, h, image, style="standard", caption="", tips="no", snd="{ca47efd9,4a5c31d7}"):
    show = "yes" if caption else "no"
    return (f'   <LEGACY clsid=GZWinBtn iid=IGZWinBtn id=0x{ident:08x} {area(x, y, w, h)} fillcolor=(204,204,204) caption="{caption}" {flags(pbuff="yes" if style != "standard" else "no", alpha="yes" if style == "standard" else "no")} '
            f"image={image} font=GenButton colorfontnormal=(63,73,103) colorfontdisabled=(102,102,102) colorfonthilited=(63,73,103) colorfontnormalbkg=(0,0,0) "
            f"colorfontdisabledbkg=(0,0,0) colorfonthilitedbkg=(0,0,0) toggle=off triggerondown=off showcaption={show} fill=yes autosize=no wrapcaption=no "
            f'shiftcaption={show} tips={tips} tipsdelay=no tipstimeout=no style={style} gutters=(0,0,0,0) tiptext="" tipoffsets=(0,0) tipflag=0x01000000 align=center btnclicksnd={snd} >')
def slider(ident, x, y, w):
    return (f"   <LEGACY clsid=GZWinSlider iid=IGZWinSlider id=0x{ident:08x} {area(x, y, w, 18)} fillcolor=(0,0,0) {flags(alpha='yes')} "
            f"minmaxvalue=(0,100) direction=horizontal image={{46a006b0,46a006a7}} initvalue=0 >")

W, H = 720, 448
RADIO, CHECK, CLOSE, PUSH = "{1abe787d,14416246}", "{1abe787d,14416245}", "{46a006b0,144161f9}", "{46a006b0,144161eb}"
def menu():
    out = ["# SC4 Volumetric Clouds: menu", window(ID["MenuButton"] and MENU_WINDOW, 0, 0, W, H, "{46a006b0,144161ee}", "yes", "yes"), "<CHILDREN>",
           text(ID["Title"], 16, 8, 500, 24, "Volumetric Clouds", "GenHeader"), text(ID["Version"], W - 140, 8, 100, 22, "v", "GenBodyLight", "rightcenter"), button(ID["CloseX"], W - 34, 9, 22, 20, CLOSE)]
    out += [text(ID["SkyHeader"], 20, 44, 160, 22, "Sky", "GenHeader"), text(ID["OftenHeader"], 186, 44, 160, 22, "How often", "GenHeader")]
    for i, name in enumerate(["Changes by itself"] + KINDS):
        y = 70 + i * 24
        out += [button(ID["SkyRadio"] + i, 20, y + 3, 16, 16, RADIO, "radiocheck"), text(ID["SkyLabel"] + i, 40, y, 142, 22, name)]
        if i: out += [slider(ID["OftenSlider"] + i - 1, 186, y + 2, 116), text(ID["OftenValue"] + i - 1, 306, y, 40, 22, "1", align="rightcenter")]
    out += [text(ID["QualityHeader"], 20, 268, 76, 22, "Quality")]
    for i, name in enumerate(["Low", "Medium", "High"]):
        x = 98 + i * 84
        out += [button(ID["QualityRadio"] + i, x, 271, 16, 16, RADIO, "radiocheck"), text(ID["QualityLabel"] + i, x + 18, 268, 64, 22, name)]
    out += [button(ID["MeltCheck"], 20, 297, 16, 16, CHECK, "radiocheck"), text(ID["MeltLabel"], 40, 294, 306, 22, "Fade under the cursor"),
            button(ID["RegionCheck"], 20, 321, 16, 16, CHECK, "radiocheck"), text(ID["RegionLabel"], 40, 318, 306, 22, "Clouds on the region map"),
            button(ID["EnabledCheck"], 20, 345, 16, 16, CHECK, "radiocheck"), text(ID["EnabledLabel"], 40, 342, 306, 22, "Clouds of this mod")]
    for i, name in enumerate(SLIDERS):
        y = 46 + i * 29
        out += [text(ID["SliderLabel"] + i, 372, y, 146, 22, name), slider(ID["Slider"] + i, 522, y + 2, 130), text(ID["SliderValue"] + i, 656, y, 44, 22, "1", align="rightcenter")]
    # What the control under the cursor does
    out += [text(ID["Help"], 20, 374, W - 40, 22, "", "GenBodyLight"), text(ID["Author"], 16, H - 33, 180, 22, "by AnaBi0S", "GenBodyLight")]
    out += [button(ID["Defaults"], W // 2 - 160, H - 37, 150, 30, PUSH, caption="Defaults"), button(ID["Close"], W // 2 + 10, H - 37, 150, 30, PUSH, caption="Close"), "</CHILDREN>", ""]
    return "\r\n".join(out)

BW, BH = 48, 44
def button_window():
    return "\r\n".join(["# SC4 Volumetric Clouds: button", window(BUTTON_WINDOW, 0, 0, BW, BH, None, "no", "no"), "<CHILDREN>",
        button(ID["MenuButton"], 0, 0, BW, BH, f"{{{GROUP:08x},{ICON:08x}}}", tips="yes"), "</CHILDREN>", ""])

def icon():
    """Four states side by side, as the game has them: disabled, normal, pressed, under the cursor"""
    s, rows = 4, []
    puffs = [(15.5, 24.5, 6.0), (22.5, 19.5, 7.5), (30.5, 22.0, 6.5), (34.5, 26.0, 4.8)]
    def cloud(x, y): return any((x - a) ** 2 + (y - b) ** 2 < r * r for a, b, r in puffs) and y < 29.5 or (15.5 <= x <= 34.5 and 24 <= y < 30.5) or any((x - a) ** 2 + (y - 25.7) ** 2 < 23 for a in (15.5, 34.5))
    def tab(x, y, m):       # hangs from the edge of the screen
        r = 9.0; x0, x1, y1 = m, BW - m, BH - 4 - m
        if not (x0 <= x <= x1 and y <= y1): return False
        cx, cy = min(max(x, x0 + r), x1 - r), min(y, y1 - r)
        return (x - cx) ** 2 + (y - cy) ** 2 <= r * r or y < y1 - r
    for py in range(BH):
        row = bytearray([0])
        for state in range(4):
            shift = 1.0 if state == 2 else 0.0
            for px in range(BW):
                acc = [0.0] * 4
                for k in range(s * s):
                    x, y = px + (k % s + .5) / s, py + (k // s + .5) / s
                    if tab(x, y, 2):
                        if not tab(x, y, 3.6): c = (232, 240, 244) if state == 3 else (150, 165, 180)
                        elif cloud(x - shift, y - shift):
                            t = min(max((y - shift - 13) / 18, 0), 1); c = tuple(int(a + (b - a) * t) for a, b in zip((255, 255, 255), (178, 192, 212)))
                        else:
                            t = y / BH; c = tuple(int(a + (b - a) * t) for a, b in zip((62, 84, 132), (96, 128, 176)))
                            if state == 3: c = tuple(min(255, v + 26) for v in c)
                            if state == 2: c = tuple(int(v * .8) for v in c)
                        if state == 0: g = sum(c) // 3; c = (g, g, g)
                        a = 1.0
                    elif tab(x - 1.5, y - 2, 2): c, a = (0, 0, 0), 0.35
                    else: c, a = (0, 0, 0), 0.0
                    for n in range(3): acc[n] += c[n] * a
                    acc[3] += a
                row += bytes([int(acc[n] / acc[3] + .5) if acc[3] else 0 for n in range(3)] + [int(acc[3] / (s * s) * 255 + .5)])
        rows.append(bytes(row))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", BW * 4, BH, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")

if __name__ == "__main__":
    scripts = {MENU_WINDOW: menu(), BUTTON_WINDOW: button_window()}
    png = icon()
    (ROOT / "build").mkdir(exist_ok=True)
    dbpf.write(ROOT / "build" / "SC4VolumetricClouds.dat", [(0, GROUP, i, s.encode("ascii")) for i, s in scripts.items()] + [(0x856DDBAC, GROUP, ICON, png)])
    lines = ["// Made by tools/menu/make_menu.py. Do not edit.", "#pragma once", "#include <cstdint>", "", "namespace MenuIds {"]
    lines += [f"	constexpr uint32_t k{n} = 0x{v:08X};" for n, v in [("Group", GROUP), ("ButtonWindow", BUTTON_WINDOW), ("MenuWindow", MENU_WINDOW)] + list(ID.items())]
    (ROOT / "src" / "generated" / "MenuIds.h").write_text("\n".join(lines + ["}", ""]), encoding="ascii", newline="\n")
    work = ROOT / "work" / "menu"; work.mkdir(parents=True, exist_ok=True)
    (work / "icon.png").write_bytes(png); (work / "menu.txt").write_text(scripts[MENU_WINDOW], newline="")
    print("menu made")
