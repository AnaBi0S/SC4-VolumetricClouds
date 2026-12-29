// Volumetric clouds for SimCity 4, drawn before the game's interface. World units are SC4 metres, Y is up.
//
// tools/bake compiles this into src/generated/Shader.h, so the DLL needs no shader compiler.
// The passes, their textures and samplers are listed in tools/bake/bake.cpp. src/Renderer.cpp runs them.

#define MAX_CLOUDS 16

// The DLL sets these by name. The defaults are the ones of the settings.
cbuffer Constants : register(b0)
{
    float fDensity = 1.0;
    float fErosion = 0.70;
    float fSoftness = 0.45;
    float fChangeSpeed = 1.0;
    float fSunPower = 1.0;
    float fAmbient = 1.0;
    float fShadowStrength = 0.35;
    int iSteps = 48;
    int iDebug = 0;             // 1 = grid on the ground (100 m, city edge red), 2 = coverage, 3 = shadow
    int bActive = 0;            // in a city

    // A point of the view is origin + right * u + down * v + forward * depth, all of them 0..1.
    float3 fOrigin;
    float3 fRight;
    float3 fDown;
    float3 fForward;
    float3 fSun;
    float3 fLight;
    float4 fGust;               // xy = how far the tops are blown ahead, metres; z = strength
    float2 fRoll;               // way of the billows through the clouds, metres
    float2 fStreak;             // way of streaks and rows, length 1
    float4 fCity;               // size x, size z, number of clouds, seconds
    float4 fClouds[MAX_CLOUDS]; // x, flat base, z, presence
    float4 fShapes[MAX_CLOUDS]; // shape, size, place in the noise, opacity
    float2 fLowTexel;           // of the textures of half the size
};

//-----------------------------------------------------------------------------
// Constants and resources
//-----------------------------------------------------------------------------

#define NOISE_SIZE 128
#define NOISE_SLAB 4                    // slices baked per run
#define NOISE_RUNS (NOISE_SIZE / NOISE_SLAB)
#define SHEET_CELLS 8                   // shapes along each side of the sheet
#define SHEET_ROWS 20                   // 8 of cumulus, then 2 for every other kind
#define SHAPE_METRES 1230.0             // width of one shape's square at size 1
#define COVER_MARGIN 1100.0             // metres kept around the city
#define THICKNESS 330.0                 // tallest cloud, metres

SamplerState sLinearClamp;
SamplerState sPointClamp;
SamplerState sLinearWrap;

Texture2D<float4> tScene;               // the picture so far
Texture2D<float> tDepth;                // of the game, linear

// x = number of runs, so that baking is spread over the first runs and done once
Texture2D<float> tState;
Texture2D<float> tStatePrev;

// r = billowy shape, g = fine detail, b and a = slow swirl for wisps
Texture3D<float4> tNoise;
RWTexture3D<unorm float4> uNoise;

// Cloud shapes seen from above. r = body (0 at the edge, 1 in the core), g = top height
Texture2D<float2> tSheet;

// The city from above, drawn anew every frame.
// Cover: x = body, y = top as a share of THICKNESS, z = opacity, w = smoothness
// Place: xz = origin of the cloud's own noise, y = flat base, w = scale of the noise
Texture2D<float4> tCover;
Texture2D<float4> tPlace;

// Half resolution
// rgb = light scattered to the camera, a = what remains of the scene behind
Texture2D<float4> tCloud;
// r = light reaching the ground, g = where the ray was cut, 0..1 of the layer
Texture2D<float2> tAux;

