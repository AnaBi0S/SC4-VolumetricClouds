"""Checks build/SC4VolumetricClouds.dat against Menu.cpp and, if they are there, against the game's own window scripts.
Those are not part of this repository. To have them, copy SimCity_1.dat to work/SimCity_1.copy.dat and run
python tools/scripts/dbpf.py work/SimCity_1.copy.dat work/ui 0 96a006b0"""
import pathlib, re, sys
R = pathlib.Path(__file__).resolve().parents[1]; sys.path.insert(0, str(R / "tools/scripts")); import dbpf
bad = 0
def check(ok, what):
    global bad; print("ok  " if ok else "FAIL", what); bad += not ok
def parse(s): return [(l, dict(re.findall(r'(\w+)=("[^"]*"|\([^)]*\)|\{[^}]*\}|[^\s>]+)', l))) for l in s.splitlines() if "<LEGACY" in l]
game = {}
for p in (R / "work/ui").glob("*.bin"):
    for _, a in parse(p.read_text("latin1")):
        for k, v in a.items(): game.setdefault((a["clsid"], k), set()).add(v)
files = {(t, g, i): d for t, g, i, d in dbpf.read(R / "build/SC4VolumetricClouds.dat", lambda *a: True)}
stock = R / "work/SimCity_1.copy.dat"; compare = stock.exists() and bool(game)
if not compare: print("skip the game's own windows are not here, only the layout and the ids are checked")
images = {(g, i) for t, g, i, d in (dbpf.read(stock, lambda t, g, i: t == 0x856DDBAC and g in (0x46A006B0, 0x1ABE787D)) if compare else ())} | {(g, i) for t, g, i in files if t == 0x856DDBAC}
ids = {k: int(v, 16) for k, v in re.findall(r"k(\w+) = (0x\w+)", (R / "src/generated/MenuIds.h").read_text())}
seen = {}
FREE = {"area", "id", "caption", "image", "minmaxvalue", "gutters", "tiptext", "fillcolor"}
for (t, g, i), d in files.items():
    if t: continue
    s = d.decode("ascii"); rows = parse(s)
    check(s.count("<CHILDREN>") == s.count("</CHILDREN>") == 1, f"{i:08x}: {len(rows)} elements, children closed")
    for l, a in rows:
        for k, v in a.items() if compare else ():
            if (a["clsid"], k) not in game: check(False, f"the game never uses {k} with {a['clsid']}")
            elif k not in FREE and v not in game[a["clsid"], k]: check(False, f"the game never uses {k}={v} with {a['clsid']}")
        if compare and "image" in a: x = tuple(int(v, 16) for v in a["image"][1:-1].split(",")); check(x in images, f"picture {a['image']}") if x not in images else None
        n = int(a["id"], 16); check(n not in seen, f"id {n:08x} twice") if n in seen else None
        seen[n] = tuple(map(int, a["area"][1:-1].split(",")))
    W, H = seen[i][2:] ; inner = [(int(a["id"], 16), seen[int(a["id"], 16)]) for _, a in rows[1:]]
    check(all(0 <= l < r <= W and 0 <= t < b <= H for _, (l, t, r, b) in inner), "everything lies inside the window")
    over = [(f"{a:08x}", f"{b:08x}") for n, (a, p) in enumerate(inner) for b, q in inner[:n] if p[0] < q[2] and q[0] < p[2] and p[1] < q[3] and q[1] < p[3]]
    check(not over, f"nothing overlaps {over}")
code = (R / "src/Menu.cpp").read_text("utf-8")
for name, extra in re.findall(r"\{k(\w+)(?: \+ (\d))?, \"", code): check(ids[name] + int(extra or 0) in seen, f"{name}+{extra or 0} exists") if ids[name] + int(extra or 0) not in seen else None
for name, n in dict(SkyRadio=8, SkyLabel=8, OftenSlider=7, OftenValue=7, Slider=10, SliderValue=10, SliderLabel=10, QualityRadio=3, QualityLabel=3, EnabledCheck=1, MeltCheck=1, RegionCheck=1, RegionLabel=1, MenuButton=1, Close=1, CloseX=1, Defaults=1).items():
    check(all(ids[name] + k in seen for k in range(n)), f"{name} x{n}")
helps = re.findall(r'\{k(\w+)(?: \+ (\d))?, k(\w+)(?: \+ (\d))?, "([^"]*)", "([^"]*)"\}', code)
box = {n: (seen[ids[a] + int(i or 0)], seen[ids[b] + int(j or 0)]) for n, (a, i, b, j, _, _) in enumerate(helps)}
box = {n: (p[0], min(p[1], q[1]), q[2], max(p[3], q[3])) for n, (p, q) in box.items()}
check(len(helps) == 24 and all(l < r and t < b for l, t, r, b in box.values()), f"{len(helps)} descriptions")
check(all(any(l <= (seen[ids[n] + k][0] + seen[ids[n] + k][2]) / 2 < r and t <= (seen[ids[n] + k][1] + seen[ids[n] + k][3]) / 2 < b for l, t, r, b in box.values())
      for n, c in dict(SkyRadio=8, SkyLabel=8, OftenSlider=7, OftenValue=7, Slider=10, SliderValue=10, SliderLabel=10, QualityRadio=3, QualityLabel=3, EnabledCheck=1, MeltCheck=1, RegionCheck=1).items() for k in range(c)), "every setting has a description")
check(max(len(t) for h in helps for t in h[4:]) <= 80, "descriptions fit into the line")
check(all(ids[n] in seen for n in ("Version", "Author", "Help")), "version, author and the line for descriptions")
print("all passed" if not bad else f"{bad} FAILED"); sys.exit(bad != 0)
