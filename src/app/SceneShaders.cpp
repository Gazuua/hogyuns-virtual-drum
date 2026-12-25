#include "SceneShaders.h"

namespace sceneshaders
{

namespace
{

const char* const version = "#version 430 core\n";

//==============================================================================
// 난수와 무늬
const char* const noise = R"glsl(
const float PI = 3.14159265;

// 0에서 1로 부드럽게. from이 to보다 커도 된다 (smoothstep은 그때의 결과를 정해 두지 않았다).
float ramp (float from, float to, float x)    { float t = clamp ((x - from) / (to - from), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
vec2 ramp (vec2 from, vec2 to, vec2 x)        { return vec2 (ramp (from.x, to.x, x.x), ramp (from.y, to.y, x.y)); }

uint hash (uint v)
{
    uint s = v * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

float unit (uint v)                           { return float (v) * 2.3283064e-10; }

float cell (vec2 p)
{
    uvec2 q = uvec2 (ivec2 (floor (p)) + 32768);
    return unit (hash (q.x + hash (q.y)));
}

float grain (vec2 p)
{
    vec2 i = floor (p), f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    return mix (mix (cell (i), cell (i + vec2 (1, 0)), f.x), mix (cell (i + vec2 (0, 1)), cell (i + vec2 (1, 1)), f.x), f.y);
}

float cloud (vec2 p)                          { return grain (p) * 0.55 + grain (p * 2.03 + 7.0) * 0.28 + grain (p * 4.1 + 3.0) * 0.17; }
)glsl";

//==============================================================================
// 조명과 그림자. 한 프레임을 여러 번 그리며 조명 안의 자리를 조금씩 옮겨 그림자의 가장자리를 부드럽게 한다.
const char* const lights = R"glsl(
const int numLights = 6;
uniform vec3 lightPosition[numLights];
uniform vec3 lightDirection[numLights];
uniform vec3 lightColour[numLights];
uniform vec2 lightCone[numLights];            // 다 밝은 각도와 끝나는 각도의 코사인
uniform mat4 lightMatrix[numLights];

float lightDistance (float depth)             { return 12.0 / (12.0 - depth * 11.0); }

bool lightSpace (int i, vec3 p, out vec3 q)
{
    vec4 c = lightMatrix[i] * vec4 (p, 1.0);
    q = c.xyz / c.w * 0.5 + 0.5;
    return q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0;
}

float shadowDepth (sampler2DArray map, vec2 at, int layer, int size, vec2 jitter)
{
    ivec2 t = clamp (ivec2 (at * float (size) + jitter), ivec2 (0), ivec2 (size - 1));
    return lightDistance (texelFetch (map, ivec3 (t, layer), 0).r);
}
)glsl";

//==============================================================================
const char* const surfaceInputs = R"glsl(
in vec3 position, meshNormal, meshTangent, local, restPosition;
flat in vec2 tag;                             // 재질, 물건 번호

uniform vec3 eye;
uniform int pass;                             // 몇 번째로 겹쳐 그리는지
uniform sampler2DArray fixedShadow;           // 안 움직이는 것의 그림자
uniform sampler2DArray movingShadow;          // 움직이는 것의 그림자
uniform int shadowSet;                        // fixedShadow에서 이번에 쓸 여섯 장의 번호

uniform vec4 cylinderTop[NUM_CYLINDERS];      // 윗면의 가운데, 반지름
uniform vec4 cylinderAxis[NUM_CYLINDERS];     // 윗면 쪽 축, 깊이
uniform vec4 discCentre[NUM_DISCS];           // 가운데, 반지름
uniform vec4 discNormal[NUM_DISCS];           // 법선, 물건 번호

uint seed;
vec2 shadowJitter;

float random()                                { seed = hash (seed); return unit (seed); }

// 겹쳐 그릴수록 고르게 퍼지는 수열
vec2 spread (uint kind)
{
    vec2 moved = float (pass) * vec2 (0.7548776662, 0.5698402910);
#ifdef MOVING_PARTS
    // 프레임마다 적게 겹치므로 화소마다 다르게 하지 않는다. 그러면 지글거린다.
    return fract (vec2 (0.5) + moved + float (kind) * vec2 (0.37, 0.61));
#else
    uvec2 q = uvec2 (gl_FragCoord.xy);
    uint h = hash (q.x + hash (q.y + hash (kind)));
    return fract (vec2 (unit (h), unit (hash (h))) + moved);
#endif
}

float shadow (int i, vec3 p)
{
    vec3 q;

    if (! lightSpace (i, p, q))
        return 0.0;

    float depth = lightDistance (q.z);
#ifdef MOVING_PARTS
    if (depth > shadowDepth (fixedShadow, q.xy, shadowSet * numLights + i, 1024, shadowJitter * 0.7) + 0.008)
        return 0.0;

    return depth < shadowDepth (movingShadow, q.xy, i, 2048, shadowJitter) + 0.0045 ? 1.0 : 0.0;
#else
    return depth < shadowDepth (fixedShadow, q.xy, i, 2048, shadowJitter) + 0.0045 ? 1.0 : 0.0;
#endif
}

// 이 자리에 오는 빛. toLight는 조명 쪽 방향
vec3 lightAt (int i, vec3 p, out vec3 toLight)
{
    toLight = lightPosition[i] - p;
    float d2 = dot (toLight, toLight);
    toLight /= sqrt (d2);
    return lightColour[i] * ramp (lightCone[i].y, lightCone[i].x, dot (-toLight, lightDirection[i])) / d2;
}

bool isDark (vec3 c)                          { return c.x + c.y + c.z < 1e-4; }
)glsl";

//==============================================================================
// 무대: 둘레의 조명과 연무, 바닥
const char* const stage = R"glsl(
float panel (vec2 p, vec2 centre, vec2 size, float soft)
{
    vec2 d = ramp (size + soft, size - soft, abs (p - centre));
    return d.x * d.y;
}

// 그 방향에 있는 무대의 둘레 가운데 화면에도 보이는 것: 어두운 벽과 드러머 뒤쪽의 조명
vec3 walls (vec3 d)
{
    float up = d.y, around = atan (d.x, d.z);
    vec3 c = vec3 (0.010, 0.011, 0.015);

    // 객석 쪽의 붉은 빛
    c += vec3 (0.105, 0.046, 0.018) * ramp (0.0, 1.0, -d.z) * exp (-max (up - 0.06, 0.0) * 6.0) * ramp (-0.10, 0.06, up);

    // 드러머 뒤쪽의 세로 조명 셋과 넓은 빛
    float band = ramp (-0.06, 0.02, up) * ramp (0.62, 0.50, up);
    c += band * (vec3 (1.0, 0.90, 0.78) * 9.0 * ramp (0.055, 0.035, abs (around + 0.62))
               + vec3 (0.80, 0.90, 1.0) * 7.0 * ramp (0.045, 0.028, abs (around - 0.42))
               + vec3 (1.0, 0.90, 0.78) * 7.0 * ramp (0.06, 0.04, abs (around - 1.25)));
    c += vec3 (0.42, 0.46, 0.56) * 0.75 * ramp (0.25, 0.9, d.z) * ramp (-0.05, 0.18, up) * ramp (0.75, 0.35, up)
       * (0.35 + 0.65 * ramp (0.25, 0.0, abs (fract (around * 1.6 + 0.2) - 0.5) - 0.12));
    return c + vec3 (0.020, 0.026, 0.040) * ramp (-0.2, 0.9, up);
}

// 드럼에 되비치는 둘레. 심벌과 쉘에 긴 빛이 걸리게 천장에 넓은 조명판들이 있는 것으로 친다.
vec3 surroundings (vec3 d)
{
    float up = d.y;
    vec3 c = walls (d);

    if (up > 0.04)
    {
        vec2 p = d.xz / up * 3.4;    // 천장에 닿는 자리
        c += vec3 (1.0, 0.84, 0.66) * 4.2 * panel (p, vec2 (-0.9, -1.9), vec2 (1.0, 0.16), 0.05);
        c += vec3 (1.0, 0.84, 0.66) * 4.2 * panel (p, vec2 (2.0, -3.1), vec2 (1.3, 0.20), 0.07);
        c += vec3 (1.0, 0.50, 0.18) * 4.5 * panel (p, vec2 (-3.0, -5.2), vec2 (1.6, 0.35), 0.10);
        c += vec3 (1.0, 0.78, 0.55) * 3.2 * panel (p, vec2 (1.5, -7.5), vec2 (2.6, 0.55), 0.20);
        c += vec3 (1.0, 0.42, 0.14) * 4.0 * panel (p, vec2 (7.5, -7.5), vec2 (2.4, 0.8), 0.25);
        c += vec3 (1.0, 0.70, 0.42) * 3.0 * panel (p, vec2 (-7.0, -11.0), vec2 (3.5, 1.2), 0.4);
        c += vec3 (0.62, 0.76, 1.0) * 3.6 * panel (p, vec2 (-3.4, 0.6), vec2 (0.22, 1.6), 0.06);
        c += vec3 (0.62, 0.76, 1.0) * 3.0 * panel (p, vec2 (4.4, 0.2), vec2 (0.25, 1.8), 0.07);
        c += vec3 (1.0, 0.9, 0.8) * 2.4 * panel (p, vec2 (0.0, 2.6), vec2 (1.6, 0.2), 0.06);
    }

    return c;
}

// 객석 뒤의 하늘. 지평선 둘레의 빛은 공연 중에 따로 얹는다.
float horizon (vec3 d)
{
    float g = (d.y + 0.03) / 0.10;
    return exp (-g * g) * (0.62 + 0.38 * cos (d.x * 5.0));
}

vec3 skyColour (vec3 d)
{
    return walls (d) * 0.5 + vec3 (0.075, 0.030, 0.014) * horizon (d) + vec3 (0.030, 0.016, 0.012) * exp (-abs (d.y) * 3.0);
}

vec3 floorColour (vec3 p, out float roughness)
{
    vec2 q = p.xz, size = vec2 (1.72, 1.28), a = abs (q - vec2 (0.18, -0.22));

    if (a.x <= size.x && a.y <= size.y)
    {
        // 드럼 밑의 러그: 테두리 줄 둘과 옅은 마름모
        roughness = 0.95;
        float weave = 0.80 + 0.35 * (sin (q.x * 1500.0) * sin (q.y * 1500.0)) * 0.5 + 0.35 * (cloud (q * 28.0) - 0.5);
        float edge = min (size.x - a.x, size.y - a.y);
        float lines = ramp (0.004, 0.0, abs (edge - 0.115) - 0.011) + 0.65 * ramp (0.004, 0.0, abs (edge - 0.165) - 0.0045);
        vec2 g = abs (fract (q * 3.2) - 0.5);
        float diamonds = ramp (0.03, 0.0, abs (g.x + g.y - 0.5) - 0.012) * step (0.22, edge);

        vec3 k = mix (vec3 (0.060, 0.052, 0.047), vec3 (0.105, 0.080, 0.058), diamonds * 0.55);
        k = mix (k, vec3 (0.62, 0.24, 0.045), clamp (lines, 0.0, 1.0) * 0.8);
        return k * mix (0.55, 1.0, ramp (0.0, 0.02, edge)) * weave;
    }

    // 무대의 마루
    roughness = 0.38;
    float b = q.x / 0.14, board = floor (b);
    float g = cloud (vec2 (q.x * 60.0, q.y * 3.0 + board * 17.0));
    vec3 k = mix (vec3 (0.050, 0.034, 0.024), vec3 (0.105, 0.070, 0.045), g) * (0.75 + 0.5 * cell (vec2 (board, 3.0)));
    return k * ramp (0.5, 0.485, abs (fract (b) - 0.5));
}

)glsl";

//==============================================================================
const char* const tracing = R"glsl(
// 광선 하나가 가져오는 빛. 드럼 세트를 원통과 원판으로 어림한다.
vec3 trace (vec3 from, vec3 ray, float self)
{
    const int nothing = 0, ground = 1, headOfDrum = 2, shell = 3, cymbal = 4;
    float t = 1e9;
    vec3 n = vec3 (0, 1, 0), albedo = vec3 (0);
    int found = nothing;

    if (ray.y < -1e-3)
    {
        float h = -from.y / ray.y;

        if (h > 1e-3)
        {
            t = h;
            found = ground;
        }
    }

    for (int i = 0; i < NUM_CYLINDERS; i++)
    {
        vec3 axis = cylinderAxis[i].xyz, o = from - cylinderTop[i].xyz;
        float radius = cylinderTop[i].w, depth = cylinderAxis[i].w;
        float da = dot (ray, axis), oa = dot (o, axis);
        vec3 u = ray - axis * da, w = o - axis * oa;
        float A = dot (u, u), B = dot (u, w), C = dot (w, w) - radius * radius;

        if (abs (da) > 1e-4)
            for (int k = 0; k < 2; k++)
            {
                float h = ((k == 0 ? 0.0 : -depth) - oa) / da;
                vec3 q = w + u * h;

                if (h > 1e-3 && h < t && dot (q, q) < radius * radius)
                {
                    t = h;
                    n = k == 0 ? axis : -axis;
                    albedo = vec3 (0.72, 0.70, 0.65);
                    found = headOfDrum;
                }
            }

        float D = B * B - A * C;

        if (D > 0.0 && A > 1e-6)
        {
            float h = (-B - sqrt (D)) / A, y = oa + da * h;

            if (h > 1e-3 && h < t && y < 0.0 && y > -depth)
            {
                t = h;
                n = (w + u * h) / radius;
                albedo = vec3 (0.36, 0.035, 0.045);
                found = shell;
            }
        }
    }

    for (int i = 0; i < NUM_DISCS; i++)
    {
        float dn = dot (ray, discNormal[i].xyz);

        if (abs (discNormal[i].w - self) < 0.5 || abs (dn) < 1e-4)
            continue;

        float h = dot (discCentre[i].xyz - from, discNormal[i].xyz) / dn;
        vec3 q = from + ray * h - discCentre[i].xyz;

        if (h > 1e-3 && h < t && dot (q, q) < discCentre[i].w * discCentre[i].w)
        {
            t = h;
            n = discNormal[i].xyz;
            found = cymbal;
        }
    }

    if (found == nothing)
        return surroundings (ray);

    vec3 p = from + ray * t;

    if (dot (n, ray) > 0.0)
        n = -n;

    if (found == ground)
    {
        if (p.z < -4.9 || abs (p.x) > 7.0)
            return vec3 (0.004);

        float roughness;
        albedo = floorColour (p, roughness);
    }

    vec3 e = vec3 (0.030, 0.027, 0.026);

    for (int i = 0; i < numLights; i++)
    {
        vec3 l, c = lightAt (i, p, l);
        float nl = dot (n, l);

        if (nl > 0.0 && ! isDark (c))
            e += c * nl * shadow (i, p + n * 0.006) / PI;
    }

    if (found == cymbal)
        return vec3 (0.92, 0.68, 0.34) * (e * 0.55 + surroundings (reflect (ray, n)) * 0.55);

    vec3 result = albedo * e;

    if (found == shell)
        result += surroundings (reflect (ray, n)) * (0.04 + 0.96 * pow (1.0 - abs (dot (n, ray)), 5.0));

    return result;
}
)glsl";