// One triangle over the whole target
void VS_Screen(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2(id == 2 ? 2.0 : 0.0, id == 1 ? 2.0 : 0.0);
    position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

//-----------------------------------------------------------------------------
// Kinds of clouds, in the order of CloudKinds.h
//-----------------------------------------------------------------------------

// x = density, y = height of the tallest top as a share of THICKNESS,
// z = smoothness (0 = billows and shreds, 1 = plain veil), w = scale of the noise, 0 = as large as the cloud
static const float4 kKinds[7] = {
    float4(1.00, 1.00, 0.00, 0.00),     // cumulus
    float4(1.00, 0.32, 0.25, 0.80),     // stratocumulus
    float4(0.90, 0.22, 0.42, 0.40),     // altocumulus
    float4(1.00, 0.17, 0.66, 0.60),     // cirrus
    float4(0.62, 0.24, 0.50, 1.10),     // stratus
    float4(0.42, 0.16, 0.72, 1.50),     // altostratus
    float4(1.10, 0.13, 0.66, 0.30)      // cirrocumulus
};

// How far a gust draws them out. Fine even patterns would look like rubber.
static const float kElastic[7] = { 1.0, 0.30, 0.0, 0.0, 0.30, 0.30, 0.0 };

int KindOf(float shape)             { return max(int(shape) / SHEET_CELLS - 6, 0) / 2; }

//-----------------------------------------------------------------------------
// Noise
//-----------------------------------------------------------------------------

float3 Hash33(int3 p)
{
    uint3 v = uint3(p) * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return float3(v & 0xFFFFu) / 65535.0;
}

int3 WrapCell(int3 cell, int period)
{
    return (cell % period + period) % period;
}

// 1 at a feature point, 0 far from it: round bumps
float WorleyTiled(float3 p, int period)
{
    p *= period;
    int3 cell = int3(floor(p));
    float3 f = p - floor(p);
    float best = 1.0;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                int3 o = int3(x, y, z);
                float3 d = float3(o) + Hash33(WrapCell(cell + o, period) + period * 7) - f;
                best = min(best, dot(d, d));
            }
    return 1.0 - sqrt(best);
}

float GradientTiled(float3 p, int period)
{
    p *= period;
    int3 cell = int3(floor(p));
    float3 f = p - floor(p);
    float3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float sum = 0.0;
    for (int z = 0; z <= 1; ++z)
        for (int y = 0; y <= 1; ++y)
            for (int x = 0; x <= 1; ++x)
            {
                int3 o = int3(x, y, z);
                float3 g = Hash33(WrapCell(cell + o, period) + period * 13) * 2.0 - 1.0;
                float3 w = lerp(1.0 - u, u, float3(o));
                sum += w.x * w.y * w.z * dot(g, f - float3(o));
            }
    return sum;
}

float Remap(float v, float a, float b)
{
    return saturate((v - a) / (b - a));
}

[numthreads(8, 8, NOISE_SLAB)]
void CS_Noise(uint3 id : SV_DispatchThreadID)
{
    int run = int(tState.Load(int3(0, 0, 0))) - 1;
    if (run >= NOISE_RUNS)
        return;
    int3 texel = int3(id.xy, id.z + run * NOISE_SLAB);
    float3 p = (float3(texel) + 0.5) / NOISE_SIZE;

    float worley = WorleyTiled(p, 4) * 0.60 + WorleyTiled(p, 8) * 0.28 + WorleyTiled(p, 16) * 0.12;
    float perlin = GradientTiled(p, 4) * 0.6 + GradientTiled(p, 8) * 0.3 + GradientTiled(p, 16) * 0.15;
    float shape = Remap(worley + perlin * 0.55, 0.12, 0.85);
    float detail = WorleyTiled(p, 8) * 0.55 + WorleyTiled(p, 16) * 0.30 + WorleyTiled(p, 32) * 0.15;
    float2 swirl = float2(GradientTiled(p, 6) + GradientTiled(p, 12) * 0.5,
                          GradientTiled(p.yzx, 6) + GradientTiled(p.zxy, 12) * 0.5) * 0.8 + 0.5;
    uNoise[texel] = float4(shape, Remap(detail, 0.1, 0.85), swirl);
}

//-----------------------------------------------------------------------------
// Shapes: every square of the first 8 rows holds one cumulus, a long ragged group of towers of very
// different size standing on a common flat base
//-----------------------------------------------------------------------------

