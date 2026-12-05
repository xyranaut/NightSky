// NightSky: the real night sky for SA 1.0 (US), an ASI plugin.
//
// The game draws twelve stars, always in the same places, and a moon that
// hangs low due south, its phase the day of the month. NightSky draws the
// sky over the place the camera is, at the game's time and date:
//
//  - the 2,887 stars the eye sees on a dark night (src/stars.inc, from the
//    Yale Bright Star Catalogue), where they are, as bright as they are and
//    of their colour, turning through the night, dimmer near the horizon,
//    fewer under the cities' lights, twinkling;
//  - Mercury, Venus, Mars, Jupiter and Saturn where they are that night;
//  - the Milky Way where the sky is dark enough (the desert, the country,
//    not the cities), across the sky as it lies, its bright middle in
//    Sagittarius and the dark rift through Aquila and Cygnus;
//  - the moon where it is, rising and setting as it does, in its phase.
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
using RenderSpriteFn = void(__cdecl*)(float, float, float, float, float, uint8_t, uint8_t, uint8_t, int16_t, float,
                                      uint8_t);
const auto RenderBufferedOneXLUSprite = reinterpret_cast<RenderSpriteFn>(0x0070E4A0);
const auto FlushSpriteBuffer = reinterpret_cast<void(__cdecl*)()>(0x0070CF20);
const auto InitSpriteBuffer = reinterpret_cast<void(__cdecl*)()>(0x0070CFB0);
const auto CloudsRender = reinterpret_cast<void(__cdecl*)()>(0x00713950);

// The calls NightSky takes: CClouds::Render's (two: the scene and its
// mirror), and in it CalcScreenCoors for the moon and for the game's stars.
constexpr uintptr_t kCloudsCalls[] = {0x0053DCA2, 0x0053DFA0};
constexpr uintptr_t kMoonCall = 0x00713ABB;
constexpr uintptr_t kStarCalls[] = {0x00713E81, 0x00713FB9};

enum : int { kRaster = 1, kZWrite = 6, kZTest = 8, kSrcBlend = 10, kDestBlend = 11, kVertexAlpha = 12 };
constexpr int kBlendOne = 2;

void RenderState(int state, uintptr_t value) {
  using Fn = int(__cdecl*)(int, uintptr_t);
  reinterpret_cast<Fn>(*reinterpret_cast<uintptr_t*>(g_rw_engine + 0x20))(state, value);
}

// ---- settings (NightSky.ini, beside the plugin)

enum class DateMode { Story, Today, Fixed };
struct Settings {
  bool stars = true, planets = true, galaxy = true, moon = true, city_lights = true;
  DateMode date = DateMode::Story;
  int year = 1992, month = 1, day = 1;  // Fixed's date; Story's start
  float brightness = 1.0f;
} g_set;
bool g_multiplayer = false;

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
  char text[64];
  GetPrivateProfileStringA("NightSky", "Date", "Story", text, sizeof text, path);
  g_set.date = !_stricmp(text, "Today") ? DateMode::Today : !_stricmp(text, "Fixed") ? DateMode::Fixed : DateMode::Story;
  g_set.year = GetPrivateProfileIntA("NightSky", "Year", 1992, path);
  g_set.month = std::clamp<int>(GetPrivateProfileIntA("NightSky", "Month", 1, path), 1, 12);
  g_set.day = std::clamp<int>(GetPrivateProfileIntA("NightSky", "Day", 1, path), 1, 31);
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
  Vec3 j2000;          // as catalogued
  float x, y, z;       // of the date
  float mag;
  float r, g, b;
  float freq, phase;   // its twinkle (0: steady)
  float size = 1;      // the galaxy's glow: bigger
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