//==============================================================================
// 무대 앞 끝의 불기둥이 비추는 빛. 미리 그릴 때는 흔들리는 불꽃 대신 평균 모습을 쓴다.
const char* const blazing = R"glsl(
const int numJets = 6;
#define HAS_JETS
uniform vec2 jetPlace[numJets];               // x와, 저마다 다르게 하는 값
uniform float jetDepth;                       // 불기둥이 선 z
const vec3 blazeColour = vec3 (1.0, 0.44, 0.11);

vec3 blaze (vec2 p)
{
    float up = p.y / 3.3;

    if (up < 0.0 || up > 1.15)
        return vec3 (0);

    float x = p.x / (0.10 + 0.36 * pow (up, 0.7) * (1.0 - 0.5 * up));
    return blazeColour * 4.5 * exp (-x * x * 1.3) * ramp (1.15, 0.35, up);
}

// 드럼 세트에 막히지 않고 far까지 가는지. self는 자기 자신인 심벌
bool openWay (vec3 from, vec3 ray, float far, float self)
{
    for (int i = 0; i < NUM_CYLINDERS; i++)
    {
        vec3 axis = cylinderAxis[i].xyz, o = from - cylinderTop[i].xyz;
        float radius = cylinderTop[i].w, depth = cylinderAxis[i].w, da = dot (ray, axis), oa = dot (o, axis);
        vec3 u = ray - axis * da, w = o - axis * oa;
        float A = dot (u, u), B = dot (u, w), C = dot (w, w) - radius * radius, D = B * B - A * C;

        if (abs (da) > 1e-4)
            for (int k = 0; k < 2; k++)
            {
                float h = ((k == 0 ? 0.0 : -depth) - oa) / da;
                vec3 q = w + u * h;

                if (h > 0.01 && h < far && dot (q, q) < radius * radius)
                    return false;
            }

        if (D > 0.0 && A > 1e-6)
        {
            float h = (-B - sqrt (D)) / A, y = oa + da * h;

            if (h > 0.01 && h < far && y < 0.0 && y > -depth)
                return false;
        }
    }

    for (int i = 0; i < NUM_DISCS; i++)
    {
        float dn = dot (ray, discNormal[i].xyz);

        if (abs (discNormal[i].w - self) < 0.5 || abs (dn) < 1e-4)
            continue;

        float h = dot (discCentre[i].xyz - from, discNormal[i].xyz) / dn;
        vec3 q = from + ray * h - discCentre[i].xyz;

        if (h > 0.01 && h < far && dot (q, q) < discCentre[i].w * discCentre[i].w)
            return false;
    }

    return true;
}
)glsl";

