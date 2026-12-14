// ============================================================================
//  Sample settings: stored in settings.ini next to the exe
// ============================================================================
#pragma once
#include <cstdio>
#include <cstring>
#include <string>

namespace lite {
struct Settings {
    // graphics
    int quality = 1;          // 0 = basic (classic renderer), 1 = high (shaders)
    bool shadows = true;
    int msaa = 4;             // 0, 2 or 4
    bool bloom = true;
    bool vsync = true;
    float viewDist = 1.0f;    // 0.5 .. 1.5
    float brightness = 1.0f;  // 0.7 .. 1.4
    // audio
    float master = 0.85f, music = 0.55f, sfx = 0.85f, engine = 0.7f;
    int station = 1;          // 0 off, 1..3
    // display / controls
    bool fullscreen = true;
    float fov = 62.f;
    float sens = 0.5f;        // mouse sensitivity 0.1 .. 1.0
    bool showFps = false;
    char name[20] = "Player"; // multiplayer name
};
inline Settings& cfg() { static Settings s; return s; }

inline void saveSettings(const char* path = "settings.ini") {
    FILE* f = fopen(path, "w");
    if (!f) return;
    Settings& s = cfg();
    fprintf(f, "quality=%d\nshadows=%d\nmsaa=%d\nbloom=%d\nvsync=%d\nviewDist=%.2f\nbrightness=%.2f\n", s.quality, s.shadows, s.msaa, s.bloom, s.vsync, s.viewDist, s.brightness);
    fprintf(f, "master=%.2f\nmusic=%.2f\nsfx=%.2f\nengine=%.2f\nstation=%d\n", s.master, s.music, s.sfx, s.engine, s.station);
    fprintf(f, "fullscreen=%d\nfov=%.1f\nsens=%.2f\nshowFps=%d\nname=%s\n", s.fullscreen, s.fov, s.sens, s.showFps, s.name);
    fclose(f);
}
inline void loadSettings(const char* path = "settings.ini") {
    FILE* f = fopen(path, "r");
    if (!f) return;
    Settings& s = cfg();
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char* k = line;
        char* v = eq + 1;
        size_t n = strlen(v);
        while (n && (v[n - 1] == '\n' || v[n - 1] == '\r')) v[--n] = 0;
        float x = (float)atof(v);
        if (!strcmp(k, "quality")) s.quality = (int)x;
        else if (!strcmp(k, "shadows")) s.shadows = x != 0;
        else if (!strcmp(k, "msaa")) s.msaa = (int)x;
        else if (!strcmp(k, "bloom")) s.bloom = x != 0;
        else if (!strcmp(k, "vsync")) s.vsync = x != 0;
        else if (!strcmp(k, "viewDist")) s.viewDist = x;
        else if (!strcmp(k, "brightness")) s.brightness = x;
        else if (!strcmp(k, "master")) s.master = x;
        else if (!strcmp(k, "music")) s.music = x;
        else if (!strcmp(k, "sfx")) s.sfx = x;
        else if (!strcmp(k, "engine")) s.engine = x;
        else if (!strcmp(k, "station")) s.station = (int)x;
        else if (!strcmp(k, "fullscreen")) s.fullscreen = x != 0;
        else if (!strcmp(k, "fov")) s.fov = x;
        else if (!strcmp(k, "sens")) s.sens = x;
        else if (!strcmp(k, "showFps")) s.showFps = x != 0;
        else if (!strcmp(k, "name")) { strncpy(s.name, v, sizeof(s.name) - 1); s.name[sizeof(s.name) - 1] = 0; }
    }
    fclose(f);
    if (s.msaa != 0 && s.msaa != 2 && s.msaa != 4) s.msaa = 4;
    if (s.viewDist < 0.5f) s.viewDist = 0.5f;
    if (s.viewDist > 1.5f) s.viewDist = 1.5f;
    if (s.sens < 0.1f) s.sens = 0.1f;
    if (s.fov < 45.f) s.fov = 45.f;
    if (s.fov > 90.f) s.fov = 90.f;
}
}  // namespace lite