// The flat kinds: a patch with ragged ends, filled with lumps, rows, streaks or nothing.
// Streaks and rows run along x here and are turned to the wind later.
float2 FlatShape(float2 plain, int kind)
{
    int3 key = int3(floor(plain), 5);
    float2 c = frac(plain) - 0.5;
    float3 at = float3(plain / SHEET_CELLS, 0.11 + 0.13 * kind);
    float3 random = Hash33(key);
    float wide = GradientTiled(at, 24), middle = GradientTiled(at.yxz, 48), small = GradientTiled(at, 104);

    // Outline: no two alike, never round
    float2 stretch = kind == 3 ? float2(1.0, 1.75) : kind >= 4 && kind <= 5 ? float2(1.0, 1.20) : float2(1.0, 1.35);
    float2 e = c * stretch * lerp(0.95, 1.15, random.x);
    float inside = 0.47 - length(e) + wide * 0.26 + middle * 0.13 + small * 0.05;
    float patch = smoothstep(0.0, kind >= 4 && kind <= 5 ? 0.40 : 0.20, inside);

    float body = patch, top = 1.0;
    if (kind == 1)
    {
        // Rolls and lumps that nearly touch
        float lump = WorleyTiled(at + float3(middle, wide, 0.0) * 0.010, 56);
        body = patch * (0.20 + 0.80 * smoothstep(0.22, 0.70, lump + wide * 0.35));
        top = 0.35 + 0.65 * saturate(lump * 1.25);
    }
    else if (kind == 2)
    {
        // Flocks of small puffs in rows
        float puff = WorleyTiled(at + float3(wide, middle, 0.0) * 0.012, 96);
        float rows = 0.5 + 0.5 * sin((c.y + wide * 0.10 + middle * 0.03) * 6.2831853 * 8.0);
        body = patch * smoothstep(0.34, 0.66, puff + rows * 0.16 + wide * 0.30);
        top = 0.35 + 0.65 * saturate(puff * 1.2);
    }
    else if (kind == 3)
    {
        // Combed threads, bent at one end
        float bent = c.y + (c.x + 0.5) * (c.x + 0.5) * lerp(-0.22, 0.22, random.y) + wide * 0.05;
        float3 comb = float3(plain.x / SHEET_CELLS, (floor(plain.y) + bent + 0.5) / SHEET_CELLS * 12.0, at.z);
        float thread = GradientTiled(comb, 10) * 0.9 + GradientTiled(comb, 24) * 0.75 + GradientTiled(comb, 52) * 0.45;
        float tuft = saturate(0.78 + middle * 1.1 + wide * 0.8);
        body = patch * smoothstep(-0.30, 0.42, thread) * tuft;
        top = 0.5 + 0.5 * body;
    }
    else if (kind == 6)
    {
        // Fine ripples across the wind
        float ripple = 0.5 + 0.5 * sin((c.x + wide * 0.09 + middle * 0.035) * 6.2831853 * 15.0);
        float grain = WorleyTiled(at, 128);
        body = patch * smoothstep(0.36, 0.84, ripple * 0.30 + grain * 0.85 + wide * 0.55 + middle * 0.25);
    }
    else
    {
        // Veils, a little thicker here and there
        body = patch * saturate(0.62 + wide * 0.9 + middle * 0.8 + small * 0.4);
        top = saturate(0.75 + wide * 0.5);
    }
    float2 border = 0.5 - abs(c);
    return float2(body * saturate(min(border.x, border.y) * 14.0), saturate(top));
}

