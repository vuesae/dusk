dusk
====

first-person motorcycle ride at night, in the rain. C + raylib, one window,
no menus.

run
---
double-click Dusk.exe. it pulls the project files from
github.com/vuesae/dusk into the same folder and starts the game.
after the first run the files are already there, so it starts straight away.
bump version.txt in the repo to make everyone download the new files.

controls
--------
  W / Up ........ throttle
  S / Down ...... brake
  A D / Left Right ... steer
  Space ......... lean forward
  F11 ........... toggle fullscreen
  ESC ........... quit

  round button top-right ... flips the night ride into the ink doodle
                              (and the bike + renderer with it)

what you see
------------
  - intro logo: heart, beat, swirl into a dot (12 fps), one-frame rgb tear
  - full moon fixed in the sky, stars, clouds, rain
  - wet road, puddle ripples, reflections, lamp glare
  - far lights bloom into bokeh, centre stays sharp, edges fall off
  - oncoming headlights flash the eye, thunder answers lightning
  - crash: black flicker, hard cut, slow fade back in
  - sound: engine note tied to revs, rain bed, wind / road rush that
    rises with speed, delayed thunder, car pass-by whoosh, crash
    crunch, exhaust pop when you chop the throttle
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
