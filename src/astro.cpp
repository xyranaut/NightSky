#include "astro.h"

#include <algorithm>
#include <cstdint>
#include <cmath>

namespace nightsky {
namespace {

constexpr double kPi = 3.14159265358979323846, kDeg = kPi / 180, kArcsec = kDeg / 3600;

double Wrap360(double d) {
  d = std::fmod(d, 360);
  return d < 0 ? d + 360 : d;
}

// 0 Sunday ... 6 Saturday.
int Weekday(int year, int month, int day) {
  return int(std::fmod(std::floor(JulianDay(year, month, day) + 1.5), 7.0));
}
// The day of the month of the n-th (1-based; 0: the last) Sunday.
int Sunday(int year, int month, int n) {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (n > 0) {
    const int first = 1 + (7 - Weekday(year, month, 1)) % 7;
    return first + 7 * (n - 1);
  }
  int last = kDays[month - 1];
  if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) last = 29;
  return last - Weekday(year, month, last);
}

struct Elements {
  double a, e, i, l, peri, node;           // J2000: AU, -, degrees
  double da, de, di, dl, dperi, dnode;     // per Julian century
};
constexpr Elements kEarth = {1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0,
                             0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0};
struct PlanetData {
  Elements el;
  double mag0;  // its visual magnitude at 1 AU from the sun and from us
};
const PlanetData kPlanetData[kPlanets] = {
    {{0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593, 0.00000037, 0.00001906,
      -0.00594749, 149472.67411175, 0.16047689, -0.12534081},
     -0.42},  // Mercury
    {{0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255, 0.00000390, -0.00004107,
      -0.00078890, 58517.81538729, 0.00268329, -0.27769418},
     -4.40},  // Venus
    {{1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891, 0.00001847, 0.00007882,
      -0.00813131, 19140.30268499, 0.44441088, -0.29257343},
     -1.52},  // Mars
    {{5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909, -0.00011607, -0.00013253,
      -0.00183714, 3034.74612775, 0.21252668, 0.20469106},
     -9.40},  // Jupiter
    {{9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448, -0.00125060, -0.00050991,
      0.00193609, 1222.49362201, -0.41897216, -0.28867794},
     -8.88},  // Saturn
};

// A body's place around the sun: ecliptic J2000 coordinates (AU), T
// centuries from J2000.
Vec3 Heliocentric(const Elements& el, double t) {
  const double a = el.a + el.da * t, e = el.e + el.de * t, i = (el.i + el.di * t) * kDeg;
  const double l = el.l + el.dl * t, peri = el.peri + el.dperi * t, node = el.node + el.dnode * t;
  const double w = (peri - node) * kDeg, o = node * kDeg, m = Wrap360(l - peri) * kDeg;
  double ea = m + e * std::sin(m);
  for (int k = 0; k < 8; k++) ea -= (ea - e * std::sin(ea) - m) / (1 - e * std::cos(ea));
  const double xp = a * (std::cos(ea) - e), yp = a * std::sqrt(1 - e * e) * std::sin(ea);
  const double cw = std::cos(w), sw = std::sin(w), co = std::cos(o), so = std::sin(o), ci = std::cos(i),
               si = std::sin(i);
  return {(cw * co - sw * so * ci) * xp + (-sw * co - cw * so * ci) * yp,
          (cw * so + sw * co * ci) * xp + (-sw * so + cw * co * ci) * yp, (sw * si) * xp + (cw * si) * yp};
}

}  // namespace

// Ecliptic (degrees) to an equatorial direction, at an obliquity (degrees).
Vec3 FromEcliptic(double lambda, double beta, double obliquity) {
  const double e = obliquity * kDeg, l = lambda * kDeg, b = beta * kDeg;
  const double x = std::cos(b) * std::cos(l), y = std::cos(b) * std::sin(l), z = std::sin(b);
  return {x, y * std::cos(e) - z * std::sin(e), y * std::sin(e) + z * std::cos(e)};
}


double JulianDay(int year, int month, double day) {
  if (month <= 2) {
    year--;
    month += 12;
  }
  const int a = year / 100, b = 2 - a + a / 4;
  return std::floor(365.25 * (year + 4716)) + std::floor(30.6001 * (month + 1)) + day + b - 1524.5;
}