void PS_Sheet(float4 vpos : SV_Position, float2 uv : TEXCOORD, out float2 sheet : SV_Target)
{
    if (tState.Load(int3(0, 0, 0)) > 1.5)
        discard;

    float2 plain = uv * float2(SHEET_CELLS, SHEET_ROWS);
    if (plain.y >= 8.0)
    {
        sheet = FlatShape(plain, int(plain.y - 6.0) / 2);
        return;
    }

    // Bend the plan so that no outline stays round
    uv = plain / SHEET_CELLS;
    float3 at = float3(uv, 0.37);
    float2 bend = float2(GradientTiled(at, 30), GradientTiled(at.yxz, 30)) * 0.16
                + float2(GradientTiled(at, 78), GradientTiled(at.yxz, 78)) * 0.09;
    int3 key = int3(floor(plain), 0);
    float2 p = (frac(plain) - 0.5) * 1.5 + bend;

    float size = lerp(0.70, 1.05, Hash33(key + int3(0, 0, 101)).z);
    float2 axis;
    sincos(Hash33(key + int3(0, 0, 131)).x * 6.2831853, axis.y, axis.x);
    float body = 0.0, top = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        float3 q = Hash33(key + int3(i * 3, 17, 211 + i));
        float3 q2 = Hash33(key + int3(i * 5, 29, 307 + i));
        // Long, with the big towers near the middle and scraps at the ends
        float along = (q.x + q2.y - 1.0) * 0.36;
        float across = (q.y - 0.5) * 0.26 * (1.0 - abs(along));
        float radius = lerp(0.045, 0.19, q.z * q.z) * (1.0 - abs(along) * 0.9);
        if (i == 0) { along = 0.0; across = 0.0; radius = 0.20; }
        float2 offset = float2(along * axis.x - across * axis.y, along * axis.y + across * axis.x);
        float2 d = (p - offset * size) / (radius * size);
        float dome = saturate(1.0 - dot(d, d));
        float height = saturate(radius / 0.20) * lerp(0.55, 1.05, q2.z) * lerp(0.45, 1.0, size);
        // Small lumps are thin and end up as shreds
        float solid = lerp(0.35, 1.0, saturate(radius / 0.13));
        body = 1.0 - (1.0 - body) * (1.0 - dome * solid);
        top = max(top, height * sqrt(dome));
    }
    // A thin skirt ties the towers together
    float2 s = float2(p.x * axis.x + p.y * axis.y, p.y * axis.x - p.x * axis.y) / (size * float2(0.44, 0.24));
    float skirt = saturate(1.0 - dot(s, s));
    body = 1.0 - (1.0 - body) * (1.0 - skirt * 0.55);
    top = max(top, 0.28 * sqrt(skirt));

    // Nothing may touch the border of the square
    float2 border = 0.75 - abs((frac(plain) - 0.5) * 1.5);
    sheet = float2(body * saturate(min(border.x, border.y) * 12.0), saturate(top));
}

float2 CoverSpan()                  { return fCity.xy + COVER_MARGIN * 2.0; }

// The wind bends all clouds alike, the higher the further. Instead of bending clouds, straight
// rays are bent the other way once, so the samples along them cost nothing extra.
float2 Shear()                      { return fGust.xy / THICKNESS; }
float3 BendPoint(float3 p)          { return float3(p.xz - Shear() * (p.y - fClouds[0].y), p.y).xzy; }
float3 BendDirection(float3 d)      { return float3(d.xz - Shear() * d.y, d.y).xzy; }

float2 CoverUV(float2 xz)           { return (xz + COVER_MARGIN) / CoverSpan(); }

