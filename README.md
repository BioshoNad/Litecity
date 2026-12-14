# SAMPLE v0.4 on LiteEngine

An open-world game with a story, built on a from-scratch engine (Win32 + OpenGL, **zero dependencies**).
Builds to one `LiteCity.exe` (rename it to anything). Run it: intro -> main menu -> play.

## Build
- Double-click `build.bat` (needs MSYS2/MinGW-w64 or Visual Studio Build Tools), **or**
- upload everything to GitHub: the included Action builds it (Actions tab -> Artifacts -> LiteCity-exe).

Manual MinGW command:
`g++ -std=c++17 -O2 main.cpp -o LiteCity.exe -mwindows -static -lopengl32 -lgdi32 -luser32 -lwinmm -lws2_32`

## First run creates
- `cars sound/` with `start_engine.wav` and `car_sound.wav` - replace them with your own 16-bit WAV sounds any time
- `settings.ini` (your options) and `sample.sav` (when you save from the phone: J > G Files > SAVE)
- `sample_gl_log.txt` only if the HD renderer cannot start (then the game uses BASIC graphics; send me that file)

## Controls
| Key / mouse | Action |
|---|---|
| W A S D | move (relative to the camera) / drive |
| MOUSE | look around (also around your car) |
| RIGHT mouse (hold) | aim (over-the-shoulder camera + crosshair) |
| LEFT mouse | fire / punch |
| R | reload |
| U | weapon slots: click one to equip (time slows down) |
| SHIFT | sprint (uses stamina) |
| E | use / enter shops / pick items / talk |
| F | enter or leave a car |
| I | engine on / off |
| H | horn |
| Q | switch John <-> Jason |
| J | phone: LP Media, Messages, Calls, G Files |
| M | full map (drag, wheel = zoom, click = waypoint, X = clear) |
| ESC | pause menu: Back to game / Settings / Exit |
| F2 / F11 | HD <-> BASIC graphics / fullscreen |

## What is in v0.4
- **Intro**: "Powered By M.hosein's HandMade created engine LITEENGINE" with a rising light, then the `m.ho*` square that becomes a star and releases six stars
- **Main menu**: Single Player, Multiplayer, **Settings**, Quit (blue shape grows on hover). Multiplayer asks for your **name** first
- **Settings**: Graphics (HD, shadows, anti-aliasing, bloom, vsync, view distance, brightness), Music, Sound, Display (fullscreen, FOV, mouse sensitivity, FPS)
- **Pause menu** (ESC) with Settings, and Exit -> Back / Exit to main menu / Exit to desktop
- **New map**: Central District towers, Maple Heights suburbs with houses, Sunset Beach with palms and a pier, Harbor Docks (containers, cranes), Skyline Airport (runway, tower), Greenfield Park, ocean and mountains
- **GTA-style HUD**: round rotating radar (bottom-left) with **health, armor, food** bars and a stamina line, cash, wanted stars, weapon and ammo (top-right)
- **Full-screen map** (M) with district names, blips and waypoint
- **Characters**: articulated people (faces, hair styles, clothes), animated walk/run/aim/punch/hands-up, ragdoll-style falls
- **Weapons**: M1911, Glock 17, Revolver, Desert Hawk, Micro SMG, Machine Pistol, AK-47, Pump Shotgun, Combat Shotgun, Sniper. **6 sidearm slots + 2 heavy slots**
- **Ammu-Nation** (walk inside, clerk shows the guns, buy / sell / ammo / body armor). The **gym entrance is behind the shop**
- **Supermarket**: shelves of chips, Nuffela, yoghurt, burgers; basket + checkout; **rob the seller** by aiming a gun at him
- **Bills House**: pay your bills down to $0
- **Gym**: treadmill, bench press, dumbbells, punching bag, pull-up bar, protein shake machine; train strength and stamina
- Hunger, armor, stamina; story with John, Jason, Marcus and Dante; phone, radio, multiplayer presence

## Engine files
`engine.h` window/input/text | `glapi.h` OpenGL layer | `renderer.h` shaders, shadow maps, MSAA, bloom | `gfx.h` sky, textures, cars | `human.h` characters + guns |
`audio.h` sound | `net.h` multiplayer | `model.h` OBJ loader | `settings.h` options | `fontdata.h` embedded font | `main.cpp` the game

## Real car models
Drop a Wavefront OBJ at `assets/car.obj` (see assets/README.txt).

## Honest limits
It is a real modern lighting pipeline, but models are procedural shapes and textures are generated in code, so it looks like a stylised
game from the early 2010s - not GTA 5 / Unreal 5. The next big jump needs real art assets (OBJ models, photo textures), which the engine can load.
Font: DejaVu Sans Mono Bold (Bitstream Vera / DejaVu licence).