//==============================================================================
// 재질
const char* const materials = R"glsl(
struct Look
{
    vec3 diffuse, specular;
    vec2 roughness;       // 접선 쪽, 그 직각 쪽
    bool coated;          // 맑은 칠 (쉘, 기타)
    float open;           // 트인 정도. 옷 주름 사이나 겨드랑이처럼 가려진 곳은 작다
};

const int sky = 0, head = 1, shell = 2, chrome = 3, cymbal = 4, black = 5, felt = 6, wood = 7, ground = 8, crowd = 9,
          lamp = 10, hoop = 11, kickHead = 12, redFelt = 13, plate = 14, skin = 15, cloth = 16, hair = 17, paint = 18;

// 사람과 기타의 색 (core/StagePeople.cpp의 Dye와 같은 순서)
const vec3 dyes[12] = vec3[12] (
    vec3 (0.016, 0.016, 0.019), vec3 (0.040, 0.043, 0.052), vec3 (0.56, 0.54, 0.50), vec3 (0.34, 0.022, 0.034),
    vec3 (0.028, 0.044, 0.120), vec3 (0.030, 0.019, 0.014), vec3 (0.30, 0.185, 0.080), vec3 (0.150, 0.030, 0.036),
    vec3 (0.36, 0.016, 0.014), vec3 (0.20, 0.42, 0.50), vec3 (0.40, 0.235, 0.100), vec3 (0.55, 0.36, 0.10));

// 재질의 색과 거칠기. n은 잔 무늬만큼 흔든다.
Look lookOf (int material, float object, vec3 tangent, inout vec3 n)
{
    Look k = Look (vec3 (0.5), vec3 (0.04), vec2 (0.4), false, 1.0);

    if (material == head || material == kickHead)
    {
        // 코팅한 헤드. 북은 스틱 자국이 가운데에 몰려 있고, 킥은 비터가 닿는 자리에 패치를 댔다.
        vec2 u = local.xz;
        float s = grain (u * 900.0) * 0.5 + grain (u * 430.0 + 9.0) * 0.5, wear = 0.0;

        if (material == head)
        {
            for (int i = 0; i < 70; i++)
            {
                vec2 o = vec2 (float (i), object * 13.0 + 1.0);
                vec4 h = vec4 (cell (o), cell (o + 50.0), cell (o + 101.0), cell (o + 177.0));
                float a = h.x * 6.2832, b = (h.z - 0.5) * 1.5 + 1.35, half_ = 0.002 + 0.005 * h.w;
                vec2 e = u - vec2 (cos (a), sin (a)) * (0.010 + 0.068 * h.y * h.y) - vec2 (0.0, 0.012), along = vec2 (cos (b), sin (b));
                wear += ramp (0.0052, 0.0, length (e - along * clamp (dot (e, along), -half_, half_))) * (0.06 + 0.13 * h.z);
            }

            wear = min (wear, 0.42) * (0.6 + 0.7 * s) + 0.16 * ramp (0.095, 0.01, length (u)) * cloud (u * 55.0 + object);
        }
        else
        {
            wear = 0.5 * ramp (0.052, 0.050, length (u));
        }

        k.diffuse = mix (vec3 (0.80, 0.785, 0.735) * (0.93 + 0.10 * s), vec3 (0.30, 0.29, 0.28), clamp (wear, 0.0, 0.8));
        k.roughness = vec2 (0.52);
        n = normalize (n + (grain (u * 900.0) - 0.5) * 0.16 * tangent + (grain (u * 900.0 + 40.0) - 0.5) * 0.16 * cross (n, tangent));
    }
    else if (material == shell || material == hoop)
    {
        // 붉은 스파클에 맑은 칠
        float flake = cell (vec2 (atan (local.z, local.x) * 900.0, local.y * 3200.0));
        k.diffuse = material == shell ? vec3 (0.20, 0.0055, 0.0095) : vec3 (0.23, 0.007, 0.012);
        k.specular = material == shell ? vec3 (0.50, 0.030, 0.040) * (0.75 + 0.5 * flake) : vec3 (0.30, 0.02, 0.03);
        k.roughness = vec2 (0.34);
        k.coated = true;
        n = normalize (n + (flake - 0.5) * 0.10 * tangent);
    }
    else if (material == chrome)
    {
        k.diffuse = vec3 (0.0);
        k.specular = vec3 (0.78, 0.79, 0.81);
        k.roughness = vec2 (0.075);
    }
    else if (material == cymbal)
    {
        // 돌려 깎은 홈 때문에 빛이 홈의 직각으로 번진다. 물건 번호의 소수 부분이 빛깔이다.
        float r = length (local.xz), tone = fract (tag.y);
        vec3 across = normalize (cross (n, tangent));
        float grooves = (grain (vec2 (r * 2300.0, object)) - 0.5) * 0.10 + (grain (vec2 (r * 620.0, object + 5.0)) - 0.5) * 0.07;
        vec2 hammer = vec2 (cloud (local.xz * 52.0 + object * 7.0), cloud (local.xz * 52.0 + 31.0 + object * 7.0)) - 0.5;
        n = normalize (n + across * grooves + tangent * hammer.x * 0.045 + across * hammer.y * 0.045);

        float ring = grain (vec2 (r * 210.0, object + 2.0));
        vec3 bronze = mix (vec3 (0.86, 0.62, 0.30), vec3 (0.66, 0.42, 0.18), clamp (tone * 1.1 + ring * 0.22 - 0.05, 0.0, 1.0));
        bronze *= (0.80 + 0.22 * ring) * mix (1.0, 0.80, ramp (0.45, 0.75, cloud (local.xz * 17.0 + object)) * 0.7);
        k.diffuse = bronze * vec3 (0.05, 0.04, 0.03);
        k.specular = bronze;
        k.roughness = vec2 (0.075, 0.215);
    }
    else if (material == plate)
    {
        k.diffuse = vec3 (0.02);
        k.specular = vec3 (0.27, 0.275, 0.29);
        k.roughness = vec2 (0.20, 0.32);
    }
    else if (material == black)
    {
        k.diffuse = vec3 (0.018);
        k.roughness = vec2 (0.5);
    }
    else if (material == felt)
    {
        k.diffuse = vec3 (0.030, 0.030, 0.032) * (0.7 + 0.6 * grain (local.xz * 800.0 + local.y * 900.0));
        k.specular = vec3 (0.02);
        k.roughness = vec2 (0.95);
    }
    else if (material == redFelt)
    {
        k.diffuse = vec3 (0.34, 0.022, 0.020);
        k.specular = vec3 (0.02);
        k.roughness = vec2 (0.95);
    }
    else if (material == wood)
    {
        float a = atan (local.z, local.x);
        float g = cloud (vec2 (a * 2.2 + 3.0, local.y * 9.0)) * 0.6 + 0.4 * grain (vec2 (a * 9.0, local.y * 55.0));
        k.diffuse = mix (mix (vec3 (0.60, 0.385, 0.185), vec3 (0.80, 0.575, 0.33), g), vec3 (0.72, 0.46, 0.22) * 0.8, ramp (0.016, 0.012, local.y) * 0.4);
        k.roughness = vec2 (0.36);
    }
    else if (material == ground)
    {
        float roughness;
        k.diffuse = floorColour (position, roughness);
        k.roughness = vec2 (roughness);

        if (roughness < 0.5)
        {
            // 러그 밖의 마루는 반들반들하게 닦여 있다.
            k.diffuse *= 0.60;
            k.specular = vec3 (0.035);
            k.roughness = vec2 (0.10 + 0.10 * cloud (position.xz * vec2 (30.0, 2.0)));
            k.coated = true;
        }
    }
    else if (material == skin)
    {
        float mottled = cloud (local.xy * 60.0 + local.z * 45.0);
        k.diffuse = vec3 (0.56, 0.335, 0.235) * (0.93 + 0.14 * mottled);
        k.specular = vec3 (0.030);
        k.roughness = vec2 (0.44);
    }
    else if (material == cloth)
    {
        // 천: 굵은 주름과 잔결
        vec3 q = local * 17.0;
        vec2 fold = vec2 (cloud (q.xy + q.z * 0.8), cloud (q.xy * 1.1 + 19.0 - q.z * 0.7)) - 0.5;
        n = normalize (n + tangent * fold.x * 0.85 + cross (n, tangent) * fold.y * 0.45);
        k.diffuse = dyes[clamp (int (object), 0, 11)] * (0.85 + 0.30 * grain (local.xy * 900.0 + local.z * 700.0));
        k.specular = vec3 (0.03);
        k.roughness = vec2 (0.75);
    }
    else if (material == hair)
    {
        // 가닥을 따라 아래로 흐르는 결
        float across = atan (local.x, local.z) * 46.0;
        float strand = grain (vec2 (across, local.y * 7.0)) * 0.6 + grain (vec2 (across * 2.7, local.y * 12.0)) * 0.4;
        n = normalize (n + tangent * (strand - 0.5) * 1.1);
        k.diffuse = dyes[clamp (int (object), 0, 11)] * (0.55 + 0.9 * strand);
        k.specular = vec3 (0.055) + k.diffuse * 0.35;
        k.roughness = vec2 (0.62, 0.36);
    }
    else if (material == paint)
    {
        k.diffuse = dyes[clamp (int (object), 0, 11)];
        k.specular = vec3 (0.07);
        k.roughness = vec2 (0.34);
    }

    if (material >= skin)
        k.open = clamp ((fract (tag.y) - 0.05) / 0.9, 0.0, 1.0);

    return k;
}
)glsl";