void PS_Cover(float4 vpos : SV_Position, float2 uv : TEXCOORD, out float4 cover : SV_Target0, out float4 place : SV_Target1)
{
    cover = 0.0;
    place = float4(0.0, 0.0, 0.0, 1.0);
    if (!bActive)
        return;
    float2 xz = uv * CoverSpan() - COVER_MARGIN;
    float best = 0.0, second = 0.0;
    int bestKind = -1;
    int count = min(int(fCity.z), MAX_CLOUDS);
    [loop]
    for (int i = 0; i < count; ++i)
    {
        float4 cloud = fClouds[i];
        float4 shape = fShapes[i];
        // A cloud whose base is higher or lower than the first one's must not move aside
        cloud.xz -= Shear() * (cloud.y - fClouds[0].y);
        float2 d = (xz - cloud.xz) / (SHAPE_METRES * shape.y);
        // Drawn out along the gust, squeezed across it
        int kind = KindOf(shape.x);
        float pull = fGust.z * kElastic[kind];
        if (pull > 0.001)
        {
            float2 along = normalize(fGust.xy);
            float part = dot(d, along);
            d = along * part / (1.0 + 0.28 * pull) + (d - along * part) * (1.0 + 0.16 * pull);
        }
        if (kind > 0)
            d = float2(dot(d, fStreak), dot(d, float2(-fStreak.y, fStreak.x)));
        if (max(abs(d.x), abs(d.y)) >= 0.5 || cloud.w <= 0.0 || shape.w <= 0.0)
            continue;
        float2 cell = float2(frac(shape.x / SHEET_CELLS) * SHEET_CELLS, floor(shape.x / SHEET_CELLS));
        float2 m = tSheet.SampleLevel(sLinearClamp, (cell + 0.5 + d) / float2(SHEET_CELLS, SHEET_ROWS), 0.0);
        // A young or old cloud is only its core
        float shrink = 1.0 - cloud.w;
        float body = saturate((m.x - shrink) / max(1.0 - shrink * 0.6, 0.01));
        if (body > best)
        {
            // Patches of one flat kind join, everything else keeps apart
            second = kind > 0 && kind == bestKind ? second : best;
            best = body;
            bestKind = kind;
            float4 traits = kKinds[kind];
            cover.yzw = float3(m.y * traits.y * (0.35 + 0.65 * cloud.w), shape.w * traits.x, traits.z);
            place = float4(cloud.x - shape.z * 37.0 + fRoll.x, cloud.y, cloud.z + shape.z * 23.0 + fRoll.y, traits.w > 0.0 ? traits.w : shape.y);
        }
        else if (kind == 0 || kind != bestKind)
            second = max(second, body);
    }
    // Neighbours thin out toward each other, so there is no cut between them.
    cover.x = best - second;
}

//-----------------------------------------------------------------------------
// Density
//-----------------------------------------------------------------------------

float Seconds() { return fCity.w; }

float4 Cover(float2 xz) { return tCover.SampleLevel(sLinearClamp, CoverUV(xz), 0.0); }
float4 Place(float2 xz) { return tPlace.SampleLevel(sPointClamp, CoverUV(xz), 0.0); }

float Density(float3 p, float4 cover, float4 place, bool fine)
{
    float h = (p.y - place.y) / THICKNESS;
    float x = h / max(cover.y, 0.02);
    if (cover.x <= 0.0 || h <= 0.0 || x >= 1.1)
        return 0.0;

    // Steep sides and round tops above a flat base
    float field = saturate(cover.x * 1.9) * saturate(1.0 - x * x);
    field *= saturate(h * 16.0);

    float t = Seconds() * fChangeSpeed;
    float3 q = (p - place.xyz) / place.w;
    float4 low = tNoise.SampleLevel(sLinearWrap, (q - float3(0.0, t * 2.2, 0.0)) / 480.0, 0.0);
    float torn = fErosion * (1.0 + 0.22 * fGust.z) * (1.0 - cover.w);
    float bite = torn * lerp(0.80, 1.25, saturate(x * 1.3));
    field = field - (1.0 - low.r) * bite * 1.15;
    if (field <= 0.0)
        return 0.0;

    if (fine)
    {
        // Billows on the tops, torn threads around the base
        float3 w = q;
        w += (low.bab - 0.5) * float3(120.0, 50.0, 120.0);
        float detail = tNoise.SampleLevel(sLinearWrap, (w - float3(0.0, t * 3.5, 0.0)) / 210.0, 0.0).g;
        detail = lerp(detail, 1.0 - detail, saturate(x * 5.0));
        float finer = 1.0 - tNoise.SampleLevel(sLinearWrap, (w.zxy + float3(t * 2.0, 0.0, 0.0)) / 83.0, 0.0).g;
        detail = detail * 0.68 + finer * 0.32;
        field -= detail * 0.95 * torn * saturate(1.0 - field * 0.55);
    }
    // Thin at the edge, solid inside
    field = saturate(field / max(lerp(fSoftness, 1.5, cover.w), 0.02));
    return cover.z * field * (0.35 + 0.65 * field) * lerp(0.55, 1.0, saturate(h * 3.0));
}

