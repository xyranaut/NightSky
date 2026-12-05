# NightSky for SA

The real night sky for SA (PC, 1.0 US): the stars, the planets, the Milky Way
and the moon where they really are, over the place you are, at the game's time
and date.

The game draws twelve stars, always in the same places, and a moon that hangs
low in the south. NightSky replaces them with:

- **The stars you would see:** the 2,887 stars of magnitude 5.5 or brighter,
  from the Yale Bright Star Catalogue. Each is where it is, as bright as it
  is and its own colour. They turn across the sky through the night, fade
  near the horizon and twinkle.
- **The planets:** Mercury, Venus, Mars, Jupiter and Saturn, where they were
  that night, shining steadily.
- **The Milky Way:** where the sky is dark enough (the desert, the country),
  lying across the sky as it does, brightest towards Sagittarius, with the
  dark rift through Aquila and Cygnus.
- **City lights:** fewer stars in Los Santos than out in the desert, and no
  Milky Way in town.
- **The moon:** where it is, rising and setting as it does, in its real phase.

## Where and when

- **Where:** the map is laid over California and Nevada, with Los Santos on
  Los Angeles, San Fierro on San Francisco and Las Venturas on Las Vegas.
  Wherever the camera is gives the latitude and longitude the sky is
  worked out for, so it changes as you travel.
- **When:** the game's clock is Pacific time. The date is the story's: a new
  game starts on 1 January 1992, the year the game is set in, and each of
  the game's days moves the date on a day. As the story goes on, the seasons'
  stars come round and the planets move. In SA-MP and open.mp the date is
  always today's, the real one.
- **Accuracy:** stars are placed for that date (precession from J2000). The
  planets follow JPL's approximate orbital elements (1800 to 2050). The moon
  uses its main periodic terms, good to about a tenth of a degree.

## Settings

`NightSky.ini`, beside the plugin:

| Key | |
|---|---|
| `Stars`, `Planets`, `MilkyWay`, `Moon` | 1 on, 0 off |
| `CityLights` | 1: fewer stars under the cities' lights |
| `Date` | `Story` (1992 on, as the game's days pass), `Today` (your computer's date) or `Fixed` (`Year`, `Month`, `Day`) |
| `Brightness` | How bright the stars are drawn, 0.1 to 4 |

## Installing

Put `NightSky.asi` and `NightSky.ini` in the game's folder or in a Modloader
folder. It needs an ASI loader, and the 1.0 US game; on any other version it
does nothing.

On a Mac, [MacAndreas](https://github.com/Mac-Andreas/app) builds it from this
source and runs it.

## Building

- **Windows:** `cmake -S . -B build -A Win32` and `cmake --build build --config Release`
  (Visual Studio, x86). Every push builds `NightSky.asi` (Actions), and a tag
  makes a release.
- **Anywhere else:** clang-cl with the Windows SDK and C runtime from
  [xwin](https://github.com/Jake-Shadle/xwin), as MacAndreas does.

`src/stars.inc` comes from the catalogue: `tools/make-stars.py bsc5.dat > src/stars.inc`.

## How it works

The plugin takes the game's calls to `CClouds::Render` (the sky), and in it
the calls placing the moon and the game's own stars.

- **Stars, planets and Milky Way:** drawn with the game's own sprites before
  its moon and clouds.
- **The moon:** the game's own, drawn in the place NightSky gives it. For the
  moment it's drawn, the game's clock and day are set to give its brightness
  and phase.
- **The game's own stars:** left out.

## Credits

- **The Yale Bright Star Catalogue, 5th revised edition** (Hoffleit and
  Warren, 1991; public domain) for the stars.
- **E. M. Standish's approximate positions of the major planets** (JPL) for
  the planets.
- **Jean Meeus's *Astronomical Algorithms*** for the moon and the time.

## Licence

MIT (`LICENSE`).
