# NightSky for SA

The real night sky for SA (PC, 1.0 US): the stars, the planets, the Milky Way
and the moon where they really are, over the place you are, at the game's time
and date.

The game draws twelve stars, always in the same places, and a moon that hangs
low in the south. NightSky replaces them with:

- **The stars you would see:** every star the eye can see, from the Yale
  Bright Star Catalogue. Each is where it is, as bright as it
  is and its own colour. They turn across the sky through the night, fade
  near the horizon and twinkle.
- **The planets:** Mercury, Venus, Mars, Jupiter and Saturn, where they were
  that night, shining steadily.
- **The Milky Way:** where the sky is dark enough (the desert, the country),
  lying across the sky as it does, brightest towards Sagittarius, with the
  dark rift through Aquila and Cygnus.
- **The moon:** where it is, rising and setting as it does, in its real phase.
  In a lunar eclipse on its real dates it goes dark (9 December 1992, total
  over the Americas).
- **Meteors:** one now and then, and the year's showers on their nights,
  streaming from their radiants: the Quadrantids, Lyrids, Eta Aquariids,
  Perseids, Orionids, Leonids and Geminids.

What you see depends on where you are and what you've just seen, as in real
life:

- **Light pollution:** the cities' cores (downtown Los Santos, the Strip,
  central San Fierro), their suburbs and airports, and the towns (Palomino
  Creek, Montgomery, Fort Carson, Bayside and the rest) each light the sky.
  Over them the faint stars and the Milky Way are gone. From afar their glow
  sits low on the horizon in their direction, so out in the desert the sky
  is dark overhead and Las Venturas glows to the north-east.
- **Height:** there's less air and haze above you the higher you are. From
  Mount Chiliad's top, a tower's roof or a plane at night you see more and
  fainter stars, down to magnitude 6.5: 8,404 of them, and a brighter Milky
  Way.
- **The moon:** a bright moon up washes out the faint stars and the Milky
  Way. Moonless nights are the darkest.
- **Your eyes:** out of a lit room or a city, the faint stars come out over a
  minute or so, as eyes adapt to the dark. Bright lights take that away
  again in seconds.

## In the game

Clear nights around the map, from MacAndreas on a Mac, with the HUD hidden.
The sky's colour is the game's own; the stars, the planets and the Milky
Way are NightSky's.

| | |
|---|---|
| ![The desert at Verdant Meadows](screenshots/desert.jpg)<br>**The desert** at Verdant Meadows, looking north-east towards Las Venturas | ![The desert, straight up](screenshots/desert-overhead.jpg)<br>**The desert, straight up:** far from the towns, the faint stars are out |
| ![Mount Chiliad's top, straight up](screenshots/chiliad-overhead.jpg)<br>**Mount Chiliad's top, straight up:** the Milky Way, with more and fainter stars for the height | ![Mount Chiliad's top](screenshots/chiliad.jpg)<br>**Mount Chiliad's top,** looking north-west |
| ![Out at sea](screenshots/sea.jpg)<br>**Out at sea** south of Los Santos: the Milky Way over the water | ![Montgomery](screenshots/montgomery.jpg)<br>**Montgomery,** a country town: more stars than in the cities, fewer than in the desert |
| ![Grove Street](screenshots/grove-street.jpg)<br>**Grove Street, Los Santos:** only a few bright stars through the city's lights | ![The Strip](screenshots/the-strip.jpg)<br>**The Strip, Las Venturas:** its lights wash out every star |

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
| `CityLights` | 1: the places' lights wash the sky out over them and glow on the horizon |
| `EyeAdaptation` | 1: the faint stars come out as your eyes get used to the dark |
| `Moonlight` | 1: a bright moon washes out the faint stars |
| `Meteors` | 1: meteors, and the showers on their nights |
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

## With other mods

A clouds or sky mod that takes the same calls as NightSky keeps working:
NightSky draws the stars, then hands over to it, so its clouds pass in front
of the stars. NightSky also dims the stars with the game's own cloud cover
and fog.

## Credits

- **The Yale Bright Star Catalogue, 5th revised edition** (Hoffleit and
  Warren, 1991; public domain) for the stars.
- **E. M. Standish's approximate positions of the major planets** (JPL) for
  the planets.
- **Jean Meeus's *Astronomical Algorithms*** for the moon and the time.

## Licence

MIT (`LICENSE`).