//==============================================================================
// 빛을 모은다
const char* const surfaceMain = R"glsl(
#ifdef FIXED_PARTS
layout (location = 0) out vec4 colour[numLights + 2];    // 나머지 빛, 조명마다 한 장, 불기둥의 빛 한 장
#else
layout (location = 0) out vec4 colour;
#endif

uniform sampler2D restGlow;       // 가만히 있는 심벌이 되비치는 빛 (미리 그린 것)
uniform mat4 restView;
uniform vec4 pivot;               // 심벌을 매단 자리. w가 1이면 restGlow를 쓴다
uniform vec3 ambientGain;         // 둘레 빛에 곱할 값 (프레임마다)

#ifdef OVERLAY
uniform sampler2D behind;         // 방금 쌓은 한 겹
uniform float share;              // 한 겹에서 이번 것의 몫
#endif

// 밴드만 비추는 조명: 앞쪽 트러스의 둘(테두리)과 드럼 뒤 높은 곳의 하나(등). 그림자는 없다.
// 드럼 자리에서 보는 밴드는 역광이다: 등은 어둡고, 객석 쪽 빛이 윤곽을 타고 넘어온다.
const int numShowLights = 3;
uniform bool onStage;
uniform vec3 showPosition[numShowLights];
uniform vec3 showColour[numShowLights];
uniform vec3 backGlow;            // 밴드 너머 객석 쪽 하늘의 빛
const float backShare = 0.09;     // 드럼 쪽 조명이 등에 닿는 몫

float stretched (vec3 v, vec2 a)  { return length (vec3 (a.x * v.x, a.y * v.y, v.z)); }

// 조명 하나가 면에서 튀어 눈으로 오는 몫
vec3 directResponse (Look k, vec3 l, vec3 v, vec3 n, vec3 t, vec3 b, vec3 localView)
{
    vec3 h = normalize (l + v);
    float vh = max (dot (v, h), 0.0), nh = max (dot (n, h), 0.0), nl = dot (n, l);
    vec2 a = max (k.roughness, vec2 (0.09));

    vec3 q = vec3 (dot (h, t) / a.x, dot (h, b) / a.y, nh);
    float q2 = dot (q, q);
    float D = 1.0 / (PI * a.x * a.y * q2 * q2);
    float G = 0.5 / (nl * stretched (localView, a) + localView.z * stretched (vec3 (dot (l, t), dot (l, b), nl), a));
    vec3 F = k.specular + (1.0 - k.specular) * pow (1.0 - vh, 5.0);
    vec3 result = k.diffuse / PI * (1.0 - F) + F * D * G;

    if (k.coated)
    {
        float f = 0.04 + 0.96 * pow (1.0 - vh, 5.0), a2 = 0.0064, d = nh * nh * (a2 - 1.0) + 1.0;
        result = result * (1.0 - f) + f * a2 / (PI * d * d) * 0.25 / max (vh * vh, 0.05);
    }

    return result;
}

// 둘레에서 오는 빛: 고루 퍼지는 광선 하나와 되비치는 광선 하나
// mirrored와 mirroredShare: 되비치는 광선의 방향과, 그쪽에서 오는 빛이 눈에 닿는 몫
vec3 indirect (Look k, vec3 n, vec3 facing, vec3 t, vec3 b, vec3 localView, float self, out vec3 mirrored, out vec3 mirroredShare)
{
    mirrored = facing;
    mirroredShare = vec3 (0);
    vec3 from = position + facing * 0.004, sum = vec3 (0);
    vec2 u = spread (1u);

    if (max (k.diffuse.x, k.diffuse.y) > 0.004)
    {
        float r = sqrt (u.x), f = 6.2831853 * u.y;
        vec3 ray = normalize (t * r * cos (f) + b * r * sin (f) + n * sqrt (1.0 - u.x));
        sum += k.diffuse * min (trace (from, ray, self), vec3 (4.0));
    }

    u = spread (2u);
    bool coat = k.coated && random() < 0.5;
    vec2 a = coat ? vec2 (0.03) : k.roughness;

    // 거칠기에 맞춰 보이는 쪽의 작은 면을 하나 고른다.
    vec3 vh = normalize (vec3 (a.x * localView.x, a.y * localView.y, localView.z));
    float l2 = vh.x * vh.x + vh.y * vh.y;
    vec3 t1 = l2 > 1e-7 ? vec3 (-vh.y, vh.x, 0.0) / sqrt (l2) : vec3 (1, 0, 0), t2 = cross (vh, t1);
    float r = sqrt (u.x), f = 6.2831853 * u.y, p1 = r * cos (f), s = 0.5 * (1.0 + vh.z);
    float p2 = (1.0 - s) * sqrt (1.0 - p1 * p1) + s * r * sin (f);
    vec3 nh = p1 * t1 + p2 * t2 + sqrt (max (0.0, 1.0 - p1 * p1 - p2 * p2)) * vh;
    vec3 h = normalize (vec3 (a.x * nh.x, a.y * nh.y, max (1e-4, nh.z)));
    vec3 out_ = reflect (-localView, h);

    if (out_.z > 0.0)
    {
        vec3 f0 = coat ? vec3 (0.04) : k.specular;
        vec3 F = f0 + (1.0 - f0) * pow (1.0 - max (dot (localView, h), 0.0), 5.0);
        float maskOut = (stretched (out_, a) - out_.z) / (2.0 * out_.z), maskIn = (stretched (localView, a) - localView.z) / (2.0 * localView.z);
        float weight = (1.0 + maskIn) / (1.0 + maskIn + maskOut);

        if (k.coated)
        {
            weight *= 2.0;

            if (! coat)
                F *= 1.0 - (0.04 + 0.96 * pow (1.0 - localView.z, 5.0));
        }

        vec3 ray = normalize (t * out_.x + b * out_.y + n * out_.z);

        if (dot (ray, facing) > 0.0)
        {
            mirrored = ray;
            mirroredShare = F * weight;
            sum += mirroredShare * min (trace (from, ray, self), vec3 (12.0));

            // 테와 러그처럼 쇠붙이가 모인 곳에서는 아래로 튄 빛이 다른 쇠붙이에 또 튀어 천장의 조명을 비춘다.
            if (int (tag.x + 0.5) == chrome && ray.y < 0.0)
                sum += mirroredShare * 0.45 * min (surroundings (vec3 (ray.x, -ray.y, ray.z)), vec3 (12.0));
        }
    }

    return sum;
}

