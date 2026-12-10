// NightSky: the real night sky for SA 1.0 (US), an ASI plugin.
//
// The game draws twelve stars, always in the same places, and a moon that
// hangs low due south, its phase the day of the month. NightSky draws the
// sky over the place the camera is, at the game's time and date:
//
//  - the stars the eye sees (src/stars.inc, from the Yale Bright Star
//    Catalogue: 8,404 to magnitude 6.5), where they are, as bright as they
//    are and of their colour, turning through the night, dimmer near the
//    horizon, fewer under the cities' lights, more the higher you are (Mount
//    Chiliad's top, a tower's roof, a plane at night: less air and haze
//    above), twinkling;
//  - Mercury, Venus, Mars, Jupiter and Saturn where they are that night;
//  - the Milky Way where the sky is dark enough (the desert, the country,
//    not the cities), across the sky as it lies, its bright middle in
//    Sagittarius and the dark rift through Aquila and Cygnus;
//  - the moon where it is, rising and setting as it does, in its phase,
//    dimmed in a lunar eclipse on the real dates (9 December 1992);
//  - meteors: now and then one, and the year's showers on their nights
//    (the Perseids, the Geminids and the rest), from their radiants.
//
// What you see depends on where you are and what you've seen, as in life:
// the lights of the places around (the cities' cores brightest, the towns
// less, the country dark: the sky over you, and each place's glow low on the
// horizon towards it, seen from far off), the height (more stars above the
// air's haze), the moon (a bright one washes the faint stars and the Milky
// Way out), and the eyes' adaptation (out of a lit room or a city, the faint
// stars come out over a minute or so; bright lights take it away again).
//
// Where: the map is laid over California and Nevada (Los Santos on Los
// Angeles, San Fierro on San Francisco, Las Venturas on Las Vegas): the
// camera's place gives a latitude and longitude. When: the game's clock is
// Pacific time; the date is the story's (1 January 1992, the game's start,
// and a day more for each of the game's days: the seasons and the planets
// move on as the story does), or in SA-MP and open.mp today's, or a fixed
// one (NightSky.ini). Stars are placed for the date (precession from
// J2000).
//
// How: the game's CClouds::Render (00713950) is called through NightSky,
// which draws the stars and the galaxy first with the game's own sprites
// (CSprite), then lets the game draw its moon and clouds: its moon's
// CSprite::CalcScreenCoors gets the moon's place, and the game's clock and
// day, for that moment, give its brightness and phase; its own stars are
// left out.

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "astro.h"

using namespace nightsky;

