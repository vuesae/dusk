dusk
====

first-person motorcycle ride down a wide highway under a flat overcast sky.
C + raylib, one window, no menus.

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

what you see
------------
  - intro logo: heart, beat, swirl into a dot (12 fps), one-frame rgb tear
  - blown-out white overcast sky, pale fields, low tree line, guardrails
  - wide action-cam lens: barrel FOV, radial speed blur around the
    vanishing point, sharp centre and blurred edges, edge chromatic
    aberration, halation bloom around the sky and tail lights
  - dry grey asphalt with dashed lane lines and solid white edge lines
  - silver traffic ahead with glowing red tail lights, oncoming lights
  - soft low-contrast phone-camera grade, lifted blacks, slight cool cast
  - crash: black flicker, hard cut, slow fade back in
  - sound: engine note tied to revs, wind / road rush that rises with
    speed, car pass-by whoosh, crash crunch, exhaust pop when you chop
    the throttle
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