void CalendarDate(double jd, int* year, int* month, double* day) {
  const double z = std::floor(jd + 0.5), f = jd + 0.5 - z;
  const double alpha = std::floor((z - 1867216.25) / 36524.25);
  const double a = z + 1 + alpha - std::floor(alpha / 4);
  const double b = a + 1524, c = std::floor((b - 122.1) / 365.25), d = std::floor(365.25 * c);
  const double e = std::floor((b - d) / 30.6001);
  *day = b - d - std::floor(30.6001 * e) + f;
  *month = int(e < 14 ? e - 1 : e - 13);
  *year = int(*month > 2 ? c - 4716 : c - 4715);
}

bool UsDaylightSaving(int year, int month, int day) {
  int start_month, start_day, end_month, end_day;
  if (year >= 2007) {
    start_month = 3, start_day = Sunday(year, 3, 2), end_month = 11, end_day = Sunday(year, 11, 1);
  } else if (year >= 1987) {
    start_month = 4, start_day = Sunday(year, 4, 1), end_month = 10, end_day = Sunday(year, 10, 0);
  } else {
    start_month = 4, start_day = Sunday(year, 4, 0), end_month = 10, end_day = Sunday(year, 10, 0);
  }
  const int at = month * 100 + day;
  return at >= start_month * 100 + start_day && at < end_month * 100 + end_day;
}

double SiderealDegrees(double jd_ut, double lon_east) {
  const double t = (jd_ut - 2451545.0) / 36525;
  return Wrap360(280.46061837 + 360.98564736629 * (jd_ut - 2451545.0) + 0.000387933 * t * t + lon_east);
}

void Precession(double jd, double m[3][3]) {
  const double t = (jd - 2451545.0) / 36525;
  const double zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) * kArcsec;
  const double z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) * kArcsec;
  const double theta = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) * kArcsec;
  const double cz = std::cos(zeta), sz = std::sin(zeta), cZ = std::cos(z), sZ = std::sin(z);
  const double ct = std::cos(theta), st = std::sin(theta);
  m[0][0] = cz * ct * cZ - sz * sZ;
  m[0][1] = -sz * ct * cZ - cz * sZ;
  m[0][2] = -st * cZ;
  m[1][0] = cz * ct * sZ + sz * cZ;
  m[1][1] = -sz * ct * sZ + cz * cZ;
  m[1][2] = -st * sZ;
  m[2][0] = cz * st;
  m[2][1] = -sz * st;
  m[2][2] = ct;
}

Vec3 Apply(const double m[3][3], const Vec3& v) {
  return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
          m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
}

