dusk
====

first-person motorcycle ride down a wide highway through a full 24-hour
day / night cycle, with a Genshin-style settings drawer in the corner.
C + raylib, one window.

run
---
double-click Dusk.exe. it pulls the project files from
github.com/vuesae/dusk into the same folder and starts the game.
after the first run the files are already there, so it starts straight away.
bump version.txt in the repo to make everyone download the new files.

controls
--------
  W / Up ........ throttle
  S / Down / Space ... brake
  A D / Left Right ... steer
  F11 ........... toggle fullscreen
  ESC ........... quit

  round button top-right ... flips the ride into the ink doodle
                              (and the bike + renderer with it)
  SETTINGS tab bottom-left .. opens the settings panel

settings panel
--------------
  opens from the bottom-left tab with a slide/fade, pauses the ride
  Graphics tab:
    - graphics quality: Low / Medium / High (draw distance, tree count,
      blur / bloom / focus tap counts, lens droplet layers)
    - motion blur slider 0..150% (whole-screen camera blur + tree smear)
  World tab:
    - time of day: 24-hour slider (00:00 .. 23:45, 15 min steps) blending
      night -> dawn -> day -> dusk palettes, stars, moon, sun glow, lamps
    - weather: Clear / Rain (falling rain, water beads and rivulets
      running down the lens, wet road with puddles, ripples, reflections)

what you see
------------
  - intro logo: heart, beat, swirl into a dot (12 fps), one-frame rgb tear
  - overcast day matches the classic look; night has stars, moon, glowing
    street lamps and tail lights; dawn / dusk get a low warm sun glow
  - whole-screen motion blur: radial zoom blur + directional smearing
    around the vanishing point, stronger with speed, scaled by the slider
  - trees sway in the wind and receive extra radial motion blur taps
  - wide action-cam lens: barrel FOV, sharp centre and blurred edges,
    edge chromatic aberration, halation bloom around the sky and lights
  - dry grey asphalt with dashed lane lines and solid white edge lines
  - in rain: running rivulets with refraction / glints, condensation
    beads, wet asphalt film, puddles with ripples and sky reflections
  - silver traffic ahead with glowing red tail lights, oncoming lights
  - soft low-contrast phone-camera grade, lifted blacks, slight cool cast
  - crash: black flicker, hard cut, slow fade back in
  - sound: engine note tied to revs, wind / road rush that rises with
    speed, rain loop when it rains, car pass-by whoosh, crash crunch,
    exhaust pop when you chop the throttle
  - the whole render has a second life as pen-on-paper sketch

layout
------
  Dusk.exe                bootstrapper: fetch from the repo, then play
  version.txt             bump to trigger a re-download
  prebuilt/dusk.exe       the game
  src/dusk.c              game source
  src/shaders/*.frag      scene / post / cockpit / logo shaders
  src/dusk_assets.h       embedded cockpit atlas + shader strings
  assets/                 cockpit art (real + doodle), atlas
  tools/embed_assets.py   rebuilds dusk_assets.h from assets + shaders
  vendor/                 raylib 5.5 static lib for mingw64
  screenshots/            the two modes

build by hand
-------------
  gcc -O2 -std=c99 src\dusk.c -Ivendor\raylib-5.5_win64_mingw-w64\include ^
      vendor\raylib-5.5_win64_mingw-w64\lib\libraylib.a ^
      -lopengl32 -lgdi32 -lwinmm -lm -o prebuilt\dusk.exe -s

raylib is zlib-licensed, see LICENSE-RAYLIB.txt.
