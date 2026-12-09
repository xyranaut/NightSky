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
  const float limit = m.limit - 6.5f * (1 - m.night);  // (only the brightest in twilight)
  if (seen > limit) return;
  float v = std::clamp(1.25f - 0.19f * seen, m.hd ? 0.32f : 0.18f, 1.0f) * Smooth(limit, limit - 0.8f, seen);
  if (l.freq > 0) {
    const float k = 0.15f + 0.3f * Clamp01(airmass / 6);
    v *= 1 - k * (0.5f + 0.5f * std::sin(m.secs * l.freq + l.phase));
  }
  v *= 255 * scale * m.clear * g_set.brightness * Smooth(0.0f, 0.04f, d[2]);
  if (v < 3) return;
  v = std::min(v, 255.0f);
  // (HD's sprite is a sharp point in a faint halo: smaller, the brighter
  // ones a little bigger)
  const float size = m.hd && l.size == 1 ? std::clamp(2.0f - 0.22f * mag, 0.75f, 2.4f)
                                         : std::clamp(0.95f - 0.12f * mag, 0.3f, 1.3f) * l.size;
  RwV3d in = {m.cam[0] + d[0] * kDistance, m.cam[1] + d[1] * kDistance, m.cam[2] + d[2] * kDistance}, out;
  float w, h;
  if (!CalcScreenCoors(&in, &out, &w, &h, false, true)) return;
  RenderBufferedOneXLUSprite(out.x, out.y, out.z, w * size, h * size, uint8_t(v * l.r), uint8_t(v * l.g),
                             uint8_t(v * l.b), 255, 1 / out.z, 255);
}

// HD Sky's textures, read once: "milkyway" (NASA's Deep Star Maps 2020
// Milky Way, in J2000 right ascension and declination) and "star".
void* g_milkyway = nullptr;
void* g_hd_star = nullptr;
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
  if (!mw || !star) return false;
  g_milkyway = *reinterpret_cast<void**>(mw);
  g_hd_star = *reinterpret_cast<void**>(star);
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
RwV3d g_moon_at;
uint16_t g_was_seconds;
uint8_t g_was_minutes, g_was_hours, g_was_day;
float g_was_cloud;

void RestoreClock() {
  if (!g_clock_set) return;
  g_seconds = g_was_seconds, g_minutes = g_was_minutes, g_hours = g_was_hours;
  g_clock_set = false;
}