Vec3 FromRaDec(double ra, double dec) {
  return {std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
}

Vec3 FromGalactic(double l, double b) {
  const double x = std::cos(b * kDeg) * std::cos(l * kDeg), y = std::cos(b * kDeg) * std::sin(l * kDeg),
               z = std::sin(b * kDeg);
  // The galactic frame to J2000 (the IAU's, as Hipparcos gives it).
  return {-0.0548755604 * x + 0.4941094279 * y - 0.8676661490 * z,
          -0.8734370902 * x - 0.4448296300 * y - 0.1980763734 * z,
          -0.4838350155 * x + 0.7469822445 * y + 0.4559837762 * z};
}

void Planets(double jd, PlanetSeen out[kPlanets]) {
  const double t = (jd - 2451545.0) / 36525;
  const Vec3 earth = Heliocentric(kEarth, t);
  for (int k = 0; k < kPlanets; k++) {
    const Vec3 p = Heliocentric(kPlanetData[k].el, t);
    const Vec3 g = {p.x - earth.x, p.y - earth.y, p.z - earth.z};
    const double r = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    const double delta = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
    const double lambda = std::atan2(g.y, g.x) / kDeg, beta = std::asin(g.z / delta) / kDeg;
    out[k].dir = FromEcliptic(lambda, beta, 23.43928);
    out[k].mag = kPlanetData[k].mag0 + 5 * std::log10(r * delta);
  }
}

// The moon: ELP-2000/82's main periodic terms as Meeus gives them
// (Astronomical Algorithms, chapter 47: about 10 arcseconds, 0.003 degrees,
// enough for eclipses to the minute). Each row: the multiples of D, M, M'
// and F; the longitude's sine coefficient and the distance's cosine one
// (millionths of a degree, metres) or the latitude's sine one.
struct LunarTerm {
  int8_t d, m, mp, f;
  int32_t a, b;
};
constexpr LunarTerm kLunarLR[] = {
    {0, 0, 1, 0, 6288774, -20905355}, {2, 0, -1, 0, 1274027, -3699111}, {2, 0, 0, 0, 658314, -2955968},
    {0, 0, 2, 0, 213618, -569925},    {0, 1, 0, 0, -185116, 48888},     {0, 0, 0, 2, -114332, -3149},
    {2, 0, -2, 0, 58793, 246158},     {2, -1, -1, 0, 57066, -152138},   {2, 0, 1, 0, 53322, -170733},
    {2, -1, 0, 0, 45758, -204586},    {0, 1, -1, 0, -40923, -129620},   {1, 0, 0, 0, -34720, 108743},
    {0, 1, 1, 0, -30383, 104755},     {2, 0, 0, -2, 15327, 10321},      {0, 0, 1, 2, -12528, 0},
    {0, 0, 1, -2, 10980, 79661},      {4, 0, -1, 0, 10675, -34782},     {0, 0, 3, 0, 10034, -23210},
    {4, 0, -2, 0, 8548, -21636},      {2, 1, -1, 0, -7888, 24208},      {2, 1, 0, 0, -6766, 30824},
    {1, 0, -1, 0, -5163, -8379},      {1, 1, 0, 0, 4987, -16675},       {2, -1, 1, 0, 4036, -12831},
    {2, 0, 2, 0, 3994, -10445},       {4, 0, 0, 0, 3861, -11650},       {2, 0, -3, 0, 3665, 14403},
    {0, 1, -2, 0, -2689, -7003},      {2, 0, -1, 2, -2602, 0},          {2, -1, -2, 0, 2390, 10056},
    {1, 0, 1, 0, -2348, 6322},        {2, -2, 0, 0, 2236, -9884},       {0, 1, 2, 0, -2120, 5751},
    {0, 2, 0, 0, -2069, 0},           {2, -2, -1, 0, 2048, -4950},      {2, 0, 1, -2, -1773, 4130},
    {2, 0, 0, 2, -1595, 0},           {4, -1, -1, 0, 1215, -3958},      {0, 0, 2, 2, -1110, 0},
    {3, 0, -1, 0, -892, 3258},        {2, 1, 1, 0, -810, 2616},         {4, -1, -2, 0, 759, -1897},
    {0, 2, -1, 0, -713, -2117},       {2, 2, -1, 0, -700, 2354},        {2, 1, -2, 0, 691, 0},
    {2, -1, 0, -2, 596, 0},           {4, 0, 1, 0, 549, -1423},         {0, 0, 4, 0, 537, -1117},
    {4, -1, 0, 0, 520, -1571},        {1, 0, -2, 0, -487, -1739},       {2, 1, 0, -2, -399, 0},
    {0, 0, 2, -2, -381, -4421},       {1, 1, 1, 0, 351, 0},             {3, 0, -2, 0, -340, 0},
    {4, 0, -3, 0, 330, 0},            {2, -1, 2, 0, 327, 0},            {0, 2, 1, 0, -323, 1165},
    {1, 1, -1, 0, 299, 0},            {2, 0, 3, 0, 294, 0},             {2, 0, -1, -2, 0, 8752},
};
constexpr LunarTerm kLunarB[] = {
    {0, 0, 0, 1, 5128122, 0}, {0, 0, 1, 1, 280602, 0},   {0, 0, 1, -1, 277693, 0}, {2, 0, 0, -1, 173237, 0},
    {2, 0, -1, 1, 55413, 0},  {2, 0, -1, -1, 46271, 0},  {2, 0, 0, 1, 32573, 0},   {0, 0, 2, 1, 17198, 0},
    {2, 0, 1, -1, 9266, 0},   {0, 0, 2, -1, 8822, 0},    {2, -1, 0, -1, 8216, 0},  {2, 0, -2, -1, 4324, 0},
    {2, 0, 1, 1, 4200, 0},    {2, 1, 0, -1, -3359, 0},   {2, -1, -1, 1, 2463, 0},  {2, -1, 0, 1, 2211, 0},
    {2, -1, -1, -1, 2065, 0}, {0, 1, -1, -1, -1870, 0},  {4, 0, -1, -1, 1828, 0},  {0, 1, 0, 1, -1794, 0},
    {0, 0, 0, 3, -1749, 0},   {0, 1, -1, 1, -1565, 0},   {1, 0, 0, 1, -1491, 0},   {0, 1, 1, 1, -1475, 0},
    {0, 1, 1, -1, -1410, 0},  {0, 1, 0, -1, -1344, 0},   {1, 0, 0, -1, -1335, 0},  {0, 0, 3, 1, 1107, 0},
    {4, 0, 0, -1, 1021, 0},   {4, 0, -1, 1, 833, 0},     {0, 0, 1, -3, 777, 0},    {4, 0, -2, 1, 671, 0},
    {2, 0, 0, -3, 607, 0},    {2, 0, 2, -1, 596, 0},     {2, -1, 1, -1, 491, 0},   {2, 0, -2, 1, -451, 0},
    {0, 0, 3, -1, 439, 0},    {2, 0, 2, 1, 422, 0},      {2, 0, -3, -1, 421, 0},   {2, 1, -1, 1, -366, 0},
    {2, 1, 0, 1, -351, 0},    {4, 0, 0, 1, 331, 0},      {2, -1, 1, 1, 315, 0},    {2, -2, 0, -1, 302, 0},
    {0, 0, 1, 3, -283, 0},    {2, 1, 1, -1, -229, 0},    {1, 1, 0, -1, 223, 0},    {1, 1, 0, 1, 223, 0},
    {0, 1, -2, -1, -220, 0},  {2, 1, -1, -1, -220, 0},   {1, 0, 1, 1, -185, 0},    {2, -1, -2, -1, 181, 0},
    {0, 1, 2, 1, -177, 0},    {4, 0, -2, -1, 176, 0},    {4, -1, -1, -1, 166, 0},  {1, 0, 1, -1, -164, 0},
    {4, 0, 1, -1, 132, 0},    {1, 0, -1, -1, -119, 0},   {4, -1, 0, -1, 115, 0},   {2, -2, 0, 1, 107, 0},
};

struct LunarNow {
  double lambda, beta, km;  // of the date's equinox (geometric), degrees and km
};
LunarNow Lunar(double jd) {
  const double t = (jd - 2451545.0) / 36525, t2 = t * t, t3 = t2 * t, t4 = t3 * t;
  const double lp = 218.3164477 + 481267.88123421 * t - 0.0015786 * t2 + t3 / 538841 - t4 / 65194000;
  const double d = (297.8501921 + 445267.1114034 * t - 0.0018819 * t2 + t3 / 545868 - t4 / 113065000) * kDeg;
  const double m = (357.5291092 + 35999.0502909 * t - 0.0001536 * t2 + t3 / 24490000) * kDeg;
  const double mp = (134.9633964 + 477198.8675055 * t + 0.0087414 * t2 + t3 / 69699 - t4 / 14712000) * kDeg;
  const double f = (93.2720950 + 483202.0175233 * t - 0.0036539 * t2 - t3 / 3526000 + t4 / 863310000) * kDeg;
  const double e = 1 - 0.002516 * t - 0.0000074 * t2;  // (the earth's orbit's shrinking eccentricity)
  double sl = 0, sr = 0, sb = 0;
  for (const LunarTerm& k : kLunarLR) {
    const double arg = k.d * d + k.m * m + k.mp * mp + k.f * f;
    const double ef = k.m == 0 ? 1 : (k.m == 1 || k.m == -1) ? e : e * e;
    sl += k.a * ef * std::sin(arg);
    sr += k.b * ef * std::cos(arg);
  }
  for (const LunarTerm& k : kLunarB) {
    const double ef = k.m == 0 ? 1 : (k.m == 1 || k.m == -1) ? e : e * e;
    sb += k.a * ef * std::sin(k.d * d + k.m * m + k.mp * mp + k.f * f);
  }
  const double a1 = (119.75 + 131.849 * t) * kDeg, a2 = (53.09 + 479264.290 * t) * kDeg;
  const double a3 = (313.45 + 481266.484 * t) * kDeg, lpr = lp * kDeg;
  sl += 3958 * std::sin(a1) + 1962 * std::sin(lpr - f) + 318 * std::sin(a2);
  sb += -2235 * std::sin(lpr) + 382 * std::sin(a3) + 175 * std::sin(a1 - f) + 175 * std::sin(a1 + f) +
        127 * std::sin(lpr - mp) - 115 * std::sin(lpr + mp);
  return {Wrap360(lp + sl / 1e6), sb / 1e6, 385000.56 + sr / 1000};
}

// The sun's apparent longitude (degrees, of the date; aberration in) and
// distance (AU): Meeus chapter 25, about 0.01 degrees.
void Solar(double jd, double* lon, double* au) {
  const double t = (jd - 2451545.0) / 36525;
  const double l0 = 280.46646 + 36000.76983 * t + 0.0003032 * t * t;
  const double m = (357.52911 + 35999.05029 * t - 0.0001537 * t * t) * kDeg;
  const double c = (1.914602 - 0.004817 * t - 0.000014 * t * t) * std::sin(m) +
                   (0.019993 - 0.000101 * t) * std::sin(2 * m) + 0.000289 * std::sin(3 * m);
  const double e = 0.016708634 - 0.000042037 * t;
  const double nu = m + c * kDeg;
  *au = 1.000001018 * (1 - e * e) / (1 + e * std::cos(nu));
  *lon = Wrap360(l0 + c - 0.00569);
}

void MoonSun(double jd, double* lambda, double* beta, double* sun) {
  const LunarNow l = Lunar(jd);
  double au;
  Solar(jd, sun, &au);
  *lambda = l.lambda, *beta = l.beta;
}

Vec3 Sun(double jd) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  return FromEcliptic(sun, 0, 23.43929 - 0.01300417 * (jd - 2451545.0) / 36525);
}

