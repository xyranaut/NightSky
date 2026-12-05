#include "astro.h"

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

// Ecliptic (degrees) to an equatorial direction, at an obliquity (degrees).
Vec3 FromEcliptic(double lambda, double beta, double obliquity) {
  const double e = obliquity * kDeg, l = lambda * kDeg, b = beta * kDeg;
  const double x = std::cos(b) * std::cos(l), y = std::cos(b) * std::sin(l), z = std::sin(b);
  return {x, y * std::cos(e) - z * std::sin(e), y * std::sin(e) + z * std::cos(e)};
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

// The moon's ecliptic longitude and latitude, and the sun's longitude
// (degrees, of the date).
void MoonSun(double jd, double* lambda, double* beta, double* sun) {
  const double d = jd - 2451545.0;
  const double l = 218.316 + 13.176396 * d, m = (134.963 + 13.064993 * d) * kDeg;
  const double f = (93.272 + 13.229350 * d) * kDeg, dd = (297.850 + 12.190749 * d) * kDeg;
  const double ms = (357.529 + 0.98560028 * d) * kDeg;
  *lambda = l + 6.289 * std::sin(m) + 1.274 * std::sin(2 * dd - m) + 0.658 * std::sin(2 * dd) -
            0.186 * std::sin(ms) - 0.059 * std::sin(2 * dd - 2 * m) - 0.057 * std::sin(2 * dd - ms - m) +
            0.053 * std::sin(2 * dd + m) - 0.046 * std::sin(2 * dd - ms) - 0.041 * std::sin(m - ms) -
            0.035 * std::sin(dd) + 0.031 * std::sin(m + ms);
  *beta = 5.128 * std::sin(f) + 0.281 * std::sin(m + f) + 0.278 * std::sin(m - f) + 0.173 * std::sin(2 * dd - f);
  *sun = 280.459 + 0.98564736 * d + 1.915 * std::sin(ms) + 0.020 * std::sin(2 * ms);
}

double MoonLit(double age) { return 0.5 * (1 - std::cos(2 * kPi * age)); }

double MoonEclipse(double jd) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  // Its distance from the shadow's middle (opposite the sun), degrees;
  // the umbra about 0.70 degrees across from the middle, the penumbra 1.25,
  // the moon 0.26 itself.
  const double dl = Wrap360(lambda - sun) - 180;
  const double gap = std::sqrt(dl * dl + beta * beta);
  if (gap > 1.25 + 0.26) return 1;
  if (gap > 0.70 + 0.26) return 1 - 0.25 * (1.51 - gap) / 0.55;  // the penumbra: a little dimmer
  if (gap > 0.70 - 0.26) return 0.75 - 0.70 * (0.96 - gap) / 0.52;  // going in
  return 0.05;  // deep in the umbra
}

void Moon(double jd, Vec3* dir, double* age) {
  double lambda, beta, sun;
  MoonSun(jd, &lambda, &beta, &sun);
  *dir = FromEcliptic(lambda, beta, 23.43929 - 0.01300417 * (jd - 2451545.0) / 36525);
  *age = Wrap360(lambda - sun) / 360;
}

}  // namespace nightsky