#ifdef FIXED_PARTS
// 불기둥이 비추는 빛: 거친 면은 불꽃 위의 한 점을 골라 받고, 매끈한 면에는 불꽃이 그대로 비친다.
vec3 fireOn (Look k, vec3 v, vec3 n, vec3 facing, vec3 t, vec3 b, vec3 localView, vec3 mirrored, vec3 mirroredShare, bool polishedFloor)
{
    vec3 from = position + facing * 0.004, sum = vec3 (0);
    bool rough = min (k.roughness.x, k.roughness.y) > 0.25 && ! k.coated;
    vec2 u = spread (4u);
    int i = min (int (random() * float (numJets)), numJets - 1);
    const float wide = 0.62, tall = 3.6;
    vec2 flame = vec2 ((u.x * 2.0 - 1.0) * wide, u.y * tall);
    vec3 l = vec3 (jetPlace[i].x + flame.x, flame.y, jetDepth) - from;
    float d2 = dot (l, l), d = sqrt (d2);
    l /= d;

    if (dot (n, l) > 0.0 && dot (facing, l) > 0.0 && openWay (from, l, d, -1.0))
        sum += 3.0 * blaze (flame) * dot (n, l) * (float (numJets) * 2.0 * wide * tall) / max (d2, 0.15)
             * (rough ? directResponse (k, l, v, n, t, b, localView) : k.diffuse / PI) * (polishedFloor ? 0.6 : 1.0);

    // 마루에 비친 불꽃은 프레임마다 따로 그린다 (흔들리는 모양 그대로).
    if (! rough && ! polishedFloor && mirrored.z < -0.05)
    {
        float far = (jetDepth - from.z) / mirrored.z;
        vec3 at = from + mirrored * far;

        for (int j = 0; j < numJets; j++)
            if (abs (at.x - jetPlace[j].x) < 1.2 && openWay (from, mirrored, far, -1.0))
                sum += mirroredShare * blaze (vec2 (at.x - jetPlace[j].x, at.y));
    }

    return min (sum, vec3 (24.0));
}
#endif

#ifdef MOVING_PARTS
uniform float fire;               // 불기둥이 비추는 세기 (0이면 없음)

// 움직이는 것에는 기둥마다 되비치는 쪽에 가장 가까운 점 하나의 빛으로 어림한다.
vec3 fireOn (Look k, vec3 v, vec3 n, vec3 facing, vec3 t, vec3 b, vec3 localView)
{
    vec3 sum = vec3 (0), r = reflect (-v, n);
    k.roughness = max (k.roughness, vec2 (0.14));

    for (int i = 0; i < numJets; i++)
    {
        vec3 foot = vec3 (jetPlace[i].x, 0.0, jetDepth) - position;
        float along = clamp ((r.y * dot (foot, r) - foot.y) / max (1.0 - r.y * r.y, 0.02), 0.4, 2.6);
        vec3 l = foot + vec3 (0.0, along, 0.0);
        float d2 = dot (l, l);
        l /= sqrt (d2);

        if (dot (n, l) > 0.0 && dot (facing, l) > 0.0)
            sum += blazeColour * (17.0 / d2) * directResponse (k, l, v, n, t, b, localView) * dot (n, l);
    }

    return sum * fire;
}
#endif

// 연무 속의 빛줄기: 시선 위의 한 점에서 빛을 모은다.
vec3 haze (vec3 ray, float distance_)
{
    float reach = min (distance_, 10.0), t = reach * spread (3u).x;
    vec3 x = eye + ray * t, sum = vec3 (0);

    for (int i = 0; i < numLights; i++)
    {
        const float g = 0.55;
        vec3 l, c = lightAt (i, x, l);

        if (! isDark (c))
            sum += c * (1.0 - g * g) / (4.0 * PI * pow (1.0 + g * g - 2.0 * g * dot (l, ray), 1.5)) * shadow (i, x);
    }

    return sum * reach * 0.016;
}

void main()
{
    int material = int (tag.x + 0.5);
    seed = hash (uint (gl_FragCoord.x) + hash (uint (gl_FragCoord.y) + hash (uint (pass) + 91u)));
    shadowJitter = vec2 (random(), random()) * 2.0 - 1.0;

    vec3 ray = position - eye, sum = vec3 (0);

#ifdef OVERLAY
    // 앞면만 한 번 얹는다.
    if (dot (meshNormal, ray) >= 0.0)
        discard;
#endif

    float distance_ = length (ray);
    ray /= distance_;

    vec3 fromLight[numLights], fromFire = vec3 (0);

    for (int i = 0; i < numLights; i++)
        fromLight[i] = vec3 (0);

    if (material == sky)
    {
        sum = skyColour (ray);
    }
    else if (material == lamp)
    {
        sum = (tag.y > 0.5 ? vec3 (1.0, 0.46, 0.15) : vec3 (1.0, 0.66, 0.34)) * 22.0;
    }
    else
    {
        vec3 v = -ray, n = normalize (meshNormal), tangent = normalize (meshTangent);

        if (dot (n, v) < 0.0)
            n = -n;

        vec3 facing = n;
        float object = floor (tag.y);
        Look k = lookOf (material, object, tangent, n);

        vec3 t = normalize (tangent - n * dot (tangent, n)), b = cross (n, t);
        vec3 localView = vec3 (dot (v, t), dot (v, b), max (dot (n, v), 1e-3));

#ifndef RESTING_CYMBALS
        for (int i = 0; i < numLights; i++)
        {
            vec3 l, c = lightAt (i, position, l);

            if (dot (n, l) <= 0.0 || dot (facing, l) <= 0.0 || isDark (c) || shadow (i, position + facing * 0.0025) <= 0.0)
                continue;

            fromLight[i] = c * directResponse (k, l, v, n, t, b, localView) * dot (n, l);
        }
#endif

        bool done = false;

#ifdef MOVING_PARTS
        if (pivot.w > 0.5 && material == cymbal)
        {
            // 심벌: 가만히 있을 때의 같은 자리에서 가져온다. 끝에서 바깥을 읽지 않게 가운데로 조금 당긴다.
            vec4 c = restView * vec4 (mix (restPosition, pivot.xyz, 0.018), 1.0);
            vec4 glow = textureLod (restGlow, c.xy / c.w * 0.5 + 0.5, 0.0);

            if (glow.a > 0.04)
            {
                sum += glow.rgb / glow.a;
                done = true;
            }
        }

        if (! done && k.roughness.x > 0.33 && ! k.coated)
        {
            // 작고 무광인 것(스틱, 비터)은 방향으로만 어림한다. 광선을 몇 개 안 쏘면 무늬가 생긴다.
            float up = n.y * 0.5 + 0.5;
            vec3 ambient = mix (vec3 (0.050, 0.038, 0.030), vec3 (0.34, 0.30, 0.25), up * up)
                         + vec3 (0.12, 0.055, 0.022) * max (-n.z, 0.0) + vec3 (0.10, 0.105, 0.12) * max (n.z, 0.0);
            sum += (k.diffuse + 0.03) * ambient * 1.25 * k.open;
            done = true;
        }

        if (onStage)
        {
            sum *= backShare;

            for (int i = 0; i < numLights; i++)
                fromLight[i] *= backShare;

            // 비스듬히 보이는 가장자리는 뒤의 밝은 하늘을 되비친다. 화소 두엇의 폭으로 고르게 (더 가늘면 점선처럼 끊긴다).
            float edge = 0.62 * smoothstep (0.45, 0.85, 1.0 - clamp (dot (facing, v), 0.0, 1.0));
            fromLight[0] += backGlow * edge * (0.25 + 0.5 * k.diffuse) * mix (0.3, 1.0, k.open) * smoothstep (-0.5, 0.3, n.y * 0.6 - n.z * 0.4 + 0.25);

            for (int i = 0; i < numShowLights; i++)
            {
                vec3 l = showPosition[i] - position;
                float d2 = dot (l, l);
                l /= sqrt (d2);

                if (dot (n, l) > 0.0 && dot (facing, l) > -0.15)
                    fromLight[0] += showColour[i] / d2 * directResponse (k, l, v, n, t, b, localView) * dot (n, l) * mix (0.35, 1.0, k.open);
            }
        }
#endif

        vec3 mirrored = facing, mirroredShare = vec3 (0);

        if (! done)
            sum += indirect (k, n, facing, t, b, localView, material == cymbal ? object : -1.0, mirrored, mirroredShare);

#ifdef FIXED_PARTS
        fromFire = fireOn (k, v, n, facing, t, b, localView, mirrored, mirroredShare, material == ground && k.coated);
#elif defined (MOVING_PARTS)
        if (fire > 0.0 && ! onStage)
            fromLight[0] += fireOn (k, v, n, facing, t, b, localView);
#endif
    }

#ifdef RESTING_CYMBALS
    colour = vec4 (min (sum, vec3 (60.0)), 1.0);    // 연무는 움직인 자리에서 다시 얹는다
#else
    float clear = exp (-distance_ * 0.018);
    vec3 fog = haze (ray, distance_);

 #ifdef FIXED_PARTS
    colour[0] = vec4 (min (sum * clear + fog, vec3 (24.0)), 1.0);

    for (int i = 0; i < numLights; i++)
        colour[i + 1] = vec4 (min (fromLight[i] * clear, vec3 (24.0)), 1.0);

    colour[numLights + 1] = vec4 (fromFire * clear, 1.0);
 #else
    sum *= ambientGain;

    for (int i = 0; i < numLights; i++)
        sum += fromLight[i];

    colour = vec4 (min (sum * clear + fog * ambientGain, vec3 (60.0)), 0.0);    // 알파는 객석 쪽이 보이는 몫이다

  #ifdef OVERLAY
    vec4 was = texelFetch (behind, ivec2 (gl_FragCoord.xy), 0);
    colour = (min (colour, vec4 (24.0)) - vec4 (min (was.rgb, vec3 (24.0)), was.a)) * share;
  #endif
 #endif
#endif
}
)glsl";