// The faintest star seen there: 5.5 in the desert, about 3 under a city.
float Limit(float x, float y) {
  if (!g_set.city_lights) return 5.5f;
  struct City {
    float x, y, r;
  };
  static const City kCities[] = {{1800, -1500, 1300}, {-2000, 500, 1000}, {2100, 1600, 1000}};
  float glow = 0;
  for (const City& c : kCities) {
    const float d2 = ((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y)) / (c.r * c.r);
    glow = std::max(glow, std::exp(-d2));
  }
  return 5.5f - 2.5f * glow;
}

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
  float limit;    // the faintest magnitude seen
  float secs;     // for the twinkle
  Frame frame;
  double jd;
};

// One light, if it's up, in sight and bright enough.
void Draw(const Moment& m, const Light& l, float mag, float scale) {
  const float d[3] = {m.frame.To(l, 0), m.frame.To(l, 1), m.frame.To(l, 2)};
  if (d[2] <= 0.0f) return;
  if (d[0] * m.fwd[0] + d[1] * m.fwd[1] + d[2] * m.fwd[2] < 0.1f) return;  // (behind the camera)
  // The air: dimmer towards the horizon (an air mass's extinction).
  const float airmass = 1 / (d[2] + 0.025f);
  const float seen = mag + 0.25f * (std::min(airmass, 12.0f) - 1);
  const float limit = m.limit - 6.5f * (1 - m.night);  // (only the brightest in twilight)
  if (seen > limit) return;
  float v = std::clamp(1.25f - 0.19f * seen, 0.18f, 1.0f) * Smooth(limit, limit - 0.8f, seen);
  if (l.freq > 0) {
    const float k = 0.15f + 0.3f * Clamp01(airmass / 6);
    v *= 1 - k * (0.5f + 0.5f * std::sin(m.secs * l.freq + l.phase));
  }
  v *= 255 * scale * m.clear * g_set.brightness * Smooth(0.0f, 0.04f, d[2]);
  if (v < 3) return;
  v = std::min(v, 255.0f);
  const float size = std::clamp(0.95f - 0.12f * mag, 0.3f, 1.3f) * l.size;
  RwV3d in = {m.cam[0] + d[0] * kDistance, m.cam[1] + d[1] * kDistance, m.cam[2] + d[2] * kDistance}, out;
  float w, h;
  if (!CalcScreenCoors(&in, &out, &w, &h, false, true)) return;
  RenderBufferedOneXLUSprite(out.x, out.y, out.z, w * size, h * size, uint8_t(v * l.r), uint8_t(v * l.g),
                             uint8_t(v * l.b), 255, 1 / out.z, 255);
}