//-----------------------------------------------------------------------------
// Camera and light
//-----------------------------------------------------------------------------

struct Ray
{
    float3 origin;      // on the near plane
    float3 dir;
    float surface;      // distance from origin to the scene
    bool sky;
};

Ray GetRay(float2 uv)
{
    Ray ray;
    float range = length(fForward);
    ray.dir = fForward / range;
    ray.origin = fOrigin + fRight * uv.x + fDown * uv.y;
    float depth = tDepth.SampleLevel(sLinearClamp, uv, 0.0);
    ray.sky = depth >= 0.9999;
    ray.surface = ray.sky ? 1e7 : depth * range;
    return ray;
}

// Kept off the horizon, where shadows would run across the whole city
float3 SunDirection() { return normalize(float3(fSun.x, max(fSun.y, 0.35), fSun.z)); }

// The clouds of one city hang at nearly the same height.
float2 Layer()
{
    float low = 1e6, high = -1e6;
    int count = min(int(fCity.z), MAX_CLOUDS);
    [loop]
    for (int i = 0; i < count; ++i)
        if (fClouds[i].w > 0.0)
        {
            low = min(low, fClouds[i].y);
            high = max(high, fClouds[i].y + kKinds[KindOf(fShapes[i].x)].y * THICKNESS * 1.1);
        }
    return float2(low, high);
}

float Phase(float c, float g)
{
    float k = 1.0 + g * g - 2.0 * g * c;
    return (1.0 - g * g) / (k * sqrt(k));
}

// Optical depth toward the sun, longer steps further away
float SunDepth(float3 p, float3 sun, float roof, int fine)
{
    float sum = 0.0, step = THICKNESS * 0.040, travelled = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        float3 q = p + sun * (travelled + step * 0.5);
        if (q.y > roof)
            break;
        float4 cover = Cover(q.xz);
        if (cover.x > 0.0)
            sum += Density(q, cover, Place(q.xz), i < fine) * step;
        travelled += step;
        step *= 1.9;
    }
    return sum;
}

float GroundLight(float3 p, float3 sun, float2 layer)
{
    float2 outside = max(-p.xz, p.xz - fCity.xy);
    if (max(outside.x, outside.y) > 40.0 || p.y > layer.x)
        return 1.0;
    p = BendPoint(p);
    sun = BendDirection(sun);
    float depth = 0.0;
    int count = min(int(fCity.z), MAX_CLOUDS);
    // Cloud by cloud, each through its own height, so that thin high ones are not missed
    [loop]
    for (int c = 0; c < count; ++c)
    {
        float4 cloud = fClouds[c];
        if (cloud.w <= 0.0 || fShapes[c].w <= 0.0)
            continue;
        cloud.xz -= Shear() * (cloud.y - fClouds[0].y);
        float path = kKinds[KindOf(fShapes[c].x)].y * THICKNESS * 0.85 / 6.0;
        float2 middle = p.xz + sun.xz * ((cloud.y + path * 3.0 - p.y) / sun.y);
        float reach = SHAPE_METRES * fShapes[c].y * 0.92 + length(sun.xz) / sun.y * path * 3.0;
        float2 away = middle - cloud.xz;
        if (dot(away, away) > reach * reach)
            continue;
        float sum = 0.0;
        for (int i = 0; i < 6; ++i)
        {
            float3 q = p + sun * ((cloud.y + path * (i + 0.5) - p.y) / sun.y);
            float4 cover = Cover(q.xz);
            if (cover.x <= 0.0)
                continue;
            float4 place = Place(q.xz);
            // The same column may belong to a neighbour, which has its own turn
            if (abs(place.y - cloud.y) < 0.01)
                sum += Density(q, cover, place, false);
        }
        depth += sum * path;
    }
    return exp(-depth / sun.y * 0.020 * fDensity);
}