std::string replaced (std::string text, const std::string& from, const std::string& to)
{
    for (auto at = text.find (from); at != std::string::npos; at = text.find (from, at + to.size()))
        text.replace (at, from.size(), to);

    return text;
}

} // namespace

//==============================================================================
std::string meshVertex (Placing placing)
{
    const auto* define = placing == Placing::skinned ? "#define SKINNED\n" : placing == Placing::instanced ? "#define INSTANCED\n" : "";
    return std::string (version) + define + "const int maxBones = " + std::to_string (maxBones) + R"glsl(;
layout (location = 0) in vec3 inPosition;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec3 inTangent;
layout (location = 3) in vec3 inLocal;
layout (location = 4) in vec2 inTag;

uniform mat4 view;            // 세계 → 화면

#ifdef SKINNED
layout (location = 5) in vec3 inBones;        // 뼈 둘의 번호, 둘째 뼈의 몫
uniform mat4 bones[maxBones];
#elif defined (INSTANCED)
layout (location = 5) in mat4 inModel;
layout (location = 9) in vec4 inColour;
flat out vec4 tint;
#else
uniform mat4 model;           // 놓인 자리 → 움직인 자리
#endif

out vec3 position, meshNormal, meshTangent, local, restPosition;
flat out vec2 tag;
invariant gl_Position;

void main()
{
#ifdef SKINNED
    mat4 model = bones[int (inBones.x + 0.5)] * (1.0 - inBones.z) + bones[int (inBones.y + 0.5)] * inBones.z;
#elif defined (INSTANCED)
    mat4 model = inModel;
    tint = inColour;
#endif

    vec4 moved = model * vec4 (inPosition, 1.0);
    position = moved.xyz;
    restPosition = inPosition;
    meshNormal = mat3 (model) * inNormal;
    meshTangent = mat3 (model) * inTangent;
    local = inLocal;
    tag = inTag;
    gl_Position = view * moved;
}
)glsl";
}

std::string depthOnly()
{
    return std::string (version) + "void main() {}\n";
}

std::string surface (Lighting lighting, int numCylinders, int numDiscs)
{
    const auto* define = lighting == Lighting::fixedParts ? "#define FIXED_PARTS\n"
                       : lighting == Lighting::restingCymbals ? "#define RESTING_CYMBALS\n"
                       : lighting == Lighting::overlay ? "#define MOVING_PARTS\n#define OVERLAY\n" : "#define MOVING_PARTS\n";
    auto text = std::string (version) + define + noise + lights + surfaceInputs + stage + tracing + blazing + materials + surfaceMain;
    text = replaced (std::move (text), "NUM_CYLINDERS", std::to_string (numCylinders));
    return replaced (std::move (text), "NUM_DISCS", std::to_string (numDiscs));
}

std::string relight()
{
    return std::string (version) + noise + lights + stage + R"glsl(
in vec3 position, meshNormal, meshTangent, local, restPosition;
flat in vec2 tag;
layout (location = 0) out vec4 colour;

uniform sampler2D baked[numLights + 2];
uniform sampler2DArray movingShadow;
uniform vec3 eye;
uniform vec3 lightGain[numLights];
uniform vec3 ambientGain, hazeGain, skyGain;
uniform float fire;                           // 불기둥이 비추는 세기
uniform vec3 standing[3];                     // 밴드가 선 자리. 발밑은 어둡고 둘레에 색 조명이 떨어진다
uniform vec3 pool[3];                         // 그 조명의 색

bool isDark (vec3 c)     { return c.x + c.y + c.z < 1e-4; }
float dither (vec2 p)    { return fract (52.9829189 * fract (dot (p, vec2 (0.06711056, 0.00583715)))); }

void main()
{
    ivec2 at = ivec2 (gl_FragCoord.xy);
    vec3 n = normalize (meshNormal);

    if (dot (n, eye - position) < 0.0)
        n = -n;

    vec3 p = position + n * 0.0025, sum = texelFetch (baked[0], at, 0).rgb;
    int material = int (tag.x + 0.5);
    bool outside = material == 0;
    sum *= outside ? hazeGain : ambientGain;

    if (outside)
    {
        colour = vec4 (sum + horizon (normalize (position - eye)) * skyGain * 0.15, 1.0);
        return;
    }

    if (material == 8)
        for (int i = 0; i < 3; i++)
        {
            float roughness;
            vec2 d = position.xz - standing[i].xz;
            float d2 = dot (d, d);
            sum += floorColour (position, roughness) * pool[i] * exp (-d2 / 0.75);
            sum *= 1.0 - 0.75 * exp (-d2 / 0.07);
        }

    if (fire > 0.0)
        sum += texelFetch (baked[numLights + 1], at, 0).rgb * fire;

    vec2 jitter = vec2 (dither (gl_FragCoord.xy), dither (gl_FragCoord.yx + 17.0)) * 2.0 - 1.0;

    for (int i = 0; i < numLights; i++)
    {
        // 어차피 닿지 않는 조명의 그림자는 찾지 않는다.
        vec3 q, lit = texelFetch (baked[i + 1], at, 0).rgb;

        if (isDark (lit))
            continue;

        bool hidden = lightSpace (i, p, q) && lightDistance (q.z) >= shadowDepth (movingShadow, q.xy, i, 2048, jitter) + 0.0045;

        if (! hidden)
            sum += lit * lightGain[i];
    }

    colour = vec4 (sum, 0.0);
}
)glsl";
}

std::string crowd()
{
    return std::string (version) + noise + lights + stage + R"glsl(
in vec3 position, meshNormal, meshTangent, local, restPosition;
flat in vec2 tag;
flat in vec4 tint;                            // 옷의 색. w가 1이면 스스로 빛나고, 0과 1 사이면 꽃가루다
layout (location = 0) out vec4 colour;

uniform sampler2D baked;                      // 미리 그린 나머지 빛. 관객이 선 곳은 하늘만 그려져 있다
uniform vec3 eye;
uniform vec3 hazeGain, skyGain, wash;
uniform vec3 paperLight, paperBack[3];        // 꽃가루에 고르게 닿는 빛과, 은박에 되비치는 조명 셋

void main()
{
    vec3 ray = position - eye;
    float away = length (ray);
    ray /= away;

    if (tint.w > 0.2 && tint.w < 0.5)
    {
        const vec3 lampAt[3] = vec3[3] (vec3 (-3.8, 4.4, -8.2), vec3 (3.8, 4.4, -8.2), vec3 (-1.5, 4.1, 1.5));
        vec3 n = normalize (meshNormal);
        n = dot (n, ray) > 0.0 ? -n : n;

        vec3 bounced = reflect (ray, n), sum = tint.rgb * paperLight * (0.45 + 0.55 * abs (n.y));

        for (int i = 0; i < 3; i++)
        {
            vec3 l = normalize (lampAt[i] - position);
            sum += tint.rgb * paperBack[i] * (0.30 * abs (dot (n, l)) + 5.0 * pow (max (dot (bounced, l), 0.0), 22.0));
        }

        colour = vec4 (sum * exp (-away * 0.018), 0.0);
        return;
    }

    if (tint.w > 0.5)
    {
        // 응원봉과 전구: 가운데가 희고 가장자리가 제 색이다.
        float facing = abs (dot (normalize (meshNormal), ray));
        float white = max (tint.r, max (tint.g, tint.b)) * 0.20 * facing * facing;
        colour = vec4 (tint.rgb + white, 1.0);
        return;
    }

    int material = int (tag.x + 0.5);
    float open = clamp ((fract (tag.y) - 0.05) / 0.9, 0.0, 1.0);
    vec3 n = normalize (meshNormal);
    vec3 albedo = material == 15 ? vec3 (0.42, 0.25, 0.18) : material == 17 ? tint.rgb * 0.25 + 0.012 : tint.rgb;

    // 무대에서 넘어온 빛과, 뒤의 하늘빛이 테두리에 걸린 것
    vec3 toStage = normalize (vec3 (0.0, 2.6, -2.0) - position);
    float d = max (1.0, -position.z - 3.0);
    vec3 light = wash * max (dot (n, toStage) * 0.8 + 0.2, 0.0) * open / (d * 0.55 + 0.45);
    vec3 sum = albedo * light + skyGain * 0.045 * pow (1.0 - abs (dot (n, ray)), 3.0) * max (n.y + 0.4, 0.0);

    // 뒤로 갈수록 빛 안개에 잠긴다: 앞줄은 검은 실루엣이고, 밴드의 어두운 등이 그 앞에 떠 보인다.
    sum += skyGain * 0.046 * smoothstep (5.5, 12.0, away);

    // 그 앞의 연무는 미리 그린 하늘에서 하늘을 뺀 것이다.
    vec3 fog = max (texelFetch (baked, ivec2 (gl_FragCoord.xy), 0).rgb - skyColour (ray) * exp (-40.0 * 0.018), vec3 (0));
    colour = vec4 (sum * exp (-away * 0.018) + fog * hazeGain, 1.0);
}
)glsl";
}