// Where the moon is in the sky (east, north, up), its age and how much light
// it keeps (an eclipse).
struct MoonNow {
  float d[3];
  double age, eclipse;
};
MoonNow MoonAt(const Moment& m) {
  MoonNow n;
  Vec3 dir;
  Moon(m.jd, &dir, &n.age);
  Light l;
  l.x = float(dir.x), l.y = float(dir.y), l.z = float(dir.z);
  for (int k = 0; k < 3; k++) n.d[k] = m.frame.To(l, k);
  n.eclipse = MoonEclipse(m.jd);
  return n;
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

// ---- meteors

// The year's showers: their peak (month, day), how many days either side,
// meteors a minute at the peak (as seen here: fewer than in life, for the
// screen's sake), and the radiant they stream from (degrees, J2000).
struct Shower {
  int month, day;
  float width, per_minute, ra, dec;
};
constexpr Shower kShowers[] = {
    {1, 3, 0.6f, 5, 230, 49},   // Quadrantids
    {4, 22, 1.0f, 1.5f, 272, 33},  // Lyrids
    {5, 6, 3.0f, 2, 338, -1},   // Eta Aquariids
    {8, 12, 2.5f, 5, 48, 58},   // Perseids
    {10, 21, 2.0f, 1.5f, 95, 16},  // Orionids
    {11, 17, 1.0f, 1.5f, 152, 22},  // Leonids
    {12, 14, 1.5f, 6, 112, 33},  // Geminids
};
constexpr float kSporadicPerMinute = 0.4f;

struct Meteor {
  float p0[3], t[3];  // where it starts (east, north, up) and the way it goes
  float speed;        // radians a second
  float life, age;    // seconds
  float mag;
};
std::vector<Meteor> g_meteors;

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Normalize(float v[3]) {
  const float n = std::sqrt(Dot(v, v)) + 1e-9f;
  for (int k = 0; k < 3; k++) v[k] /= n;
}

// A meteor from a radiant (east, north, up): somewhere 10 to 60 degrees
// from it, going away from it.
void Spawn(const float r[3], float mag) {
  float a[3] = {r[1], -r[0], 0};  // (some direction across the radiant)
  if (Dot(a, a) < 1e-4f) a[0] = 1, a[1] = 0, a[2] = 0;
  Normalize(a);
  const float b[3] = {r[1] * a[2] - r[2] * a[1], r[2] * a[0] - r[0] * a[2], r[0] * a[1] - r[1] * a[0]};
  const float spin = float(2 * kPi) * Random(), off = float((10 + 50 * Random()) * kDeg);
  Meteor m;
  for (int k = 0; k < 3; k++)
    m.p0[k] = r[k] * std::cos(off) + (a[k] * std::cos(spin) + b[k] * std::sin(spin)) * std::sin(off);
  if (m.p0[2] < 0.15f) return;
  for (int k = 0; k < 3; k++) m.t[k] = m.p0[k] - r[k];
  const float along = Dot(m.t, m.p0);
  for (int k = 0; k < 3; k++) m.t[k] -= m.p0[k] * along;
  Normalize(m.t);
  m.speed = float((15 + 25 * Random()) * kDeg);
  m.life = 0.35f + 0.6f * Random();
  m.age = 0;
  m.mag = mag;
  if (g_meteors.size() < 6) g_meteors.push_back(m);
}

// This frame's new meteors (dt seconds), and those under way drawn: a head
// and a fading trail.
void Meteors(const Moment& m, float dt) {
  if (m.night > 0.6f && m.clear > 0.5f) {
    int year, month;
    double day;
    CalendarDate(m.jd, &year, &month, &day);
    for (const Shower& s : kShowers) {
      double off = m.jd - JulianDay(year, s.month, s.day);
      if (off > 182) off -= 365.25;
      if (off < -182) off += 365.25;
      const float activity = std::exp(-float(off * off) / (s.width * s.width));
      if (activity < 0.02f) continue;
      Vec3 v = FromRaDec(s.ra * kDeg, s.dec * kDeg);
      double pm[3][3];
      Precession(m.jd, pm);
      v = Apply(pm, v);
      Light r;
      r.x = float(v.x), r.y = float(v.y), r.z = float(v.z);
      const float rad[3] = {m.frame.To(r, 0), m.frame.To(r, 1), m.frame.To(r, 2)};
      if (rad[2] <= 0) continue;  // (its radiant below the horizon: none)
      if (Random() < s.per_minute * activity * rad[2] * dt / 60) Spawn(rad, 3.5f * Random() - 1);
    }
    if (Random() < kSporadicPerMinute * dt / 60) {
      float r[3] = {2 * Random() - 1, 2 * Random() - 1, 2 * Random() - 1};
      Normalize(r);
      Spawn(r, 1 + 2.5f * Random());
    }
  }
  for (size_t i = 0; i < g_meteors.size();) {
    Meteor& e = g_meteors[i];
    e.age += dt;
    if (e.age > e.life) {
      g_meteors.erase(g_meteors.begin() + i);
      continue;
    }
    const float fade = std::sin(float(kPi) * e.age / e.life);  // (brightens, then goes out)
    for (int k = 0; k < 8; k++) {
      const float back = e.age - 0.02f * k;
      if (back < 0) break;
      const float ang = e.speed * back;
      Light l;
      l.x = e.p0[0] * std::cos(ang) + e.t[0] * std::sin(ang);
      l.y = e.p0[1] * std::cos(ang) + e.t[1] * std::sin(ang);
      l.z = e.p0[2] * std::cos(ang) + e.t[2] * std::sin(ang);
      // (already east, north, up: drawn through an identity frame)
      Moment local = m;
      local.frame = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
      local.dome[0] = local.dome[1] = 0;
      l.r = 1, l.g = 0.97f, l.b = 0.9f;
      l.freq = 0;
      l.size = 0.8f - 0.07f * k;
      Draw(local, l, e.mag + 0.35f * k + 2.5f * (1 - fade), 1);
    }
    i++;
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
  const MoonNow moon = MoonAt(m);
  // A bright moon up washes out the faint stars and the Milky Way.
  if (g_set.moonlight)
    m.limit -= 1.8f * float(MoonLit(moon.age) * moon.eclipse) * Smooth(-0.05f, 0.3f, moon.d[2]);
  if (m.night > 0.01f && m.clear > 0.01f && (g_set.stars || g_set.planets || g_set.galaxy || g_set.meteors)) {
    DrawSky(m);
    if (g_set.meteors) {
      g_sprite_flag = 0;
      InitSpriteBuffer();
      Meteors(m, dt);
      FlushSpriteBuffer();
    }
  }
  if (g_set.moon) PlaceMoon(m, moon);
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