float Dither(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

//-----------------------------------------------------------------------------
// Passes
//-----------------------------------------------------------------------------

float PS_StateCopy(float4 vpos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    return tState.Load(int3(0, 0, 0));
}

float PS_State(float4 vpos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    return min(tStatePrev.Load(int3(0, 0, 0)) + 1.0, 1000.0);
}

void PS_March(float4 vpos : SV_Position, float2 uv : TEXCOORD, out float4 cloud : SV_Target0, out float2 aux : SV_Target1)
{
    cloud = float4(0.0, 0.0, 0.0, 1.0);
    aux = 1.0;
    if (!bActive || fCity.z < 0.5 || tState.Load(int3(0, 0, 0)) <= NOISE_RUNS)
        return;

    Ray ray = GetRay(uv);
    float2 layer = Layer();
    if (layer.y <= layer.x)
        return;
    float3 sun = SunDirection();
    if (!ray.sky && fShadowStrength > 0.0)
        aux.x = GroundLight(ray.origin + ray.dir * ray.surface, sun, layer);

    // The camera is orthographic, so the layer may start behind the near plane.
    float enter = (layer.y - ray.origin.y) / ray.dir.y;
    float leave = (layer.x - ray.origin.y) / ray.dir.y;
    float length = leave - enter;
    float end = min(leave, ray.surface);
    aux.y = saturate((end - enter) / length);
    if (end <= enter)
        return;

    // Short steps inside clouds, long ones through clear air
    float across = THICKNESS * 1.1 / -ray.dir.y;
    float fineStep = min(max(across / (iSteps * 4.0), THICKNESS / iSteps), across / iSteps);
    float t = enter + fineStep * Dither(vpos.xy);
    bool searching = true;
    float extinction = 0.065 * fDensity;
    float cosine = dot(ray.dir, sun);
    float phase0 = lerp(Phase(cosine, 0.55), Phase(cosine, -0.25), 0.5);
    float phase1 = lerp(Phase(cosine, 0.25), Phase(cosine, -0.10), 0.5);

    // From here on everything is in the space where clouds stand straight.
    ray.origin = BendPoint(ray.origin);
    ray.dir = BendDirection(ray.dir);
    sun = BendDirection(sun);

    static const float3 kSun = float3(1.00, 0.94, 0.84);
    static const float3 kSky = float3(0.42, 0.58, 0.92);
    static const float3 kGround = float3(0.30, 0.31, 0.27);

    float3 light = 0.0;
    float visible = 1.0, depth = 0.0;
    int lit = 0;
    [loop]
    for (int i = 0; i < iSteps * 4; ++i)
    {
        if (t >= end || visible < 0.04)
            break;
        float3 p = ray.origin + ray.dir * t;
        float4 cover = Cover(p.xz);
        if (cover.x <= 0.0)
        {
            searching = true;
            t += fineStep * 3.0;
            continue;
        }
        float4 place = Place(p.xz);
        float h = (p.y - place.y) / THICKNESS;
        if (h > cover.y * 1.1 || h < 0.0)
        {
            searching = true;
            t += fineStep * 3.0;
            continue;
        }
        if (searching)
        {
            // Went past the edge: go back and look closely
            searching = false;
            t = max(t - fineStep * 2.0, enter);
            p = ray.origin + ray.dir * t;
            cover = Cover(p.xz);
            place = Place(p.xz);
            h = (p.y - place.y) / THICKNESS;
        }
        // Smooth clouds have nothing small to miss
        float stride = fineStep * (cover.w > 0.0 ? 1.45 + cover.w * 0.8 : 1.0);
        float density = Density(p, cover, place, true);
        if (density > 0.003)
        {
            // The light changes slowly along the ray: every second sample is enough
            // once the front of the cloud is behind.
            bool flat = cover.w > 0.0;
            if (lit == 0 || (flat ? lit % 3 == 0 : lit < 2 || (lit & 1) == 0))
                depth = SunDepth(p, sun, layer.y, flat ? 1 : 2) * extinction * 1.5;
            ++lit;
            // Three octaves stand in for light bouncing inside the cloud.
            float3 direct = kSun * (phase0 * exp(-depth) + 0.36 * phase1 * exp(-depth * 0.22) + 0.07 * exp(-depth * 0.05));
            float up = saturate(h / max(cover.y, 0.1));
            float open = lerp(0.35, 1.0, up) * lerp(1.0, 0.55, density);
            float3 ambient = kSky * open + kGround * (1.0 - up) * (1.0 - up) * 0.35;
            float3 source = direct * fSunPower * 1.60 + ambient * fAmbient * 0.36;
            float through = exp(-density * extinction * stride);
            light += visible * (1.0 - through) * source;
            visible *= through;
        }
        t += stride;
    }
    visible = saturate((visible - 0.04) / 0.96);
    cloud = float4(light, visible);
}

float3 ToDisplay(float3 c)
{
    // Gentle shoulder so that lit tops keep their shape instead of clipping
    c = c * (1.0 + c * 0.12) / (1.0 + c * 0.55);
    return pow(saturate(c), 1.0 / 2.2);
}

float3 DebugGrid(float3 scene, Ray ray)
{
    float3 p = ray.origin + ray.dir * ray.surface;
    float2 g = abs(frac(p.xz / 100.0 + 0.5) - 0.5) * 100.0;
    float2 edge = min(abs(p.xz), abs(p.xz - fCity.xy));
    if (ray.sky) return scene;
    if (min(edge.x, edge.y) < 12.0) return float3(1.0, 0.1, 0.1);
    return min(g.x, g.y) < 3.0 ? float3(1.0, 0.9, 0.2) : scene;
}

float3 PS_Composite(float4 vpos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    float3 scene = tScene.Load(int3(vpos.xy, 0)).rgb;
    if (!bActive)
        return scene;
    Ray ray = GetRay(uv);
    if (iDebug == 1)
        scene = DebugGrid(scene, ray);
    float2 layer = Layer();
    if (layer.y <= layer.x)
        return scene;

    // Upscale from half resolution. Samples whose ray was cut at a different
    // place belong to another surface and get little weight.
    float enter = (layer.y - ray.origin.y) / ray.dir.y;
    float leave = (layer.x - ray.origin.y) / ray.dir.y;
    float cut = saturate((min(leave, ray.surface) - enter) / (leave - enter));

    float4 cloud = 0.0;
    float ground = 0.0, total = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            float2 at = uv + float2(x, y) * fLowTexel;
            float2 aux = tAux.SampleLevel(sLinearClamp, at, 0.0);
            float weight = (x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0) / (0.02 + abs(aux.y - cut));
            cloud += tCloud.SampleLevel(sLinearClamp, at, 0.0) * weight;
            ground += aux.x * weight;
            total += weight;
        }
    cloud /= total;
    ground /= total;

    float opacity = 1.0 - cloud.a;
    float3 color = opacity > 0.001 ? ToDisplay(cloud.rgb / opacity) * fLight : 0.0;
    if (iDebug == 2) return opacity;
    if (iDebug == 3) return ground;

    float day = saturate(dot(fLight, 1.0 / 3.0));
    float shade = lerp(1.0, ground, fShadowStrength * day);
    scene *= lerp(float3(shade, shade, shade), 1.0, float3(0.0, 0.03, 0.12) * (1.0 - shade));
    return lerp(scene, saturate(color), opacity);
}