namespace
{

// 연무 속의 빛줄기와 무대 앞 끝에서 솟는 것. eye에서 ray 쪽을 볼 때 더해지는 빛
const char* const glowing = R"glsl(
uniform vec3 beamFrom[numBeams], beamDirection[numBeams];
uniform vec4 beamColour[numBeams];            // w는 퍼지는 각도의 탄젠트
uniform float drift;                          // 연무가 흐른 정도

// 무대 앞 끝에서 솟는 것: 불기둥(x가 0)이나 연기(1), 솟은 지 몇 초(음수면 없음), 세기, 서 있는 z
uniform vec4 jet;
#ifndef HAS_JETS
uniform vec2 jetPlace[6];                     // x와, 저마다 다르게 하는 값
#endif
uniform vec3 smokeLight;

vec3 flame (vec2 p, float age, float seed)
{
    float tall = 3.5 * jet.z * (1.0 - exp (-age * 11.0)), up = p.y / tall;

    if (p.y < 0.0 || up > 1.25)
        return vec3 (0);

    // 위로 빠르게 흐르는 소용돌이에 휘고 뜯긴다.
    float rise = age * 6.5;
    float bend = cloud (vec2 (p.x * 1.1 + seed, p.y * 1.0 - rise * 0.8)) - 0.5, rough = cloud (vec2 (p.x * 3.4 - seed, p.y * 1.9 - rise * 1.6));
    float x = p.x + bend * 0.95 * smoothstep (0.0, 0.7, up) * (0.4 + up);
    float width = 0.13 + 0.62 * pow (clamp (up, 0.0, 1.0), 0.70) * (1.0 - 0.50 * up);
    float body = 1.0 - abs (x) / width + (rough - 0.50) * (0.9 + 2.1 * up) - 0.80 * up * up;

    // 꺼질 때는 밑에서부터 끊겨 올라간다.
    float cut = (age - 0.62) * 4.2;
    body -= 2.2 * ramp (cut + 0.9, cut - 0.5, p.y) * step (0.0, age - 0.50);

    float hot = clamp (body, 0.0, 1.0);
    vec3 c = mix (vec3 (0.95, 0.10, 0.008), vec3 (1.0, 0.36, 0.045), ramp (0.05, 0.40, hot));
    c = mix (c, vec3 (1.0, 0.70, 0.26), ramp (0.35, 0.85, hot));
    return c * (hot * (1.3 + 6.5 * hot)) * ramp (1.8, 0.9, age);
}

vec3 smoke (vec2 p, float age, float seed)
{
    float tall = 4.6 * jet.z * (1.0 - exp (-age * 5.5)), up = p.y / tall;

    if (p.y < 0.0 || up > 1.4)
        return vec3 (0);

    float rise = 5.0 * (1.0 - exp (-age * 2.2)) + age * 0.5;
    float puff = cloud (vec2 (p.x * 1.5 + seed, p.y * 1.0 - rise)), fine = cloud (vec2 (p.x * 3.9 - seed, p.y * 2.7 - rise * 1.5));
    float width = 0.09 + 0.24 * up + 0.22 * age * (0.3 + up);
    float x = (p.x + (puff - 0.5) * 0.55 * up) / width;
    float thick = exp (-x * x * 1.5) * (0.25 + 1.35 * puff * fine * 2.0) * ramp (1.35, 0.65, up + (puff - 0.5) * 0.5);
    return smokeLight * thick * exp (-max (age - 0.35, 0.0) * 1.35) * ramp (0.0, 0.08, age);
}

vec3 glowAlong (vec3 eye, vec3 ray)
{
    vec3 sum = vec3 (0);

    for (int i = 0; i < numBeams; i++)
    {
        // 시선과 빛줄기의 축이 가장 가까운 곳에서 얼마나 떨어져 있는지로 밝기를 어림한다.
        vec3 d = beamDirection[i], o = eye - beamFrom[i];
        float b = dot (ray, d), c = dot (ray, o), f = dot (d, o), k = max (1.0 - b * b, 1e-3);
        float along = (f - b * c) / k, away = (b * f - c) / k;

        if (along < 0.05)
        {
            along = 0.05;
            away = b * along - c;
        }

        if (away <= 0.0)
            continue;

        float radius = 0.045 + along * beamColour[i].w, miss = length (o + ray * away - d * along) / radius;

        // 빛줄기에서 멀면 더할 것이 없다.
        if (miss > 3.5 || along > 13.0)
            continue;

        float smoke = 0.70 + 0.60 * cloud (vec2 (along * 1.3 - drift, float (i) * 7.0 + miss * 0.5));
        float source = exp (-along * 3.0) * 1.5;
        sum += beamColour[i].rgb * (exp (-miss * miss * 1.7) * smoke / (0.55 + along * 0.55) / max (sqrt (k), 0.25) * 0.30 + source * exp (-miss * miss * 0.6) * 0.5)
             * ramp (13.0, 7.0, along);
    }

    if (jet.y >= 0.0 && ray.z < -0.05)
    {
        vec3 p = eye + ray * ((jet.w - eye.z) / ray.z);

        for (int i = 0; i < 6; i++)
        {
            // 가운데에서 바깥으로 조금씩 늦게 솟는다.
            float age = jet.y - abs (jetPlace[i].x) * 0.016;
            vec2 from = vec2 (p.x - jetPlace[i].x, p.y);

            if (age > 0.0 && abs (from.x) < 1.6)
                sum += jet.x < 0.5 ? flame (from, age, jetPlace[i].y) : smoke (from, age, jetPlace[i].y);
        }
    }

    return sum;
}
)glsl";

} // namespace

std::string beams (int numBeams)
{
    return std::string (version) + noise + "const int numBeams = " + std::to_string (numBeams) + ";\n" + glowing + R"glsl(
in vec2 uv;
uniform vec3 eye, right, up, forward;         // 화면의 축. right와 up에는 화면 절반의 탄젠트가 곱해져 있다
layout (location = 0) out vec4 colour;

void main()
{
    // 쌓인 그림의 알파가 객석 쪽이 보이는 몫이라, 드럼과 밴드 앞에는 얹히지 않는다 (섞기: 알파 x 새 빛 + 있던 것).
    colour = vec4 (glowAlong (eye, normalize (forward + right * (uv.x * 2.0 - 1.0) + up * (uv.y * 2.0 - 1.0))), 0.0);
}
)glsl";
}