namespace {

// ---- the game (1.0 US)

struct RwV3d {
  float x, y, z;
};

// CClock: seconds (16 bits), minutes, hours; the calendar's day.
auto& g_seconds = *reinterpret_cast<uint16_t*>(0x00B70150);
auto& g_minutes = *reinterpret_cast<uint8_t*>(0x00B70152);
auto& g_hours = *reinterpret_cast<uint8_t*>(0x00B70153);
auto& g_day = *reinterpret_cast<uint8_t*>(0x00B70154);
// CStats: stat 134, the days passed in the game (an int stat).
auto& g_days_passed = *reinterpret_cast<int32_t*>(0x00B78E20 + 134 * 4);
auto& g_time_ms = *reinterpret_cast<uint32_t*>(0x00B7CB84);  // CTimer::m_snTimeInMilliseconds
// TheCamera's matrix (right, forward, up, position), or its placement.
auto& g_camera_matrix = *reinterpret_cast<float**>(0x00B6F03C);
float* const g_camera_pos = reinterpret_cast<float*>(0x00B6F02C);
// What the game's moon fades behind: the larger (CWeather).
auto& g_fog = *reinterpret_cast<float*>(0x00C81300);
auto& g_cloud = *reinterpret_cast<float*>(0x00C81304);
auto& g_area = *reinterpret_cast<int32_t*>(0x00B72914);  // CGame::currArea: 0 outside
auto& g_rw_engine = *reinterpret_cast<uint8_t**>(0x00C97B24);  // RwEngineInstance
auto& g_screen_h = *reinterpret_cast<int32_t*>(0x00C17048);     // RsGlobal.maximumHeight
auto& g_screen_w = *reinterpret_cast<int32_t*>(0x00C17044);     // RsGlobal.maximumWidth
auto& g_star_texture = *reinterpret_cast<void***>(0x00C3E000);  // gpCoronaTexture[0]
auto& g_sprite_flag = *reinterpret_cast<uint8_t*>(0x00C3E030);

using CalcScreenCoorsFn = bool(__cdecl*)(const RwV3d*, RwV3d*, float*, float*, bool, bool);
const auto CalcScreenCoors = reinterpret_cast<CalcScreenCoorsFn>(0x0070CE30);
CalcScreenCoorsFn g_moon_next = CalcScreenCoors, g_star_next[2] = {CalcScreenCoors, CalcScreenCoors};
using RenderSpriteFn = void(__cdecl*)(float, float, float, float, float, uint8_t, uint8_t, uint8_t, int16_t, float,
                                      uint8_t);
const auto RenderBufferedOneXLUSprite = reinterpret_cast<RenderSpriteFn>(0x0070E4A0);
const auto FlushSpriteBuffer = reinterpret_cast<void(__cdecl*)()>(0x0070CF20);
const auto InitSpriteBuffer = reinterpret_cast<void(__cdecl*)()>(0x0070CFB0);
// What each call NightSky takes went to before it (the game's, or another
// plugin's that took it first: a clouds mod), called on from NightSky's;
// each call's own, as another plugin may have taken one and not the other.
using RenderFn = void(__cdecl*)();
RenderFn g_clouds_next[2] = {reinterpret_cast<RenderFn>(0x00713950), reinterpret_cast<RenderFn>(0x00713950)};
int g_clouds_call = 1;  // the call being run (0 the mirror's, 1 the scene's)
void CloudsRender() { g_clouds_next[g_clouds_call](); }

// The calls NightSky takes: CClouds::Render's (two: the scene and its
// mirror), and in it CalcScreenCoors for the moon and for the game's stars.
constexpr uintptr_t kCloudsCalls[] = {0x0053DCA2, 0x0053DFA0};
constexpr uintptr_t kMoonCall = 0x00713ABB;
constexpr uintptr_t kStarCalls[] = {0x00713E81, 0x00713FB9};
// CTimeCycle::CalcColoursForPoint's call to CShadows::CalcPedShadowValues
// with the "sun" it has just set (a circle through the day, night or not):
// at night the moon's way instead, and the shadows as strong as its light.
constexpr uintptr_t kShadowCall = 0x005612AA;
using ShadowFn = void(__cdecl*)(float, float, float, float*, float*, float*, float*, float*, float*);
ShadowFn g_shadow_next = nullptr;
// The real-time shadows (0x707CA0, its one call): each turned toward the
// time cycle's "sun"; at night, while it runs, the moon's way instead (and
// the sun's put back after, for the coronas and the game's own sun).
constexpr uintptr_t kRealTimeShadowCall = 0x00706B68;
using RealTimeShadowFn = void(__cdecl*)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
RealTimeShadowFn g_rt_shadow_next = nullptr;
float g_shadow_light[3] = {0, 0, 0};  // the moon's way for the shadows this frame
bool g_shadow_light_on = false;
auto& g_sun_index = *reinterpret_cast<int32_t*>(0x00B79FD0);    // CTimeCycle::m_CurrentStoredValue
float* const g_sun_dirs = reinterpret_cast<float*>(0x00B7CA50);  // CTimeCycle::m_VectorToSun[16]
// CTimeCycle::m_CurrentColours: m_nShadowStrength, m_nLightShadowStrength, m_nPoleShadowStrength
uint16_t* const g_shadow_strength = reinterpret_cast<uint16_t*>(0x00B7C4A0 + 0x48);

enum : int {
  kRaster = 1, kAddressU = 3, kAddressV = 4, kZTest = 6, kZWrite = 8, kFilter = 9, kSrcBlend = 10, kDestBlend = 11,
  kVertexAlpha = 12, kFog = 14, kCull = 20,
};
constexpr int kBlendOne = 2, kAddressWrap = 1, kAddressClamp = 3, kFilterLinearMipLinear = 6, kCullNone = 1;

void RenderState(int state, uintptr_t value) {
  using Fn = int(__cdecl*)(int, uintptr_t);
  reinterpret_cast<Fn>(*reinterpret_cast<uintptr_t*>(g_rw_engine + 0x20))(state, value);
}
uintptr_t GetRenderState(int state) {
  using Fn = int(__cdecl*)(int, uintptr_t*);
  uintptr_t v = 0;
  reinterpret_cast<Fn>(*reinterpret_cast<uintptr_t*>(g_rw_engine + 0x24))(state, &v);
  return v;
}

// HD Sky's textures (NightSky.txd, beside the plugin) through the game's
// RenderWare, and its immediate-mode triangles.
struct RwTexture;  // (its raster first)
const auto StreamOpen = reinterpret_cast<void*(__cdecl*)(int, int, const void*)>(0x007ECEF0);
const auto StreamClose = reinterpret_cast<int(__cdecl*)(void*, void*)>(0x007ECE20);
const auto StreamFindChunk = reinterpret_cast<int(__cdecl*)(void*, uint32_t, uint32_t*, uint32_t*)>(0x007ED2D0);
const auto TexDictionaryStreamRead = reinterpret_cast<void*(__cdecl*)(void*)>(0x00804C30);
const auto TexDictionaryFindNamedTexture = reinterpret_cast<RwTexture*(__cdecl*)(void*, const char*)>(0x007F39F0);
const auto Im3DTransform = reinterpret_cast<void*(__cdecl*)(void*, uint32_t, void*, uint32_t)>(0x007EF450);
const auto Im3DRenderIndexed = reinterpret_cast<int(__cdecl*)(int, uint16_t*, int)>(0x007EF550);
const auto Im3DEnd = reinterpret_cast<int(__cdecl*)()>(0x007EF520);
constexpr uint32_t kIm3DFlags = 1 | 8 | 16;  // rwIM3D_VERTEXUV | VERTEXXYZ | VERTEXRGBA
constexpr int kTriList = 3;
struct Im3DVertex {  // RxObjSpace3DVertex (D3D9)
  float x, y, z, nx, ny, nz;
  uint32_t colour;  // ARGB
  float u, v;
};

// ---- settings (NightSky.ini, beside the plugin)

enum class DateMode { Story, Today, Fixed };
struct Settings {
  bool stars = true, planets = true, galaxy = true, moon = true, city_lights = true;
  bool adaptation = true, meteors = true, moonlight = true;
  bool hd = true;  // Style: HD (NASA's Milky Way, sharp stars) or SA (the game's own sprites)
  float moon_size = 2.0f;  // HD's moon, times its real size
  float meteor_test = 0;   // [Test] Meteors: so many a minute, whatever the night (pictures)
  bool debug = false;      // [Test] Debug: the eclipse's sums in the log every 2 s
  bool eclipse_eyes = true;  // staring at a solar eclipse hurts the eyes (single player)
  bool eclipse_notice = true;  // a day with an eclipse: a brief help box saying when, kept in the Brief (single player)
  bool moon_shadows = true;  // at night the shadows the moon casts
  DateMode date = DateMode::Story;
  int year = 1992, month = 1, day = 1;  // Fixed's date; Story's start
  float brightness = 1.0f;
} g_set;
bool g_multiplayer = false;
char g_txd_path[MAX_PATH];  // NightSky.txd, beside the plugin (HD)

void ReadSettings(HMODULE self) {
  char path[MAX_PATH];
  GetModuleFileNameA(self, path, MAX_PATH);
  if (char* dot = std::strrchr(path, '.'); dot && dot + 5 <= path + MAX_PATH) std::memcpy(dot, ".ini", 5);
  auto on = [&](const char* key, bool def) { return GetPrivateProfileIntA("NightSky", key, def, path) != 0; };
  g_set.stars = on("Stars", true);
  g_set.planets = on("Planets", true);
  g_set.galaxy = on("MilkyWay", true);
  g_set.moon = on("Moon", true);
  g_set.city_lights = on("CityLights", true);
  g_set.adaptation = on("EyeAdaptation", true);
  g_set.meteors = on("Meteors", true);
  g_set.moonlight = on("Moonlight", true);
  char text[64];
  GetPrivateProfileStringA("NightSky", "Date", "Story", text, sizeof text, path);
  g_set.date = !_stricmp(text, "Today") ? DateMode::Today : !_stricmp(text, "Fixed") ? DateMode::Fixed : DateMode::Story;
  g_set.year = GetPrivateProfileIntA("NightSky", "Year", 1992, path);
  g_set.month = std::clamp<int>(GetPrivateProfileIntA("NightSky", "Month", 1, path), 1, 12);
  g_set.day = std::clamp<int>(GetPrivateProfileIntA("NightSky", "Day", 1, path), 1, 31);
  GetPrivateProfileStringA("NightSky", "Style", "HD", text, sizeof text, path);
  g_set.hd = _stricmp(text, "SA") != 0;
  std::memcpy(g_txd_path, path, sizeof g_txd_path);
  if (char* dot = std::strrchr(g_txd_path, '.')) std::memcpy(dot, ".txd", 5);
  g_set.moon_shadows = on("MoonShadows", true);
  g_set.eclipse_eyes = on("EclipseEyes", true);
  g_set.eclipse_notice = on("EclipseNotice", true);
  GetPrivateProfileStringA("Test", "Meteors", "0", text, sizeof text, path);
  g_set.meteor_test = std::clamp(float(std::atof(text)), 0.0f, 600.0f);
  g_set.debug = GetPrivateProfileIntA("Test", "Debug", 0, path) != 0;
  GetPrivateProfileStringA("NightSky", "MoonSize", "2.0", text, sizeof text, path);
  g_set.moon_size = std::clamp(float(std::atof(text)), 0.5f, 4.0f);
  GetPrivateProfileStringA("NightSky", "Brightness", "1.0", text, sizeof text, path);
  g_set.brightness = std::clamp(float(std::atof(text)), 0.1f, 4.0f);
  // SA-MP and open.mp: the server sets the clock, and the date is today's.
  g_multiplayer = GetModuleHandleA("samp.dll") || GetModuleHandleA("omp-client.dll");
}

// ---- the sky's objects

constexpr double kPi = 3.14159265358979323846, kDeg = kPi / 180;
constexpr float kDistance = 100;  // from the camera, as the game's stars

float Clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
float Smooth(float a, float b, float x) {
  const float t = Clamp01((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

struct CatalogStar {
  float ra, dec, mag, bv;
};
const CatalogStar kCatalog[] = {
#include "stars.inc"
};

// What is drawn: its direction (of the date), magnitude, colour, twinkle.
struct Light {
  Vec3 j2000;                     // as catalogued
  float x = 0, y = 0, z = 0;      // of the date
  float mag = 0;
  float r = 1, g = 1, b = 1;
  float freq = 0, phase = 0;      // its twinkle (0: steady)
  float size = 1;                 // the galaxy's glow: bigger
};
std::vector<Light> g_stars, g_glow;
double g_precessed_for = -1;  // the date the directions are of

uint32_t g_seed = 0x5A17A5u;
float Random() {
  g_seed = g_seed * 1664525u + 1013904223u;
  return float(g_seed >> 8) * (1.0f / 16777216.0f);
}

// A star's colour from its B-V index.
void Colour(float bv, Light& l) {
  static const float kBv[] = {-0.3f, 0.0f, 0.3f, 0.6f, 0.9f, 1.3f, 1.8f};
  static const float kRgb[][3] = {{0.70f, 0.80f, 1.00f}, {0.85f, 0.91f, 1.00f}, {0.97f, 0.97f, 1.00f},
                                  {1.00f, 0.97f, 0.90f}, {1.00f, 0.91f, 0.76f}, {1.00f, 0.83f, 0.62f},
                                  {1.00f, 0.72f, 0.52f}};
  int i = 0;
  while (i < 5 && bv > kBv[i + 1]) i++;
  const float t = Clamp01((bv - kBv[i]) / (kBv[i + 1] - kBv[i]));
  l.r = kRgb[i][0] + (kRgb[i + 1][0] - kRgb[i][0]) * t;
  l.g = kRgb[i][1] + (kRgb[i + 1][1] - kRgb[i][1]) * t;
  l.b = kRgb[i][2] + (kRgb[i + 1][2] - kRgb[i][2]) * t;
}

void MakeSky() {
  g_stars.reserve(std::size(kCatalog));
  for (const CatalogStar& c : kCatalog) {
    Light l;
    l.j2000 = FromRaDec(c.ra, c.dec);
    l.mag = c.mag;
    Colour(c.bv, l);
    l.freq = 1.5f + 3.5f * Random();
    l.phase = float(2 * kPi) * Random();
    g_stars.push_back(l);
  }
  // The Milky Way: soft glows along the galactic plane, thicker and brighter
  // towards its middle (Sagittarius) and in Cygnus, darker in the rift.
  for (int n = 0; n < 1600;) {
    const float l = 360 * Random();
    const float dl = std::fabs(l > 180 ? l - 360 : l);
    float weight = 0.25f + 0.75f * std::exp(-(dl / 45) * (dl / 45)) + 0.35f * std::exp(-((l - 80) / 18) * ((l - 80) / 18)) +
                   0.25f * std::exp(-((l - 287) / 20) * ((l - 287) / 20));
    if (Random() > weight / 1.2f) continue;
    const float sigma = 4.0f + 7.0f * std::exp(-(dl / 22) * (dl / 22));
    // (a normal deviate, Box-Muller)
    const float u = std::max(Random(), 1e-6f), v = Random();
    const float b = sigma * std::sqrt(-2 * std::log(u)) * std::cos(float(2 * kPi) * v);
    if (l > 12 && l < 70 && b > -1.5f && b < 4.5f) weight *= 0.3f;  // the Great Rift
    Light g;
    g.j2000 = FromGalactic(l, b);
    g.mag = 0;  // (weighted below)
    g.r = 1.0f, g.g = 0.95f - 0.05f * std::exp(-(dl / 30) * (dl / 30)), g.b = 0.86f;
    g.freq = 0;
    g.phase = weight * (0.6f + 0.4f * Random()) * std::exp(-0.5f * (b / sigma) * (b / sigma));  // its brightness
    g.size = 4.5f + 3.0f * Random();
    g_glow.push_back(g);
    n++;
  }
}

void Precess(double jd) {
  if (std::fabs(jd - g_precessed_for) < 30) return;  // (a month moves them nothing)
  double m[3][3];
  Precession(jd, m);
  for (std::vector<Light>* list : {&g_stars, &g_glow})
    for (Light& l : *list) {
      const Vec3 v = Apply(m, l.j2000);
      l.x = float(v.x), l.y = float(v.y), l.z = float(v.z);
    }
  g_precessed_for = jd;
}

// ---- where and when

// The camera's place on the real map: a plane through the three cities'
// middles (the game's x east, y north) and their latitudes and longitudes.
void Where(float x, float y, double* lat, double* lon) {
  struct Anchor {
    double x, y, lat, lon;
  };
  static const Anchor a[3] = {
      {1800, -1600, 34.05, -118.25},  // Los Santos: Los Angeles
      {-2000, 500, 37.78, -122.42},   // San Fierro: San Francisco
      {2050, 1500, 36.12, -115.17},   // Las Venturas: Las Vegas
  };
  auto fit = [&](double v0, double v1, double v2, double out[3]) {
    const double det =
        a[0].x * (a[1].y - a[2].y) - a[0].y * (a[1].x - a[2].x) + (a[1].x * a[2].y - a[2].x * a[1].y);
    out[0] = (v0 * (a[1].y - a[2].y) - a[0].y * (v1 - v2) + (v1 * a[2].y - v2 * a[1].y)) / det;
    out[1] = (a[0].x * (v1 - v2) - v0 * (a[1].x - a[2].x) + (a[1].x * v2 - a[2].x * v1)) / det;
    out[2] = (a[0].x * (a[1].y * v2 - a[2].y * v1) - a[0].y * (a[1].x * v2 - a[2].x * v1) +
              v0 * (a[1].x * a[2].y - a[2].x * a[1].y)) /
             det;
  };
  static double flat[3], flon[3];
  static const bool once = (fit(a[0].lat, a[1].lat, a[2].lat, flat), fit(a[0].lon, a[1].lon, a[2].lon, flon), true);
  (void)once;
  *lat = flat[0] * x + flat[1] * y + flat[2];
  *lon = flon[0] * x + flon[1] * y + flon[2];
}

// The places that light the night (the game's x, y; how bright; how far
// their light reaches): the cities' cores, their spread and airports, the
// towns. Over one, the sky is washed out; from afar, its glow lies low on
// the horizon towards it.
struct LightPlace {
  float x, y, bright, reach;
};
constexpr LightPlace kLights[] = {
    {1500, -1600, 1.0f, 600},  {1900, -1700, 0.8f, 1300}, {500, -1700, 0.6f, 600}, {1800, -2450, 0.6f, 400},  // Los Santos
    {-1900, 900, 1.0f, 500},   {-2100, 400, 0.8f, 1000},  {-1350, -150, 0.5f, 400},                         // San Fierro
    {2050, 1500, 1.2f, 500},   {1900, 1900, 0.8f, 1000},  {1500, 1450, 0.5f, 400},                          // Las Venturas
    {2300, 60, 0.3f, 250},     {1320, 300, 0.3f, 250},    {680, -530, 0.3f, 250},  {240, -130, 0.3f, 250},  // Red County
    {-2150, -2400, 0.3f, 250}, {-2500, 2300, 0.3f, 250},  {-150, 1100, 0.3f, 250}, {-1450, 2600, 0.25f, 250},
    {-760, 1520, 0.2f, 200},   {-220, 2700, 0.2f, 200},   {200, 1900, 0.4f, 300},  {-400, 2250, 0.15f, 200},
};

// The lights around: how washed out the sky is overhead (0 dark .. 1 a
// city's core), and the glow on the horizon, a direction (east, north) as
// long as it is bright. Less of both higher up.
struct Glow {
  float over = 0, dome[2] = {0, 0};
};
Glow Lights(float x, float y, float z) {
  Glow g;
  if (!g_set.city_lights) return g;
  const float above = std::exp(-std::max(z, 0.0f) / 1500);
  for (const LightPlace& l : kLights) {
    const float dx = l.x - x, dy = l.y - y, d = std::sqrt(dx * dx + dy * dy) + 1;
    g.over += l.bright * std::exp(-(d * d) / (l.reach * l.reach));
    const float distant = l.bright * std::exp(-d / (2.5f * l.reach)) * (1 - std::exp(-(d * d) / (l.reach * l.reach)));
    g.dome[0] += distant * dx / d;
    g.dome[1] += distant * dy / d;
  }
  g.over = std::min(g.over, 1.3f) * above;
  g.dome[0] *= above, g.dome[1] *= above;
  return g;
}

// The faintest star seen from there before the moon and the eyes: 5.5 in
// the desert at sea level, about 3 under a city's core, 6.5 from Mount
// Chiliad's top (about 530 m: less air and haze above) or a plane.
float Limit(float z, const Glow& g) {
  const float high = 1 - std::exp(-std::max(z, 0.0f) / 400);
  return 5.5f + 1.0f * high - 2.5f * std::min(g.over, 1.0f);
}
// How much the air dims a star near the horizon (magnitudes per air mass),
// less higher up.
float Extinction(float z) { return 0.25f * std::exp(-std::max(z, 0.0f) / 800); }

// The game's moment as a Julian date (UT).
double Now(float minutes) {
  int year, month;
  double day;
  if (g_multiplayer || g_set.date == DateMode::Today) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    year = st.wYear, month = st.wMonth, day = st.wDay;
  } else if (g_set.date == DateMode::Fixed) {
    year = g_set.year, month = g_set.month, day = g_set.day;
  } else {
    CalendarDate(JulianDay(g_set.year, 1, 1) + std::max(0, g_days_passed), &year, &month, &day);
  }
  const int d = int(day);
  const double hours_to_ut = UsDaylightSaving(year, month, d) ? 7 : 8;
  return JulianDay(year, month, d) + (minutes / 60 + hours_to_ut) / 24;
}

void Camera(float p[3], float fwd[3]) {
  if (const float* m = g_camera_matrix) {
    for (int i = 0; i < 3; i++) p[i] = m[12 + i], fwd[i] = m[4 + i];
  } else {
    for (int i = 0; i < 3; i++) p[i] = g_camera_pos[i];
    fwd[0] = 0, fwd[1] = 1, fwd[2] = 0;
  }
}

// From the equatorial frame of the date to the game's (east, north, up),
// for a latitude and local sidereal time.
struct Frame {
  float m[3][3];
  float To(const Light& l, int k) const { return m[k][0] * l.x + m[k][1] * l.y + m[k][2] * l.z; }
};
Frame Local(double lat, double lst_deg) {
  const float sl = float(std::sin(lat * kDeg)), cl = float(std::cos(lat * kDeg));
  const float st = float(std::sin(lst_deg * kDeg)), ct = float(std::cos(lst_deg * kDeg));
  return {{{-st, ct, 0}, {-sl * ct, -sl * st, cl}, {cl * ct, cl * st, sl}}};
}

// ---- drawing

struct Moment {
  float cam[3], fwd[3];
  float night;    // 0 day .. 1 night (the game's sky)
  float clear;    // 1 - fog and cloud
  float limit;    // the faintest magnitude seen overhead
  float extinction;  // per air mass
  float dome[2];  // the lights' glow on the horizon (east, north)
  float secs;     // for the twinkle
  Frame frame;
  double jd;
  bool hd;        // HD Sky's sharp stars and Milky Way
  float galaxy_gain;  // a camera's exposure: the Milky Way brighter
  float moon_d[3];    // the moon's direction (east, north, up)
  float moon_glow;    // its light on the sky: 0 none .. 1 full and high
  float moon_radius;  // HD's moon, its radius (radians)
};

// One light, if it's up, in sight and bright enough.
void Draw(const Moment& m, const Light& l, float mag, float scale) {
  const float d[3] = {m.frame.To(l, 0), m.frame.To(l, 1), m.frame.To(l, 2)};
  if (d[2] <= 0.0f) return;
  if (d[0] * m.fwd[0] + d[1] * m.fwd[1] + d[2] * m.fwd[2] < 0.1f) return;  // (behind the camera)
  // The air: dimmer towards the horizon (an air mass's extinction).
  const float airmass = 1 / (d[2] + 0.025f);
  float seen = mag + m.extinction * (std::min(airmass, 12.0f) - 1);
  // A place's glow low on the horizon towards it.
  if (const float dome = d[0] * m.dome[0] + d[1] * m.dome[1]; dome > 0) {
    const float low = 1 - d[2];
    seen += 2.2f * dome * low * low / (std::sqrt(d[0] * d[0] + d[1] * d[1]) + 0.01f);
  }
  // The moon's light, the more the nearer it: the sky round it bright.
  if (m.moon_glow > 0 || m.hd) {
    const float c = d[0] * m.moon_d[0] + d[1] * m.moon_d[1] + d[2] * m.moon_d[2];
    const float angle = std::acos(std::clamp(c, -1.0f, 1.0f));
    if (m.hd && angle < m.moon_radius * 1.05f) return;  // (behind the moon)
    seen += 2.2f * m.moon_glow * std::exp(-(angle / 0.35f) * (angle / 0.35f));
  }
  const float limit = m.limit - 6.5f * (1 - m.night);  // (only the brightest in twilight)
  if (seen > limit) return;
  float v = std::clamp(1.25f - 0.19f * seen, m.hd ? 0.32f : 0.18f, 1.0f) * Smooth(limit, limit - 0.8f, seen);
  float cr = 1, cg = 1, cb = 1, twinkle = 1;
  if (l.freq > 0) {
    // Twinkling: the air's turbulence, a few rhythms at once (uneven, a few
    // times a second), deeper low down; the bright ones low down flash
    // colours too.
    const float deep = 0.22f + 0.45f * Clamp01((airmass - 1) / 4);
    const float t = m.secs * l.freq * 2.4f + l.phase;
    const float tw = 0.55f * std::sin(t) + 0.30f * std::sin(t * 2.31f + 1.7f * l.phase) +
                     0.15f * std::sin(t * 5.13f + 2.9f * l.phase);
    twinkle = 1 - deep * (0.5f + 0.5f * tw);
    v *= twinkle;
    if (mag < 1.8f) {
      const float flash = 0.3f * Clamp01((airmass - 1.5f) / 3);
      cr = 1 + flash * std::sin(t * 3.7f), cg = 1 + flash * std::sin(t * 4.3f + 2.1f), cb = 1 + flash * std::sin(t * 3.1f + 4.2f);
    }
  }
  v *= 255 * scale * m.clear * g_set.brightness * Smooth(0.0f, 0.04f, d[2]);
  if (v < 3) return;
  v = std::min(v, 255.0f);
  const float size = std::clamp(0.95f - 0.12f * mag, 0.3f, 1.3f) * l.size;
  RwV3d in = {m.cam[0] + d[0] * kDistance, m.cam[1] + d[1] * kDistance, m.cam[2] + d[2] * kDistance}, out;
  float w, h;
  if (!CalcScreenCoors(&in, &out, &w, &h, false, true)) return;
  if (m.hd && l.size == 1) {
    // HD: a round sprite so many pixels across, the brighter the bigger, by
    // the screen's height (the game's sizes are for 4:3: on a wide screen
    // they'd stretch it): its sharp point a pixel or two, its glow round it.
    // (its glow swelling and shrinking as it twinkles: seen even where its
    // middle is as bright as the screen goes)
    w = h = float(g_screen_h) / 1976.0f * std::clamp(34.0f - 2.6f * mag, 18.0f, 40.0f) * (0.7f + 0.3f * twinkle);
    RenderBufferedOneXLUSprite(out.x, out.y, out.z, w, h, uint8_t(std::min(255.0f, v * l.r * cr)),
                               uint8_t(std::min(255.0f, v * l.g * cg)), uint8_t(std::min(255.0f, v * l.b * cb)), 255,
                               1 / out.z, 255);
    return;
  }
  RenderBufferedOneXLUSprite(out.x, out.y, out.z, w * size, h * size, uint8_t(v * l.r), uint8_t(v * l.g),
                             uint8_t(v * l.b), 255, 1 / out.z, 255);
}

// HD Sky's textures, read once: "milkyway" (NASA's Deep Star Maps 2020
// Milky Way, in J2000 right ascension and declination) and "star".
void* g_milkyway = nullptr;
void* g_hd_star = nullptr;
void* g_hd_moon = nullptr;
bool LoadHd() {
  static int state = 0;  // 0 not tried, 1 read, 2 not there
  if (state) return state == 1;
  state = 2;
  void* stream = StreamOpen(2, 1, g_txd_path);  // rwSTREAMFILENAME, rwSTREAMREAD
  if (!stream) return false;
  void* txd = StreamFindChunk(stream, 0x16, nullptr, nullptr) ? TexDictionaryStreamRead(stream) : nullptr;
  StreamClose(stream, nullptr);
  if (!txd) return false;
  RwTexture* mw = TexDictionaryFindNamedTexture(txd, "milkyway");
  RwTexture* star = TexDictionaryFindNamedTexture(txd, "star");
  RwTexture* moon = TexDictionaryFindNamedTexture(txd, "moon");
  if (!mw || !star) return false;
  g_milkyway = *reinterpret_cast<void**>(mw);
  g_hd_star = *reinterpret_cast<void**>(star);
  g_hd_moon = moon ? *reinterpret_cast<void**>(moon) : nullptr;
  state = 1;
  return true;
}

// The Milky Way (HD): the map on a sphere round the camera, turned with the
// sky, before the stars; as bright as the sky is dark (`level`), dimmer
// towards the horizon (the air) and a town's glow low that way.
void DrawMilkyWay(const Moment& m, float level) {
  constexpr int kU = 64, kV = 32, kRows = 8;  // (a band of rows at a time)
  static std::vector<Vec3> dirs;               // each vertex's direction, of the date
  static double dirs_for = -1;
  if (dirs.empty() || std::fabs(m.jd - dirs_for) > 30) {
    double pm[3][3];
    Precession(m.jd, pm);
    dirs.resize((kV + 1) * (kU + 1));
    for (int j = 0; j <= kV; j++)
      for (int i = 0; i <= kU; i++)  // (the map: right ascension 12h at its left edge, increasing leftwards)
        dirs[j * (kU + 1) + i] = Apply(pm, FromRaDec((180.0 - 360.0 * i / kU) * kDeg, (90.0 - 180.0 * j / kV) * kDeg));
    dirs_for = m.jd;
  }
  static std::vector<uint16_t> idx;
  if (idx.empty())
    for (int j = 0; j < kRows; j++)
      for (int i = 0; i < kU; i++) {
        const uint16_t a = uint16_t(j * (kU + 1) + i), b = uint16_t(a + 1), c = uint16_t(a + kU + 1),
                       d = uint16_t(c + 1);
        idx.insert(idx.end(), {a, c, b, b, c, d});
      }
  const uintptr_t was[] = {GetRenderState(kAddressU), GetRenderState(kAddressV), GetRenderState(kFilter),
                           GetRenderState(kFog), GetRenderState(kCull)};
  RenderState(kRaster, reinterpret_cast<uintptr_t>(g_milkyway));
  RenderState(kAddressU, kAddressWrap);
  RenderState(kAddressV, kAddressClamp);
  RenderState(kFilter, kFilterLinearMipLinear);
  RenderState(kFog, 0);
  RenderState(kCull, kCullNone);
  std::vector<Im3DVertex> v((kRows + 1) * (kU + 1));
  for (int j0 = 0; j0 < kV; j0 += kRows) {
    for (int j = 0; j <= kRows; j++)
      for (int i = 0; i <= kU; i++) {
        const Vec3& e = dirs[(j0 + j) * (kU + 1) + i];
        Light l;
        l.x = float(e.x), l.y = float(e.y), l.z = float(e.z);
        const float d[3] = {m.frame.To(l, 0), m.frame.To(l, 1), m.frame.To(l, 2)};
        float dim = m.extinction * (std::min(1 / (std::max(d[2], 0.0f) + 0.025f), 12.0f) - 1);
        if (const float dome = d[0] * m.dome[0] + d[1] * m.dome[1]; dome > 0) {
          const float low = 1 - std::max(d[2], 0.0f);
          dim += 2.2f * dome * low * low / (std::sqrt(d[0] * d[0] + d[1] * d[1]) + 0.01f);
        }
        if (m.moon_glow > 0) {
          const float c = d[0] * m.moon_d[0] + d[1] * m.moon_d[1] + d[2] * m.moon_d[2];
          const float angle = std::acos(std::clamp(c, -1.0f, 1.0f));
          dim += 2.2f * m.moon_glow * std::exp(-(angle / 0.35f) * (angle / 0.35f));
        }
        const float k = level * Smooth(-0.02f, 0.2f, d[2]) * std::pow(10.0f, -0.4f * dim);
        const uint32_t c = uint32_t(std::clamp(k * 255, 0.0f, 255.0f));
        Im3DVertex& x = v[j * (kU + 1) + i];
        x = {};
        x.x = m.cam[0] + d[0] * kDistance, x.y = m.cam[1] + d[1] * kDistance, x.z = m.cam[2] + d[2] * kDistance;
        x.colour = 0xFF000000u | c << 16 | c << 8 | c;
        x.u = float(i) / kU, x.v = float(j0 + j) / kV;
      }
    if (Im3DTransform(v.data(), uint32_t(v.size()), nullptr, kIm3DFlags)) {
      Im3DRenderIndexed(kTriList, idx.data(), int(idx.size()));
      Im3DEnd();
    }
  }
  RenderState(kAddressU, was[0]);
  RenderState(kAddressV, was[1]);
  RenderState(kFilter, was[2]);
  RenderState(kFog, was[3]);
  RenderState(kCull, was[4]);
}

void DrawSky(const Moment& m) {
  RenderState(kZTest, 0);
  RenderState(kZWrite, 0);
  RenderState(kVertexAlpha, 1);
  RenderState(kSrcBlend, kBlendOne);
  RenderState(kDestBlend, kBlendOne);
  // The galaxy, where the sky is dark enough, before the stars: HD's
  // NASA map, or SA's soft glows.
  const float galaxy = Smooth(4.4f, 5.4f, m.limit) * (0.8f + 0.4f * Smooth(5.5f, 6.5f, m.limit)) * m.night;
  if (m.hd && g_set.galaxy && galaxy > 0.02f)
    DrawMilkyWay(m, 0.5f * galaxy * m.galaxy_gain * m.clear * g_set.brightness);
  RenderState(kRaster, reinterpret_cast<uintptr_t>(m.hd ? g_hd_star : *g_star_texture));
  g_sprite_flag = 0;
  InitSpriteBuffer();
  if (!m.hd && g_set.galaxy && galaxy > 0.02f)
    for (const Light& g : g_glow) Draw(m, g, 2.5f, 0.11f * galaxy * g.phase);
  if (g_set.stars) {
    const float faintest = m.limit - 6.5f * (1 - m.night);
    for (const Light& s : g_stars) {
      if (s.mag > faintest) break;  // (brightest first: the rest are fainter still)
      Draw(m, s, s.mag, 1);
    }
  }
  if (g_set.planets) {
    PlanetSeen p[kPlanets];
    Planets(m.jd, p);
    double pm[3][3];
    Precession(m.jd, pm);
    static const float kBv[kPlanets] = {0.9f, 0.75f, 1.45f, 0.85f, 1.05f};
    for (int k = 0; k < kPlanets; k++) {
      const Vec3 v = Apply(pm, p[k].dir);
      Light l;
      l.x = float(v.x), l.y = float(v.y), l.z = float(v.z);
      Colour(kBv[k], l);
      l.freq = 0;  // (planets shine steadily)
      Draw(m, l, float(p[k].mag), 1);
    }
  }
  FlushSpriteBuffer();
}

// ---- the moon, through the game's own

bool g_moon_pending = false, g_clock_set = false, g_day_set = false, g_cloud_set = false;
bool g_hd_frame = false;  // this frame's sky HD's: its own moon
float g_moon_last[3] = {0, 0, -1};  // the moon's way last frame (east, north, up)
float g_moon_light = 0;             // its light then: 0 none .. 1 full and high
float g_night_last = 0;
RwV3d g_moon_at;
uint16_t g_was_seconds;
uint8_t g_was_minutes, g_was_hours, g_was_day;
float g_was_cloud;

void RestoreClock() {
  if (!g_clock_set) return;
  g_seconds = g_was_seconds, g_minutes = g_was_minutes, g_hours = g_was_hours;
  g_clock_set = false;
}

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Normalize(float v[3]) {
  const float n = std::sqrt(Dot(v, v)) + 1e-9f;
  for (int k = 0; k < 3; k++) v[k] /= n;
}

// Where the moon is in the sky (east, north, up), its age and how much light
// it keeps (an eclipse).
struct MoonNow {
  float d[3];      // as seen from here (east, north, up)
  float geo[3];    // as from the earth's middle (its shadow's frame)
  float radius;    // as seen from here, radians
  double age, eclipse;
  double umbra, penumbra;  // the earth's shadow's radii where it is, degrees
};
void EclipseNotice(double lat, double lon, float minutes);  // (below, after the eyes)
MoonNow MoonAt(const Moment& m) {
  MoonNow n;
  Vec3 dir;
  Moon(m.jd, &dir, &n.age);
  Light l;
  l.x = float(dir.x), l.y = float(dir.y), l.z = float(dir.z);
  for (int k = 0; k < 3; k++) n.geo[k] = m.frame.To(l, k);
  // From the ground, an earth's radius above the earth's middle: up to a
  // degree lower (its parallax), and as big as it is from there.
  const double km = MoonDistanceKm(m.jd);
  double t[3] = {n.geo[0] * km, n.geo[1] * km, n.geo[2] * km - 6378.14};
  const double seen = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
  for (int k = 0; k < 3; k++) n.d[k] = float(t[k] / seen);
  n.radius = float(MoonRadiusDeg(seen) * kDeg);
  n.eclipse = MoonEclipse(m.jd);
  EarthShadow(m.jd, &n.umbra, &n.penumbra);
  return n;
}

// A solar eclipse as seen from here (the moon over the sun): where the
// moon's middle is from the sun's, in the sun's radii, to the right and up
// as one faces the sun; how big the moon is against it; how much of the sun
// it covers.
struct SolarNow {
  bool on = false;
  float x = 0, y = 0, ratio = 1, cover = 0;
};
SolarNow g_solar;
int g_coronas_calls = 0;  // (the coronas hook's calls: [Test] Debug)

// How much of a circle of radius 1 one of radius r covers, their middles d apart.
float CircleCover(float d, float r) {
  if (d >= 1 + r) return 0;
  if (d <= std::fabs(1 - r)) return std::min(1.0f, r * r);
  const float a = r * r * std::acos(std::clamp((d * d + r * r - 1) / (2 * d * r), -1.0f, 1.0f)) +
                  std::acos(std::clamp((d * d + 1 - r * r) / (2 * d), -1.0f, 1.0f)) -
                  0.5f * std::sqrt(std::max(0.0f, (-d + r + 1) * (d + r - 1) * (d - r + 1) * (d + r + 1)));
  return a / float(kPi);
}

SolarNow SolarAt(const Moment& m, const MoonNow& moon, const float sun[3]) {
  SolarNow e;
  const float rs = float(SunRadiusDeg(SunDistanceAu(m.jd)) * kDeg);
  const float sep = std::acos(std::clamp(moon.d[0] * sun[0] + moon.d[1] * sun[1] + moon.d[2] * sun[2], -1.0f, 1.0f));
  if (sep >= rs + moon.radius) return e;  // (on the game's sun, wherever that is: the whole eclipse)
  float right[3] = {sun[1], -sun[0], 0};  // (sun x up)
  Normalize(right);
  const float up[3] = {right[1] * sun[2] - right[2] * sun[1], right[2] * sun[0] - right[0] * sun[2],
                       right[0] * sun[1] - right[1] * sun[0]};
  float off[3];
  for (int k = 0; k < 3; k++) off[k] = moon.d[k] - sun[k];
  e.on = true;
  e.x = Dot(off, right) / rs, e.y = Dot(off, up) / rs;
  e.ratio = moon.radius / rs;
  e.cover = CircleCover(std::sqrt(e.x * e.x + e.y * e.y), e.ratio);
  return e;
}

void PlaceMoon(const Moment& m, const MoonNow& moon) {
  const double age = moon.age;
  const float* d = moon.d;
  // The game's moon is as bright as 220 less the minutes from 03:40 (at most
  // 220), times what fog and cloud leave: the time that gives this brightness.
  const int bright = int(220 * m.night * Smooth(-0.01f, 0.1f, d[2]) * float(moon.eclipse));
  if (bright >= 2 && float(bright) * m.clear >= 2) {
    for (int i = 0; i < 3; i++) (&g_moon_at.x)[i] = m.cam[i] + d[i] * kDistance;
    g_was_seconds = g_seconds, g_was_minutes = g_minutes, g_was_hours = g_hours;
    g_clock_set = true;
    g_hours = uint8_t(bright / 60), g_minutes = uint8_t(bright % 60), g_seconds = 0;
    // Its phase: the game's shadow over the moon moves with the day of the
    // month (day/31 - 0.5: centred, new; at the ends, full; on the left as
    // it waxes, the right as it wanes).
    g_was_day = g_day;
    g_day_set = true;
    double p = std::fmod(1.5 - age, 1.0);
    g_day = uint8_t(std::clamp(int(std::lround(p * 31)), 1, 31));
    g_moon_pending = true;
  } else {
    // Not up (or hidden): the game's own, hidden for this frame.
    g_was_cloud = g_cloud;
    g_cloud_set = true;
    g_cloud = 1.0f;
  }
}

// HD's moon: its near side (the "moon" texture) on a disc facing the camera
// where it is, its north toward the sky's, lit from the sun's side as it is
// that night (each point by how squarely the sun lights it there: the real
// phase, the terminator where it is), the earth's light faint on the rest;
// a glow round it as bright as it is lit; warmer low down.
void DrawMoonHd(const Moment& m, const MoonNow& moon, const float sun[3]) {
  const float* d = moon.d;
  if (d[2] < -0.03f || !g_hd_moon) return;
  // Across the disc: north (the celestial pole's way) and west (to the right).
  Light pole;
  pole.x = 0, pole.y = 0, pole.z = 1;
  float north[3] = {m.frame.To(pole, 0), m.frame.To(pole, 1), m.frame.To(pole, 2)};
  const float along = north[0] * d[0] + north[1] * d[1] + north[2] * d[2];
  for (int k = 0; k < 3; k++) north[k] -= along * d[k];
  const float nl = std::sqrt(north[0] * north[0] + north[1] * north[1] + north[2] * north[2]);
  if (nl < 1e-4f) return;
  for (float& v : north) v /= nl;
  const float west[3] = {d[1] * north[2] - d[2] * north[1], d[2] * north[0] - d[0] * north[2],
                         d[0] * north[1] - d[1] * north[0]};
  const float lit_part = float(MoonLit(moon.age));
  const float low = 1 - Smooth(0.0f, 0.35f, d[2]);
  const float air = std::pow(10.0f, -0.4f * m.extinction * (std::min(1 / (std::max(d[2], 0.0f) + 0.025f), 12.0f) - 1));
  const float seen = m.clear * Smooth(-0.03f, 0.02f, d[2]);
  const float k = (0.45f + 0.55f * m.night) * air * seen * float(moon.eclipse);  // (its glow: faint in the day)
  // The disc: as bright in twilight as at night, the air low down mostly
  // reddening it; over a bright sky that shows through, pale (cover).
  const float kd = std::sqrt(std::sqrt(air)) * seen * (1 + 0.25f * (1 - m.night)), cover = 0.4f + 0.6f * m.night;
  const float tint[3] = {1.0f, 0.97f - 0.12f * low, 0.92f - 0.30f * low};
  // The "ashen light" (the earth's on its night side): plain beside a thin
  // crescent, hardly there by the quarter, lost in a twilit sky.
  const float earthshine = 0.2f * (1 - lit_part) * (1 - lit_part) * (1 - lit_part) * m.night * m.night;
  const float r = std::tan(moon.radius * g_set.moon_size) * kDistance;
  // In a lunar eclipse each point as deep in the earth's shadow as it is (from
  // the earth's middle: the moon's place there, the shadow opposite the sun).
  const bool shadowed = moon.eclipse < 0.999;
  const float geo_r = std::tan(moon.radius);
  RwV3d at = {m.cam[0] + d[0] * kDistance, m.cam[1] + d[1] * kDistance, m.cam[2] + d[2] * kDistance};
  // The glow round it first: the air it lights in front of it, a smooth haze
  // (no core: it lies over its dark part as evenly as round it), as bright as
  // it's lit; rings out to sixteen of its radii.
  {
    const float g = 70.0f / 255 * lit_part * k;
    if (g * 255 >= 2) {
      // (falling as scattered light does, 1 / (1 + (r / 1.2)^2), eased to
      // nothing by sixteen radii: smooth through its edge, where a corner in
      // it would show as a rim)
      constexpr int kRingsG = 11, kSegsG = 32;
      constexpr float kRadius[kRingsG] = {0, 0.5f, 1, 1.5f, 2, 3, 4, 6, 8, 11, 16};
      float kLevel[kRingsG];
      for (int i = 0; i < kRingsG; i++) {
        const float q = kRadius[i] / 1.2f, tail = 1 / (1 + (16 / 1.2f) * (16 / 1.2f));
        kLevel[i] = (1 / (1 + q * q) - tail) / (1 - tail);
      }
      static Im3DVertex gv[1 + (kRingsG - 1) * kSegsG];
      static uint16_t gi[kSegsG * 3 + (kRingsG - 2) * kSegsG * 6];
      const float rg = std::tan(moon.radius * g_set.moon_size) * kDistance;
      auto c8 = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
      int n = 0, q = 0;
      for (int ring = 0; ring < kRingsG; ring++)
        for (int sg = 0; sg < (ring ? kSegsG : 1); sg++) {
          const float a = 6.2831853f * sg / kSegsG, rr = kRadius[ring] * rg, b = g * kLevel[ring];
          Im3DVertex& x = gv[n++];
          x = {};
          x.x = at.x + (std::cos(a) * west[0] + std::sin(a) * north[0]) * rr;
          x.y = at.y + (std::cos(a) * west[1] + std::sin(a) * north[1]) * rr;
          x.z = at.z + (std::cos(a) * west[2] + std::sin(a) * north[2]) * rr;
          x.colour = 0xFF000000u | c8(b * tint[0]) << 16 | c8(b * tint[1]) << 8 | c8(b * tint[2]);
        }
      for (int sg = 0; sg < kSegsG; sg++)
        gi[q++] = 0, gi[q++] = uint16_t(1 + sg), gi[q++] = uint16_t(1 + (sg + 1) % kSegsG);
      for (int ring = 1; ring < kRingsG - 1; ring++)
        for (int sg = 0; sg < kSegsG; sg++) {
          const uint16_t a = uint16_t(1 + (ring - 1) * kSegsG + sg), b = uint16_t(1 + (ring - 1) * kSegsG + (sg + 1) % kSegsG);
          gi[q++] = a, gi[q++] = uint16_t(a + kSegsG), gi[q++] = b;
          gi[q++] = b, gi[q++] = uint16_t(a + kSegsG), gi[q++] = uint16_t(b + kSegsG);
        }
      RenderState(kRaster, 0);
      RenderState(kZTest, 0);
      RenderState(kZWrite, 0);
      RenderState(kVertexAlpha, 1);
      RenderState(kSrcBlend, kBlendOne);
      RenderState(kDestBlend, kBlendOne);
      if (Im3DTransform(gv, uint32_t(n), nullptr, kIm3DFlags)) {
        Im3DRenderIndexed(kTriList, gi, q);
        Im3DEnd();
      }
    }
  }
  // The disc: rings out from its middle.
  constexpr int kRings = 10, kSegs = 40;
  static Im3DVertex v[1 + kRings * kSegs];
  static uint16_t idx[kSegs * 3 + (kRings - 1) * kSegs * 6];
  static bool made = false;
  if (!made) {
    int n = 0;
    for (int s = 0; s < kSegs; s++) idx[n++] = 0, idx[n++] = uint16_t(1 + s), idx[n++] = uint16_t(1 + (s + 1) % kSegs);
    for (int ring = 1; ring < kRings; ring++)
      for (int s = 0; s < kSegs; s++) {
        const uint16_t a = uint16_t(1 + (ring - 1) * kSegs + s), b = uint16_t(1 + (ring - 1) * kSegs + (s + 1) % kSegs);
        const uint16_t c = uint16_t(a + kSegs), e = uint16_t(b + kSegs);
        idx[n++] = a, idx[n++] = c, idx[n++] = b, idx[n++] = b, idx[n++] = c, idx[n++] = e;
      }
    made = true;
  }
  // (two passes: the sunlit part laid over the sky, as opaque as it's lit,
  // the night side not drawn dark over it but the earth's faint light added)
  bool ashen = false;
  auto vertex = [&](int i, float u, float vv) {
    // The moon's surface there: its normal, toward us and across.
    const float z = std::sqrt(std::max(0.0f, 1 - u * u - vv * vv));
    float n[3];
    for (int q = 0; q < 3; q++) n[q] = u * west[q] + vv * north[q] - z * d[q];
    const float sunlit = Smooth(-0.04f, 0.10f, n[0] * sun[0] + n[1] * sun[1] + n[2] * sun[2]);
    double ecl[3] = {1, 1, 1};
    if (shadowed && !ashen) {
      float p[3];
      for (int q = 0; q < 3; q++) p[q] = moon.geo[q] + (u * west[q] + vv * north[q]) * geo_r;
      Normalize(p);
      const double gap = std::acos(std::clamp(-Dot(p, sun), -1.0f, 1.0f)) / kDeg;
      EclipseLight(gap, moon.umbra, moon.penumbra, ecl);
    }
    // (the sunlit part premultiplied: its light, plus the sky through what isn't covered)
    // (low down and in twilight brighter still, against a brighter sky: as the
    // eye sees a low crescent at dawn, near white; high at night as it is,
    // its seas and craters kept)
    const float b = ashen ? kd * earthshine * (1 - sunlit) : kd * 0.82f * (1 + 0.6f * low + 0.5f * (1 - m.night)) * sunlit;
    const uint32_t alpha = ashen ? 255u : uint32_t(std::clamp(sunlit * cover, 0.0f, 1.0f) * 255 + 0.5f);
    Im3DVertex& x = v[i];
    x = {};
    x.x = at.x + (u * west[0] + vv * north[0]) * r;
    x.y = at.y + (u * west[1] + vv * north[1]) * r;
    x.z = at.z + (u * west[2] + vv * north[2]) * r;
    auto c8 = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
    x.colour = alpha << 24 | c8(b * tint[0] * float(ecl[0])) << 16 | c8(b * tint[1] * float(ecl[1])) << 8 |
               c8(b * tint[2] * float(ecl[2]));
    x.u = 0.5f + 0.5f * u, x.v = 0.5f - 0.5f * vv;  // (the texture: east, its right, our west)
  };
  auto mesh = [&]() {
    vertex(0, 0, 0);
    for (int ring = 1; ring <= kRings; ring++)
      for (int s = 0; s < kSegs; s++) {
        const float a = 6.2831853f * s / kSegs, rr = float(ring) / kRings;
        vertex(1 + (ring - 1) * kSegs + s, rr * std::cos(a), rr * std::sin(a));
      }
    if (Im3DTransform(v, uint32_t(std::size(v)), nullptr, kIm3DFlags)) {
      Im3DRenderIndexed(kTriList, idx, int(std::size(idx)));
      Im3DEnd();
    }
  };
  const uintptr_t was[] = {GetRenderState(kAddressU), GetRenderState(kAddressV), GetRenderState(kFilter),
                           GetRenderState(kFog), GetRenderState(kCull)};
  RenderState(kZTest, 0);
  RenderState(kZWrite, 0);
  RenderState(kVertexAlpha, 1);
  RenderState(kRaster, reinterpret_cast<uintptr_t>(g_hd_moon));
  RenderState(kAddressU, kAddressClamp);
  RenderState(kAddressV, kAddressClamp);
  RenderState(kFilter, kFilterLinearMipLinear);
  RenderState(kFog, 0);
  RenderState(kCull, kCullNone);
  RenderState(kSrcBlend, kBlendOne);  // (the sunlit part over the sky, its surface as it is)
  RenderState(kDestBlend, 6);         // (INVSRCALPHA)
  ashen = false;
  mesh();
  if (earthshine * kd > 0.004f) {
    RenderState(kSrcBlend, kBlendOne);  // (the night side: the earth's light added)
    RenderState(kDestBlend, kBlendOne);
    ashen = true;
    mesh();
  }
  RenderState(kAddressU, was[0]);
  RenderState(kAddressV, was[1]);
  RenderState(kFilter, was[2]);
  RenderState(kFog, was[3]);
  RenderState(kCull, was[4]);
}

// ---- meteors

// The year's showers as the International Meteor Organization gives them:
// the sun's longitude at the peak (J2000, degrees: the same point in the
// earth's orbit each year, so each year's own dates and hours), the peak's
// zenithal hourly rate (meteors an hour for one watcher, the radiant
// overhead, a sky to magnitude 6.5), how fast it rises and falls (ZHR times
// 10^-B per degree from the peak), the population index (how many more each
// magnitude fainter), the speed they hit the air at (km/s), the radiant at
// the peak (J2000) and its drift a day. No outbursts: the usual years'.
struct Shower {
  float peak, zhr, rise, fall, r, speed, ra, dec, dra, ddec;
};
constexpr Shower kShowers[] = {
    {283.15f, 110, 2.5f, 2.5f, 2.1f, 41, 230, 49, 0.8f, -0.2f},   // Quadrantids (early January)
    {32.32f, 18, 0.3f, 0.3f, 2.1f, 49, 271, 34, 1.1f, 0.0f},      // Lyrids (April)
    {45.5f, 50, 0.08f, 0.08f, 2.4f, 66, 338, -1, 0.9f, 0.4f},     // Eta Aquariids (May)
    {127.0f, 25, 0.09f, 0.09f, 2.5f, 41, 340, -16, 0.8f, 0.2f},   // Southern Delta Aquariids (July)
    {127.0f, 5, 0.04f, 0.04f, 2.5f, 23, 307, -10, 0.9f, 0.3f},    // Alpha Capricornids (July)
    {140.0f, 100, 0.20f, 0.40f, 2.2f, 59, 48, 58, 1.3f, 0.2f},    // Perseids (August)
    {208.0f, 20, 0.12f, 0.12f, 2.5f, 66, 95, 16, 0.7f, 0.1f},     // Orionids (October)
    {197.0f, 5, 0.026f, 0.026f, 2.3f, 27, 32, 9, 0.8f, 0.3f},     // Southern Taurids (October)
    {230.0f, 5, 0.026f, 0.026f, 2.3f, 29, 58, 22, 0.8f, 0.2f},    // Northern Taurids (November)
    {235.27f, 15, 0.4f, 0.4f, 2.5f, 71, 152, 22, 0.7f, -0.4f},    // Leonids (November)
    {262.2f, 120, 0.39f, 0.81f, 2.6f, 35, 112, 33, 1.0f, -0.1f},  // Geminids (December)
    {270.7f, 10, 0.6f, 0.6f, 3.0f, 33, 217, 76, 0.0f, 0.0f},      // Ursids (December)
};
// The stray (sporadic) meteors of any night, from no shower: about 2 an hour
// in the evening to 14 before dawn (the earth's morning side runs into them),
// to magnitude 6.5; population index 3.
constexpr float kSporadicEvening = 2, kSporadicDawn = 14, kSporadicR = 3.0f;

// A meteor: a grain hitting the air, its path straight (a great circle on
// the sky), slowing as it burns; its light rising smoothly as it ablates (no
// twinkle: it's the air itself glowing, 100 km up), the bright ones flaring
// where they break up, ending suddenly. Behind it the air it lit glows a
// moment and fades: each frame where its head was and how bright, kept, the
// trail drawn from those as each fades (brighter, longer where it flared).
constexpr int kWake = 72;  // (frames of its wake kept)
struct Meteor {
  float p0[3], t[3];  // where it starts (east, north, up) and the way it goes
  float speed;        // radians a second, at the start
  float slow;         // how much it slows by its end (0.15 .. 0.5)
  float span;         // the time its slowing is measured over (its life as it started)
  float life, age;    // seconds
  float mag;          // at its brightest
  float colour[3];    // its head: white-hot, blue-white when fast, yellower when slow
  float trail[3];     // the air glowing behind it: green (oxygen, magnesium) when fast, yellow-orange (sodium) when slow
  float train;        // seconds a faint glowing train stays on its path after it's gone (bright, fast ones)
  float glow;         // seconds the air behind it glows (its wake's fading)
  float flare_at[3], flare[3];  // flares: when (of its life) and how much brighter
  float split_at;     // when it breaks in two (of its life), 0: it doesn't
  bool piece;         // a fragment of another
  int wake_n = 0, wake_head = 0;
  float wake_age[kWake], wake_ang[kWake], wake_b[kWake];
};
// How far along its path it is (radians) at an age: slowing as it goes.
float MeteorAngle(const Meteor& e, float age) {
  return e.speed * (age - e.slow * age * age * age / (3 * e.span * e.span));
}
// Its light at an age, 0 .. about 1: rising as it burns, its
// flares, gone suddenly at the end.
float MeteorLight(const Meteor& e, float age) {
  const float x = age / e.life;
  if (x <= 0 || x >= 1) return 0;
  float b = 0.25f + 0.75f * std::pow(x, 0.7f);
  for (int k = 0; k < 3; k++) {
    const float d = (x - e.flare_at[k]) / 0.045f;
    b += e.flare[k] * std::exp(-d * d);
  }
  return b * (1 - Smooth(0.9f, 1.0f, x));
}
std::vector<Meteor> g_meteors;


// A meteor's magnitude: as many more each magnitude fainter as r says, down
// to the faintest the sky shows (`limit`); a fireball now and then.
float MeteorMag(float limit, float r) {
  const float u = std::max(Random(), 1e-6f);
  return std::max(limit + std::log(u) / std::log(r), -6.0f);
}

// A meteor from a radiant (east, north, up) at `kms` km/s: somewhere in the
// sky above 8 degrees (and not within 3 of the radiant), going away from it,
// as fast across the sky as its speed and distance make it (about 100 km up:
// far off low down) and the angle from the radiant (short and slow near it),
// lasting as long as 15 to 50 km of air takes at its speed.
void Spawn(const float r[3], float mag, float kms) {
  Meteor m;
  for (int tries = 0;; tries++) {
    if (tries == 8) return;
    const float z = 0.14f + 0.86f * Random(), az = float(2 * kPi) * Random();  // (8 degrees up, or more)
    const float h = std::sqrt(1 - z * z);
    m.p0[0] = h * std::cos(az), m.p0[1] = h * std::sin(az), m.p0[2] = z;
    if (Dot(m.p0, r) < 0.9986f) break;
  }
  for (int k = 0; k < 3; k++) m.t[k] = m.p0[k] - r[k];
  const float along = Dot(m.t, m.p0);
  for (int k = 0; k < 3; k++) m.t[k] -= m.p0[k] * along;
  Normalize(m.t);
  const float from = std::acos(std::clamp(Dot(m.p0, r), -1.0f, 1.0f));
  const float km = 100.0f / std::max(m.p0[2], 0.2f);
  m.speed = kms / km * std::sin(from) * (0.8f + 0.4f * Random());
  m.life = (15 + 35 * Random()) / kms * (1 + 0.15f * std::max(0.0f, 2 - mag));  // (the bright ones bigger)
  m.life = std::clamp(m.life, 0.15f, 2.5f);
  m.age = 0;
  m.mag = mag;
  // Its colours by its speed (a fast one burns hotter: bluer head, the air
  // behind it green; a slow one yellow to orange), and a little each its own.
  const float fast = Smooth(30, 65, kms), own = Random();
  const float head[3] = {1.0f - 0.15f * fast, 0.93f + 0.05f * fast, 0.78f + 0.22f * fast};
  float trail[3] = {1.0f - 0.68f * fast, 0.6f + 0.4f * fast, 0.25f + 0.2f * fast};
  if (own < 0.12f) trail[0] = 0.45f, trail[1] = 1.0f, trail[2] = 0.55f;        // (some green whatever their speed)
  else if (own > 0.92f) trail[0] = 1.0f, trail[1] = 0.62f, trail[2] = 0.3f;    // (some orange)
  for (int k = 0; k < 3; k++) m.colour[k] = head[k], m.trail[k] = trail[k];
  m.train = mag < -1 && kms > 45 ? 1.0f + 1.5f * Random() : 0;
  m.slow = 0.15f + 0.35f * Random();
  m.span = m.life;
  m.glow = 0.07f + 0.05f * Random() + 0.06f * std::clamp(1.5f - mag, 0.0f, 4.0f);  // (a fireball's air glows longer)
  // (flares only on the bright ones, where they break up; a fireball's
  // last one its burst at the end; a faint one burns out smoothly)
  const int flares = mag < -2 ? 2 + (Random() < 0.5f) : mag < 1 ? int(Random() * 2.5f) : 0;
  for (int k = 0; k < 3; k++) {
    m.flare_at[k] = 0.35f + 0.55f * Random();
    m.flare[k] = k < flares ? 0.4f + 1.2f * Random() : 0;
  }
  if (mag < -2) m.flare_at[0] = 0.86f + 0.06f * Random(), m.flare[0] = 1.5f + Random();
  m.split_at = mag < 0 && Random() < 0.4f ? 0.6f + 0.25f * Random() : 0;
  m.piece = false;
  if (g_meteors.size() < 8) g_meteors.push_back(m);
}

// The sun's longitude (J2000, degrees) at a Julian date: where the earth is
// in its orbit, which fixes the showers.
float SunLongitude2000(double jd) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  const double years = (jd - 2451545.0) / 365.25;
  return float(std::fmod(std::fmod(sun - 0.013970 * years, 360.0) + 360.0, 360.0));
}

// This frame's new meteors (dt seconds), and those under way drawn: a head
// and a fading trail.
void Meteors(const Moment& m, float dt) {
  // Only as many as there were: each meteor's chance this frame is its
  // rate (meteors a second of watching, for the sky as dark as it is here)
  // times dt. A watcher's hourly rate: ZHR x the radiant's height (sine) x
  // r^(limit - 6.5).
  const float seen = Smooth(0.5f, 0.9f, m.night) * Smooth(0.3f, 0.7f, m.clear);
  if (seen > 0) {
    const float limit = std::clamp(m.limit, -2.0f, 6.8f);
    const float sun_lon = SunLongitude2000(m.jd);
    double pm[3][3];
    Precession(m.jd, pm);
    for (const Shower& s : kShowers) {
      float off = std::fmod(sun_lon - s.peak + 540.0f, 360.0f) - 180;  // (degrees, about days)
      const float zhr = s.zhr * std::pow(10.0f, -(off < 0 ? s.rise : s.fall) * std::fabs(off));
      if (zhr < 0.3f) continue;
      Vec3 v = Apply(pm, FromRaDec((s.ra + s.dra * off) * kDeg, (s.dec + s.ddec * off) * kDeg));
      Light rl;
      rl.x = float(v.x), rl.y = float(v.y), rl.z = float(v.z);
      const float rad[3] = {m.frame.To(rl, 0), m.frame.To(rl, 1), m.frame.To(rl, 2)};
      if (rad[2] <= 0) continue;  // (its radiant below the horizon: none)
      const float per_hour = zhr * rad[2] * std::pow(s.r, limit - 6.5f) * seen;
      if (Random() < per_hour * dt / 3600) Spawn(rad, MeteorMag(limit, s.r), s.speed);
    }
    // The stray ones, more as the earth's leading side (the apex: 90 degrees
    // behind the sun along the ecliptic) turns up toward dawn.
    Vec3 apex = FromEcliptic(sun_lon - 90.0, 0, 23.43929);
    apex = Apply(pm, apex);
    Light al;
    al.x = float(apex.x), al.y = float(apex.y), al.z = float(apex.z);
    const float up = m.frame.To(al, 2);
    const float per_hour = (kSporadicEvening + (kSporadicDawn - kSporadicEvening) * 0.5f * (1 + up)) *
                           std::pow(kSporadicR, limit - 6.5f) * seen;
    if (Random() < (per_hour + 60 * g_set.meteor_test) * dt / 3600) {
      float r[3];  // (its own radiant: anywhere above the horizon, more of them high)
      const float z = std::sqrt(Random()), az = float(2 * kPi) * Random(), h = std::sqrt(1 - z * z);
      r[0] = h * std::cos(az), r[1] = h * std::sin(az), r[2] = z;
      Spawn(r, g_set.meteor_test > 0 ? -2 + 4.5f * Random() : MeteorMag(limit, kSporadicR), 20 + 50 * Random());
    }
  }
  std::vector<Meteor> pieces;
  for (size_t i = 0; i < g_meteors.size();) {
    Meteor& e = g_meteors[i];
    const float was = e.age;
    e.age += dt;
    if (e.age > e.life + std::max(5 * e.glow, e.train)) {
      g_meteors.erase(g_meteors.begin() + i);
      continue;
    }
    if (was >= e.life) {  // (gone: only its wake and train, drawn with the trails)
      i++;
      continue;
    }
    const float age = std::min(e.age, e.life);
    const float ang = MeteorAngle(e, age), light = MeteorLight(e, age);
    // Its wake: where it is and how bright, this frame.
    e.wake_age[e.wake_head] = age, e.wake_ang[e.wake_head] = ang, e.wake_b[e.wake_head] = light;
    e.wake_head = (e.wake_head + 1) % kWake;
    e.wake_n = std::min(e.wake_n + 1, kWake);
    float pos[3], dir[3];
    for (int k = 0; k < 3; k++) {
      pos[k] = e.p0[k] * std::cos(ang) + e.t[k] * std::sin(ang);
      dir[k] = -e.p0[k] * std::sin(ang) + e.t[k] * std::cos(ang);
    }
    // Breaking up: one or two pieces from here, a little apart, dimmer, slower, soon gone.
    if (e.split_at > 0 && was < e.split_at * e.life && e.age >= e.split_at * e.life) {
      float side[3] = {pos[1] * dir[2] - pos[2] * dir[1], pos[2] * dir[0] - pos[0] * dir[2], pos[0] * dir[1] - pos[1] * dir[0]};
      Normalize(side);
      const int n = 1 + (Random() < 0.4f);
      for (int j = 0; j < n; j++) {
        Meteor f = e;
        const float turn = (j ? -1.0f : 1.0f) * (0.01f + 0.02f * Random());  // (radians off its way)
        for (int k = 0; k < 3; k++) f.p0[k] = pos[k], f.t[k] = dir[k] + side[k] * turn;
        Normalize(f.t);
        f.speed = e.speed * (1 - e.slow * e.split_at * e.split_at) * (0.85f + 0.1f * Random());
        f.life = f.span = (1 - e.split_at) * e.life * (0.6f + 0.5f * Random());
        f.age = 0, f.mag = e.mag + 1 + Random(), f.train = 0, f.split_at = 0, f.piece = true, f.wake_n = 0, f.wake_head = 0;
        f.flare[0] = f.flare[1] = f.flare[2] = 0;
        pieces.push_back(f);
      }
      e.life = std::max(e.age + 0.05f, e.life * (e.split_at + 0.08f));  // (the main one soon spent too)
    }
    // Its head, as a star (its trail after: DrawMeteorTrails).
    if (light > 0.01f) {
      Light l;
      l.x = pos[0], l.y = pos[1], l.z = pos[2];
      Moment local = m;  // (already east, north, up: through an identity frame)
      local.frame = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
      local.dome[0] = local.dome[1] = 0;
      l.r = e.colour[0], l.g = e.colour[1], l.b = e.colour[2];
      l.freq = 0;
      Draw(local, l, e.mag - 2.5f * std::log10(std::max(light, 0.02f)), 1);
    }
    i++;
  }
  for (Meteor& f : pieces)
    if (g_meteors.size() < 10) g_meteors.push_back(f);
}

// The meteors' trails, from their wakes: each point the head passed glows as
// bright as the head was there, fading as the moment it passed recedes
// (exp(-time/glow)): so the trail grows behind it, keeps its flares, and dies
// away after it's gone. Soft across (dark at its sides, its colour along the
// middle), white-hot where fresh, then the colour of the air it lit (green
// behind a fast one, yellow to orange behind a slow one), then the air's
// faint red as it fades. After a bright fast one, a faint green train on its
// path for a second or two. Additive, no texture.
void DrawMeteorTrails(const Moment& m) {
  if (g_meteors.empty()) return;
  const float red[3] = {0.85f, 0.32f, 0.22f};
  static Im3DVertex v[3 * kWake];
  static uint16_t idx[12 * kWake];
  for (const Meteor& e : g_meteors) {
    if (e.wake_n < 2) continue;
    const float peak = Clamp01((m.limit - e.mag) / 4) * m.clear * g_set.brightness;
    if (peak < 0.02f) continue;
    const bool gone = e.age > e.life;
    const float train = gone && e.train > 0 ? Clamp01(1 - (e.age - e.life) / e.train) : 0;
    int n = 0;
    for (int j = 0; j < e.wake_n; j++) {  // newest (the head) first
      const int w = (e.wake_head - 1 - j + 2 * kWake) % kWake;
      const float since = e.age - e.wake_age[w];  // (how long ago it passed there)
      const float left = std::exp(-since / e.glow);
      float b = peak * e.wake_b[w] * left * 0.9f, c[3];
      const float fresh = Smooth(0.0f, 0.5f, since / e.glow), old = Smooth(1.3f, 3.5f, since / e.glow);
      for (int k = 0; k < 3; k++) c[k] = (e.colour[k] * (1 - fresh) + e.trail[k] * fresh) * (1 - old) + red[k] * old;
      if (train > 0) {  // (the train: green, even, fading)
        const float tb = 0.2f * peak * train * train;
        const float mix = tb / std::max(b + tb, 1e-4f);
        c[0] += (0.4f - c[0]) * mix, c[1] += (0.95f - c[1]) * mix, c[2] += (0.55f - c[2]) * mix;
        b += tb;
      }
      if (b < 0.004f && j > 0 && n > 1) break;  // (faded out from here on)
      const float ang = e.wake_ang[w];
      float p[3], dir[3];
      for (int k = 0; k < 3; k++) {
        p[k] = e.p0[k] * std::cos(ang) + e.t[k] * std::sin(ang);
        dir[k] = -e.p0[k] * std::sin(ang) + e.t[k] * std::cos(ang);
      }
      float across[3] = {p[1] * dir[2] - p[2] * dir[1], p[2] * dir[0] - p[0] * dir[2], p[0] * dir[1] - p[1] * dir[0]};
      Normalize(across);
      const float half = (0.0007f + 0.0011f * std::sqrt(Clamp01(b)) + 0.0012f * train) * kDistance;
      auto c8 = [](float x) { return uint32_t(std::clamp(x, 0.0f, 1.0f) * 255 + 0.5f); };
      const uint32_t middle = 0xFF000000u | c8(b * c[0]) << 16 | c8(b * c[1]) << 8 | c8(b * c[2]);
      for (int side = 0; side < 3; side++) {
        Im3DVertex& x = v[3 * n + side];
        x = {};
        const float s = (side - 1) * half;
        x.x = m.cam[0] + p[0] * kDistance + across[0] * s;
        x.y = m.cam[1] + p[1] * kDistance + across[1] * s;
        x.z = m.cam[2] + p[2] * kDistance + across[2] * s;
        x.colour = side == 1 ? middle : 0xFF000000u;
      }
      n++;
    }
    if (n < 2) continue;
    for (int i = 0; i + 1 < n; i++)
      for (int h = 0; h < 2; h++) {
        const uint16_t a = uint16_t(3 * i + h), b = uint16_t(a + 1), c = uint16_t(a + 3), d = uint16_t(a + 4);
        const uint16_t q[6] = {a, b, c, b, d, c};
        std::memcpy(idx + 12 * i + 6 * h, q, sizeof q);
      }
    RenderState(kRaster, 0);
    RenderState(kZTest, 0);
    RenderState(kZWrite, 0);
    RenderState(kVertexAlpha, 1);
    RenderState(kSrcBlend, kBlendOne);
    RenderState(kDestBlend, kBlendOne);
    if (Im3DTransform(v, uint32_t(3 * n), nullptr, kIm3DFlags)) {
      Im3DRenderIndexed(kTriList, idx, 12 * (n - 1));
      Im3DEnd();
    }
  }
}

// ---- a camera's exposure (Enhanced Photo Camera, or another camera mod)

// How many magnitudes fainter than the eye a camera reaches (its exposure,
// film and lens against the eye's), said each frame while it's aimed: the
// sky drawn as the film sees it, the eye's adaptation aside.
float g_photo_mag = 0;
uint32_t g_photo_ms = 0;
bool PhotoNow() { return g_photo_ms && g_time_ms - g_photo_ms < 250; }

// ---- the eyes: dark adaptation

float g_adapt = 0;          // 0 light-adapted .. 1 adapted to the dark
uint32_t g_last_ms = 0;

// Eyes used to the light see only the brightest stars, about three
// magnitudes short of eyes used to the dark. Looking up at a dark sky they
// get used to it over a minute or so, the faint stars coming out, most
// where it's darkest or high up; looking down at lit streets, or a city's
// glow overhead, keeps them from it, and lights take it away in seconds.
void Adapt(const Moment& m, float over, float dt) {
  const float up = Smooth(-0.05f, 0.45f, m.fwd[2]);  // (the camera looking up at the sky)
  const float target = g_set.adaptation ? m.night * (1 - 0.8f * std::min(over, 1.0f)) * (0.3f + 0.7f * up) : 1;
  const float tau = target > g_adapt ? 25.0f : 3.0f;
  g_adapt += (target - g_adapt) * std::min(1.0f, dt / tau);
}

// CClouds::Render, through NightSky.
void __cdecl CloudsRenderHook() {
  if (g_area != 0) {
    g_adapt = 0;  // (indoors: lit)
    CloudsRender();
    return;
  }
  static bool made = false;
  if (!made) MakeSky(), made = true;
  Moment m;
  Camera(m.cam, m.fwd);
  m.hd = g_set.hd && LoadHd();
  const float minutes = float(g_hours) * 60 + float(g_minutes) + float(g_seconds) / 60;
  // Night as the game's sky has it: dark from about 21:00 to 05:00, twilight
  // either side.
  m.night = minutes >= 1200 ? Smooth(1200, 1320, minutes) : 1 - Smooth(240, 360, minutes);
  m.clear = Clamp01(1 - std::max(g_fog, g_cloud));
  const uint32_t now_ms = g_time_ms;
  const float dt = g_last_ms && now_ms > g_last_ms ? std::min(float(now_ms - g_last_ms) / 1000, 0.25f) : 0;
  g_last_ms = now_ms;
  const Glow glow = Lights(m.cam[0], m.cam[1], m.cam[2]);
  m.dome[0] = glow.dome[0], m.dome[1] = glow.dome[1];
  m.limit = Limit(m.cam[2], glow) - 3 * (1 - m.clear);
  m.extinction = Extinction(m.cam[2]);
  Adapt(m, glow.over, dt);
  float galaxy_gain = 1;
  if (PhotoNow()) {
    m.limit += g_photo_mag;  // (the film, not the eye: no adaptation)
    galaxy_gain = 1 + 0.05f * std::clamp(g_photo_mag, 0.0f, 6.0f);
  } else if (g_set.adaptation) {
    m.limit -= 3.0f * (1 - g_adapt);
  }
  m.galaxy_gain = galaxy_gain;
  m.secs = float(g_time_ms % 600000u) / 1000;
  m.jd = Now(minutes);
  double lat, lon;
  Where(m.cam[0], m.cam[1], &lat, &lon);
  m.frame = Local(lat, SiderealDegrees(m.jd, lon));
  Precess(m.jd);
  EclipseNotice(lat, lon, minutes);
  const MoonNow moon = MoonAt(m);
  // A bright moon up washes out the faint stars and the Milky Way: all over
  // (a full moon high: about the fourth magnitude at best), and more round it.
  for (int k = 0; k < 3; k++) m.moon_d[k] = moon.d[k];
  m.moon_radius = moon.radius * g_set.moon_size;
  m.moon_glow = g_set.moonlight
                    ? float(MoonLit(moon.age) * moon.eclipse) * Smooth(-0.05f, 0.3f, moon.d[2]) * m.night
                    : 0;
  m.limit -= 1.6f * m.moon_glow;
  for (int k = 0; k < 3; k++) g_moon_last[k] = moon.d[k];
  g_moon_light = float(MoonLit(moon.age) * moon.eclipse) * Smooth(0.03f, 0.35f, moon.d[2]) * m.clear;
  g_night_last = m.night;
  if (m.night > 0.01f && m.clear > 0.01f && (g_set.stars || g_set.planets || g_set.galaxy || g_set.meteors)) {
    DrawSky(m);
    if (g_set.meteors) {
      g_sprite_flag = 0;
      InitSpriteBuffer();
      Meteors(m, dt);
      FlushSpriteBuffer();
      DrawMeteorTrails(m);
    }
  }
  g_hd_frame = m.hd;
  const Vec3 sv = Sun(m.jd);  // (of the date, as the moon's)
  Light sl;
  sl.x = float(sv.x), sl.y = float(sv.y), sl.z = float(sv.z);
  const float sun[3] = {m.frame.To(sl, 0), m.frame.To(sl, 1), m.frame.To(sl, 2)};
  g_solar = g_set.moon ? SolarAt(m, moon, sun) : SolarNow{};
  if (g_set.debug) {
    static uint32_t last = 0;
    if (g_time_ms - last > 2000) {
      last = g_time_ms;
      const float* gs = g_sun_dirs + 3 * (g_sun_index & 15);
      char line[400];
      std::snprintf(line, sizeof line,
                    "NightSky: jd %.4f moon up %.3f (geo %.3f) radius %.4f deg; sun up %.3f; solar %d x %.2f y %.2f "
                    "ratio %.3f cover %.2f; game sun %.2f %.2f %.2f size %.2f far %.0f; coronas hook %d\n",
                    m.jd, moon.d[2], moon.geo[2], moon.radius / kDeg, sun[2], int(g_solar.on), g_solar.x, g_solar.y,
                    g_solar.ratio, g_solar.cover, gs[0], gs[1], gs[2], *reinterpret_cast<const float*>(0x00B7C4DC),
                    *reinterpret_cast<const float*>(0x00C3EF9C), g_coronas_calls);
      OutputDebugStringA(line);
    }
  }
  if (g_set.moon && m.hd) {  // (HD: its own moon; the game's left out)
    DrawMoonHd(m, moon, sun);
  } else if (g_set.moon) {
    PlaceMoon(m, moon);
  }
  CloudsRender();
  g_moon_pending = false;
  RestoreClock();
  if (g_day_set) g_day = g_was_day, g_day_set = false;
  if (g_cloud_set) g_cloud = g_was_cloud, g_cloud_set = false;
}

// Each call's way in: which one it is, then NightSky's.
template <int I>
void __cdecl CloudsRenderAt() {
  g_clouds_call = I;
  CloudsRenderHook();
}

// The moon's CalcScreenCoors: the moon's place (and the clock back, the
// brightness taken; the day stays until its phase is drawn).
bool __cdecl MoonCoorsHook(const RwV3d* in, RwV3d* out, float* w, float* h, bool far_check, bool near_check) {
  if (g_hd_frame) return false;  // (HD draws its own moon)
  if (g_moon_pending) {
    g_moon_pending = false;
    RestoreClock();
    return g_moon_next(&g_moon_at, out, w, h, far_check, near_check);
  }
  return g_moon_next(in, out, w, h, far_check, near_check);
}

// The game's stars' CalcScreenCoors (its eleven, its big one): not on the
// screen, with NightSky's on.
template <int K>
bool __cdecl StarCoorsHook(const RwV3d* in, RwV3d* out, float* w, float* h, bool far_check, bool near_check) {
  if (g_set.stars && g_area == 0) return false;
  return g_star_next[K](in, out, w, h, far_check, near_check);
}

// The shadows' light at night: the moon's way, while it's up (blended in as
// the sky darkens), and their strength the night's as the time cycle has it
// times the moon's light (a moonless night: faint).
void __cdecl ShadowHook(float x, float y, float z, float* a, float* b, float* c, float* d, float* e, float* f) {
  if (g_solar.on && g_solar.cover > 0.01f) {
    // A solar eclipse: the sun's glow as much less as it's covered, the
    // day's light and sky dimmer only when most of it is (the eyes adapt).
    const float light = 1 - 0.8f * Smooth(0.55f, 1.0f, g_solar.cover);
    float* ambient = reinterpret_cast<float*>(0x00B7C4A0);  // ambient, ambient for objects
    for (int i = 0; i < 6; i++) ambient[i] *= light;
    int16_t* colours = reinterpret_cast<int16_t*>(0x00B7C4C4);  // sky top, sky bottom, sun core, sun glow
    for (int i = 0; i < 6; i++) colours[i] = int16_t(float(colours[i]) * light + 0.5f);
    for (int i = 9; i < 12; i++) colours[i] = int16_t(float(colours[i]) * (1 - g_solar.cover) + 0.5f);
  }
  const float night = g_set.moon_shadows ? g_night_last : 0;
  g_shadow_light_on = false;
  if (night > 0.01f && g_moon_last[2] > 0.03f) {
    const float w = night * Smooth(0.03f, 0.15f, g_moon_last[2]);
    const float len = std::sqrt(x * x + y * y + z * z);
    x = x * (1 - w) + g_moon_last[0] * len * w;
    y = y * (1 - w) + g_moon_last[1] * len * w;
    z = z * (1 - w) + g_moon_last[2] * len * w;
    g_shadow_light[0] = x, g_shadow_light[1] = y, g_shadow_light[2] = z;
    g_shadow_light_on = true;
  }
  if (night > 0.01f) {
    // (as dark as the moon's light makes them: the time cycle's own night
    // values aside, often none at all; poles' a little fainter)
    const float target[3] = {170 * g_moon_light, float(g_shadow_strength[1]), 140 * g_moon_light};
    for (int i = 0; i < 3; i++)
      g_shadow_strength[i] = uint16_t(float(g_shadow_strength[i]) * (1 - night) + target[i] * night + 0.5f);
  }
  g_shadow_next(x, y, z, a, b, c, d, e, f);
}

// ---- eyes and a solar eclipse (single player)
//
// Staring at the eclipsed sun (the game's, near the middle of the view, the
// way to it clear) for a few seconds: CJ reacts as to spray in the face (the
// game's own CTaskSimpleChoking: coughing, rubbing his eyes), loses a little
// health (never below 25), the health bar flashes. Again and again: a dazzle
// and an afterimage in the middle of his view and blurred sight (the game's
// speed blur), longer each time; forgiven after three minutes. Not in a
// vehicle, a menu, a cutscene, a scripted scene, a fade, indoors, nor in
// SA-MP / open.mp.
namespace eyes {
auto& player = *reinterpret_cast<uint8_t**>(0x00B7CD98);  // CWorld::Players[0].m_pPed
using TaskNewFn = void*(__cdecl*)(uint32_t);
using ChokeCtorFn = void*(__thiscall*)(void*, void*, bool);
using ChokeUpdateFn = void(__thiscall*)(void*, void*, void*, bool);
using ActiveTaskFn = void*(__thiscall*)(void*);
using AddPhysFn = void(__thiscall*)(void*, void*, bool);
using AliveFn = bool(__thiscall*)(void*);
using LosFn = bool(__cdecl*)(const RwV3d*, const RwV3d*, bool, bool, bool, bool, bool, bool, bool);
using SpeedFxFn = void(__cdecl*)(float);
const auto TaskNew = reinterpret_cast<TaskNewFn>(0x0061A5A0);         // CTask::operator new (the task pool)
const auto ChokeCtor = reinterpret_cast<ChokeCtorFn>(0x006202C0);     // CTaskSimpleChoking(attacker, teargas)
const auto ChokeUpdate = reinterpret_cast<ChokeUpdateFn>(0x00620660);  // CTaskSimpleChoking::UpdateChoke
const auto ActiveTask = reinterpret_cast<ActiveTaskFn>(0x00681720);   // CTaskManager::GetActiveTask
const auto AddPhys = reinterpret_cast<AddPhysFn>(0x00600DC0);         // CPedIntelligence::AddTaskPhysResponse
const auto Alive = reinterpret_cast<AliveFn>(0x005E0170);             // CPed::IsAlive
const auto LineClear = reinterpret_cast<LosFn>(0x0056A490);           // CWorld::GetIsLineOfSightClear
const auto SpeedFx = reinterpret_cast<SpeedFxFn>(0x00700BE0);         // CPostEffects::SetSpeedFXManualSpeedCurrentFrame
template <class T> T& At(uintptr_t a) { return *reinterpret_cast<T*>(a); }

float stare = 0;              // seconds looking at it (falls back when not)
int strikes = 0;              // times hurt lately
uint32_t last_strike = 0;     // when (game ms)
uint32_t blur_until = 0, blur_from = 0, glare_from = 0, glare_until = 0, flash_until = 0;
uint32_t los_at = 0;
bool los_clear = false, flashing = false;

bool Quiet() {  // (times it mustn't happen)
  return At<uint8_t>(0x00B7CB49) || At<uint8_t>(0x00B7CB48) || At<uint8_t>(0x00BA67A4) ||  // paused, menu
         At<uint8_t>(0x00B5F851) || At<uint8_t>(0x00B5F852) || At<uint8_t>(0x00B6F065) ||  // cutscene, widescreen
         At<uint16_t>(0x00B73566) || At<uint8_t>(0x00B6F079) || At<float>(0x00B6FC24) > 0 ||  // controls off, fading
         At<uint8_t>(0x00A43088) == 1 || At<int32_t>(0x00B72914) != 0 ||                   // replay, indoors
         At<int32_t>(0x00B7CE74) != 0 || At<void*>(0x00B7CF28) != nullptr;                 // not playing, two players
}

// The spray reaction, as the game starts it: on foot and free (no attack
// under way), the task now made to stop, the choke as his physical response.
void Choke(uint8_t* ped) {
  uint8_t* intel = At<uint8_t*>(uintptr_t(ped) + 0x47C);
  if (!intel) return;
  uint8_t* tm = intel + 4;
  if (At<void*>(uintptr_t(tm) + 0x14)) return;  // (an attack under way)
  void* active = ActiveTask(tm);
  if (!active) return;
  void** vt = *reinterpret_cast<void***>(active);
  const int type = reinterpret_cast<int(__thiscall*)(void*)>(vt[4])(active);  // GetTaskType
  if (type == 0x107) {  // (already choking: longer)
    ChokeUpdate(active, ped, nullptr, false);
    return;
  }
  if (type != 0) return;  // (not just on foot)
  if (!reinterpret_cast<bool(__thiscall*)(void*, void*, int, void*)>(vt[6])(active, ped, 1, nullptr)) return;  // MakeAbortable
  void* task = TaskNew(0x1C);
  if (!task) return;
  ChokeCtor(task, nullptr, false);
  AddPhys(intel, task, true);
}

void Strike(uint8_t* ped, uint32_t now) {
  if (now - last_strike > 180000) strikes = 0;  // (forgiven after three minutes)
  strikes = std::min(strikes + 1, 6);
  last_strike = now;
  Choke(ped);
  float& health = At<float>(uintptr_t(ped) + 0x540);
  if (!At<uint8_t>(0x0096916D) && health > 25) {  // (not with the infinite-health cheat; never below 25)
    health = std::max(25.0f, health - std::min(12.0f, 3.0f * float(strikes)));
    At<uint32_t>(0x00B7CE7C) = now;  // Players[0].m_nLastTimeEnergyLost
  }
  int16_t& flash = At<int16_t>(0x00BAB1DC);  // CHud::m_ItemToFlash
  if (flash == -1) flash = 4, flashing = true, flash_until = now + 1500;
  glare_from = now, glare_until = now + 4000 + 3000 * uint32_t(strikes - 1);
  if (strikes >= 2) blur_from = now, blur_until = now + 4000 * uint32_t(strikes);
}

void Update(const float cam[3], const float fwd[3], const float sun[3], float dt, uint32_t now) {
  if (flashing && now > flash_until) {
    if (At<int16_t>(0x00BAB1DC) == 4) At<int16_t>(0x00BAB1DC) = -1;
    flashing = false;
  }
  if (now < blur_until) {  // (the game's speed blur, eased out)
    const float left = float(blur_until - now) / float(blur_until - blur_from);
    SpeedFx(0.6f + 0.3f * left);
  }
  uint8_t* ped = player;
  bool looking = false;
  if (ped && !Quiet() && !(At<uint32_t>(uintptr_t(ped) + 0x46C) & 0x100) && Alive(ped) && g_solar.on &&
      g_solar.cover > 0.05f && sun[2] > 0.02f) {
    const float along = fwd[0] * sun[0] + fwd[1] * sun[1] + fwd[2] * sun[2];
    if (along > 0.985f) {  // (within about 10 degrees of the middle of the view)
      if (now - los_at > 150) {
        los_at = now;
        const RwV3d a = {cam[0], cam[1], cam[2]}, b = {cam[0] + sun[0] * 800, cam[1] + sun[1] * 800, cam[2] + sun[2] * 800};
        los_clear = LineClear(&a, &b, true, true, false, true, false, true, false);
      }
      looking = los_clear;
    }
  }
  stare = looking ? stare + dt : std::max(0.0f, stare - 0.5f * dt);
  if (stare > 3.5f && now - last_strike > 4000) {
    Strike(ped, now);
    stare = 0;
  }
}

// The dazzle, then the afterimage: in the middle of the view where the sun
// was, bright and warm at first, then a faint green spot fading.
void DrawGlare(uint32_t now) {
  if (now >= glare_until || !*g_star_texture) return;
  const float age = float(now - glare_from) / 1000, span = float(glare_until - glare_from) / 1000;
  const float dazzle = std::max(0.0f, 1 - age / 1.2f), after = (1 - age / span) * std::min(1.0f, age / 0.8f);
  const float w = float(g_screen_w), h = float(g_screen_h), size = h * (0.10f + 0.02f * float(strikes));
  RenderState(kRaster, reinterpret_cast<uintptr_t>(*g_star_texture));
  RenderState(kZTest, 0);
  RenderState(kZWrite, 0);
  RenderState(kVertexAlpha, 1);
  RenderState(kSrcBlend, kBlendOne);
  RenderState(kDestBlend, kBlendOne);
  g_sprite_flag = 0;
  InitSpriteBuffer();
  auto c8 = [](float x) { return uint8_t(std::clamp(x, 0.0f, 1.0f) * 255); };
  if (dazzle > 0)
    RenderBufferedOneXLUSprite(w * 0.5f, h * 0.5f, 1, size * 1.6f, size * 1.6f, c8(dazzle), c8(dazzle * 0.95f),
                               c8(dazzle * 0.8f), 255, 1, 255);
  if (after > 0)
    RenderBufferedOneXLUSprite(w * 0.5f, h * 0.5f, 1, size, size, c8(0.10f * after), c8(0.28f * after),
                               c8(0.16f * after), 255, 1, 255);
  FlushSpriteBuffer();
}
}  // namespace eyes

// ---- an eclipse today: a brief help box ------------------------------------------
// Once a game day: the day looked through every 4 minutes from where you are
// (the same moon and sun as the sky's): a solar eclipse while the sun is up,
// the moon over it (its greatest cover); a lunar one while the moon is up, in
// the earth's shadow (its greatest umbral magnitude; a penumbral one only when
// deep enough to see). When one is still to come (or under way), the game's
// help box says so at the top left, briefly, once a day, as play allows; the
// pause menu's Brief keeps it.
// CHud::SetHelpMessage 00588BE0 (cdecl text, quick, permanent, add to brief).
// The Brief (CMessages::AddToPreviousBriefArray 0069DD50) keeps the text's
// pointer, not a copy, on each of its 20 lines: a buffer of its own for each.
using HelpFn = void(__cdecl*)(const char*, bool, bool, bool);
const auto SetHelpMessage = reinterpret_cast<HelpFn>(0x00588BE0);

struct DayEclipse {
  int solar_at = -1, lunar_at = -1;  // minutes of the greatest phase (-1 none)
  float solar_cover = 0, solar_ratio = 1, solar_d = 9;
  double lunar_umbral = -9, lunar_penumbral = -9;
};

DayEclipse ScanDay(double lat, double lon) {
  DayEclipse e;
  for (int t = 0; t < 1440; t += 4) {
    Moment mm{};
    mm.jd = Now(float(t));
    mm.frame = Local(lat, SiderealDegrees(mm.jd, lon));
    const MoonNow moon = MoonAt(mm);
    const Vec3 sv = Sun(mm.jd);
    Light sl;
    sl.x = float(sv.x), sl.y = float(sv.y), sl.z = float(sv.z);
    const float sun[3] = {mm.frame.To(sl, 0), mm.frame.To(sl, 1), mm.frame.To(sl, 2)};
    if (sun[2] > -0.01f) {
      const SolarNow so = SolarAt(mm, moon, sun);
      if (so.on && so.cover > e.solar_cover) {
        e.solar_cover = so.cover, e.solar_at = t, e.solar_ratio = so.ratio;
        e.solar_d = std::sqrt(so.x * so.x + so.y * so.y);
      }
    }
    if (moon.d[2] > 0) {
      // The moon's middle from the shadow's axis (opposite the sun, from the
      // earth's middle), against the shadow's radii, in the moon's diameters.
      const float anti[3] = {-sun[0], -sun[1], -sun[2]};
      const double sep = std::acos(std::clamp(double(Dot(moon.geo, anti)), -1.0, 1.0)) / kDeg;
      const double r = MoonRadiusDeg(MoonDistanceKm(mm.jd));
      const double umbral = (moon.umbra + r - sep) / (2 * r), penumbral = (moon.penumbra + r - sep) / (2 * r);
      if (umbral > e.lunar_umbral) e.lunar_umbral = umbral, e.lunar_at = umbral > 0 ? t : e.lunar_at;
      if (penumbral > e.lunar_penumbral) {
        e.lunar_penumbral = penumbral;
        if (e.lunar_umbral <= 0 && penumbral > 0) e.lunar_at = t;
      }
    }
  }
  return e;
}

bool NoticeQuiet() {  // (not while the game holds the screen)
  using eyes::At;
  return At<uint8_t>(0x00B7CB49) || At<uint8_t>(0x00B7CB48) || At<uint8_t>(0x00BA67A4) ||  // paused, menu
         At<uint8_t>(0x00B5F851) || At<uint8_t>(0x00B5F852) || At<uint8_t>(0x00B6F065) ||  // cutscene, widescreen
         At<uint8_t>(0x00B6F079) || At<float>(0x00B6FC24) > 0 ||                           // fading
         At<uint8_t>(0x00A43088) == 1 || At<int32_t>(0x00B7CE74) != 0;                     // replay, not playing
}

void EclipseNotice(double lat, double lon, float minutes) {
  if (!g_set.eclipse_notice || !g_set.moon || g_multiplayer) return;
  static int64_t day = INT64_MIN, shown = INT64_MIN;
  static DayEclipse e;
  const int64_t today = int64_t(std::llround(Now(0) * 24));  // (the date, as Now gives it)
  if (today != day) {
    day = today;
    e = ScanDay(lat, lon);
  }
  if (shown == today || NoticeQuiet()) return;
  static char texts[20][200];
  static int next = 0;
  char* text = texts[next];
  constexpr size_t kText = sizeof texts[0];
  auto clock = [](int t, char* out) { std::snprintf(out, 8, "%02d:%02d", t / 60, t % 60); };
  char at[8];
  const bool solar = e.solar_at >= 0 && e.solar_cover > 0.01f && float(e.solar_at) > minutes - 60;
  const bool lunar = e.lunar_at >= 0 && (e.lunar_umbral > 0 || e.lunar_penumbral > 0.6) && float(e.lunar_at) > minutes - 60;
  if (solar && (!lunar || e.solar_at <= e.lunar_at)) {
    clock(e.solar_at, at);
    const char* kind = e.solar_ratio < 1 && e.solar_d + e.solar_ratio <= 1 ? "an annular"
                       : e.solar_cover >= 0.999f                           ? "a total"
                                                                           : "a partial";
    std::snprintf(text, kText, "Today at %s: %s solar eclipse, %d%% of the sun covered. Don't stare at it.", at,
                  kind, int(std::lround(e.solar_cover * 100)));
  } else if (lunar) {
    clock(e.lunar_at, at);
    const char* when = e.lunar_at >= 18 * 60 || e.lunar_at < 6 * 60 ? "Tonight" : "Today";
    if (e.lunar_umbral >= 1)
      std::snprintf(text, kText, "%s at %s: a total lunar eclipse, the moon red in the earth's shadow.", when, at);
    else if (e.lunar_umbral > 0)
      std::snprintf(text, kText, "%s at %s: a partial lunar eclipse, %d%% of the moon in the earth's shadow.",
                    when, at, int(std::lround(std::min(e.lunar_umbral, 1.0) * 100)));
    else
      std::snprintf(text, kText, "%s at %s: a penumbral lunar eclipse, the moon a little dimmed.", when, at);
  } else {
    return;
  }
  shown = today;
  next = (next + 1) % 20;
  SetHelpMessage(text, true, false, true);
}


// After the game's coronas (CCoronas::Render, 0x6FAEC0, its one call), the
// sun among them: in a solar eclipse the moon over it, a disc the sky's
// colour where the sun is (the game's sun, wherever the game has it: the
// moon placed against it as it really is against the real one, to its
// size), leaving the uncovered part: a crescent, a ring.
constexpr uintptr_t kCoronasCall = 0x0053E18E;
using VoidFn = void(__cdecl*)();
VoidFn g_coronas_next = nullptr;
uint32_t g_eyes_ms = 0;
void __cdecl CoronasHook() {
  g_coronas_next();
  g_coronas_calls++;
  if (g_set.eclipse_eyes && !g_multiplayer) {
    const uint32_t now = g_time_ms;
    const float dt = g_eyes_ms && now > g_eyes_ms ? std::min(float(now - g_eyes_ms) / 1000, 0.25f) : 0;
    g_eyes_ms = now;
    float cam[3], fwd[3], sun[3];
    Camera(cam, fwd);
    for (int k = 0; k < 3; k++) sun[k] = g_sun_dirs[3 * (g_sun_index & 15) + k];
    Normalize(sun);
    eyes::Update(cam, fwd, sun, dt, now);
    eyes::DrawGlare(now);
    if (g_set.debug) {
      static uint32_t last = 0;
      if (now - last > 2000) {
        last = now;
        char line[200];
        std::snprintf(line, sizeof line, "NightSky eyes: looking %.3f clear %d stare %.1f strikes %d quiet %d\n",
                      fwd[0] * sun[0] + fwd[1] * sun[1] + fwd[2] * sun[2], int(eyes::los_clear), eyes::stare,
                      eyes::strikes, int(eyes::Quiet()));
        OutputDebugStringA(line);
      }
    }
  }
  if (!g_solar.on) return;
  float s[3];
  for (int k = 0; k < 3; k++) s[k] = g_sun_dirs[3 * (g_sun_index & 15) + k];
  Normalize(s);
  if (s[2] < -0.1f) return;
  float cam[3], fwd[3];
  Camera(cam, fwd);
  // Drawn over what is there (no depth test: at the far distance it lost to
  // the depth buffer and never showed), so only while the sun itself is in
  // view: the line to it clear of buildings, objects and vehicles (checked
  // every 150 ms), as the game's own sun glow fades when it isn't.
  static uint32_t sun_los_at = 0;
  static bool sun_clear = true;
  if (g_time_ms - sun_los_at > 150 || g_time_ms < sun_los_at) {
    sun_los_at = g_time_ms;
    const RwV3d a = {cam[0], cam[1], cam[2]}, b = {cam[0] + s[0] * 800, cam[1] + s[1] * 800, cam[2] + s[2] * 800};
    sun_clear = eyes::LineClear(&a, &b, true, true, false, true, false, true, false);
  }
  if (!sun_clear) return;
  const float away = *reinterpret_cast<const float*>(0x00C3EF9C) * 0.95f;  // (where the game puts its sun)
  const float size = *reinterpret_cast<const float*>(0x00B7C4DC);         // its m_fSunSize
  const float core = size * 2.7335f * 0.45f;  // (the bright disc in its corona, world units out there)
  float right[3] = {s[1], -s[0], 0};
  Normalize(right);
  const float up[3] = {right[1] * s[2] - right[2] * s[1], right[2] * s[0] - right[0] * s[2],
                       right[0] * s[1] - right[1] * s[0]};
  float at[3];
  for (int k = 0; k < 3; k++) at[k] = cam[k] + s[k] * away + (right[k] * g_solar.x + up[k] * g_solar.y) * core;
  const float r = core * g_solar.ratio;
  // The sky's colour at the sun's height (the game's sky: bottom to top).
  const int16_t* sky = reinterpret_cast<const int16_t*>(0x00B7C4C4);
  const float t = Clamp01(s[2] * 2);
  auto ch = [&](int i) { return uint32_t(std::clamp(int(float(sky[3 + i]) * (1 - t) + float(sky[i]) * t), 0, 255)); };
  const uint32_t colour = g_set.debug ? 0xFFFF0000u : 0xFF000000u | ch(0) << 16 | ch(1) << 8 | ch(2);  // (Debug: red)
  constexpr int kSegs = 32;
  Im3DVertex v[kSegs + 1];
  uint16_t idx[kSegs * 3];
  v[0] = {};
  v[0].x = at[0], v[0].y = at[1], v[0].z = at[2], v[0].colour = colour;
  for (int i = 0; i < kSegs; i++) {
    const float a = 6.2831853f * float(i) / kSegs;
    Im3DVertex& x = v[1 + i];
    x = {};
    x.x = at[0] + (right[0] * std::cos(a) + up[0] * std::sin(a)) * r;
    x.y = at[1] + (right[1] * std::cos(a) + up[1] * std::sin(a)) * r;
    x.z = at[2] + (right[2] * std::cos(a) + up[2] * std::sin(a)) * r;
    x.colour = colour;
    idx[3 * i] = 0, idx[3 * i + 1] = uint16_t(1 + i), idx[3 * i + 2] = uint16_t(1 + (i + 1) % kSegs);
  }
  const uintptr_t was[] = {GetRenderState(kFog), GetRenderState(kCull)};
  RenderState(kRaster, 0);
  RenderState(kZTest, 0);
  RenderState(kZWrite, 0);
  RenderState(kVertexAlpha, 0);
  RenderState(kFog, 0);
  RenderState(kCull, kCullNone);
  if (Im3DTransform(v, uint32_t(std::size(v)), nullptr, kIm3DFlags)) {
    Im3DRenderIndexed(kTriList, idx, int(std::size(idx)));
    Im3DEnd();
  }
  RenderState(kFog, was[0]);
  RenderState(kCull, was[1]);
}

void __cdecl RealTimeShadowHook(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t g) {
  if (!g_shadow_light_on) return g_rt_shadow_next(a, b, c, d, e, f, g);
  float* sun = g_sun_dirs + 3 * (g_sun_index & 15);
  const float was[3] = {sun[0], sun[1], sun[2]};
  sun[0] = g_shadow_light[0], sun[1] = g_shadow_light[1], sun[2] = g_shadow_light[2];
  g_rt_shadow_next(a, b, c, d, e, f, g);
  sun[0] = was[0], sun[1] = was[1], sun[2] = was[2];
}

// ---- hooking

// Where the call at `at` (E8 rel32) goes; 0 if it isn't a call.
uintptr_t CallTarget(uintptr_t at) {
  const auto* p = reinterpret_cast<const uint8_t*>(at);
  int32_t rel;
  std::memcpy(&rel, p + 1, 4);
  return p[0] == 0xE8 ? at + 5 + uintptr_t(rel) : 0;
}
void Redirect(uintptr_t at, void* to) {
  DWORD old;
  VirtualProtect(reinterpret_cast<void*>(at), 5, PAGE_EXECUTE_READWRITE, &old);
  const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (at + 5));
  std::memcpy(reinterpret_cast<uint8_t*>(at) + 1, &rel, 4);
  VirtualProtect(reinterpret_cast<void*>(at), 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 5);
}

// The 1.0 US game (its CClouds::Render where NightSky expects it), then each
// call taken, on to where it went before (the game's own, or another
// plugin's: a clouds mod's CClouds::Render, drawn after the stars).
void Install() {
  const auto* code = reinterpret_cast<const uint8_t*>(0x00713950);
  if (code[0] != 0x83 && code[0] != 0xE9) return;  // (not the game NightSky knows: nothing done)
  for (uintptr_t at : kCloudsCalls)
    if (!CallTarget(at)) return;
  if (!CallTarget(kMoonCall)) return;
  for (uintptr_t at : kStarCalls)
    if (!CallTarget(at)) return;
  for (int i = 0; i < 2; i++) g_clouds_next[i] = reinterpret_cast<RenderFn>(CallTarget(kCloudsCalls[i]));
  Redirect(kCloudsCalls[0], reinterpret_cast<void*>(&CloudsRenderAt<0>));
  Redirect(kCloudsCalls[1], reinterpret_cast<void*>(&CloudsRenderAt<1>));
  g_moon_next = reinterpret_cast<CalcScreenCoorsFn>(CallTarget(kMoonCall));
  Redirect(kMoonCall, reinterpret_cast<void*>(&MoonCoorsHook));
  g_star_next[0] = reinterpret_cast<CalcScreenCoorsFn>(CallTarget(kStarCalls[0]));
  g_star_next[1] = reinterpret_cast<CalcScreenCoorsFn>(CallTarget(kStarCalls[1]));
  Redirect(kStarCalls[0], reinterpret_cast<void*>(&StarCoorsHook<0>));
  Redirect(kStarCalls[1], reinterpret_cast<void*>(&StarCoorsHook<1>));
  if (uintptr_t to = CallTarget(kShadowCall)) {
    g_shadow_next = reinterpret_cast<ShadowFn>(to);
    Redirect(kShadowCall, reinterpret_cast<void*>(&ShadowHook));
  }
  if (uintptr_t to = CallTarget(kCoronasCall)) {
    g_coronas_next = reinterpret_cast<VoidFn>(to);
    Redirect(kCoronasCall, reinterpret_cast<void*>(&CoronasHook));
  }
  if (uintptr_t to = CallTarget(kRealTimeShadowCall)) {
    g_rt_shadow_next = reinterpret_cast<RealTimeShadowFn>(to);
    Redirect(kRealTimeShadowCall, reinterpret_cast<void*>(&RealTimeShadowHook));
  }
}

}  // namespace

// For a camera mod: how many magnitudes fainter than the eye its exposure
// reaches (negative: brighter only), this frame and the next.
extern "C" __declspec(dllexport) void __cdecl NightSky_Photo(float extra_magnitudes) {
  g_photo_mag = std::clamp(extra_magnitudes, -6.0f, 10.0f);
  g_photo_ms = g_time_ms ? g_time_ms : 1;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    ReadSettings(module);
    Install();
  }
  return TRUE;
}