void DrawSky(const Moment& m) {
  RenderState(kZTest, 0);
  RenderState(kZWrite, 0);
  RenderState(kVertexAlpha, 1);
  RenderState(kSrcBlend, kBlendOne);
  RenderState(kDestBlend, kBlendOne);
  RenderState(kRaster, reinterpret_cast<uintptr_t>(*g_star_texture));
  g_sprite_flag = 0;
  InitSpriteBuffer();
  // The galaxy, where the sky is dark enough, before the stars.
  if (g_set.galaxy) {
    const float seen = Smooth(4.4f, 5.4f, m.limit) * m.night;
    if (seen > 0.02f)
      for (const Light& g : g_glow) Draw(m, g, 2.5f, 0.11f * seen * g.phase);
  }
  if (g_set.stars)
    for (const Light& s : g_stars) Draw(m, s, s.mag, 1);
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

void PlaceMoon(const Moment& m) {
  Vec3 dir;
  double age;
  Moon(m.jd, &dir, &age);
  const Light l = {{}, float(dir.x), float(dir.y), float(dir.z)};
  const float d[3] = {m.frame.To(l, 0), m.frame.To(l, 1), m.frame.To(l, 2)};
  // The game's moon is as bright as 220 less the minutes from 03:40 (at most
  // 220), times what fog and cloud leave: the time that gives this brightness.
  const int bright = int(220 * m.night * Smooth(-0.01f, 0.1f, d[2]));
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

// CClouds::Render, through NightSky.
void __cdecl CloudsRenderHook() {
  if (g_area != 0) {
    CloudsRender();
    return;
  }
  static bool made = false;
  if (!made) MakeSky(), made = true;
  Moment m;
  Camera(m.cam, m.fwd);
  const float minutes = float(g_hours) * 60 + float(g_minutes) + float(g_seconds) / 60;
  // Night as the game's sky has it: dark from about 21:00 to 05:00, twilight
  // either side.
  m.night = minutes >= 1200 ? Smooth(1200, 1320, minutes) : 1 - Smooth(240, 360, minutes);
  m.clear = Clamp01(1 - std::max(g_fog, g_cloud));
  m.limit = Limit(m.cam[0], m.cam[1]) - 3 * (1 - m.clear);
  m.secs = float(g_time_ms % 600000u) / 1000;
  m.jd = Now(minutes);
  double lat, lon;
  Where(m.cam[0], m.cam[1], &lat, &lon);
  m.frame = Local(lat, SiderealDegrees(m.jd, lon));
  Precess(m.jd);
  if (m.night > 0.01f && m.clear > 0.01f && (g_set.stars || g_set.planets || g_set.galaxy)) DrawSky(m);
  if (g_set.moon) PlaceMoon(m);
  CloudsRender();
  g_moon_pending = false;
  RestoreClock();
  if (g_day_set) g_day = g_was_day, g_day_set = false;
  if (g_cloud_set) g_cloud = g_was_cloud, g_cloud_set = false;
}

// The moon's CalcScreenCoors: the moon's place (and the clock back, the
// brightness taken; the day stays until its phase is drawn).
bool __cdecl MoonCoorsHook(const RwV3d* in, RwV3d* out, float* w, float* h, bool far_check, bool near_check) {
  if (g_moon_pending) {
    g_moon_pending = false;
    RestoreClock();
    return CalcScreenCoors(&g_moon_at, out, w, h, far_check, near_check);
  }
  return CalcScreenCoors(in, out, w, h, far_check, near_check);
}

// The game's stars' CalcScreenCoors: not on the screen, with NightSky's on.
bool __cdecl StarCoorsHook(const RwV3d* in, RwV3d* out, float* w, float* h, bool far_check, bool near_check) {
  if (g_set.stars && g_area == 0) return false;
  return CalcScreenCoors(in, out, w, h, far_check, near_check);
}

// ---- hooking

// The call at `at` (E8 rel32) to `want`, made a call to `to`; false if it
// isn't that call (not the 1.0 US game, or another plugin took it).
bool IsCall(uintptr_t at, uintptr_t want) {
  const auto* p = reinterpret_cast<const uint8_t*>(at);
  int32_t rel;
  std::memcpy(&rel, p + 1, 4);
  return p[0] == 0xE8 && at + 5 + uintptr_t(rel) == want;
}
void Redirect(uintptr_t at, void* to) {
  DWORD old;
  VirtualProtect(reinterpret_cast<void*>(at), 5, PAGE_EXECUTE_READWRITE, &old);
  const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (at + 5));
  std::memcpy(reinterpret_cast<uint8_t*>(at) + 1, &rel, 4);
  VirtualProtect(reinterpret_cast<void*>(at), 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 5);
}

void Install() {
  for (uintptr_t at : kCloudsCalls)
    if (!IsCall(at, 0x00713950)) return;  // (another game version: nothing done)
  if (!IsCall(kMoonCall, 0x0070CE30)) return;
  for (uintptr_t at : kStarCalls)
    if (!IsCall(at, 0x0070CE30)) return;
  for (uintptr_t at : kCloudsCalls) Redirect(at, reinterpret_cast<void*>(&CloudsRenderHook));
  Redirect(kMoonCall, reinterpret_cast<void*>(&MoonCoorsHook));
  for (uintptr_t at : kStarCalls) Redirect(at, reinterpret_cast<void*>(&StarCoorsHook));
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    ReadSettings(module);
    Install();
  }
  return TRUE;
}