std::string mirror (int numBeams, int numCylinders, int numDiscs)
{
    auto text = std::string (version) + noise + "const int numBeams = " + std::to_string (numBeams) + ";\n" + stage + R"glsl(
uniform vec4 cylinderTop[NUM_CYLINDERS], cylinderAxis[NUM_CYLINDERS], discCentre[NUM_DISCS], discNormal[NUM_DISCS];
)glsl" + blazing + glowing + R"glsl(
in vec2 uv;
uniform vec3 eye, right, up, forward;
uniform sampler2D depthMap;                   // 마지막으로 겹쳐 그린 것의 깊이
uniform vec2 nearFar;
uniform vec3 standing[3];                     // 밴드가 선 자리
uniform vec3 skyGain, stickGlow;              // 객석 뒤의 하늘, 응원봉 물결의 빛
uniform float scale;                          // 겹쳐 그린 수
layout (location = 0) out vec4 colour;

// 밴드에 가리지 않고 보이는 몫. 한 사람을 선 기둥으로 본다.
float pastBand (vec3 p, vec3 ray)
{
    float open = 1.0;

    for (int i = 0; i < 3; i++)
    {
        vec2 to = standing[i].xz - p.xz, d = ray.xz;
        float t = dot (to, d) / max (dot (d, d), 1e-5);
        float y = p.y + ray.y * t, girth = y < 0.85 ? 0.13 : 0.19;

        if (t > 0.0 && y < 1.70)
            open *= max (ramp (girth - 0.05, girth + 0.09, length (to - d * t)), ramp (1.55, 1.70, y));
    }

    return open;
}

void main()
{
    float depth = texelFetch (depthMap, ivec2 (gl_FragCoord.xy), 0).r * 2.0 - 1.0;
    float away = 2.0 * nearFar.x * nearFar.y / (nearFar.y + nearFar.x - depth * (nearFar.y - nearFar.x));
    vec3 line = forward + right * (uv.x * 2.0 - 1.0) + up * (uv.y * 2.0 - 1.0), p = eye + line * away, ray = normalize (line);
    vec2 rug = abs (p.xz - vec2 (0.18, -0.22));
    colour = vec4 (0);

    if (abs (p.y) > 0.018 || p.z < -4.86 || abs (p.x) > 7.0 || (rug.x < 1.72 && rug.y < 1.28))
        return;

    // 매끈한 칠과 그 밑의 나뭇결, 두 겹으로 비친다. 광선마다 면을 조금씩 기울여 번지게 한다.
    float turn = fract (52.9829189 * fract (dot (gl_FragCoord.xy, vec2 (0.06711056, 0.00583715))));
    float grainy = 0.10 + 0.10 * cloud (p.xz * vec2 (30.0, 2.0)), face = -ray.y;
    vec3 sum = vec3 (0);
    const int rays = 20, half_ = rays / 2;

    for (int i = 0; i < rays; i++)
    {
        bool coat = i < half_;
        float r = sqrt ((float (i % half_) + turn) / float (half_)), a = 6.2831853 * (float (i) * 0.618034 + turn), wide = coat ? 0.028 : grainy * 0.60;
        vec3 n = normalize (vec3 (r * cos (a) * wide, 1.0, r * sin (a) * wide)), q = reflect (ray, n);
        float share = coat ? 0.04 + 0.96 * pow (1.0 - face, 5.0) : 0.05 + 0.20 * pow (1.0 - face, 5.0);
        float far = q.z < -1e-3 ? (jetDepth - p.z) / q.z : 30.0;

        float open = pastBand (p, q);

        if (q.y <= 0.0 || open < 0.01 || ! openWay (p + vec3 (0.0, 0.004, 0.0), q, far, -1.0))
            continue;

        vec3 seen = glowAlong (p, q) + horizon (q) * skyGain * 0.15;

        if (q.z < -1e-3)
        {
            float y = p.y + q.y * (-7.2 - p.z) / q.z - 1.25;
            seen += stickGlow * exp (-y * y * 9.0);
        }

        sum += min (seen, vec3 (14.0)) * share * open;
    }

    colour = vec4 (sum / float (half_) * exp (-away * 0.018) * scale, 0.0);
}
)glsl";
    text = replaced (std::move (text), "NUM_CYLINDERS", std::to_string (numCylinders));
    return replaced (std::move (text), "NUM_DISCS", std::to_string (numDiscs));
}

std::string screenVertex()
{
    return std::string (version) + R"glsl(
out vec2 uv;

void main()
{
    uv = vec2 ((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4 (uv * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";
}

std::string addEight()
{
    return std::string (version) + R"glsl(
uniform sampler2D source[8];
uniform float scale;
layout (location = 0) out vec4 colour[8];

void main()
{
    for (int i = 0; i < 8; i++)
        colour[i] = vec4 (texelFetch (source[i], ivec2 (gl_FragCoord.xy), 0).rgb * scale, 1.0);
}
)glsl";
}

std::string addOne()
{
    return std::string (version) + R"glsl(
uniform sampler2D source;
layout (location = 0) out vec4 colour;

void main()
{
    vec4 c = texelFetch (source, ivec2 (gl_FragCoord.xy), 0);
    colour = vec4 (min (c.rgb, vec3 (24.0)), c.a);
}
)glsl";
}

std::string shrink()
{
    return std::string (version) + R"glsl(
in vec2 uv;
uniform sampler2D source;
uniform float scale;
uniform vec2 texel;
layout (location = 0) out vec4 colour;

void main()
{
    vec3 sum = vec3 (0);
    float total = 0.0;

    for (int y = -2; y <= 2; y++)
        for (int x = -2; x <= 2; x++)
        {
            float w = exp (-float (x * x + y * y) * 0.35);
            sum += textureLod (source, uv + vec2 (x, y) * texel, 0.0).rgb * w;
            total += w;
        }

    colour = vec4 (sum / total * scale, 1.0);
}
)glsl";
}

std::string develop()
{
    return std::string (version) + R"glsl(
in vec2 uv;
uniform sampler2D source;
uniform sampler2D glow[5];
uniform float scale, exposure;
uniform vec2 room;            // 쌓은 그림이 화면보다 넓은 배율
uniform vec4 nudge;           // 카메라의 흔들림: 옮긴 양(화면 높이의 몫), 돌린 각도, 당긴 배율
layout (location = 0) out vec4 colour;

// 아주 밝은 점이 둘레로 번지지 않게 눌러서 섞는다.
vec3 pressed (vec3 v)         { return v / (1.0 + max (v.r, max (v.g, v.b))); }
vec3 released (vec3 v)        { return v / max (1.0 - max (v.r, max (v.g, v.b)), 1e-3); }

// 화소 사이의 자리를 또렷하게 읽는다 (Catmull-Rom, 둘레 열여섯 화소).
vec3 sharp (vec2 at)
{
    vec2 whole = floor (at - 0.5), f = at - 0.5 - whole;
    vec2 w[4] = vec2[4] (f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f), f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f));
    ivec2 last = textureSize (source, 0) - 1;
    vec3 total = vec3 (0), low = vec3 (1), high = vec3 (0);

    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            vec3 c = pressed (texelFetch (source, clamp (ivec2 (whole) + ivec2 (x - 1, y - 1), ivec2 (0), last), 0).rgb * scale);
            total += c * w[x].x * w[y].y;

            // 가장 가까운 네 화소보다 밝거나 어두워지지 않게 한다 (밝은 조명 둘레에 점이 튄다).
            if (x == 1 || x == 2)
                if (y == 1 || y == 2)
                {
                    low = min (low, c);
                    high = max (high, c);
                }
        }

    return released (clamp (total, low, high));
}

// 필름처럼 밝은 곳을 누른다 (ACES 어림).
vec3 filmic (vec3 v)
{
    v = mat3 (0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777) * v;
    v = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
    return clamp (mat3 (1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602) * v, 0.0, 1.0);
}

void main()
{
    // 읽어 가는 쪽은 맨 윗줄부터 받는다.
    vec2 where = vec2 (uv.x, 1.0 - uv.y);

    // 이 화소가 넓게 그린 그림의 어디인지
    vec2 shape = vec2 (textureSize (source, 0)) / room;
    vec2 q = (where - 0.5) * vec2 (shape.x / shape.y, 1.0) / nudge.w;
    q = vec2 (q.x * cos (nudge.z) - q.y * sin (nudge.z), q.x * sin (nudge.z) + q.y * cos (nudge.z)) + nudge.xy;
    vec2 from = q * vec2 (shape.y / shape.x, 1.0) / room + 0.5;

    vec3 c = sharp (from * vec2 (textureSize (source, 0)));
    vec3 b = textureLod (glow[0], from, 0.0).rgb * 0.22 + textureLod (glow[1], from, 0.0).rgb * 0.22 + textureLod (glow[2], from, 0.0).rgb * 0.20
           + textureLod (glow[3], from, 0.0).rgb * 0.20 + textureLod (glow[4], from, 0.0).rgb * 0.16;
    c = mix (c, b, 0.085);

    // 가장자리를 조금 어둡게
    q = (where - 0.5) * vec2 (1.0, 0.8);
    float t = clamp ((dot (q, q) - 0.10) / 0.32, 0.0, 1.0);
    c *= mix (1.0, 0.45, t * t * (3.0 - 2.0 * t));

    c = filmic (c * exposure);
    c = mix (c * 12.92, 1.055 * pow (max (c, vec3 (1e-5)), vec3 (1.0 / 2.4)) - 0.055, step (0.0031308, c));

    // 어두운 곳에 띠가 지지 않게 아주 옅은 점을 섞는다.
    float n = fract (52.9829189 * fract (dot (gl_FragCoord.xy, vec2 (0.06711056, 0.00583715))));
    colour = vec4 (c + (n - 0.5) / 255.0, 1.0);
}
)glsl";
}

} // namespace sceneshaders
