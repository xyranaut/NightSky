// The sky's astronomy: dates, sidereal time, precession, the planets, the
// moon and the galaxy. Directions are unit vectors in the equatorial frame
// (x to the March equinox, z to the north celestial pole), of J2000 or of
// the date as each says.
#pragma once

namespace nightsky {

struct Vec3 {
  double x = 0, y = 0, z = 0;
};

// The Julian date of a calendar day (Gregorian), at 0h UT plus `day`'s
// fraction.
double JulianDay(int year, int month, double day);
// The calendar day of a Julian date (Gregorian), its day's fraction kept.
void CalendarDate(double jd, int* year, int* month, double* day);
// Whether US daylight saving time is on at local noon of that day, as the
// rules of that year had it (1987-2006: the first Sunday of April to the last
// of October; from 2007: the second Sunday of March to the first of November;
// before 1987: the last Sunday of April to the last of October).
bool UsDaylightSaving(int year, int month, int day);
// Local mean sidereal time, degrees, at a longitude (east positive).
double SiderealDegrees(double jd_ut, double lon_east);
// The precession of the equinoxes from J2000 to the date (IAU 1976): a
// J2000 direction times m is the direction of the date.
void Precession(double jd, double m[3][3]);
Vec3 Apply(const double m[3][3], const Vec3& v);
// A direction from right ascension and declination (radians).
Vec3 FromRaDec(double ra, double dec);
// A direction of J2000 from galactic longitude and latitude (degrees).
Vec3 FromGalactic(double l, double b);

// The five planets the eye sees (Mercury, Venus, Mars, Jupiter, Saturn):
// their directions (J2000, geocentric) and visual magnitudes, from JPL's
// approximate Keplerian elements (Standish; 1800-2050).
struct PlanetSeen {
  Vec3 dir;
  double mag = 0;
};
constexpr int kPlanets = 5;
void Planets(double jd, PlanetSeen out[kPlanets]);

// The moon's direction (of the date, geocentric; its main periodic terms,
// about a tenth of a degree) and its age through the month: 0 new, 0.25
// first quarter, 0.5 full, 0.75 last quarter.
void Moon(double jd, Vec3* dir, double* age);
// The sun's direction (of the date, geocentric), as the moon's terms have it.
Vec3 Sun(double jd);
// Ecliptic (degrees) to an equatorial direction, at an obliquity (degrees).
Vec3 FromEcliptic(double lambda, double beta, double obliquity);
// The moon's ecliptic longitude and latitude, and the sun's longitude
// (degrees, of the date).
void MoonSun(double jd, double* lambda, double* beta, double* sun);
// The moon's distance from the earth's middle (km; its main terms, about
// 100 km) and the sun's (astronomical units).
double MoonDistanceKm(double jd);
double SunDistanceAu(double jd);
// Their radii as seen (degrees) at those distances.
double MoonRadiusDeg(double km);
double SunRadiusDeg(double au);
// The earth's shadow where the moon is: the umbra's and penumbra's radii
// (degrees, round the point opposite the sun, as from the earth's middle).
void EarthShadow(double jd, double* umbra, double* penumbra);
// The light on a point of the moon `gap` degrees from the shadow's middle
// (1 outside it): its brightness, and per colour in rgb (deep in the umbra
// dim red, from sunlight bent through the earth's air).
double EclipseLight(double gap, double umbra, double penumbra, double rgb[3]);
// How much of the moon is lit (0 new, 1 full), from its age.
double MoonLit(double age);
// How much light the moon keeps in the earth's shadow: 1 outside it, a
// little in the penumbra less, about 0.05 deep in the umbra (a lunar
// eclipse: 9 December 1992, total over the Americas).
double MoonEclipse(double jd);

}  // namespace nightsky