double MoonLit(double age) { return 0.5 * (1 - std::cos(2 * kPi * age)); }

double MoonDistanceKm(double jd) { return Lunar(jd).km; }

double SunDistanceAu(double jd) {
  double lon, au;
  Solar(jd, &lon, &au);
  return au;
}

double MoonRadiusDeg(double km) { return std::asin(1737.4 / km) / kDeg; }
double SunRadiusDeg(double au) { return 0.266563 / au; }

void EarthShadow(double jd, double* umbra, double* penumbra) {
  // (from the earth's middle, at the moon's distance: the moon's parallax and
  // the sun's, less or plus the sun's radius; the air widens both 2%)
  const double km = MoonDistanceKm(jd), au = SunDistanceAu(jd);
  const double pm = std::asin(6378.14 / km) / kDeg, ps = 8.794 / 3600 / au, ss = SunRadiusDeg(au);
  *umbra = 1.02 * (pm + ps - ss);
  *penumbra = 1.02 * (pm + ps + ss);
}

double EclipseLight(double gap, double umbra, double penumbra, double rgb[3]) {
  // (the penumbra: the part of the sun still seen from there; the umbra: only
  // the light bent through the earth's air, sunsets' red, brighter toward its
  // edge)
  const double sun = std::clamp((gap - umbra) / (penumbra - umbra), 0.0, 1.0);
  const double seen = sun * sun * (3 - 2 * sun);
  const double edge = std::clamp(gap / umbra, 0.0, 1.0);
  const double red[3] = {0.050, 0.016, 0.006};
  // (rgb as the eye sees it, which compresses light: a sliver at a third of
  // the full moon's still looks bright beside the umbra's red; the return,
  // the light itself, for how much it lights the sky)
  for (int k = 0; k < 3; k++) rgb[k] = std::pow(seen + (1 - seen) * red[k] * (0.4 + 1.6 * edge * edge), 0.45);
  return seen + (1 - seen) * 0.02 * (0.4 + 1.6 * edge * edge);
}

double MoonEclipse(double jd) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  // The moon's middle's distance from the shadow's middle (opposite the
  // sun), degrees; its light averaged over the disc (its middle and six
  // points round it).
  const double dl = Wrap360(lambda - sun) - 180;
  double umbra, penumbra, rgb[3];
  EarthShadow(jd, &umbra, &penumbra);
  const double r = MoonRadiusDeg(MoonDistanceKm(jd)) * 0.65;
  double sum = EclipseLight(std::sqrt(dl * dl + beta * beta), umbra, penumbra, rgb);
  for (int i = 0; i < 6; i++) {
    const double a = i * kPi / 3, x = dl + r * std::cos(a), y = beta + r * std::sin(a);
    sum += EclipseLight(std::sqrt(x * x + y * y), umbra, penumbra, rgb);
  }
  return sum / 7;
}

void Moon(double jd, Vec3* dir, double* age) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  *dir = FromEcliptic(lambda, beta, 23.43929 - 0.01300417 * (jd - 2451545.0) / 36525);
  *age = Wrap360(lambda - sun) / 360;
}

}  // namespace nightsky
