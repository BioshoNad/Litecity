// ============================================================================
//  SAMPLE  v0.4  -  open-world game running on LiteEngine
//  New map with districts, enterable shops, weapons, gym, characters, menus.
// ============================================================================
#include "engine.h"
#include "settings.h"
#include "audio.h"
#include "net.h"
#include "human.h"
#include "renderer.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
using namespace lite;
namespace au = lite::audio;

// ------------------------------------------------------------- constants ---
static const int   N = 12;                     // N x N city blocks
static const float PITCH = 62.f;               // block + road
static const float HALF = N * PITCH * 0.5f;    // 372
static const float DAY_LEN = 360.f;            // seconds per full day
static const int   MAXCARS = 90, MAXPEDS = 100;
enum { S_SUPER, S_AMMO, S_JOB, S_BILLS, S_HOSP, S_GYM };
enum { D_SUBURB, D_DOWNTOWN, D_BEACH, D_PORT, D_AIRPORT, D_PARK, D_COUNT };
static const char* DISTRICT_NAMES[D_COUNT] = {"MAPLE HEIGHTS", "CENTRAL DISTRICT", "SUNSET BEACH", "HARBOR DOCKS", "SKYLINE AIRPORT", "GREENFIELD PARK"};

struct Building { float x, z, hx, hz, h, r, g, b; int style; };
struct Spot { int type; float x, z, r, g, b; const char* name; };
struct Car {
    bool used = false, dead = false;
    int kind = 0;  // 0 traffic, 1 police, 2 owned/player, 3 stalled
    int type = 0;  // body shape: 0 sedan, 1 sports, 2 SUV
    float x = 0, z = 0, heading = 0, speed = 0, hp = 100, r = 1, g = 1, b = 1;
    int axis = 0, dir = 1;
    float lineC = 0, maxSpd = 12, stuck = 0, rev = 0, revSteer = 1, cool = 0, wreck = 0, idle = 0, despawn = 0;
};
struct Ped {
    bool alive = false;
    float x = 0, z = 0, heading = 0, t = 0, fear = 0, timer = 0, phase = 0, hp = 100;
    gfx::HumanLook look;
    // ragdoll-lite: a knocked-out / dead pedestrian flies, lands and lies on the ground
    float vx = 0, vy = 0, vz = 0, py = 0, lie = 0;
};
struct Particle { float x, y, z, vx, vy, vz, life, maxLife, r, g, b; };
struct Tracer { float x0, y0, z0, x1, y1, z1, life; };
struct Job { bool active = false; float x = 0, z = 0, time = 0; int reward = 0; };
struct Toast { std::string s; float t; };

// ---- weapons: 6 normal slots + 2 heavy slots, like the real thing
struct Weapon {
    const char* name; int cls;  // 0 = normal, 1 = heavy
    int price; float dmg, rate, spread, range; int mag, pack, packPrice; bool autoFire; int pellets; float heat; int snd, model; float scale;
};
static const int NW = 10, MAX_NORMAL = 6, MAX_HEAVY = 2;
static const Weapon WEAPONS[NW] = {
    {"M1911 Pistol", 0, 250, 28, 3.0f, 0.012f, 60, 12, 24, 40, false, 1, 3, 0, 0, 1.f},
    {"Glock 17", 0, 400, 24, 4.5f, 0.016f, 60, 17, 34, 50, false, 1, 3, 0, 1, 1.f},
    {"Revolver", 0, 500, 55, 1.6f, 0.010f, 70, 6, 18, 45, false, 1, 4, 0, 2, 1.f},
    {"Desert Hawk", 0, 950, 75, 1.5f, 0.012f, 70, 7, 14, 70, false, 1, 5, 0, 3, 1.f},
    {"Micro SMG", 0, 800, 17, 12.f, 0.05f, 45, 30, 60, 60, true, 1, 4, 0, 4, 1.f},
    {"Machine Pistol", 0, 650, 15, 14.f, 0.06f, 40, 25, 50, 55, true, 1, 4, 0, 4, 0.85f},
    {"AK-47", 1, 2500, 26, 9.f, 0.035f, 90, 30, 60, 120, true, 1, 6, 1, 5, 1.f},
    {"Pump Shotgun", 1, 1200, 14, 1.1f, 0.09f, 32, 6, 18, 70, false, 8, 6, 2, 6, 1.f},
    {"Combat Shotgun", 1, 1800, 12, 2.2f, 0.08f, 34, 8, 24, 90, false, 8, 6, 2, 7, 1.f},
    {"Sniper Rifle", 1, 3500, 140, 0.8f, 0.002f, 200, 5, 15, 150, false, 1, 5, 1, 8, 1.f}};
struct Inventory { bool owns[NW] = {}; int clip[NW] = {}, reserve[NW] = {}; int equipped = -1; };
static Inventory inv;

struct Game {
    float x = 0, z = 0, heading = 0, health = 100, heat = 0, billsDue = 0, billTimer = 0, clock = 0;
    float armor = 0, hunger = 100, stamina = 100, strength = 0, fitness = 0;
    float deadTimer = 0, tracerT = 0, flash = 0;
    float camH = 0, walk = 0, copCool = 0, trafCool = 0, hurt = 0, lastHealth = 100, uptime = 0, swapCool = 0;
    float fireCool = 0, reload = 0, punch = 0, hungerWarn = 0;
    int money = 500, driving = -1, state = 0, prevStars = 0;  // state: 0 play, 1 dead, 2 evicted
    int interior = -1; float retX = 0, retZ = 0;
    bool paused = false, engineOn = false;
    Job job;
};

// two playable characters (the active one lives in `g`, the other is stored here)
struct Person {
    const char* name = "";
    float x = 0, z = 0, heading = 0, health = 100, armor = 0;
    int driving = -1, interior = -1;
    gfx::HumanLook look;
};
struct Npc { const char* name; float x, z, heading; gfx::HumanLook look; int role; };
struct SMS { std::string from, text; float time; bool read; };
struct DLine { const char* who; const char* text; };

static Game g;
static std::vector<Building> blds;   // colliders of the outdoor city
static std::vector<Spot> spots;
static Car cars[MAXCARS];
static Ped peds[MAXPEDS];
static std::vector<Particle> parts;
static std::vector<Tracer> tracers;
static std::vector<Toast> toasts;
static std::vector<float> lamps;  // x, z, faceX, faceZ per lamp
static GLuint texWhite = 0, texLamp = 0, cityList = 0, texAsph = 0, texWalk = 0, texGrass = 0, texSand = 0, texConc = 0, texTarmac = 0, texB[4] = {0, 0, 0, 0};
static int districtGrid[N][N];
static std::vector<std::vector<float>> districtLabels;  // per district: sum x, sum z, count

static Person chars[2];
static int cur = 0;
static bool jasonUnlocked = false;
static Npc friends[2];
static std::vector<SMS> inbox;

// ---- scenes and UI state
enum { SC_MENU = 0, SC_GAME = 1, SC_MP = 2, SC_INTRO = 3 };
static int scene = SC_INTRO;
static float menuTime = 0.f, introT = 0.f, g_dt = 0.016f, g_nearCop = 1e9f, g_fps = 60.f;
static float hoverT[16] = {};
static std::string ipBuf = "127.0.0.1", menuMsg;
static bool mapOpen = false, wpOn = false, nameBox = false, settingsOpen = false, wheelOpen = false;
static int pauseMenu = 0;      // 0 none, 1 pause, 2 exit choices
static int settingsTab = 0;
static float wpx = 0, wpz = 0;
static float mapZoom = 1.f, mapCx = 0.f, mapCz = 0.f;
static int shopUI = 0;         // 0 none, 1 ammu-nation, 2 supermarket checkout, 3 bills, 4 robbery
enum { SH_NONE = 0, SH_AMMU = 1, SH_CHECKOUT = 2, SH_BILLS = 3 };
static int basket[4] = {0, 0, 0, 0};

struct Dialog { bool active = false; std::vector<DLine> lines; size_t idx = 0; };
static Dialog dlg;
struct Phone { bool open = false; int app = -1; int tab = 0; int callWho = -1; float callT = 0; std::string note; };
static Phone phone;

static const int NSTEPS = 6;  // number of story steps (see STEPS[] below)
static int storyStep = 0;
static bool storyWasWanted = false;

// camera + aiming
static float camYaw = 0.f, camPitch = 0.22f, camOff = 0.f, camIdle = 0.f, aimBlend = 0.f;
static bool aiming = false;

static bool uiOpen() { return phone.open || mapOpen || dlg.active || shopUI != 0 || wheelOpen || pauseMenu != 0 || settingsOpen || nameBox; }
static bool inputLocked() { return uiOpen(); }
static bool kd(int vk) { return !inputLocked() && key(vk); }
static bool kt(int vk) { return !inputLocked() && tapped(vk); }

static void toast(const std::string& s) {
    toasts.push_back({s, 4.5f});
    if (toasts.size() > 5) toasts.erase(toasts.begin());
}
static void addHeat(float v) { g.heat = std::min(100.f, g.heat + v); }
static int stars() { return g.heat <= 0.01f ? 0 : std::min(5, 1 + (int)(g.heat / 20.f)); }
static float blockC(int i) { return (i - N / 2 + 0.5f) * PITCH; }
static float dist2(float ax, float az, float bx, float bz) { return sqrtf((ax - bx) * (ax - bx) + (az - bz) * (az - bz)); }
// damage always goes through armor first
static void hurtPlayer(float d) {
    if (d <= 0) return;
    if (g.armor > 0) { float a = std::min(g.armor, d * 0.7f); g.armor -= a; d -= a; }
    g.health -= d;
}
static int countOwned(int cls) { int n = 0; for (int i = 0; i < NW; i++) if (inv.owns[i] && WEAPONS[i].cls == cls) n++; return n; }

// ---------------------------------------------------------------- world ----
static void drawTier(const Building& b, float hx, float hz, float y0, float h, float cr, float cg, float cb) {
    float x0 = b.x - hx, x1 = b.x + hx, z0 = b.z - hz, z1 = b.z + hz, y1 = y0 + h;
    float u = (hx * 2) / 16.f, w = (hz * 2) / 16.f, v0 = y0 / 20.f, v1 = y1 / 20.f;
    float refl = b.style == 0 ? 0.72f : (b.style == 2 ? 0.82f : 1.0f);  // glass towers are shiny, brick is matte
    glColor4f(cr, cg, cb, refl);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texB[b.style]);
    glBegin(GL_QUADS);
    glNormal3f(0, 0, 1);  glTexCoord2f(0, v0); glVertex3f(x0, y0, z1); glTexCoord2f(u, v0); glVertex3f(x1, y0, z1); glTexCoord2f(u, v1); glVertex3f(x1, y1, z1); glTexCoord2f(0, v1); glVertex3f(x0, y1, z1);
    glNormal3f(0, 0, -1); glTexCoord2f(0, v0); glVertex3f(x1, y0, z0); glTexCoord2f(u, v0); glVertex3f(x0, y0, z0); glTexCoord2f(u, v1); glVertex3f(x0, y1, z0); glTexCoord2f(0, v1); glVertex3f(x1, y1, z0);
    glNormal3f(1, 0, 0);  glTexCoord2f(0, v0); glVertex3f(x1, y0, z1); glTexCoord2f(w, v0); glVertex3f(x1, y0, z0); glTexCoord2f(w, v1); glVertex3f(x1, y1, z0); glTexCoord2f(0, v1); glVertex3f(x1, y1, z1);
    glNormal3f(-1, 0, 0); glTexCoord2f(0, v0); glVertex3f(x0, y0, z0); glTexCoord2f(w, v0); glVertex3f(x0, y0, z1); glTexCoord2f(w, v1); glVertex3f(x0, y1, z1); glTexCoord2f(0, v1); glVertex3f(x0, y1, z0);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texWhite);
    glColor3f(cr * 0.5f, cg * 0.5f, cb * 0.5f);
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0); glVertex3f(x0, y1, z1); glVertex3f(x1, y1, z1); glVertex3f(x1, y1, z0); glVertex3f(x0, y1, z0);
    glEnd();
}

static void quadTex(float x0, float z0, float x1, float z1, float y, float uvScale) {
    glNormal3f(0, 1, 0);
    glTexCoord2f(x0 / uvScale, z0 / uvScale); glVertex3f(x0, y, z0);
    glTexCoord2f(x1 / uvScale, z0 / uvScale); glVertex3f(x1, y, z0);
    glTexCoord2f(x1 / uvScale, z1 / uvScale); glVertex3f(x1, y, z1);
    glTexCoord2f(x0 / uvScale, z1 / uvScale); glVertex3f(x0, y, z1);
}

static void addCol(float x, float z, float hx, float hz, float h) { blds.push_back({x, z, hx, hz, h, 0, 0, 0, 0}); }

static void groundQuad(float x0, float z0, float x1, float z1, float y, GLuint tex, float uv, float r, float gg, float b, float a = 1.f) {
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glColor4f(r, gg, b, a);
    glBegin(GL_QUADS);
    quadTex(x0, z0, x1, z1, y, uv);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texWhite);
}

static int districtOf(int i, int j) {
    if (i <= 1) return D_BEACH;
    if (i >= 9 && j >= 8) return D_AIRPORT;
    if (i <= 4 && j <= 1) return D_PORT;
    if (i >= 4 && i <= 8 && j >= 5 && j <= 9) return D_DOWNTOWN;
    if ((i == 5 || i == 6) && j == 2) return D_PARK;
    if ((i == 3 && j == 9) || (i == 10 && j == 2)) return D_PARK;
    return D_SUBURB;
}

// landmark building (shop / office): textured box, flat roof, sign board and awning in the landmark colour
static void drawLandmark(float cx, float cz, float r, float gg, float b) {
    r = 0.35f + r * 0.65f; gg = 0.35f + gg * 0.65f; b = 0.35f + b * 0.65f;
    Building bd{cx, cz, 19.f, 19.f, 9.f, r, gg, b, 3};
    drawTier(bd, 19.f, 19.f, 0, 9.f, r, gg, b);
    glColor3f(r * 0.7f, gg * 0.7f, b * 0.7f);
    box(cx, 9.6f, cz, 39.f, 1.2f, 39.f);
    glColor3f(r, gg, b);
    box(cx, 11.5f, cz - 18.5f, 14.f, 3.f, 1.f);   // sign board over the entrance side
    glColor3f(r * 0.8f, gg * 0.8f, b * 0.8f);
    box(cx, 4.2f, cz - 20.3f, 12.f, 0.4f, 2.6f);   // awning
}

static void drawHouse(float cx, float cz, float w, float d, float wallH, const float* wc, const float* rc, bool chimney) {
    Building bd{cx, cz, w / 2, d / 2, wallH, wc[0], wc[1], wc[2], 3};
    drawTier(bd, w / 2, d / 2, 0, wallH, wc[0], wc[1], wc[2]);
    float x0 = cx - w / 2 - 0.5f, x1 = cx + w / 2 + 0.5f, z0 = cz - d / 2 - 0.5f, z1 = cz + d / 2 + 0.5f, rh = 2.5f, y = wallH, xm = cx;
    float ln = sqrtf(rh * rh + (xm - x0) * (xm - x0));
    glColor3f(rc[0], rc[1], rc[2]);
    glBegin(GL_QUADS);
    glNormal3f(-rh / ln, (xm - x0) / ln, 0);
    glVertex3f(x0, y, z0); glVertex3f(x0, y, z1); glVertex3f(xm, y + rh, z1); glVertex3f(xm, y + rh, z0);
    glNormal3f(rh / ln, (x1 - xm) / ln, 0);
    glVertex3f(x1, y, z1); glVertex3f(x1, y, z0); glVertex3f(xm, y + rh, z0); glVertex3f(xm, y + rh, z1);
    glEnd();
    glColor3f(wc[0] * 0.95f, wc[1] * 0.95f, wc[2] * 0.95f);  // gable triangles
    glBegin(GL_TRIANGLES);
    glNormal3f(0, 0, 1); glVertex3f(cx - w / 2, y, cz + d / 2); glVertex3f(cx + w / 2, y, cz + d / 2); glVertex3f(xm, y + rh, cz + d / 2);
    glNormal3f(0, 0, -1); glVertex3f(cx + w / 2, y, cz - d / 2); glVertex3f(cx - w / 2, y, cz - d / 2); glVertex3f(xm, y + rh, cz - d / 2);
    glEnd();
    glColor3f(0.35f, 0.22f, 0.14f);
    box(cx + w * 0.18f, 1.05f, cz - d / 2 - 0.04f, 1.1f, 2.1f, 0.1f);   // front door (faces the street, -z)
    glColor3f(0.6f, 0.6f, 0.62f);
    box(cx + w * 0.18f, 0.08f, cz - d / 2 - 0.9f, 1.5f, 0.1f, 1.8f);    // doorstep
    if (chimney) { glColor3f(0.5f, 0.28f, 0.22f); box(cx - w * 0.2f, y + rh + 0.2f, cz, 0.9f, 2.6f, 0.9f); }
}

static void drawWarehouse(float cx, float cz, float w, float d, float h, float r, float gg, float b) {
    glColor3f(r, gg, b);
    box(cx, h / 2, cz, w, h, d);
    glColor3f(r * 0.75f, gg * 0.75f, b * 0.75f);
    for (float y = 2.f; y < h; y += 2.f) box(cx, y, cz, w + 0.15f, 0.12f, d + 0.15f);  // corrugation lines
    glColor3f(0.2f, 0.2f, 0.22f);
    box(cx, h + 0.15f, cz, w + 0.6f, 0.3f, d + 0.6f);
    box(cx, 2.2f, cz - d / 2 - 0.05f, 6.f, 4.4f, 0.15f);  // big loading door
    addCol(cx, cz, w / 2, d / 2, h);
}

static void drawContainerStack(float cx, float cz, int levels, float r, float gg, float b) {
    for (int k = 0; k < levels; k++) {
        glColor3f(r, gg, b);
        box(cx, 1.3f + k * 2.6f, cz, 12.f, 2.6f, 2.4f);
        glColor3f(r * 0.7f, gg * 0.7f, b * 0.7f);
        for (float rx = -5.5f; rx <= 5.5f; rx += 1.1f) box(cx + rx, 1.3f + k * 2.6f, cz, 0.12f, 2.65f, 2.45f);  // ribs
    }
    addCol(cx, cz, 6.f, 1.2f, 2.6f * levels);
}

static void drawCrane(float cx, float cz) {
    glColor3f(0.9f, 0.55f, 0.1f);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) box(cx + sx * 9.f, 18.f, cz + sz * 5.f, 1.1f, 36.f, 1.1f);
    box(cx, 36.f, cz, 22.f, 1.6f, 12.f);
    box(cx, 41.f, cz - 10.f, 2.2f, 2.2f, 44.f);   // boom reaching over the water
    glColor3f(0.4f, 0.4f, 0.42f);
    box(cx, 34.f, cz, 20.f, 0.6f, 10.f);
    box(cx, 30.f, cz - 14.f, 0.3f, 22.f, 0.3f);
}

static void drawMountains() {
    srand(777);
    glColor3f(0.36f, 0.4f, 0.3f);
    for (int k = 0; k < 26; k++) {
        float ang = 0.f, rad = frange(150.f, 260.f), hgt = frange(90.f, 210.f), cx, cz;
        if (k < 13) { cx = -HALF + (float)k * (2.f * HALF + 800.f) / 13.f; cz = HALF + frange(520.f, 720.f); }
        else { cz = -HALF + (float)(k - 13) * (2.f * HALF + 800.f) / 13.f; cx = HALF + frange(520.f, 720.f); }
        float tone = frange(0.85f, 1.15f);
        glBegin(GL_TRIANGLES);
        for (int s = 0; s < 9; s++) {
            float a0 = ang + s * 2.f * PI / 9.f, a1 = ang + (s + 1) * 2.f * PI / 9.f;
            float x0 = cx + cosf(a0) * rad, z0 = cz + sinf(a0) * rad, x1 = cx + cosf(a1) * rad, z1 = cz + sinf(a1) * rad;
            float nx = (cosf(a0) + cosf(a1)) * 0.5f, nz = (sinf(a0) + sinf(a1)) * 0.5f;
            glColor3f(0.34f * tone, 0.38f * tone, 0.28f * tone); glNormal3f(nx, 0.8f, nz);
            glVertex3f(x0, 0, z0); glVertex3f(x1, 0, z1);
            glColor3f(0.7f * tone, 0.7f * tone, 0.68f * tone); glVertex3f(cx, hgt, cz);
        }
        glEnd();
    }
}

static void buildWorld() {
    srand(1234);
    { unsigned char wpx[4] = {255, 255, 255, 0}; texWhite = gfx::uploadTex(1, 1, wpx); }
    { unsigned char lpx[4] = {255, 255, 235, 255}; texLamp = gfx::uploadTex(1, 1, lpx); }
    texAsph = gfx::makeGroundTexture(0); texWalk = gfx::makeGroundTexture(1); texGrass = gfx::makeGroundTexture(2);
    texSand = gfx::makeGroundTexture(3); texConc = gfx::makeGroundTexture(4); texTarmac = gfx::makeGroundTexture(5);
    for (int i = 0; i < 3; i++) texB[i] = gfx::makeBuildingTexture(i);
    texB[3] = gfx::makeBuildingTexture(3);
    // landmarks: shop / office blocks (the gym entrance is on the BACK of the Ammu-Nation block)
    struct LM { int i, j, type; float r, g, b; const char* name; };
    const LM lms[] = {{3, 3, S_SUPER, 0.20f, 0.80f, 0.30f, "SUPERMARKET"}, {10, 5, S_SUPER, 0.20f, 0.75f, 0.35f, "SUPERMARKET"},
                      {7, 4, S_AMMO, 0.95f, 0.50f, 0.10f, "AMMU-NATION"}, {6, 6, S_JOB, 0.20f, 0.50f, 0.95f, "JOB CENTER"},
                      {2, 7, S_BILLS, 0.95f, 0.85f, 0.20f, "BILLS HOUSE"}, {8, 2, S_HOSP, 0.95f, 0.95f, 0.95f, "HOSPITAL"}};
    for (const LM& m : lms) {
        float cx = blockC(m.i), cz = blockC(m.j);
        addCol(cx, cz, 19.f, 19.f, 9.f);
        spots.push_back({m.type, cx, cz - 22.f, m.r, m.g, m.b, m.name});
        if (m.type == S_AMMO) spots.push_back({S_GYM, cx, cz + 22.f, 0.85f, 0.2f, 0.6f, "GYM"});
    }
    auto isLandmark = [&](int i, int j) { for (const LM& m : lms) if (m.i == i && m.j == j) return true; return false; };
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) districtGrid[i][j] = districtOf(i, j);
    districtLabels.assign(D_COUNT, std::vector<float>(3, 0.f));
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) { auto& L = districtLabels[districtGrid[i][j]]; L[0] += blockC(i); L[1] += blockC(j); L[2] += 1.f; }

    cityList = glGenLists(1);
    glNewList(cityList, GL_COMPILE);
    // ---------- terrain: grass plain, sand shore, ocean (west + south), mountains (north + east)
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texGrass);
    glBegin(GL_QUADS); glColor3f(1, 1, 1); quadTex(-2200, -2200, 2200, 2200, -0.05f, 18.f); glEnd();
    glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, texWhite);
    const float shore = HALF + 7.f;
    groundQuad(-shore - 34.f, -shore - 34.f, -shore, shore + 40.f, 0.0f, texSand, 6.f, 1, 1, 1);   // west beach
    groundQuad(-shore, -shore - 34.f, shore + 40.f, -shore, 0.0f, texSand, 6.f, 1, 1, 1);           // south beach
    groundQuad(-2200, -2200, -shore - 34.f, 2200, -0.03f, texWhite, 10.f, 0.02f, 0.14f, 0.24f, 0.3f); // ocean west (low alpha = shiny water)
    groundQuad(-shore - 34.f, -2200, 2200, -shore - 34.f, -0.03f, texWhite, 10.f, 0.02f, 0.14f, 0.24f, 0.3f);  // ocean south
    glColor3f(0.42f, 0.28f, 0.16f);  // wooden pier into the ocean
    box(-shore - 70.f, 0.55f, 40.f, 110.f, 0.3f, 8.f);
    for (float px = -shore - 18.f; px > -shore - 120.f; px -= 8.f) { box(px, 0.2f, 36.2f, 0.5f, 1.2f, 0.5f); box(px, 0.2f, 43.8f, 0.5f, 1.2f, 0.5f); box(px, 1.4f, 36.2f, 8.f, 0.15f, 0.2f); box(px, 1.4f, 43.8f, 8.f, 0.15f, 0.2f); }
    drawMountains();
    // ---------- roads
    glBindTexture(GL_TEXTURE_2D, texAsph);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glColor4f(1, 1, 1, 0.86f);
    for (int k = 0; k <= N; k++) {
        float L = k * PITCH - HALF, e = HALF + 7.f;
        quadTex(-e, L - 7, e, L + 7, 0.02f, 8.f);
        quadTex(L - 7, -e, L + 7, e, 0.021f, 8.f);
    }
    glEnd();
    glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, texWhite);
    // ---------- block ground per district
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            int d = districtGrid[i][j];
            float cx = blockC(i), cz = blockC(j);
            GLuint tex = texWalk; float tr = 1, tg = 1, tb = 1, uv = 6.f;
            if (d == D_BEACH) { tex = texSand; uv = 8.f; }
            else if (d == D_PORT) { tex = texConc; uv = 8.f; }
            else if (d == D_AIRPORT) { tex = texTarmac; uv = 8.f; }
            else if (d == D_PARK) { tex = texGrass; uv = 7.f; tr = 0.9f; tg = 1.0f; tb = 0.85f; }
            groundQuad(cx - 24, cz - 24, cx + 24, cz + 24, 0.151f, tex, uv, tr, tg, tb);
        }
    glColor3f(0.6f, 0.6f, 0.6f);
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) box(blockC(i), 0.05f, blockC(j), 48.f, 0.2f, 48.f);  // curbs
    // lane dashes + crosswalks
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    glColor3f(0.92f, 0.82f, 0.3f);
    for (int k = 0; k <= N; k++) {
        float L = k * PITCH - HALF;
        for (float t = -HALF; t < HALF; t += 10.f) {
            float dd = fmodf(t + HALF, PITCH);
            if (std::min(dd, PITCH - dd) < 11.f) continue;
            glVertex3f(t, 0.05f, L - 0.18f); glVertex3f(t + 4, 0.05f, L - 0.18f); glVertex3f(t + 4, 0.05f, L + 0.18f); glVertex3f(t, 0.05f, L + 0.18f);
            glVertex3f(L - 0.18f, 0.05f, t); glVertex3f(L + 0.18f, 0.05f, t); glVertex3f(L + 0.18f, 0.05f, t + 4); glVertex3f(L - 0.18f, 0.05f, t + 4);
        }
    }
    glColor3f(0.92f, 0.92f, 0.92f);
    for (int a = 0; a <= N; a++)
        for (int b2 = 0; b2 <= N; b2++) {
            float X = a * PITCH - HALF, Z = b2 * PITCH - HALF;
            for (int s = -1; s <= 1; s += 2)
                for (float o = -5.4f; o <= 5.5f; o += 1.2f) {
                    float cx = X + s * 9.5f, cz = Z + s * 9.5f;
                    if (fabsf(cx) <= HALF + 6.f) { glVertex3f(cx - 1.4f, 0.052f, Z + o - 0.3f); glVertex3f(cx + 1.4f, 0.052f, Z + o - 0.3f); glVertex3f(cx + 1.4f, 0.052f, Z + o + 0.3f); glVertex3f(cx - 1.4f, 0.052f, Z + o + 0.3f); }
                    if (fabsf(cz) <= HALF + 6.f) { glVertex3f(X + o - 0.3f, 0.052f, cz - 1.4f); glVertex3f(X + o + 0.3f, 0.052f, cz - 1.4f); glVertex3f(X + o + 0.3f, 0.052f, cz + 1.4f); glVertex3f(X + o - 0.3f, 0.052f, cz + 1.4f); }
                }
        }
    glEnd();
    // ---------- airport runway (over the block rows j = 9 of the airport district)
    {
        float rx0 = blockC(9) - 28.f, rx1 = blockC(11) + 28.f, rz = blockC(9), rw = 14.f;
        groundQuad(rx0, rz - rw, rx1, rz + rw, 0.07f, texTarmac, 8.f, 0.85f, 0.85f, 0.9f);
        glBegin(GL_QUADS); glNormal3f(0, 1, 0); glColor3f(0.95f, 0.95f, 0.95f);
        for (float t = rx0 + 20.f; t < rx1 - 20.f; t += 16.f) { glVertex3f(t, 0.08f, rz - 0.5f); glVertex3f(t + 8.f, 0.08f, rz - 0.5f); glVertex3f(t + 8.f, 0.08f, rz + 0.5f); glVertex3f(t, 0.08f, rz + 0.5f); }
        for (int s = -1; s <= 1; s += 2) for (float zz = -9.f; zz <= 9.f; zz += 3.f) { float x0 = s < 0 ? rx0 + 3.f : rx1 - 15.f; glVertex3f(x0, 0.08f, rz + zz - 0.6f); glVertex3f(x0 + 12.f, 0.08f, rz + zz - 0.6f); glVertex3f(x0 + 12.f, 0.08f, rz + zz + 0.6f); glVertex3f(x0, 0.08f, rz + zz + 0.6f); }
        glColor3f(0.9f, 0.75f, 0.15f);
        glVertex3f(rx0, 0.08f, rz + rw - 0.4f); glVertex3f(rx1, 0.08f, rz + rw - 0.4f); glVertex3f(rx1, 0.08f, rz + rw); glVertex3f(rx0, 0.08f, rz + rw);
        glVertex3f(rx0, 0.08f, rz - rw); glVertex3f(rx1, 0.08f, rz - rw); glVertex3f(rx1, 0.08f, rz - rw + 0.4f); glVertex3f(rx0, 0.08f, rz - rw + 0.4f);
        glEnd();
    }
    // ---------- buildings per block
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            int d = districtGrid[i][j];
            float cx = blockC(i), cz = blockC(j);
            if (isLandmark(i, j)) {
                for (const LM& m : lms) if (m.i == i && m.j == j) drawLandmark(cx, cz, m.r, m.g, m.b);
                continue;
            }
            if (d == D_DOWNTOWN) {
                for (int a = -1; a <= 1; a += 2)
                    for (int c = -1; c <= 1; c += 2) {
                        float dc = dist2(cx, cz, 0, 120.f) / 220.f;
                        float h = (frand() < 0.15f) ? frange(20, 36) : frange(42, 78 + 50 * std::max(0.f, 1.f - dc));
                        int style = (rand() % 5 < 3) ? 0 : 2;
                        float tone = frange(0.62f, 0.95f);
                        Building b{cx + a * 11.f, cz + c * 11.f, 9.5f, 9.5f, h, tone * frange(0.92f, 1.05f), tone * frange(0.94f, 1.0f), tone * frange(0.96f, 1.08f), style};
                        float tw = b.h > 32.f ? b.h * 0.72f : b.h;
                        drawTier(b, b.hx, b.hz, 0, tw, b.r, b.g, b.b);
                        if (b.h > 32.f) drawTier(b, b.hx * 0.72f, b.hz * 0.72f, tw, b.h - tw, b.r * 0.95f, b.g * 0.95f, b.b * 0.98f);
                        glColor3f(0.45f, 0.46f, 0.5f);
                        box(b.x + 3.f, b.h + 0.6f, b.z - 2.f, 2.6f, 1.2f, 1.8f);
                        if (b.h > 50.f) { glPushMatrix(); glTranslatef(b.x, b.h, b.z); glColor3f(0.7f, 0.7f, 0.72f); gfx::cylY(0.14f, 9.f, 5); glPopMatrix(); }
                        addCol(b.x, b.z, b.hx, b.hz, b.h);
                    }
            } else if (d == D_SUBURB) {
                const float lot[3] = {-15.f, 0.f, 15.f};
                const float pastel[6][3] = {{0.95f, 0.88f, 0.75f}, {0.85f, 0.92f, 0.95f}, {0.95f, 0.82f, 0.82f}, {0.82f, 0.92f, 0.82f}, {0.96f, 0.95f, 0.82f}, {0.88f, 0.86f, 0.95f}};
                const float roofs[4][3] = {{0.5f, 0.18f, 0.14f}, {0.3f, 0.3f, 0.34f}, {0.4f, 0.26f, 0.16f}, {0.22f, 0.3f, 0.26f}};
                for (int a = 0; a < 3; a++)
                    for (int c = 0; c < 3; c++) {
                        float lx = cx + lot[a], lz = cz + lot[c];
                        groundQuad(lx - 7.f, lz - 7.f, lx + 7.f, lz + 7.f, 0.16f, texGrass, 6.f, 0.95f, 1.f, 0.9f);
                        float w = frange(7.f, 9.f), dd = frange(6.5f, 8.5f);
                        float hx = lx + frange(-1.f, 1.f), hz = lz + frange(-0.6f, 1.2f);
                        drawHouse(hx, hz, w, dd, 5.2f, pastel[rand() % 6], roofs[rand() % 4], frand() < 0.5f);
                        addCol(hx, hz, w / 2, dd / 2, 7.5f);
                        if (frand() < 0.55f) gfx::drawTree(lx + (frand() < 0.5f ? -5.2f : 5.2f), lz + frange(-5.f, 5.f), frange(0.7f, 1.0f), frange(0.8f, 1.2f));
                    }
            } else if (d == D_BEACH) {
                for (int a = -1; a <= 1; a += 2)
                    for (int c = -1; c <= 1; c += 2) {
                        float h = frange(7.f, 14.f);
                        Building b{cx + a * 11.f, cz + c * 11.f, 9.5f, 9.5f, h, frange(0.85f, 1.f), frange(0.8f, 1.f), frange(0.7f, 1.f), (rand() % 2) ? 3 : 1};
                        drawTier(b, b.hx, b.hz, 0, h, b.r, b.g, b.b);
                        glColor3f(0.95f, 0.45f, 0.35f);
                        box(b.x, 3.5f, b.z - 10.2f, 12.f, 0.3f, 2.2f);   // striped awning
                        glColor3f(0.4f, 0.4f, 0.42f); box(b.x, h + 0.4f, b.z, 4.f, 0.8f, 3.f);
                        addCol(b.x, b.z, b.hx, b.hz, h);
                    }
            } else if (d == D_PORT) {
                if ((i + j) % 2 == 0) {
                    drawWarehouse(cx - 8.f, cz + 8.f, 30.f, 24.f, frange(10.f, 14.f), frange(0.3f, 0.5f), frange(0.4f, 0.55f), frange(0.5f, 0.7f));
                    drawWarehouse(cx + 6.f, cz - 14.f, 22.f, 14.f, 9.f, 0.55f, 0.5f, 0.4f);
                } else {
                    const float pal[6][3] = {{0.8f, 0.2f, 0.15f}, {0.15f, 0.35f, 0.75f}, {0.9f, 0.55f, 0.1f}, {0.2f, 0.6f, 0.3f}, {0.85f, 0.85f, 0.8f}, {0.5f, 0.15f, 0.5f}};
                    for (int ix = -1; ix <= 1; ix++)
                        for (int iz = -2; iz <= 2; iz++) {
                            if (frand() < 0.15f) continue;
                            const float* p = pal[rand() % 6];
                            drawContainerStack(cx + ix * 14.f, cz + iz * 7.5f, 1 + rand() % 3, p[0], p[1], p[2]);
                        }
                }
                if (j == 0) drawCrane(cx, cz - 21.f);
            } else if (d == D_AIRPORT) {
                if (i == 10 && j == 10) {
                    Building b{cx, cz, 26.f, 14.f, 12.f, 0.85f, 0.88f, 0.92f, 0};
                    drawTier(b, 26.f, 14.f, 0, 12.f, 0.85f, 0.88f, 0.92f); addCol(cx, cz, 26.f, 14.f, 12.f);
                    glColor3f(0.3f, 0.3f, 0.35f); box(cx, 12.5f, cz, 54.f, 1.f, 30.f);
                } else if (i == 11 && j == 11) {
                    glPushMatrix(); glTranslatef(cx, 0, cz); glColor3f(0.85f, 0.85f, 0.85f); gfx::cylY(4.f, 28.f, 12); glPopMatrix();
                    glColor3f(0.2f, 0.4f, 0.5f); box(cx, 31.f, cz, 11.f, 5.f, 11.f); glColor3f(0.3f, 0.3f, 0.32f); box(cx, 34.f, cz, 13.f, 0.8f, 13.f);
                    addCol(cx, cz, 4.f, 4.f, 30.f);
                } else if (j == 10) {
                    drawWarehouse(cx, cz, 34.f, 26.f, 11.f, 0.7f, 0.72f, 0.75f);
                } else if (j == 8) {
                    glColor3f(0.2f, 0.2f, 0.22f);
                    for (int k = -1; k <= 1; k++) box(cx + k * 12.f, 0.3f, cz, 0.3f, 0.2f, 30.f);
                }
            } else if (d == D_PARK) {
                for (int k = 0; k < 15; k++) gfx::drawTree(cx + frange(-20.f, 20.f), cz + frange(-20.f, 20.f), frange(0.9f, 1.35f), frange(0.8f, 1.2f));
                groundQuad(cx - 12.f, cz - 7.f, cx + 12.f, cz + 7.f, 0.2f, texWhite, 10.f, 0.06f, 0.28f, 0.42f, 0.f);  // pond
                groundQuad(cx - 2.f, cz - 24.f, cx + 2.f, cz + 24.f, 0.19f, texWalk, 6.f, 1, 1, 0.9f);            // paths
                groundQuad(cx - 24.f, cz - 2.f, cx + 24.f, cz + 2.f, 0.19f, texWalk, 6.f, 1, 1, 0.9f);
                glColor3f(0.4f, 0.28f, 0.16f);
                for (int k = 0; k < 4; k++) box(cx + (k % 2 ? 8.f : -8.f), 0.6f, cz + (k < 2 ? 11.f : -11.f), 2.4f, 0.12f, 0.7f);
            }
        }
    // ---------- trees along sidewalks, palms on the beach, street lamps
    lamps.clear();
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            int d = districtGrid[i][j];
            float cx = blockC(i), cz = blockC(j);
            if (d != D_PORT && d != D_AIRPORT && d != D_PARK && !isLandmark(i, j)) {
                for (int side = 0; side < 4; side++)
                    for (float t = -16.f; t <= 16.f; t += 8.f) {
                        float tx = (side == 0) ? cx + t : (side == 1) ? cx + t : (side == 2) ? cx - 22.7f : cx + 22.7f;
                        float tz = (side == 0) ? cz - 22.7f : (side == 1) ? cz + 22.7f : cz + t;
                        bool tooClose = false;
                        for (const Spot& s : spots) if (dist2(s.x, s.z, tx, tz) < 6.5f) tooClose = true;
                        if (tooClose || frand() < (d == D_DOWNTOWN ? 0.7f : 0.5f)) continue;
                        if (d == D_BEACH) gfx::drawPalm(tx, tz, frange(0.9f, 1.3f)); else gfx::drawTree(tx, tz, frange(0.8f, 1.15f), frange(0.8f, 1.2f));
                    }
            }
            const float sx[2] = {-1, 1}, sz[2] = {1, -1};
            for (int k = 0; k < 2; k++) {
                float lx = cx + sx[k] * 23.4f, lz = cz + sz[k] * 23.4f;
                gfx::drawLamp(lx, lz, sx[k], sz[k]);
                lamps.push_back(lx + sx[k] * 1.8f / 1.41f); lamps.push_back(lz + sz[k] * 1.8f / 1.41f);
                lamps.push_back(sx[k]); lamps.push_back(sz[k]);
            }
        }
    glEndList();
}

// ------------------------------------------------------------- interiors ----
// Each shop is a separate room far outside the city. Walking through a door teleports you in.
enum { INT_AMMU, INT_SUPER, INT_BILLS, INT_GYM, INT_COUNT };
enum { IS_EXIT, IS_COUNTER, IS_SHELF, IS_DEVICE, IS_TALK, IS_VEND };
struct ISpot { int type; float x, z, r; const char* label; int data; };
struct Interior {
    float cx = 0, cz = 0, hw = 10, hd = 8, h = 4.2f;
    GLuint list = 0;
    std::vector<Building> col;
    std::vector<ISpot> spots;
    std::vector<Npc> npcs;
    float spawnX = 0, spawnZ = 0;
    const char* name = "";
};
static Interior ints[INT_COUNT];
static Interior* IB = nullptr;

// food in the supermarket: name, price, hunger restored, health restored
struct Food { const char* name; int price; float hunger, health; };
static const Food FOODS[4] = {{"Crunchy Chips", 3, 12.f, 0.f}, {"Nuffela Jar", 5, 22.f, 2.f}, {"Strawberry Yoghurt", 2, 14.f, 4.f}, {"Ready Hamburger", 6, 40.f, 8.f}};
// gym machines
struct Device { const char* name; float px, pz, face; int stat; const char* hint; };
static const Device DEVICES[5] = {{"Treadmill", -8.5f, 4.6f, 0.f, 1, "Tap SPACE to run"}, {"Bench Press", -1.0f, 4.3f, 0.f, 0, "Tap SPACE to press"},
                                  {"Dumbbells", 9.2f, 4.5f, 0.f, 0, "Tap SPACE to curl"}, {"Punching Bag", 6.0f, -0.3f, 0.f, 0, "Tap SPACE to punch"},
                                  {"Pull-up Bar", 3.2f, -2.4f, 0.f, 0, "Tap SPACE to pull up"}};

static void ibox(float x, float y0, float z, float sx, float sy, float sz, float r, float gg, float b, float a = 1.f, bool col = true) {
    glColor4f(r, gg, b, a);
    box(x, y0 + sy * 0.5f, z, sx, sy, sz);
    if (col && sy > 0.45f) IB->col.push_back({x, z, sx * 0.5f, sz * 0.5f, sy, r, gg, b, 0});
}
static void icyl(float x, float y0, float z, float rad, float h, float r, float gg, float b, float a = 1.f) {
    glColor4f(r, gg, b, a);
    glPushMatrix(); glTranslatef(x, y0, z); gfx::cylY(rad, h, 10); glPopMatrix();
}
static void ipanel(float x0, float z0, float x1, float z1, float y, GLuint tex, float r, float gg, float b, bool down) {  // flat horizontal quad
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex);
    glColor3f(r, gg, b);
    glBegin(GL_QUADS);
    glNormal3f(0, down ? -1.f : 1.f, 0);
    glTexCoord2f(x0 / 4.f, z0 / 4.f); glVertex3f(x0, y, z0); glTexCoord2f(x1 / 4.f, z0 / 4.f); glVertex3f(x1, y, z0);
    glTexCoord2f(x1 / 4.f, z1 / 4.f); glVertex3f(x1, y, z1); glTexCoord2f(x0 / 4.f, z1 / 4.f); glVertex3f(x0, y, z1);
    glEnd();
    glDisable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, texWhite);
}
// walls, floor, ceiling with light panels, door gap in the south wall
static void iroom(Interior& I, float fr, float fg, float fb, float wr, float wg, float wb) {
    IB = &I;
    ipanel(I.cx - I.hw, I.cz - I.hd, I.cx + I.hw, I.cz + I.hd, 0.f, texWalk, fr, fg, fb, false);
    ipanel(I.cx - I.hw, I.cz - I.hd, I.cx + I.hw, I.cz + I.hd, I.h, texWhite, 0.95f, 0.95f, 0.92f, true);
    for (float lx = -I.hw + 3.f; lx < I.hw - 1.f; lx += 6.f)
        for (float lz = -I.hd + 3.f; lz < I.hd - 1.f; lz += 5.f) ipanel(I.cx + lx - 1.2f, I.cz + lz - 0.4f, I.cx + lx + 1.2f, I.cz + lz + 0.4f, I.h - 0.03f, texLamp, 1, 1, 1, true);
    float t = 0.4f, door = 1.6f;
    ibox(I.cx - I.hw - t / 2, 0, I.cz, t, I.h, I.hd * 2 + t * 2, wr, wg, wb);
    ibox(I.cx + I.hw + t / 2, 0, I.cz, t, I.h, I.hd * 2 + t * 2, wr, wg, wb);
    ibox(I.cx, 0, I.cz + I.hd + t / 2, I.hw * 2, I.h, t, wr, wg, wb);
    float segW = I.hw - door;
    ibox(I.cx - door - segW / 2, 0, I.cz - I.hd - t / 2, segW, I.h, t, wr, wg, wb);
    ibox(I.cx + door + segW / 2, 0, I.cz - I.hd - t / 2, segW, I.h, t, wr, wg, wb);
    ibox(I.cx, 2.8f, I.cz - I.hd - t / 2, door * 2, I.h - 2.8f, t, wr, wg, wb, 1.f, false);   // lintel
    glColor4f(0.2f, 0.45f, 0.6f, 0.f); box(I.cx, 1.4f, I.cz - I.hd - 0.5f, door * 2 - 0.2f, 2.7f, 0.05f);   // glass door (mirrors the sky)
    ibox(I.cx, 0.f, I.cz - I.hd + 0.3f, 0.01f, 0.01f, 0.01f, 1, 1, 1, 1.f, false);
    // skirting
    glColor3f(wr * 0.6f, wg * 0.6f, wb * 0.6f);
    box(I.cx, 0.12f, I.cz + I.hd - 0.02f, I.hw * 2, 0.24f, 0.04f);
    I.spots.push_back({IS_EXIT, I.cx, I.cz - I.hd + 0.9f, 1.7f, "Exit", 0});
}
static void npcAdd(Interior& I, const char* name, float x, float z, float heading, int role, const gfx::HumanLook& L) { I.npcs.push_back({name, x, z, heading, L, role}); }

static void buildInteriors() {
    // ------------------------------------------------ AMMU-NATION
    {
        Interior& I = ints[INT_AMMU]; I = Interior();
        I.name = "AMMU-NATION"; I.cx = 0; I.cz = 3000; I.hw = 9.f; I.hd = 7.f; I.h = 4.4f;
        I.spawnX = 0; I.spawnZ = I.cz - I.hd + 2.2f;
        I.list = glGenLists(1); glNewList(I.list, GL_COMPILE);
        iroom(I, 0.75f, 0.75f, 0.78f, 0.85f, 0.85f, 0.83f);
        ibox(I.cx, 0, I.cz + I.hd - 0.35f, 17.5f, 3.2f, 0.3f, 0.5f, 0.54f, 0.6f, 1.f, false);              // pegboard wall
        for (int k = 0; k < NW; k++) {   // every gun hangs on the wall, two rows
            int row = k / 5, c = k % 5;
            glPushMatrix(); glTranslatef(I.cx - 7.2f + c * 3.6f, 1.15f + row * 1.35f, I.cz + I.hd - 0.55f); glRotatef(90.f, 0, 1, 0); glScalef(1.9f, 1.9f, 1.9f);
            gfx::drawGun(WEAPONS[k].model); glPopMatrix();
        }
        ibox(I.cx, 0, I.cz + 2.6f, 13.f, 1.1f, 1.1f, 0.25f, 0.16f, 0.1f);                                    // counter
        glColor4f(0.15f, 0.35f, 0.5f, 0.f); box(I.cx, 1.22f, I.cz + 2.6f, 12.9f, 0.14f, 1.0f);                  // glass top
        ibox(I.cx - 5.6f, 0, I.cz + 1.6f, 1.6f, 1.1f, 2.2f, 0.25f, 0.16f, 0.1f);                              // counter wing
        icyl(I.cx, 1.17f, I.cz + 2.6f, 0.32f, 0.12f, 0.15f, 0.15f, 0.17f, 0.4f);                              // pedestal for the shown gun
        ibox(I.cx - 8.4f, 0, I.cz - 1.5f, 0.5f, 2.1f, 5.f, 0.35f, 0.35f, 0.4f);                               // side cabinets
        ibox(I.cx + 8.4f, 0, I.cz - 1.5f, 0.5f, 2.1f, 5.f, 0.35f, 0.35f, 0.4f);
        for (int k = 0; k < 4; k++) { glPushMatrix(); glTranslatef(I.cx - 8.05f, 1.6f, I.cz - 3.5f + k * 1.6f); glRotatef(90.f, 0, 1, 0); glScalef(1.2f, 1.2f, 1.2f); gfx::drawGun(k); glPopMatrix(); }
        ibox(I.cx, 3.1f, I.cz + I.hd - 0.5f, 7.f, 0.9f, 0.2f, 0.95f, 0.5f, 0.1f, 1.f, false);                // sign board
        glEndList();
        gfx::HumanLook w; w.shirt[0] = 0.15f; w.shirt[1] = 0.35f; w.shirt[2] = 0.2f; w.pants[0] = w.pants[1] = w.pants[2] = 0.15f; w.hairStyle = 4; w.skin = 1; w.beard = true; w.jacket = true;
        npcAdd(I, "CLERK", I.cx, I.cz + 4.0f, 3.14159f, 1, w);
        I.spots.push_back({IS_COUNTER, I.cx, I.cz + 1.1f, 2.6f, "Browse weapons", 0});
    }
    // ------------------------------------------------ SUPERMARKET
    {
        Interior& I = ints[INT_SUPER]; I = Interior();
        I.name = "SUPERMARKET"; I.cx = 0; I.cz = 3100; I.hw = 11.f; I.hd = 8.f; I.h = 4.2f;
        I.spawnX = 0; I.spawnZ = I.cz - I.hd + 2.2f;
        I.list = glGenLists(1); glNewList(I.list, GL_COMPILE);
        iroom(I, 0.92f, 0.95f, 0.92f, 0.92f, 0.95f, 0.9f);
        const float bagCol[5][3] = {{0.9f, 0.2f, 0.15f}, {0.95f, 0.75f, 0.1f}, {0.2f, 0.5f, 0.85f}, {0.2f, 0.7f, 0.3f}, {0.9f, 0.45f, 0.1f}};
        // shelf A: chips (two-sided), shelf B: nuffela jars
        for (int row = 0; row < 2; row++) {
            float sz = I.cz - 3.6f + row * 4.4f;
            ibox(I.cx - 3.5f, 0, sz, 10.f, 0.12f, 0.9f, 0.5f, 0.5f, 0.55f, 1.f, false);
            ibox(I.cx - 3.5f, 0, sz, 10.f, 2.1f, 0.12f, 0.6f, 0.6f, 0.65f);                                // back panel (collider)
            for (int lv = 0; lv < 4; lv++) ibox(I.cx - 3.5f, 0.35f + lv * 0.5f, sz, 10.f, 0.05f, 0.9f, 0.7f, 0.7f, 0.74f, 1.f, false);
            for (int lv = 0; lv < 3; lv++)
                for (int k = 0; k < 20; k++) {
                    float x = I.cx - 8.2f + k * 0.5f;
                    if (row == 0) {  // chips: colourful bags on both sides
                        const float* c = bagCol[(k + lv) % 5];
                        for (int s = -1; s <= 1; s += 2) { glColor3f(c[0], c[1], c[2]); box(x, 0.58f + lv * 0.5f, sz + s * 0.26f, 0.32f, 0.38f, 0.07f); glColor3f(1, 1, 0.9f); box(x, 0.6f + lv * 0.5f, sz + s * 0.3f, 0.16f, 0.12f, 0.01f); }
                    } else {         // nuffela jars + yoghurt multipacks
                        for (int s = -1; s <= 1; s += 2) {
                            icyl(x, 0.38f + lv * 0.5f, sz + s * 0.26f, 0.065f, 0.14f, 0.3f, 0.17f, 0.1f);
                            icyl(x, 0.52f + lv * 0.5f, sz + s * 0.26f, 0.068f, 0.035f, 0.8f, 0.1f, 0.1f);
                            icyl(x, 0.41f + lv * 0.5f, sz + s * 0.26f, 0.0665f, 0.05f, 0.9f, 0.85f, 0.7f);
                        }
                    }
                }
        }
        I.col.push_back({I.cx - 3.5f, I.cz - 3.6f, 5.f, 0.5f, 2.1f, 0, 0, 0, 0});
        I.col.push_back({I.cx - 3.5f, I.cz + 0.8f, 5.f, 0.5f, 2.1f, 0, 0, 0, 0});
        // fridges along the back wall: yoghurt (left) and hamburgers (right), lit from inside
        for (int f = 0; f < 2; f++) {
            float fx = I.cx - 5.5f + f * 8.f;
            ibox(fx, 0, I.cz + I.hd - 0.6f, 6.5f, 2.3f, 1.0f, 0.82f, 0.85f, 0.9f);
            ipanel(fx - 3.1f, I.cz + I.hd - 1.05f, fx + 3.1f, I.cz + I.hd - 1.04f, 1.2f, texLamp, 0.8f, 0.95f, 1.f, false);
            glColor4f(0.5f, 0.75f, 0.9f, 0.f); box(fx, 1.2f, I.cz + I.hd - 1.12f, 6.3f, 2.1f, 0.04f);   // glass doors
            for (int lv = 0; lv < 3; lv++)
                for (int k = 0; k < 11; k++) {
                    float x = fx - 2.9f + k * 0.58f, y = 0.35f + lv * 0.62f;
                    if (f == 0) { icyl(x, y, I.cz + I.hd - 0.8f, 0.07f, 0.1f, 0.96f, 0.96f, 0.96f); icyl(x, y + 0.1f, I.cz + I.hd - 0.8f, 0.072f, 0.03f, 0.95f, 0.35f, 0.5f); }
                    else { icyl(x, y, I.cz + I.hd - 0.8f, 0.14f, 0.05f, 0.85f, 0.65f, 0.35f); icyl(x, y + 0.05f, I.cz + I.hd - 0.8f, 0.135f, 0.03f, 0.3f, 0.15f, 0.08f); icyl(x, y + 0.08f, I.cz + I.hd - 0.8f, 0.14f, 0.03f, 0.3f, 0.7f, 0.2f); icyl(x, y + 0.11f, I.cz + I.hd - 0.8f, 0.14f, 0.06f, 0.88f, 0.68f, 0.38f); }
                }
        }
        // checkout counter (east side)
        ibox(I.cx + 8.2f, 0, I.cz - 4.5f, 1.3f, 1.1f, 5.4f, 0.85f, 0.85f, 0.88f);
        ibox(I.cx + 8.2f, 1.1f, I.cz - 3.2f, 0.5f, 0.35f, 0.5f, 0.15f, 0.15f, 0.17f, 0.5f, false);       // cash register
        ibox(I.cx, 3.1f, I.cz + I.hd - 0.2f, 8.f, 0.9f, 0.2f, 0.2f, 0.75f, 0.3f, 1.f, false);            // sign
        glEndList();
        gfx::HumanLook s; s.shirt[0] = 0.15f; s.shirt[1] = 0.6f; s.shirt[2] = 0.25f; s.pants[0] = s.pants[1] = s.pants[2] = 0.18f; s.hairStyle = 0; s.skin = 0; s.hair[0] = 0.5f; s.hair[1] = 0.45f; s.hair[2] = 0.4f;
        npcAdd(I, "SELLER", I.cx + 9.7f, I.cz - 4.5f, -1.5708f, 1, s);
        I.spots.push_back({IS_COUNTER, I.cx + 6.7f, I.cz - 4.5f, 2.0f, "Checkout", 0});
        I.spots.push_back({IS_SHELF, I.cx - 3.5f, I.cz - 5.0f, 3.2f, "Chips", 0});
        I.spots.push_back({IS_SHELF, I.cx - 3.5f, I.cz - 0.6f, 3.2f, "Nuffela", 1});
        I.spots.push_back({IS_SHELF, I.cx - 5.5f, I.cz + I.hd - 2.4f, 2.4f, "Yoghurt", 2});
        I.spots.push_back({IS_SHELF, I.cx + 2.5f, I.cz + I.hd - 2.4f, 2.4f, "Hamburgers", 3});
    }
    // ------------------------------------------------ BILLS HOUSE
    {
        Interior& I = ints[INT_BILLS]; I = Interior();
        I.name = "BILLS HOUSE"; I.cx = 0; I.cz = 3200; I.hw = 6.f; I.hd = 5.f; I.h = 3.6f;
        I.spawnX = 0; I.spawnZ = I.cz - I.hd + 2.0f;
        I.list = glGenLists(1); glNewList(I.list, GL_COMPILE);
        iroom(I, 0.8f, 0.78f, 0.7f, 0.9f, 0.88f, 0.72f);
        ibox(I.cx, 0, I.cz + 2.0f, 7.f, 1.1f, 0.9f, 0.3f, 0.3f, 0.35f);
        glColor4f(0.15f, 0.35f, 0.5f, 0.f); box(I.cx, 1.8f, I.cz + 2.0f, 7.f, 1.4f, 0.04f);                      // security glass
        for (int k = 0; k < 3; k++) { ibox(I.cx - 4.2f, 0, I.cz - 1.5f + k * 1.2f, 0.9f, 0.5f, 0.9f, 0.25f, 0.35f, 0.6f); ibox(I.cx + 4.2f, 0, I.cz - 1.5f + k * 1.2f, 0.9f, 0.5f, 0.9f, 0.25f, 0.35f, 0.6f); }
        icyl(I.cx - 5.2f, 0, I.cz + 3.8f, 0.3f, 1.2f, 0.25f, 0.18f, 0.12f); icyl(I.cx - 5.2f, 1.2f, I.cz + 3.8f, 0.45f, 0.7f, 0.15f, 0.5f, 0.2f);   // potted plant
        ibox(I.cx, 2.4f, I.cz + I.hd - 0.15f, 5.f, 0.8f, 0.1f, 0.95f, 0.85f, 0.2f, 1.f, false);
        glEndList();
        gfx::HumanLook c; c.shirt[0] = 0.8f; c.shirt[1] = 0.8f; c.shirt[2] = 0.85f; c.pants[0] = c.pants[1] = c.pants[2] = 0.2f; c.hairStyle = 1; c.skin = 2; c.hair[0] = 0.1f; c.hair[1] = 0.07f; c.hair[2] = 0.06f;
        npcAdd(I, "CLERK", I.cx, I.cz + 3.2f, 3.14159f, 1, c);
        I.spots.push_back({IS_COUNTER, I.cx, I.cz + 0.6f, 2.4f, "Pay bills", 0});
    }
    // ------------------------------------------------ GYM
    {
        Interior& I = ints[INT_GYM]; I = Interior();
        I.name = "GYM"; I.cx = 0; I.cz = 3300; I.hw = 12.f; I.hd = 8.f; I.h = 4.8f;
        I.spawnX = 0; I.spawnZ = I.cz - I.hd + 2.2f;
        I.list = glGenLists(1); glNewList(I.list, GL_COMPILE);
        iroom(I, 0.32f, 0.32f, 0.36f, 0.55f, 0.55f, 0.6f);
        glColor4f(0.7f, 0.75f, 0.8f, 0.05f); box(I.cx, 1.8f, I.cz + I.hd - 0.12f, 22.f, 3.4f, 0.06f);            // mirror wall
        for (int k = 0; k < 2; k++) {   // treadmills
            float tx = I.cx + DEVICES[0].px + k * 2.0f, tz = I.cz + 4.6f;
            ibox(tx, 0, tz, 1.0f, 0.25f, 2.1f, 0.15f, 0.15f, 0.17f); ibox(tx, 0.25f, tz - 0.05f, 0.8f, 0.05f, 1.8f, 0.35f, 0.35f, 0.38f, 0.5f, false);
            ibox(tx - 0.42f, 0.2f, tz + 0.8f, 0.08f, 1.0f, 0.08f, 0.5f, 0.5f, 0.55f, 0.4f, false); ibox(tx + 0.42f, 0.2f, tz + 0.8f, 0.08f, 1.0f, 0.08f, 0.5f, 0.5f, 0.55f, 0.4f, false);
            ibox(tx, 1.1f, tz + 0.85f, 0.7f, 0.3f, 0.12f, 0.1f, 0.1f, 0.12f, 0.5f, false);
            ipanel(tx - 0.28f, tz + 0.9f, tx + 0.28f, tz + 0.91f, 1.25f, texLamp, 0.4f, 0.9f, 1.f, false);
        }
        {   // bench press + barbell
            float bx = I.cx + DEVICES[1].px, bz = I.cz + 4.3f;
            ibox(bx, 0, bz, 0.5f, 0.45f, 1.5f, 0.12f, 0.12f, 0.14f); ibox(bx - 0.5f, 0, bz - 0.7f, 0.1f, 1.3f, 0.1f, 0.5f, 0.5f, 0.55f, 0.4f, false); ibox(bx + 0.5f, 0, bz - 0.7f, 0.1f, 1.3f, 0.1f, 0.5f, 0.5f, 0.55f, 0.4f, false);
            glPushMatrix(); glTranslatef(bx, 1.25f, bz - 0.7f); glRotatef(90.f, 0, 0, 1); glColor4f(0.6f, 0.6f, 0.65f, 0.3f); gfx::cylY(0.025f, 0.8f, 8); glTranslatef(0, -0.8f, 0); gfx::cylY(0.025f, 0.8f, 8); glPopMatrix();
            for (int s = -1; s <= 1; s += 2) { icyl(bx + s * 0.95f, 1.0f, bz - 0.7f, 0.0f, 0.0f, 0, 0, 0); glColor3f(0.1f, 0.1f, 0.12f); glPushMatrix(); glTranslatef(bx + s * 0.9f, 1.25f, bz - 0.7f); glRotatef(90.f, 0, 0, 1); gfx::cylY(0.2f, 0.06f, 12); glPopMatrix(); }
        }
        for (int k = 0; k < 3; k++) {   // dumbbell rack on the east wall
            ibox(I.cx + 10.6f, 0.3f + k * 0.6f, I.cz + 4.5f, 0.7f, 0.06f, 3.6f, 0.2f, 0.2f, 0.22f, 0.5f, false);
            for (int d = 0; d < 7; d++) { glColor4f(0.12f, 0.12f, 0.14f, 0.4f); glPushMatrix(); glTranslatef(I.cx + 10.6f, 0.4f + k * 0.6f, I.cz + 3.0f + d * 0.5f); gfx::sphere(0.09f, 6, 4); glPopMatrix(); }
        }
        ibox(I.cx + 10.2f, 0, I.cz + 4.5f, 1.4f, 0.9f, 3.8f, 0.2f, 0.2f, 0.22f);
        icyl(I.cx + DEVICES[3].px, 2.9f, I.cz + 0.6f, 0.02f, 1.9f, 0.5f, 0.5f, 0.55f, 0.4f);                       // punching bag chain
        icyl(I.cx + DEVICES[3].px, 1.0f, I.cz + 0.6f, 0.23f, 1.2f, 0.7f, 0.1f, 0.1f);                              // the bag
        ibox(I.cx + DEVICES[3].px, 0, I.cz + 0.6f, 0.5f, 0.5f, 0.5f, 0.1f, 0.1f, 0.12f);
        {   // pull-up frame
            float px = I.cx + DEVICES[4].px, pz = I.cz - 1.4f;
            ibox(px - 0.9f, 0, pz, 0.1f, 2.5f, 0.1f, 0.5f, 0.5f, 0.55f, 0.4f); ibox(px + 0.9f, 0, pz, 0.1f, 2.5f, 0.1f, 0.5f, 0.5f, 0.55f, 0.4f);
            ibox(px, 2.4f, pz, 1.9f, 0.08f, 0.08f, 0.6f, 0.6f, 0.65f, 0.3f, false);
        }
        for (int k = 0; k < 6; k++) ibox(I.cx - 11.5f, 0, I.cz - 3.f + k * 1.0f, 0.5f, 2.0f, 0.9f, 0.25f + (k % 2) * 0.15f, 0.3f, 0.55f - (k % 2) * 0.2f);   // lockers
        ibox(I.cx - 11.3f, 0, I.cz - 6.2f, 1.0f, 2.0f, 1.2f, 0.85f, 0.1f, 0.1f);                                  // vending machine
        ipanel(I.cx - 10.78f, I.cz - 6.6f, I.cx - 10.77f, I.cz - 5.8f, 1.2f, texLamp, 0.9f, 0.95f, 1.f, false);
        ibox(I.cx + 5.f, 0, I.cz - 7.6f, 3.f, 2.2f, 0.6f, 0.3f, 0.55f, 0.65f);                                    // shower cabin
        glColor3f(0.75f, 0.1f, 0.1f);
        for (int k = 0; k < 3; k++) box(I.cx - 3.f + k * 3.f, 0.02f, I.cz + 0.5f, 2.2f, 0.02f, 2.2f);               // exercise mats
        ibox(I.cx, 3.8f, I.cz + I.hd - 0.2f, 9.f, 0.9f, 0.2f, 0.85f, 0.2f, 0.6f, 1.f, false);
        glEndList();
        gfx::HumanLook m; m.shirt[0] = 0.1f; m.shirt[1] = 0.1f; m.shirt[2] = 0.1f; m.skin = 2; m.jacket = false; m.bulk = 1.2f; m.hairStyle = 2;
        gfx::HumanLook d; d.shirt[0] = 0.85f; d.shirt[1] = 0.85f; d.shirt[2] = 0.2f; d.skin = 3; d.hairStyle = 3; d.hair[0] = d.hair[1] = d.hair[2] = 0.03f; d.bulk = 1.12f;
        npcAdd(I, "MARCUS", I.cx - 4.5f, I.cz - 2.2f, 0.4f, 2, m);
        npcAdd(I, "DANTE", I.cx - 2.8f, I.cz - 2.6f, -0.3f, 2, d);
        I.spots.push_back({IS_TALK, I.cx - 3.6f, I.cz - 1.0f, 2.8f, "Talk to Marcus and Dante", 0});
        for (int k = 0; k < 5; k++) I.spots.push_back({IS_DEVICE, I.cx + DEVICES[k].px, I.cz + (k == 0 || k == 1 || k == 2 ? 2.7f : DEVICES[k].pz), 1.6f, DEVICES[k].name, k});
        I.spots.push_back({IS_VEND, I.cx - 10.0f, I.cz - 6.2f, 1.8f, "Protein shake ($5)", 0});
    }
}

// -------------------------------------------------- shop / gym logic -------
struct Exercise { bool on = false; int dev = 0; float t = 0, rate = 0, phase = 0; int reps = 0; float tapT = 0; };
static Exercise ex;
static float sellerHandsUp = 0.f, sellerRobCool = 0.f, robAim = 0.f;
static bool registerOpen = false;
static float shopPreviewSpin = 0.f;
static int ammuSel = 0;

static void enterInterior(int k) {
    Interior& I = ints[k];
    g.retX = g.x; g.retZ = g.z; g.interior = k;
    g.x = I.spawnX; g.z = I.spawnZ; g.heading = 0.f; camYaw = 0.f; camPitch = 0.2f; g.camH = 0.f;
    g.driving = -1; aiming = false;
    au::play(au::SFX_CHIME, 0.8f);
}
static void leaveInterior() {
    g.interior = -1;
    g.x = g.retX; g.z = g.retZ - 1.5f;
    shopUI = 0; ex.on = false;
    au::play(au::SFX_DOOR, 0.8f);
}
static const ISpot* nearestISpot(float& dist) {
    if (g.interior < 0) return nullptr;
    const ISpot* best = nullptr; float bd = 1e9f;
    for (const ISpot& s : ints[g.interior].spots) { float d = dist2(s.x, s.z, g.x, g.z); if (d < s.r && d < bd) { bd = d; best = &s; } }
    dist = bd;
    return best;
}
static int basketTotal() { int t = 0; for (int i = 0; i < 4; i++) t += basket[i] * FOODS[i].price; return t; }

// collision: push a circle out of all buildings. returns true if pushed.
static bool pushOut(float& x, float& z, float r, float* nx = nullptr, float* nz = nullptr, const std::vector<Building>* set = nullptr) {
    bool hit = false;
    float ax = 0, az = 0;
    for (const Building& b : (set ? *set : blds)) {
        if (fabsf(x - b.x) > b.hx + r || fabsf(z - b.z) > b.hz + r) continue;
        float cx = clampf(x, b.x - b.hx, b.x + b.hx), cz = clampf(z, b.z - b.hz, b.z + b.hz);
        float dx = x - cx, dz = z - cz, d2 = dx * dx + dz * dz;
        if (d2 >= r * r) continue;
        float px, pz;
        if (d2 > 1e-6f) {
            float d = sqrtf(d2);
            px = dx / d * (r - d); pz = dz / d * (r - d);
        } else {
            float ex = b.hx - fabsf(x - b.x), ez = b.hz - fabsf(z - b.z);
            if (ex < ez) { px = (x < b.x ? -1.f : 1.f) * (ex + r); pz = 0; }
            else { pz = (z < b.z ? -1.f : 1.f) * (ez + r); px = 0; }
        }
        x += px; z += pz; ax += px; az += pz; hit = true;
    }
    if (hit && nx) {
        float l = sqrtf(ax * ax + az * az);
        *nx = l > 1e-6f ? ax / l : 0; *nz = l > 1e-6f ? az / l : 0;
    }
    return hit;
}

static float rayBox(float ox, float oz, float dx, float dz, const Building& b) {
    float tmin = 0, tmax = 1e9f;
    float o[2] = {ox, oz}, d[2] = {dx, dz}, lo[2] = {b.x - b.hx, b.z - b.hz}, hi[2] = {b.x + b.hx, b.z + b.hz};
    for (int i = 0; i < 2; i++) {
        if (fabsf(d[i]) < 1e-6f) { if (o[i] < lo[i] || o[i] > hi[i]) return 1e9f; }
        else {
            float t1 = (lo[i] - o[i]) / d[i], t2 = (hi[i] - o[i]) / d[i];
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1); tmax = std::min(tmax, t2);
            if (tmin > tmax) return 1e9f;
        }
    }
    return tmin;
}
static bool losClear(float ax, float az, float bx, float bz) {
    float dx = bx - ax, dz = bz - az, len = sqrtf(dx * dx + dz * dz);
    if (len < 0.01f) return true;
    dx /= len; dz /= len;
    for (const Building& b : blds) if (rayBox(ax, az, dx, dz, b) < len) return false;
    return true;
}

// -------------------------------------------------------------- effects ----
static void burst(float x, float y, float z, int n, float r, float gg, float b, float spd) {
    for (int i = 0; i < n; i++) {
        Particle p;
        float a = frand() * 2 * PI, s = frand() * spd;
        p.x = x; p.y = y; p.z = z; p.vx = cosf(a) * s; p.vz = sinf(a) * s; p.vy = frange(2.f, spd);
        p.life = p.maxLife = frange(0.5f, 1.4f); p.r = r; p.g = gg; p.b = b;
        parts.push_back(p);
    }
}

// ----------------------------------------------------------------- cars ----
static int freeCar() { for (int i = 0; i < MAXCARS; i++) if (!cars[i].used) return i; return -1; }

static void setLanePos(Car& c, float a) {
    c.heading = (c.axis == 0) ? (c.dir > 0 ? PI * 0.5f : -PI * 0.5f) : (c.dir > 0 ? 0.f : PI);
    float rcx = -cosf(c.heading), rcz = sinf(c.heading);
    if (c.axis == 0) { c.x = a; c.z = c.lineC + 3.6f * rcz; }
    else { c.z = a; c.x = c.lineC + 3.6f * rcx; }
}

static void spawnTraffic(bool farFromPlayer) {
    int i = freeCar();
    if (i < 0) return;
    for (int tries = 0; tries < 15; tries++) {
        Car c;
        c.used = true; c.kind = 0; c.hp = 100; c.type = rand() % 3;
        c.axis = rand() % 2; c.dir = (rand() % 2) ? 1 : -1;
        c.lineC = (rand() % (N + 1)) * PITCH - HALF;
        c.r = frange(0.2f, 1.f); c.g = frange(0.2f, 1.f); c.b = frange(0.2f, 1.f);
        c.maxSpd = frange(9.f, 15.f); c.speed = c.maxSpd;
        setLanePos(c, frange(-HALF, HALF));
        if (dist2(c.x, c.z, g.x, g.z) < (farFromPlayer ? 90.f : 35.f)) continue;
        cars[i] = c;
        return;
    }
}

static void spawnPolice() {
    int i = freeCar();
    if (i < 0) return;
    for (int tries = 0; tries < 25; tries++) {
        Car c;
        c.used = true; c.kind = 1; c.hp = 150; c.type = 0;
        c.axis = rand() % 2; c.dir = (rand() % 2) ? 1 : -1;
        c.lineC = (rand() % (N + 1)) * PITCH - HALF;
        setLanePos(c, frange(-HALF, HALF));
        float d = dist2(c.x, c.z, g.x, g.z);
        if (d < 90.f || d > 170.f) continue;
        c.heading = atan2f(g.x - c.x, g.z - c.z);
        c.speed = 8.f; c.r = 0.08f; c.g = 0.08f; c.b = 0.1f;
        cars[i] = c;
        return;
    }
}

static void explode(int i, bool byPlayer) {
    Car& c = cars[i];
    c.dead = true; c.wreck = 14.f; c.speed = 0;
    burst(c.x, 1.2f, c.z, 45, 1.f, 0.55f, 0.1f, 9.f);
    burst(c.x, 1.0f, c.z, 25, 0.2f, 0.2f, 0.2f, 6.f);
    au::play(au::SFX_EXPLODE, clampf(1.2f - dist2(c.x, c.z, g.x, g.z) / 160.f, 0.12f, 1.f));
    float d = dist2(c.x, c.z, g.x, g.z);
    if (g.driving == i) {
        hurtPlayer(55.f); g.driving = -1; g.x = c.x + 3.f; g.z = c.z;
        toast("Your car exploded!");
    } else if (d < 7.f && g.state == 0) {
        hurtPlayer(40.f * (1.f - d / 7.f));
    }
    if (byPlayer) {
        if (c.kind == 1) { addHeat(30); toast("Officer down!"); }
        else addHeat(15);
    }
}
static void damageCar(int i, float d, bool byPlayer) {
    Car& c = cars[i];
    if (c.dead) return;
    c.hp -= d;
    if (c.hp <= 0) explode(i, byPlayer);
}

static void moveCar(int idx, float dt) {
    Car& c = cars[idx];
    c.x += sinf(c.heading) * c.speed * dt;
    c.z += cosf(c.heading) * c.speed * dt;
    float nx = 0, nz = 0;
    if (pushOut(c.x, c.z, 2.0f, &nx, &nz)) {
        float fx = sinf(c.heading), fz = cosf(c.heading);
        float into = fabsf(fx * nx + fz * nz);
        float impact = fabsf(c.speed) * into;
        if (impact > 7.f) {
            damageCar(idx, (impact - 7.f) * 3.f, idx == g.driving);
            if (idx == g.driving) hurtPlayer((impact - 7.f) * 0.5f);
            burst(c.x, 1.f, c.z, 6, 1.f, 0.8f, 0.3f, 4.f);
            au::play(au::SFX_HIT, 0.6f);
        }
        c.speed *= (1.f - 0.8f * into);
    }
    c.x = clampf(c.x, -HALF - 14, HALF + 14);
    c.z = clampf(c.z, -HALF - 14, HALF + 14);
}

static void driveInput(Car& c, float dt) {
    bool fw = kd('W') || kd(VK_UP), bk = kd('S') || kd(VK_DOWN);
    bool lf = kd('A') || kd(VK_LEFT), rt = kd('D') || kd(VK_RIGHT), hb = kd(VK_SPACE);
    if (!g.engineOn) fw = false;
    const float MAXF = 36.f, MAXR = 10.f;
    if (fw) { if (c.speed < 0) c.speed += 32 * dt; else c.speed += (16.f * (1.f - c.speed / MAXF) + 3.f) * dt; }
    else if (bk) { if (c.speed > 0.5f) c.speed -= 30 * dt; else c.speed -= 9 * dt; }
    else { float d = 5.f * dt; if (fabsf(c.speed) < d) c.speed = 0; else c.speed -= (c.speed > 0 ? d : -d); }
    if (hb) { float d = 28 * dt; if (fabsf(c.speed) < d) c.speed = 0; else c.speed -= (c.speed > 0 ? d : -d); }
    c.speed = clampf(c.speed, -MAXR, MAXF);
    float s = (lf ? 1.f : 0.f) - (rt ? 1.f : 0.f);
    c.heading += s * (hb ? 1.6f : 1.f) * 2.1f / (1.f + fabsf(c.speed) / 16.f) * clampf(c.speed / 4.f, -1.f, 1.f) * dt;
}

static void updateTraffic(Car& c, int idx, float dt) {
    float fx = sinf(c.heading), fz = cosf(c.heading), rx = -cosf(c.heading), rz = sinf(c.heading);
    bool block = false;
    for (int j = 0; j < MAXCARS && !block; j++) {
        if (j == idx || !cars[j].used) continue;
        float dx = cars[j].x - c.x, dz = cars[j].z - c.z, al = dx * fx + dz * fz;
        if (al < 0.5f || al > 14.f) continue;
        if (fabsf(dx * rx + dz * rz) < 2.6f) block = true;
    }
    for (int j = 0; j < MAXPEDS && !block; j++) {
        if (!peds[j].alive) continue;
        float dx = peds[j].x - c.x, dz = peds[j].z - c.z, al = dx * fx + dz * fz;
        if (al < 0.5f || al > 10.f) continue;
        if (fabsf(dx * rx + dz * rz) < 1.8f) block = true;
    }
    if (g.state == 0 && g.driving < 0) {  // pedestrian player
        float dx = g.x - c.x, dz = g.z - c.z, al = dx * fx + dz * fz;
        if (al > 0.5f && al < 10.f && fabsf(dx * rx + dz * rz) < 1.8f) block = true;
    }
    float target = block ? 0.f : c.maxSpd;
    c.speed += clampf(target - c.speed, -25.f * dt, 8.f * dt);
    float a = ((c.axis == 0) ? c.x : c.z) + c.speed * dt * c.dir;
    if (a > HALF + 12) a = -HALF - 12;
    if (a < -HALF - 12) a = HALF + 12;
    setLanePos(c, a);
}

static void updatePolice(Car& c, int idx, float dt) {
    int st = stars();
    if (st == 0) {
        c.speed += clampf(0.f - c.speed, -10.f * dt, 0.f);
        c.despawn += dt;
        if (c.despawn > 6.f) c.used = false;
        moveCar(idx, dt);
        return;
    }
    c.despawn = 0;
    float dx = g.x - c.x, dz = g.z - c.z, d = sqrtf(dx * dx + dz * dz);
    float diff = wrapAngle(atan2f(dx, dz) - c.heading);
    float steer = clampf(diff * 2.f, -1.f, 1.f);
    float target = (d < 7.f) ? 0.f : 22.f + st * 2.5f;
    if (c.rev > 0) { c.rev -= dt; target = -7.f; steer = c.revSteer; }
    c.speed += clampf(target - c.speed, -26.f * dt, 15.f * dt);
    c.heading += steer * 2.4f * clampf(fabsf(c.speed) / 5.f, 0.f, 1.f) * (c.speed >= 0 ? 1.f : -1.f) * dt;
    if (fabsf(c.speed) < 2.f && d > 10.f && c.rev <= 0) {
        c.stuck += dt;
        if (c.stuck > 0.7f) { c.rev = 1.1f; c.stuck = 0; c.revSteer = (rand() % 2) ? 1.f : -1.f; }
    } else if (c.rev <= 0) c.stuck = 0;
    moveCar(idx, dt);
    // gunfire at the player
    if (g.state == 0 && d < 34.f && losClear(c.x, c.z, g.x, g.z)) {
        float dps = (1.2f + st * 0.25f) * (1.f - d / 40.f) * (g.driving >= 0 ? 0.5f : 1.f);
        hurtPlayer(dps * dt);
    }
    // melee bump on foot
    if (g.state == 0 && g.driving < 0 && d < 2.8f && fabsf(c.speed) > 3.f) {
        hurtPlayer(22.f * dt * 4.f);
    }
}

// ----------------------------------------------------------------- peds ----
static void spawnPed(Ped& p, bool anywhere) {
    for (int tries = 0; tries < 20; tries++) {
        int i = rand() % N, j = rand() % N, side = rand() % 4;
        float cx = blockC(i), cz = blockC(j), e = 22.4f, t = frange(-22.f, 22.f);
        p.x = (side == 0) ? cx + t : (side == 1) ? cx + t : (side == 2) ? cx - e : cx + e;
        p.z = (side == 0) ? cz - e : (side == 1) ? cz + e : cz + t;
        if (anywhere || dist2(p.x, p.z, g.x, g.z) > 25.f) break;
    }
    p.alive = true; p.hp = 100.f; p.heading = frange(-PI, PI); p.t = frange(1, 5); p.fear = 0; p.timer = 0;
    p.vx = p.vy = p.vz = p.py = p.lie = 0.f;
    gfx::HumanLook L;
    L.shirt[0] = frange(0.12f, 1.f); L.shirt[1] = frange(0.12f, 1.f); L.shirt[2] = frange(0.12f, 1.f);
    float pk = frand();
    if (pk < 0.5f) { L.pants[0] = 0.1f; L.pants[1] = 0.14f; L.pants[2] = 0.28f; }
    else if (pk < 0.75f) { L.pants[0] = 0.55f; L.pants[1] = 0.45f; L.pants[2] = 0.3f; }
    else { L.pants[0] = frange(0.05f, 0.4f); L.pants[1] = frange(0.05f, 0.4f); L.pants[2] = frange(0.05f, 0.4f); }
    float hv = frand();
    L.hair[0] = hv < 0.45f ? 0.08f : (hv < 0.75f ? 0.35f : (hv < 0.9f ? 0.75f : 0.55f));
    L.hair[1] = hv < 0.45f ? 0.06f : (hv < 0.75f ? 0.22f : (hv < 0.9f ? 0.6f : 0.25f));
    L.hair[2] = hv < 0.45f ? 0.05f : (hv < 0.75f ? 0.12f : (hv < 0.9f ? 0.3f : 0.15f));
    L.hairStyle = rand() % 5; L.skin = rand() % 4; L.beard = frand() < 0.15f; L.jacket = frand() < 0.3f;
    L.scale = frange(0.92f, 1.06f); L.bulk = frange(0.92f, 1.12f);
    p.look = L;
}
static void killPed(Ped& p, bool byPlayer, float ix = 0, float iz = 0, float up = 0) {
    p.alive = false; p.timer = 15.f; p.vx = ix; p.vz = iz; p.vy = up; p.py = 0.01f; p.lie = 0.f;
    burst(p.x, 1.f, p.z, 10, 0.7f, 0.05f, 0.05f, 3.f);
    if (byPlayer) {
        int cash = 10 + rand() % 51;
        g.money += cash;
        addHeat(12);
        toast("+$" + std::to_string(cash));
        au::play(au::SFX_CASH, 0.7f);
    }
}
// ragdoll-lite: the body flies, lands, slides and settles lying on the ground
static void updateCorpse(Ped& p, float dt) {
    p.timer -= dt;
    if (p.timer > 3.f) {
        if (p.py > 0.001f || p.vy > 0.f) {
            p.vy -= 9.8f * dt; p.py += p.vy * dt;
            p.x += p.vx * dt; p.z += p.vz * dt;
            if (p.py <= 0.f) { p.py = 0.f; p.vy = 0.f; }
        } else {
            float k = std::max(0.f, 1.f - 5.f * dt);
            p.vx *= k; p.vz *= k;
            p.x += p.vx * dt; p.z += p.vz * dt;
        }
        pushOut(p.x, p.z, 0.4f);
        p.lie = std::min(1.f, p.lie + dt * 2.5f);
    }
    if (p.timer <= 0) spawnPed(p, false);
}

// ----------------------------------------------------------------- combat --
static void startReload() {
    int e = inv.equipped;
    if (e < 0 || g.reload > 0) return;
    if (inv.clip[e] < WEAPONS[e].mag && inv.reserve[e] > 0) { g.reload = 1.3f; au::play(au::SFX_RELOAD, 0.8f); }
}
static const std::vector<Building>& colliders() { return g.interior >= 0 ? ints[g.interior].col : blds; }

static void fireGun() {
    int e = inv.equipped;
    if (e < 0 || g.reload > 0 || g.fireCool > 0) return;
    const Weapon& w = WEAPONS[e];
    if (inv.clip[e] <= 0) { if (inv.reserve[e] > 0) startReload(); else { au::play(au::SFX_EMPTY, 0.7f); g.fireCool = 0.35f; } return; }
    inv.clip[e]--;
    g.fireCool = 1.f / w.rate; g.flash = 0.06f;
    addHeat(w.heat);
    au::play(w.snd == 0 ? au::SFX_SHOT : (w.snd == 1 ? au::SFX_RIFLE : au::SFX_SHOTGUN), 0.9f);
    float baseYaw = aiming ? camYaw : g.heading;
    float fx0 = sinf(baseYaw), fz0 = cosf(baseYaw), ox = g.x + fx0 * 0.9f, oz = g.z + fz0 * 0.9f;
    for (int pel = 0; pel < w.pellets; pel++) {
        float yaw = baseYaw + frange(-w.spread, w.spread) * (aiming ? 0.6f : 1.5f);
        float fx = sinf(yaw), fz = cosf(yaw), bt = w.range;
        for (const Building& b : colliders()) { float t = rayBox(ox, oz, fx, fz, b); if (t < bt) bt = t; }
        int hitCar = -1, hitPed = -1;
        if (g.interior < 0) {
            for (int i = 0; i < MAXCARS; i++) {
                const Car& c = cars[i];
                if (!c.used || c.dead || i == g.driving) continue;
                float rx = c.x - ox, rz = c.z - oz, al = rx * fx + rz * fz, lat = fabsf(rx * fz - rz * fx);
                if (al > 0 && al < bt && lat < 1.6f + al * 0.04f) { bt = al; hitCar = i; hitPed = -1; }
            }
            for (int i = 0; i < MAXPEDS; i++) {
                const Ped& p = peds[i];
                if (!p.alive) continue;
                float rx = p.x - ox, rz = p.z - oz, al = rx * fx + rz * fz, lat = fabsf(rx * fz - rz * fx);
                if (al > 0 && al < bt && lat < 0.6f + al * 0.03f) { bt = al; hitPed = i; hitCar = -1; }
            }
        }
        tracers.push_back({ox, 1.4f, oz, ox + fx * bt, 1.4f, oz + fz * bt, 0.07f});
        if (hitPed >= 0) {
            Ped& p = peds[hitPed];
            burst(p.x, 1.2f, p.z, 3, 0.7f, 0.05f, 0.05f, 2.f);
            p.hp -= w.dmg; p.fear = 6.f;
            if (p.hp <= 0) killPed(p, true, fx * 3.f, fz * 3.f, 1.5f);
            else addHeat(2.f);
        } else if (hitCar >= 0) {
            Car& c = cars[hitCar];
            burst(c.x, 1.2f, c.z, 3, 1.f, 0.9f, 0.4f, 3.f);
            if (c.kind == 0) { c.kind = 3; addHeat(4.f); }
            if (c.kind == 1) addHeat(6.f);
            damageCar(hitCar, w.dmg * (w.pellets > 1 ? 1.2f : 1.f), true);
        }
    }
    for (int i = 0; i < MAXPEDS; i++) if (peds[i].alive && dist2(peds[i].x, peds[i].z, g.x, g.z) < 35.f) peds[i].fear = 5.f;
    camPitch = clampf(camPitch - 0.012f - w.dmg * 0.0001f, -0.35f, 1.1f);
}
static void doPunch() {
    if (g.fireCool > 0) return;
    g.fireCool = 0.5f; g.punch = 0.3f;
    au::play(au::SFX_PUNCH, 0.8f);
    float fx = sinf(g.heading), fz = cosf(g.heading);
    for (int i = 0; i < MAXPEDS; i++) {
        Ped& p = peds[i];
        if (!p.alive) continue;
        float rx = p.x - g.x, rz = p.z - g.z, al = rx * fx + rz * fz, lat = fabsf(rx * fz - rz * fx);
        if (al > 0 && al < 1.6f && lat < 0.8f) {
            p.hp -= 14.f + g.strength * 0.3f; p.fear = 6.f; addHeat(3.f);
            p.vx = fx * 3.f; p.vz = fz * 3.f;
            burst(p.x, 1.3f, p.z, 3, 0.8f, 0.7f, 0.6f, 2.f);
            if (p.hp <= 0) killPed(p, true, fx * 2.f, fz * 2.f, 1.f);
            return;
        }
    }
}

// ----------------------------------------------------------- shops logic ---
static void buyWeapon(int w) {
    const Weapon& W = WEAPONS[w];
    if (inv.owns[w]) {
        if (g.money < W.packPrice) { toast("Not enough cash for ammo."); return; }
        g.money -= W.packPrice; inv.reserve[w] += W.pack;
        au::play(au::SFX_REGISTER, 0.8f); toast("Bought " + std::to_string(W.pack) + " rounds for the " + W.name);
        return;
    }
    if (countOwned(W.cls) >= (W.cls ? MAX_HEAVY : MAX_NORMAL)) { toast(W.cls ? "Heavy weapon slots are full (2). Sell one first." : "Normal weapon slots are full (6). Sell one first."); return; }
    if (g.money < W.price) { toast("Not enough cash for the " + std::string(W.name) + "."); return; }
    g.money -= W.price; inv.owns[w] = true; inv.clip[w] = W.mag; inv.reserve[w] = W.pack * 2;
    if (inv.equipped < 0) inv.equipped = w;
    au::play(au::SFX_REGISTER, 0.9f); toast(std::string("Bought the ") + W.name + "! Press U to choose weapons.");
}
static void sellWeapon(int w) {
    if (!inv.owns[w]) return;
    g.money += WEAPONS[w].price / 2; inv.owns[w] = false; inv.clip[w] = inv.reserve[w] = 0;
    if (inv.equipped == w) { inv.equipped = -1; for (int i = 0; i < NW; i++) if (inv.owns[i]) { inv.equipped = i; break; } }
    au::play(au::SFX_CASH, 0.8f); toast(std::string("Sold the ") + WEAPONS[w].name);
}
static void buyArmor() {
    if (g.armor >= 99.f) { toast("You already have full body armor."); return; }
    if (g.money < 500) { toast("Body armor costs $500."); return; }
    g.money -= 500; g.armor = 100.f; au::play(au::SFX_REGISTER, 0.8f); toast("Body armor equipped.");
}
static void payBillsNow() {
    if (g.billsDue <= 0) { toast("You have no bills to pay. Nice."); return; }
    int pay = std::min(g.money, (int)g.billsDue);
    if (pay <= 0) { toast("You have no cash!"); return; }
    g.money -= pay; g.billsDue -= pay;
    au::play(au::SFX_REGISTER, 0.8f); toast("Paid $" + std::to_string(pay) + (g.billsDue <= 0.5f ? ". All bills paid!" : ""));
    if (g.billsDue < 0.5f) g.billsDue = 0;
}
static void checkoutBasket() {
    int total = basketTotal();
    if (total <= 0) { toast("Your basket is empty."); return; }
    if (g.money < total) { toast("Not enough cash. Remove something or rob the place."); return; }
    g.money -= total;
    for (int i = 0; i < 4; i++) { g.hunger = std::min(100.f, g.hunger + FOODS[i].hunger * basket[i]); g.health = std::min(100.f + g.strength * 0.25f, g.health + FOODS[i].health * basket[i]); basket[i] = 0; }
    au::play(au::SFX_REGISTER, 0.9f); au::play(au::SFX_EAT, 0.7f);
    toast("Paid $" + std::to_string(total) + ". You feel better.");
    shopUI = 0;
}

// --------------------------------------------------------------- jobs/spots --
static void startJob() {
    for (int tries = 0; tries < 30; tries++) {
        int i = rand() % N, j = rand() % N;
        float x = blockC(i), z = blockC(j) - 22.f;
        bool special = false;
        for (const Spot& s : spots) if (fabsf(s.x - x) < 1 && fabsf(s.z - z) < 1) special = true;
        float d = dist2(x, z, g.x, g.z);
        if (special || d < 140.f) continue;
        g.job.active = true; g.job.x = x; g.job.z = z;
        g.job.time = d / 9.f + 30.f; g.job.reward = 80 + (int)(d * 0.6f);
        toast("Job accepted: deliver the cargo by car!");
        return;
    }
}

static int nearestSpot(float maxD) {
    int best = -1; float bd = maxD;
    for (size_t i = 0; i < spots.size(); i++) {
        float d = dist2(spots[i].x, spots[i].z, g.x, g.z);
        if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}

static void doInteract(int si) {
    switch (spots[si].type) {
    case S_SUPER: enterInterior(INT_SUPER); break;
    case S_AMMO: enterInterior(INT_AMMU); break;
    case S_BILLS: enterInterior(INT_BILLS); break;
    case S_GYM: enterInterior(INT_GYM); break;
    case S_JOB:
        if (g.job.active) toast("Finish your current job first");
        else startJob();
        break;
    case S_HOSP:
        if (g.money < 50) toast("Treatment costs $50");
        else if (g.health >= 100) toast("You are healthy");
        else { g.money -= 50; g.health = 100; toast("Treated: full health, -$50"); }
        break;
    }
}

// ------------------------------------------------- characters & story -----
static void saveCur() {
    Person& p = chars[cur];
    p.x = g.x; p.z = g.z; p.heading = g.heading; p.health = g.health; p.armor = g.armor; p.driving = g.driving; p.interior = g.interior;
}
static void loadCur() {
    Person& p = chars[cur];
    g.x = p.x; g.z = p.z; g.heading = p.heading; g.health = p.health; g.armor = p.armor; g.driving = p.driving; g.interior = p.interior;
    g.lastHealth = g.health; g.camH = g.heading; camYaw = g.heading; camOff = 0.f;
}
static void swapCharacter() {
    if (!jasonUnlocked) { toast("Jason is not with you yet."); return; }
    if (g.state != 0 || g.swapCool > 0) return;
    saveCur();
    cur = 1 - cur;
    loadCur();
    g.swapCool = 0.6f;
    au::play(au::SFX_DOOR, 0.8f);
    toast(std::string("Now playing: ") + chars[cur].name);
}

static void sendSms(const char* from, const char* text) {
    inbox.push_back({from, text, g.clock, false});
    au::play(au::SFX_MSG, 0.9f);
    toast(std::string("New message from ") + from + "  (press J)");
}

static const std::vector<std::vector<DLine>> DIALOGS = {
    {{"Marcus", "John! Look who finally came back to town."},
     {"John", "Marcus. Dante. It has been a long time."},
     {"Dante", "Long enough that your bills are stacking up, I bet."},
     {"John", "Something like that. Got any work?"},
     {"Marcus", "Maybe. First you need wheels. Our buddy Jason is waiting at the supermarket."},
     {"Marcus", "Steal whatever you can find and go pick him up."}},
    {{"Jason", "John! Nice ride. Marcus told me everything."},
     {"John", "Then you know the plan."},
     {"Jason", "We need cash and a distraction. Count me in."},
     {"Jason", "Press Q any time to swap between you and me."}},
    {{"Dante", "Clean getaway! You still have it, John."},
     {"Dante", "Bad news though. Marcus got clipped leaving the scene."}},
    {{"Marcus", "Just a scratch. Listen, the real job is at the docks."},
     {"Marcus", "A crate arrives tonight. Get there before the other crew does."},
     {"Jason", "We will handle it. Rest up, Marcus."}},
    {{"Marcus", "(phone) Is it there?"},
     {"John", "Package secured."},
     {"Marcus", "Perfect. This city is ours now."},
     {"Jason", "CHAPTER 1 COMPLETE - to be continued..."}}};

enum { ST_SPOT, ST_DRIVE_SPOT, ST_STARS, ST_LOSE, ST_POS };
struct Step { int type, spot; float x, z; int stars; const char* obj; const char* from; const char* sms; int reward, dlg; };
static const Step STEPS[] = {
    {ST_SPOT, S_GYM, 0, 0, 0, "Meet your friends at the GYM (behind the Ammo Store)", "Marcus", "Yo John, you are back? Come to the gym. I got work for you. -Marcus", 150, 0},
    {ST_DRIVE_SPOT, S_SUPER, 0, 0, 0, "Steal a car and drive to the SUPERMARKET to pick up Jason", "Jason", "Bro! I am at the supermarket. Come get me, I need a ride!", 100, 1},
    {ST_STARS, 0, 0, 0, 2, "Make some noise: reach a 2-star wanted level", "Marcus", "Cops are too relaxed. Wake them up. 2 stars. We will watch.", 0, -1},
    {ST_LOSE, 0, 0, 0, 0, "Lose the cops (get your wanted level to zero)", "Dante", "Nice! Now ditch them. Use the side streets.", 300, 2},
    {ST_SPOT, S_HOSP, 0, 0, 0, "Marcus got hurt. Go to the HOSPITAL", "Dante", "Marcus got clipped. He is at the hospital. Hurry.", 100, 3},
    {ST_POS, 0, -248, -310, 0, "Drive to the DOCKS (south-west corner of the map)", "Marcus", "Docks. South-west corner. The crate arrives tonight. Go!", 1000, 4}};
static_assert(NSTEPS == (int)(sizeof(STEPS) / sizeof(STEPS[0])), "update NSTEPS when you add story steps");

static void startDialog(int id) {
    if (id < 0 || id >= (int)DIALOGS.size()) return;
    dlg.active = true; dlg.lines = DIALOGS[id]; dlg.idx = 0;
}

static bool storyTarget(float& tx, float& tz) {
    if (storyStep >= NSTEPS) return false;
    const Step& s = STEPS[storyStep];
    if (s.type == ST_POS) { tx = s.x; tz = s.z; return true; }
    if (s.type == ST_SPOT || s.type == ST_DRIVE_SPOT) {
        for (const Spot& sp : spots) if (sp.type == s.spot) { tx = sp.x; tz = sp.z; return true; }
    }
    return false;
}

static void completeStep() {
    const Step& s = STEPS[storyStep];
    if (s.reward > 0) {
        g.money += s.reward;
        au::play(au::SFX_CASH);
        toast("Mission complete!  +$" + std::to_string(s.reward));
    }
    if (storyStep == 1) { jasonUnlocked = true; toast("Jason joined you. Press Q to switch characters."); }
    startDialog(s.dlg);
    storyWasWanted = (s.type == ST_STARS);  // the 2-star step hands over a wanted player to the 'lose the cops' step
    storyStep++;
    if (storyStep < NSTEPS) sendSms(STEPS[storyStep].from, STEPS[storyStep].sms);
    else toast("CHAPTER 1 COMPLETE. Keep playing: jobs, bills and the cops never stop.");
}

static void updateStory(float) {
    if (storyStep >= NSTEPS || g.interior >= 0) return;
    const Step& s = STEPS[storyStep];
    float tx = 0, tz = 0;
    bool done = false;
    switch (s.type) {
    case ST_SPOT: if (storyTarget(tx, tz)) done = dist2(tx, tz, g.x, g.z) < 6.5f; break;
    case ST_DRIVE_SPOT: if (storyTarget(tx, tz)) done = g.driving >= 0 && dist2(tx, tz, g.x, g.z) < 7.5f; break;
    case ST_STARS: done = stars() >= s.stars; break;
    case ST_LOSE: if (stars() > 0) storyWasWanted = true; done = storyWasWanted && stars() == 0; break;
    case ST_POS: done = g.driving >= 0 && dist2(s.x, s.z, g.x, g.z) < 10.f; break;
    }
    if (done) completeStep();
}

// ------------------------------------------------------------ save / load --
static const char* SAVE_FILE = "sample.sav";
static bool saveGame() {
    saveCur();
    FILE* f = fopen(SAVE_FILE, "w");
    if (!f) return false;
    fprintf(f, "%d %d %d %d %.2f %.2f %.1f %.1f %.1f %.1f\n", g.money, storyStep, jasonUnlocked ? 1 : 0, cur, g.billsDue, g.clock, g.strength, g.fitness, g.hunger, g.armor);
    for (int i = 0; i < 2; i++) fprintf(f, "%.2f %.2f %.3f %.1f\n", chars[i].x, chars[i].z, chars[i].heading, chars[i].health);
    fprintf(f, "%d\n", inv.equipped);
    for (int i = 0; i < NW; i++) fprintf(f, "%d %d %d\n", inv.owns[i] ? 1 : 0, inv.clip[i], inv.reserve[i]);
    fclose(f);
    return true;
}
static bool loadGame() {
    FILE* f = fopen(SAVE_FILE, "r");
    if (!f) return false;
    int money, step, jas, c;
    float bills, clk, str, fit, hun, arm;
    if (fscanf(f, "%d %d %d %d %f %f %f %f %f %f", &money, &step, &jas, &c, &bills, &clk, &str, &fit, &hun, &arm) != 10) { fclose(f); return false; }
    Person tmp[2] = {chars[0], chars[1]};
    for (int i = 0; i < 2; i++)
        if (fscanf(f, "%f %f %f %f", &tmp[i].x, &tmp[i].z, &tmp[i].heading, &tmp[i].health) != 4) { fclose(f); return false; }
    Inventory ni;
    if (fscanf(f, "%d", &ni.equipped) != 1) { fclose(f); return false; }
    for (int i = 0; i < NW; i++) { int o; if (fscanf(f, "%d %d %d", &o, &ni.clip[i], &ni.reserve[i]) != 3) { fclose(f); return false; } ni.owns[i] = o != 0; }
    fclose(f);
    chars[0] = tmp[0]; chars[1] = tmp[1];
    for (int i = 0; i < 2; i++) { chars[i].driving = -1; chars[i].interior = -1; chars[i].armor = 0; }
    inv = ni;
    g.money = money; storyStep = std::min(std::max(step, 0), NSTEPS); jasonUnlocked = jas != 0; cur = (c == 1) ? 1 : 0;
    g.billsDue = bills; g.clock = clk; g.heat = 0; g.state = 0; g.driving = -1; g.interior = -1; g.strength = str; g.fitness = fit; g.hunger = hun; g.armor = arm;
    loadCur();
    for (int i = 0; i < MAXCARS; i++) if (cars[i].kind == 1) cars[i].used = false;
    return true;
}

// ------------------------------------------------------------------ reset --
static void resetGame() {
    for (int i = 0; i < MAXCARS; i++) cars[i] = Car();
    for (int i = 0; i < MAXPEDS; i++) peds[i] = Ped();
    parts.clear(); tracers.clear(); toasts.clear(); inbox.clear();
    dlg = Dialog(); phone = Phone(); mapOpen = false; wpOn = false; shopUI = 0; wheelOpen = false; pauseMenu = 0; settingsOpen = false;
    float clock = DAY_LEN * 0.08f;
    g = Game();
    g.clock = clock;
    inv = Inventory(); for (int i = 0; i < 4; i++) basket[i] = 0;
    ex = Exercise(); sellerHandsUp = 0.f; sellerRobCool = 0.f; robAim = 0.f; registerOpen = false;
    aiming = false; camOff = 0.f; camYaw = 0.f; camPitch = 0.22f;
    chars[0] = Person(); chars[1] = Person();
    chars[0].name = "John";
    { gfx::HumanLook& L = chars[0].look; L.shirt[0] = 0.25f; L.shirt[1] = 0.32f; L.shirt[2] = 0.45f; L.pants[0] = 0.1f; L.pants[1] = 0.12f; L.pants[2] = 0.2f; L.hair[0] = 0.08f; L.hair[1] = 0.06f; L.hair[2] = 0.05f; L.skin = 1; L.jacket = true; L.hairStyle = 0; }
    chars[1].name = "Jason";
    { gfx::HumanLook& L = chars[1].look; L.shirt[0] = 0.75f; L.shirt[1] = 0.12f; L.shirt[2] = 0.12f; L.pants[0] = 0.25f; L.pants[1] = 0.22f; L.pants[2] = 0.16f; L.hair[0] = 0.8f; L.hair[1] = 0.68f; L.hair[2] = 0.3f; L.skin = 0; L.hairStyle = 1; L.beard = true; }
    chars[0].x = -9.f; chars[0].z = 0.f; chars[0].heading = 0.f;
    float jx = 0, jz = 0, gx = 0, gz = 0;
    for (const Spot& s : spots) {
        if (s.type == S_SUPER && jx == 0.f) { jx = s.x + 3.f; jz = s.z - 1.f; }
        if (s.type == S_GYM) { gx = s.x; gz = s.z; }
    }
    chars[1].x = jx; chars[1].z = jz; chars[1].heading = 3.14f;
    cur = 0; jasonUnlocked = false;
    loadCur();
    friends[0] = {"MARCUS", gx - 2.6f, gz - 1.5f, 3.14f, gfx::HumanLook(), 2};
    friends[0].look.shirt[0] = 0.1f; friends[0].look.shirt[1] = 0.1f; friends[0].look.shirt[2] = 0.1f; friends[0].look.skin = 2; friends[0].look.bulk = 1.2f; friends[0].look.hairStyle = 2;
    friends[1] = {"DANTE", gx + 2.6f, gz - 1.5f, 3.4f, gfx::HumanLook(), 2};
    friends[1].look.shirt[0] = 0.85f; friends[1].look.shirt[1] = 0.85f; friends[1].look.shirt[2] = 0.2f; friends[1].look.skin = 3; friends[1].look.hairStyle = 3; friends[1].look.hair[0] = friends[1].look.hair[1] = friends[1].look.hair[2] = 0.03f; friends[1].look.bulk = 1.12f;
    Car pc; pc.used = true; pc.kind = 2; pc.type = 1; pc.x = -5.5f; pc.z = 2.f; pc.heading = 0.f; pc.hp = 120;
    pc.r = 0.85f; pc.g = 0.1f; pc.b = 0.1f;
    cars[0] = pc;
    for (int i = 0; i < 44; i++) spawnTraffic(false);
    for (int i = 0; i < MAXPEDS; i++) spawnPed(peds[i], false);
    storyStep = 0; storyWasWanted = false;
    toast("Welcome to SAMPLE, John.");
    sendSms(STEPS[0].from, STEPS[0].sms);
}

static void respawnPlayer() {
    float hx = 0, hz = 0;
    for (const Spot& s : spots) if (s.type == S_HOSP) { hx = s.x; hz = s.z - 5.f; }
    g.x = hx; g.z = hz; g.health = 60; g.heat = 0; g.driving = -1; g.state = 0; g.interior = -1; g.hunger = std::max(g.hunger, 55.f);
    int fee = std::min(g.money, 150);
    g.money -= fee; g.lastHealth = g.health;
    for (int i = 0; i < MAXCARS; i++) if (cars[i].kind == 1) cars[i].used = false;
    toast("Treated at the hospital. Fee: $" + std::to_string(fee));
}

static void updateWorld(float dt) {
    // --- cars
    for (int i = 0; i < MAXCARS; i++) {
        Car& c = cars[i];
        if (!c.used) continue;
        if (c.cool > 0) c.cool -= dt;
        if (c.dead) {
            c.wreck -= dt;
            if (frand() < 0.5f) burst(c.x, 1.f, c.z, 1, 0.9f, 0.4f, 0.1f, 2.f);
            if (c.wreck <= 0) c.used = false;
            continue;
        }
        if (i == g.driving && g.state == 0) { driveInput(c, dt); moveCar(i, dt); }
        else if (c.kind == 0) updateTraffic(c, i, dt);
        else if (c.kind == 1) updatePolice(c, i, dt);
        else {  // owned-but-parked or stalled
            float d = 8.f * dt;
            if (fabsf(c.speed) < d) c.speed = 0; else c.speed -= (c.speed > 0 ? d : -d);
            moveCar(i, dt);
            if (c.kind == 3) {
                c.idle += dt;
                if (c.idle > 25.f && dist2(c.x, c.z, g.x, g.z) > 70.f) c.used = false;
            }
        }
    }
    // --- car vs car
    for (int i = 0; i < MAXCARS; i++) {
        if (!cars[i].used || cars[i].dead) continue;
        for (int j = i + 1; j < MAXCARS; j++) {
            if (!cars[j].used || cars[j].dead) continue;
            Car &a = cars[i], &b = cars[j];
            if (a.kind == 0 && b.kind == 0) continue;
            float dx = a.x - b.x, dz = a.z - b.z, d = sqrtf(dx * dx + dz * dz);
            if (d >= 4.2f || d < 0.001f) continue;
            float nx = dx / d, nz = dz / d, push = (4.2f - d) * 0.5f;
            a.x += nx * push; a.z += nz * push; b.x -= nx * push; b.z -= nz * push;
            float vax = sinf(a.heading) * a.speed, vaz = cosf(a.heading) * a.speed;
            float vbx = sinf(b.heading) * b.speed, vbz = cosf(b.heading) * b.speed;
            float closing = (vbx - vax) * nx + (vbz - vaz) * nz;
            if (closing > 2.f && a.cool <= 0 && b.cool <= 0) {
                a.cool = b.cool = 0.3f;
                bool pa = (i == g.driving), pb = (j == g.driving);
                damageCar(i, closing * 1.6f, pb);
                damageCar(j, closing * 1.6f, pa);
                a.speed *= 0.65f; b.speed *= 0.65f;
                burst((a.x + b.x) * 0.5f, 1.f, (a.z + b.z) * 0.5f, 6, 1.f, 0.8f, 0.3f, 4.f);
                if (pa || pb) {
                    Car& o = pa ? b : a;
                    hurtPlayer(closing * 0.25f);
                    if (o.kind == 0) { o.kind = 3; if (closing > 4.f) addHeat(8.f); }
                    if (o.kind == 1) addHeat(5.f);
                }
                if ((a.kind == 1 && pb) || (b.kind == 1 && pa)) hurtPlayer(closing * 0.6f);
            }
        }
    }
    // --- peds
    for (int i = 0; i < MAXPEDS; i++) {
        Ped& p = peds[i];
        if (!p.alive) { updateCorpse(p, dt); continue; }
        p.t -= dt;
        float speed = 1.3f;
        if (p.fear > 0) { p.fear -= dt; speed = 4.8f; p.heading = atan2f(p.x - g.x, p.z - g.z); }
        else if (p.t <= 0) { p.heading = frange(-PI, PI); p.t = frange(2.f, 6.f); }
        p.x += sinf(p.heading) * speed * dt; p.z += cosf(p.heading) * speed * dt;
        p.phase += speed * 2.2f * dt;
        pushOut(p.x, p.z, 0.5f);
        p.x = clampf(p.x, -HALF - 10, HALF + 10); p.z = clampf(p.z, -HALF - 10, HALF + 10);
        for (int j = 0; j < MAXCARS; j++) {  // run over
            const Car& c = cars[j];
            if (!c.used || c.dead || fabsf(c.speed) < 4.f) continue;
            float d = dist2(c.x, c.z, p.x, p.z);
            if (d < 10.f && fabsf(c.speed) > 8.f) p.fear = 3.f;
            if (d < 2.3f) { killPed(p, j == g.driving, sinf(c.heading) * c.speed * 0.8f, cosf(c.heading) * c.speed * 0.8f, 2.f + fabsf(c.speed) * 0.15f); break; }
        }
    }
    // --- particles
    for (size_t i = 0; i < parts.size();) {
        Particle& p = parts[i];
        p.life -= dt; p.vy -= 9.f * dt;
        p.x += p.vx * dt; p.y += p.vy * dt; p.z += p.vz * dt;
        if (p.y < 0.05f) { p.y = 0.05f; p.vy = 0; p.vx *= 0.8f; p.vz *= 0.8f; }
        if (p.life <= 0) { parts[i] = parts.back(); parts.pop_back(); } else i++;
    }
    // --- police + traffic population
    int st = stars();
    if (st > 0 && st > g.prevStars) toast(std::string("WANTED LEVEL ") + std::string(st, '*'));
    if (st == 0 && g.prevStars > 0) toast("You lost the cops.");
    g.prevStars = st;
    int cops = 0, traf = 0;
    float nearCop = 1e9f;
    for (int i = 0; i < MAXCARS; i++)
        if (cars[i].used && !cars[i].dead) {
            if (cars[i].kind == 1) { cops++; nearCop = std::min(nearCop, dist2(cars[i].x, cars[i].z, g.x, g.z)); }
            if (cars[i].kind == 0) traf++;
        }
    g.copCool -= dt; g.trafCool -= dt;
    g_nearCop = nearCop;
    if (st > 0 && cops < std::min(10, st * 2) && g.copCool <= 0) { spawnPolice(); g.copCool = 1.5f; }
    if (traf < 44 && g.trafCool <= 0) { spawnTraffic(true); g.trafCool = 0.7f; }
    if (g.heat > 0) g.heat = std::max(0.f, g.heat - ((nearCop < 45.f) ? 0.4f : 2.5f) * dt);
}

// ----------------------------------------------------------- player/update --
static const char* PED_LINES[] = {"Nice day, huh?", "Watch where you are going!", "Did you see the cops earlier?", "I love this city.",
                                  "Bills, bills, bills...", "Have you tried the burgers at the supermarket?", "Careful on the roads tonight.", "Leave me alone, man."};
static void talkToNpc() {
    for (int i = 0; i < 2; i++)
        if (dist2(friends[i].x, friends[i].z, g.x, g.z) < 5.f) {
            if (storyStep >= NSTEPS) toast(std::string(friends[i].name) + ": We run this town now. Keep an eye on the bills!");
            else toast(std::string(friends[i].name) + ": Hit J and call me if you need a hint.");
            return;
        }
    int best = -1; float bd = 3.5f;
    for (int i = 0; i < MAXPEDS; i++)
        if (peds[i].alive) { float d = dist2(peds[i].x, peds[i].z, g.x, g.z); if (d < bd) { bd = d; best = i; } }
    if (best >= 0) toast(std::string("Pedestrian: \"") + PED_LINES[rand() % 8] + "\"");
}

static float pvx = 0, pvz = 0, g_speed = 0;
static bool g_sprint = false;

static void startExercise(int dev) {
    ex = Exercise(); ex.on = true; ex.dev = dev;
    const Interior& I = ints[INT_GYM];
    g.x = I.cx + DEVICES[dev].px; g.z = I.cz + (dev == 0 || dev == 1 || dev == 2 ? DEVICES[dev].pz : DEVICES[dev].pz);
    if (dev == 3) g.z = I.cz + DEVICES[dev].pz;
    g.heading = DEVICES[dev].face; camYaw = g.heading; pvx = pvz = 0.f;
    toast(std::string(DEVICES[dev].name) + ": " + DEVICES[dev].hint + "   (ESC to stop)");
}
static void endExercise() {
    if (!ex.on) return;
    float gain = ex.reps * 0.22f;
    if (DEVICES[ex.dev].stat == 0) g.strength = std::min(100.f, g.strength + gain); else g.fitness = std::min(100.f, g.fitness + gain * 1.3f);
    g.hunger = std::max(0.f, g.hunger - ex.reps * 0.12f);
    if (ex.reps > 0) toast(std::string("Workout done: ") + std::to_string(ex.reps) + " reps, +" + std::to_string((int)(DEVICES[ex.dev].stat == 0 ? gain : gain * 1.3f)) + (DEVICES[ex.dev].stat == 0 ? " strength" : " stamina"));
    ex.on = false;
    g.z -= 1.6f;   // step away from the machine
}
static void updateExercise(float dt) {
    ex.t += dt; ex.tapT = std::max(0.f, ex.tapT - dt);
    if (tapped(VK_SPACE)) { ex.reps++; ex.phase += 1.f; ex.tapT = 0.5f; g.stamina = std::max(0.f, g.stamina - 2.2f); au::play(ex.dev == 3 ? au::SFX_PUNCH : au::SFX_CLANK, 0.5f); }
    ex.rate += (ex.phase - ex.rate) * std::min(1.f, 7.f * dt);
    if (ex.t >= 20.f || g.stamina <= 0.f) endExercise();
}

static void robRegister() {
    int cash = 150 + rand() % 550;
    g.money += cash; addHeat(46.f);
    registerOpen = false; sellerRobCool = 240.f; sellerHandsUp = std::min(sellerHandsUp, 6.f);
    au::play(au::SFX_REGISTER, 1.f); au::play(au::SFX_CASH, 0.8f);
    toast("ROBBERY! You grabbed $" + std::to_string(cash) + ". The police are coming!");
}
static void handleISpot(const ISpot& s) {
    switch (s.type) {
    case IS_EXIT: leaveInterior(); break;
    case IS_COUNTER:
        if (g.interior == INT_AMMU) { shopUI = SH_AMMU; ammuSel = 0; au::play(au::SFX_CHIME, 0.6f); }
        else if (g.interior == INT_SUPER) { if (registerOpen && sellerHandsUp > 0.f) robRegister(); else shopUI = SH_CHECKOUT; }
        else if (g.interior == INT_BILLS) shopUI = SH_BILLS;
        break;
    case IS_SHELF:
        basket[s.data]++;
        toast(std::string("+ ") + FOODS[s.data].name + "  ($" + std::to_string(FOODS[s.data].price) + ")   basket: $" + std::to_string(basketTotal()));
        au::play(au::SFX_CLICK, 0.7f);
        break;
    case IS_DEVICE: startExercise(s.data); break;
    case IS_VEND:
        if (g.money >= 5) { g.money -= 5; g.hunger = std::min(100.f, g.hunger + 18.f); g.health = std::min(100.f + g.strength * 0.25f, g.health + 2.f); au::play(au::SFX_EAT, 0.7f); toast("Protein shake: +18 food"); }
        else toast("Not enough cash ($5)");
        break;
    case IS_TALK: toast((rand() % 2) ? "Marcus: Strength wins fights, John." : "Dante: Hit the bench, then the bag. Every day."); break;
    }
}

static void updatePlayer(float dt) {
    bool locked = inputLocked();
    if (g.fireCool > 0) g.fireCool -= dt;
    if (g.punch > 0) g.punch -= dt;
    if (g.flash > 0) g.flash -= dt;
    if (g.swapCool > 0) g.swapCool -= dt;
    if (g.reload > 0) {
        g.reload -= dt;
        if (g.reload <= 0 && inv.equipped >= 0) { int e = inv.equipped; int take = std::min(WEAPONS[e].mag - inv.clip[e], inv.reserve[e]); inv.clip[e] += take; inv.reserve[e] -= take; }
    }
    if (kt('Q')) swapCharacter();
    if (kt('R')) startReload();
    // hunger
    g.hunger = std::max(0.f, g.hunger - dt * (g_sprint ? 0.25f : 0.11f));
    if (g.hunger <= 0.f) {
        g.health -= 0.8f * dt; g.hungerWarn -= dt;
        if (g.hungerWarn <= 0) { toast("You are starving! Eat something."); g.hungerWarn = 12.f; }
    } else if (g.hunger < 20.f) {
        g.hungerWarn -= dt;
        if (g.hungerWarn <= 0) { toast("You are getting hungry."); g.hungerWarn = 40.f; }
    }
    // mouse look
    float mdx = locked ? 0.f : mouseDX(), mdy = locked ? 0.f : mouseDY(), sens = cfg().sens * 0.0035f;
    camPitch = clampf(camPitch + mdy * sens, -0.35f, 1.15f);
    const std::vector<Building>* cs = g.interior >= 0 ? &ints[g.interior].col : nullptr;

    if (ex.on) {
        updateExercise(dt);
        aiming = false;
    } else if (g.driving < 0) {
        aiming = !locked && rightHeld() && inv.equipped >= 0;
        camYaw -= mdx * sens;
        float fwd = ((kd('W') || kd(VK_UP)) ? 1.f : 0.f) - ((kd('S') || kd(VK_DOWN)) ? 1.f : 0.f);
        float str = ((kd('D') || kd(VK_RIGHT)) ? 1.f : 0.f) - ((kd('A') || kd(VK_LEFT)) ? 1.f : 0.f);
        float fx = sinf(camYaw), fz = cosf(camYaw), rx = -cosf(camYaw), rz = sinf(camYaw);
        float dx = fx * fwd + rx * str, dz = fz * fwd + rz * str, len = sqrtf(dx * dx + dz * dz);
        bool moving = len > 0.01f;
        if (moving) { dx /= len; dz /= len; }
        g_sprint = moving && kd(VK_SHIFT) && !aiming && g.stamina > 1.f && g.hunger > 0.f && g.interior < 0;
        float speed = aiming ? 2.3f : (g_sprint ? 7.2f + g.fitness * 0.012f : (g.interior >= 0 ? 3.2f : 4.2f));
        float k = std::min(1.f, 9.f * dt);
        pvx += (dx * speed - pvx) * k; pvz += (dz * speed - pvz) * k;
        g.x += pvx * dt; g.z += pvz * dt;
        g_speed = sqrtf(pvx * pvx + pvz * pvz);
        if (g_sprint) g.stamina = std::max(0.f, g.stamina - 18.f * dt);
        else g.stamina = std::min(100.f + g.fitness * 0.3f, g.stamina + (g.hunger > 20.f ? 14.f : 5.f) * dt);
        if (aiming) g.heading = camYaw;
        else if (g_speed > 0.6f) g.heading += wrapAngle(atan2f(pvx, pvz) - g.heading) * std::min(1.f, 11.f * dt);
        g.walk += g_speed * 2.8f * dt;
        pushOut(g.x, g.z, 0.5f, nullptr, nullptr, cs);
        if (g.interior >= 0) {
            const Interior& I = ints[g.interior];
            g.x = clampf(g.x, I.cx - I.hw + 0.4f, I.cx + I.hw - 0.4f); g.z = clampf(g.z, I.cz - I.hd + 0.3f, I.cz + I.hd - 0.4f);
        } else { g.x = clampf(g.x, -HALF - 14, HALF + 14); g.z = clampf(g.z, -HALF - 14, HALF + 14); }
        if (!locked) {
            if (inv.equipped >= 0) { bool want = WEAPONS[inv.equipped].autoFire ? mouseHeld() : mouseClicked(); if (want) fireGun(); }
            else if (mouseClicked()) doPunch();
        }
        if (kt('F') && g.interior < 0) {
            int best = -1; float bd = 5.5f;
            for (int i = 0; i < MAXCARS; i++) {
                if (!cars[i].used || cars[i].dead || cars[i].kind == 1) continue;
                float d = dist2(cars[i].x, cars[i].z, g.x, g.z);
                if (d < bd) { bd = d; best = i; }
            }
            if (best >= 0) {
                if (cars[best].kind != 2) { addHeat(10.f); toast("Carjacked!"); }
                cars[best].kind = 2; cars[best].speed *= 0.5f; g.driving = best;
                g.engineOn = true; camOff = 0.f; pvx = pvz = 0.f;
                au::play(au::SFX_DOOR); au::playStart();
            }
        }
    } else {
        Car& c = cars[g.driving];
        aiming = false;
        g.x = c.x; g.z = c.z; g.heading = c.heading;
        camOff = clampf(camOff - mdx * sens, -2.8f, 2.8f);
        camIdle = fabsf(mdx) > 0.3f ? 0.f : camIdle + dt;
        if (camIdle > 1.0f) camOff -= camOff * std::min(1.f, 2.2f * dt);
        camYaw = c.heading + camOff;
        if (kt('I')) {
            g.engineOn = !g.engineOn;
            if (g.engineOn) au::playStart();
            toast(g.engineOn ? "Engine ON" : "Engine OFF");
        }
        if (kt('H')) {
            au::play(au::SFX_HORN, 0.7f);
            for (int i = 0; i < MAXPEDS; i++) if (peds[i].alive && dist2(peds[i].x, peds[i].z, c.x, c.z) < 18.f) peds[i].fear = 2.f;
        }
        if (kt('F') && fabsf(c.speed) < 9.f) {
            g.x = c.x + cosf(c.heading) * 2.6f; g.z = c.z - sinf(c.heading) * 2.6f;
            g.driving = -1; g.engineOn = false; camYaw = c.heading;
            au::play(au::SFX_DOOR);
        }
    }
    // ---- supermarket robbery: aim a gun at the seller
    if (g.interior == INT_SUPER) {
        if (sellerRobCool > 0) sellerRobCool -= dt;
        if (sellerHandsUp > 0) { sellerHandsUp -= dt; if (sellerHandsUp <= 0) registerOpen = false; }
        const Npc& s = ints[INT_SUPER].npcs[0];
        if (aiming && sellerRobCool <= 0 && sellerHandsUp <= 0) {
            float dx = s.x - g.x, dz = s.z - g.z, d = sqrtf(dx * dx + dz * dz), ang = fabsf(wrapAngle(atan2f(dx, dz) - camYaw));
            if (d < 11.f && ang < 0.28f) {
                robAim += dt;
                if (robAim > 0.9f) { sellerHandsUp = 25.f; registerOpen = true; robAim = 0.f; au::play(au::SFX_REGISTER, 0.9f); toast("\"Please don't shoot!\"  The register is open: press E at the counter."); addHeat(10.f); }
            } else robAim = std::max(0.f, robAim - dt * 2.f);
        } else robAim = std::max(0.f, robAim - dt * 2.f);
    }
    // ---- interactions
    float idist;
    const ISpot* is = (g.interior >= 0 && !ex.on) ? nearestISpot(idist) : nullptr;
    int si = g.interior < 0 ? nearestSpot(5.5f) : -1;
    if (kt('E') && !ex.on) {
        if (g.interior >= 0) { if (is) handleISpot(*is); }
        else if (si >= 0) doInteract(si);
        else talkToNpc();
    }
    // job delivery
    if (g.job.active) {
        g.job.time -= dt;
        if (g.driving >= 0 && dist2(g.job.x, g.job.z, g.x, g.z) < 6.f) {
            g.money += g.job.reward; au::play(au::SFX_CASH); toast("Delivered! +$" + std::to_string(g.job.reward)); g.job.active = false;
        } else if (g.job.time <= 0) { g.job.active = false; toast("Job failed: out of time."); }
    }
    // bills
    g.billTimer += dt;
    if (g.billTimer >= 75.f) { g.billTimer = 0; g.billsDue += 100.f; toast("New bill: $100. Pay it at the BILLS HOUSE."); }
    if (g.billsDue >= 600.f) g.state = 2;
    // damage flash / death
    if (g.health < g.lastHealth) g.hurt = 0.3f;
    g.lastHealth = g.health;
    if (g.health <= 0 && g.state == 0) { g.state = 1; g.deadTimer = 3.5f; g.health = 0; g.driving = -1; g.engineOn = false; ex.on = false; shopUI = 0; if (g.interior >= 0) leaveInterior(); }
}

static bool rtAvailable = false;
static int lastFullscreen = -1;
static void applySettings() {
    Settings& c = cfg();
    au::M().master = c.master; au::M().sfxVol = c.sfx; au::M().engineGain = c.engine; au::M().station = c.station;
    rt::S().shadowsOn = c.shadows;
    if (rtAvailable) {
        if (rt::S().wantSamples != c.msaa) { rt::setSamples(c.msaa); if (!rt::S().ok && rtAvailable) rt::S().ok = false; }
        rt::S().ok = rtAvailable && c.quality == 1 && rt::S().msColor != 0;
    }
    setVsync(c.vsync);
    if (lastFullscreen != (c.fullscreen ? 1 : 0)) { setFullscreen(c.fullscreen); lastFullscreen = c.fullscreen ? 1 : 0; }
}

static void audioFrame() {
    au::Mixer& m = au::M();
    float ev = 0, pitch = 0;
    if (scene == SC_GAME && g.driving >= 0 && g.state == 0 && !g.paused && pauseMenu == 0 && g.interior < 0 && g.engineOn) {
        ev = 0.6f; pitch = clampf(fabsf(cars[g.driving].speed) / 36.f, 0.f, 1.f);
    }
    m.engineVol = ev; m.enginePitch = pitch;
    float sv = 0;
    if (scene == SC_GAME && stars() > 0 && g_nearCop < 170.f && !g.paused && g.interior < 0) sv = clampf(1.f - g_nearCop / 170.f, 0.f, 1.f) * 0.9f;
    m.sirenVol = sv;
    m.musicVol = cfg().music * 0.55f * ((phone.callWho >= 0) ? 0.3f : 1.f);
}

static const float INTRO_LEN = 11.8f;
static void update(float dt) {
    g_dt = dt;
    g_fps += (1.f / std::max(dt, 0.0001f) - g_fps) * 0.05f;
    if (scene == SC_INTRO) {  // intro: credit + animated logo; any key or click skips
        introT += dt;
        bool skip = mouseClicked() || tapped(VK_SPACE) || tapped(VK_RETURN) || tapped(VK_ESCAPE);
        if (introT >= INTRO_LEN || (introT > 0.4f && skip)) { scene = SC_MENU; menuTime = 0.f; }
        setMouseCapture(false);
        audioFrame();
        return;
    }
    if (scene != SC_GAME) {  // main menu / multiplayer menu: keep the city alive behind it
        setMouseCapture(false);
        menuTime += dt;
        g.clock += dt * 2.f;
        updateWorld(dt);
        if (tapped(VK_ESCAPE)) {
            if (settingsOpen) { settingsOpen = false; saveSettings(); }
            else if (nameBox) nameBox = false;
            else if (scene == SC_MP) { scene = SC_MENU; menuMsg.clear(); }
            else quit();
        }
        audioFrame();
        return;
    }
    // ---------------- in game
    if (tapped(VK_ESCAPE)) {
        if (settingsOpen) { settingsOpen = false; saveSettings(); }
        else if (wheelOpen) wheelOpen = false;
        else if (shopUI) shopUI = 0;
        else if (phone.open) phone.open = false;
        else if (mapOpen) mapOpen = false;
        else if (ex.on) endExercise();
        else if (pauseMenu == 2) pauseMenu = 1;
        else if (pauseMenu == 1) pauseMenu = 0;
        else pauseMenu = 1;
    }
    if (pauseMenu || settingsOpen) { setMouseCapture(false); audioFrame(); return; }
    if (tapped('J') && g.state != 2 && !shopUI && !wheelOpen) { phone.open = !phone.open; phone.app = -1; phone.callWho = -1; mapOpen = false; au::play(au::SFX_CLICK, 0.7f); }
    if (tapped('M') && !phone.open && !shopUI && !wheelOpen) { mapOpen = !mapOpen; if (mapOpen) { mapCx = g.x; mapCz = g.z; mapZoom = 1.f; } au::play(au::SFX_CLICK, 0.7f); }
    if (tapped('U') && g.state == 0 && !phone.open && !mapOpen && !shopUI && !dlg.active && g.driving < 0) { wheelOpen = !wheelOpen; au::play(au::SFX_CLICK, 0.7f); }
    if (tapped('P') && g.state == 0 && !inputLocked()) g.paused = !g.paused;
    if (tapped(VK_F2) && rtAvailable) { cfg().quality = cfg().quality ? 0 : 1; applySettings(); toast(cfg().quality ? "Graphics: HIGH" : "Graphics: BASIC (faster)"); }
    if (tapped(VK_F11)) { cfg().fullscreen = !cfg().fullscreen; applySettings(); }
    if (g.state == 2 && tapped('R')) { resetGame(); return; }
    setMouseCapture(!uiOpen() && g.state == 0 && !g.paused);
    if (g.paused) { audioFrame(); return; }
    float gdt = wheelOpen ? dt * 0.15f : dt;   // time slows down while you pick a weapon
    g.clock += gdt; g.uptime += dt;
    if (g.hurt > 0) g.hurt -= dt;
    for (size_t i = 0; i < toasts.size();) { toasts[i].t -= dt; if (toasts[i].t <= 0) toasts.erase(toasts.begin() + i); else i++; }
    for (size_t i = 0; i < tracers.size();) { tracers[i].life -= dt; if (tracers[i].life <= 0) tracers.erase(tracers.begin() + i); else i++; }
    if (phone.callWho >= 0) phone.callT += dt;
    if (dlg.active) {  // the world holds still while people talk
        if (tapped('E') || tapped(VK_RETURN) || tapped(VK_SPACE) || mouseClicked()) {
            au::play(au::SFX_CLICK, 0.6f);
            if (++dlg.idx >= dlg.lines.size()) dlg.active = false;
        }
        audioFrame();
        return;
    }
    if (g.state == 0) { updatePlayer(gdt); if (g.state == 0) updateStory(gdt); }
    else if (g.state == 1) { g.deadTimer -= dt; if (g.deadTimer <= 0) respawnPlayer(); }
    if (g.state != 2) updateWorld(gdt);
    g.camH = camYaw;
    // multiplayer presence
    if (net::N().active) {
        net::Packet pk;
        memset(&pk, 0, sizeof(pk));
        pk.ch = (uint8_t)cur;
        strncpy(pk.name, cfg().name, 15);
        if (g.driving >= 0) {
            const Car& c = cars[g.driving];
            pk.inCar = 1; pk.carType = (uint8_t)c.type; pk.x = c.x; pk.z = c.z; pk.heading = c.heading; pk.speed = c.speed;
            pk.cr = c.r; pk.cg = c.g; pk.cb = c.b;
        } else { pk.x = g.interior >= 0 ? g.retX : g.x; pk.z = g.interior >= 0 ? g.retZ : g.z; pk.heading = g.heading; pk.phase = g.walk; pk.speed = g_speed; }
        net::tick(dt, pk);
    }
    audioFrame();
}

static std::string clockStr() {
    float p = fmodf(g.clock / DAY_LEN, 1.f), hour = fmodf(6.f + p * 24.f, 24.f);
    char b[16];
    snprintf(b, sizeof(b), "%02d:%02d", (int)hour, (int)((hour - floorf(hour)) * 60.f));
    return b;
}
static std::vector<std::string> wrapText(const std::string& s, int cols) {
    std::vector<std::string> out;
    std::string line, word;
    for (size_t i = 0; i <= s.size(); i++) {
        char c = i < s.size() ? s[i] : ' ';
        if (c == ' ') {
            if (line.size() + word.size() + (line.empty() ? 0 : 1) > (size_t)cols) { if (!line.empty()) out.push_back(line); line = word; }
            else line += (line.empty() ? "" : " ") + word;
            word.clear();
        } else word += c;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}
static bool uiBtn(float x, float y, float w, float h, const std::string& label, float r, float gg, float b, float a = 1.f) {
    bool hov = inRect(mouseX(), mouseY(), x, y, w, h);
    float k = hov ? 1.25f : 1.f;
    roundRect(x, y, w, h, 9, std::min(1.f, r * k), std::min(1.f, gg * k), std::min(1.f, b * k), a);
    text(x + (w - textWidth(label)) * 0.5f, y + h * 0.5f + 5.f, label, 1, 1, 1);
    bool click = hov && mouseClicked();
    if (click) au::play(au::SFX_CLICK, 0.7f);
    return click;
}
static bool menuButton(int id, float cx, float cy, const char* label) {
    float w = 380, h = 62, x = cx - w / 2, y = cy - h / 2;
    bool hov = inRect(mouseX(), mouseY(), x, y, w, h);
    float prev = hoverT[id];
    hoverT[id] += ((hov ? 1.f : 0.f) - hoverT[id]) * std::min(1.f, 14.f * g_dt);
    if (hov && prev < 0.05f) au::play(au::SFX_HOVER);
    float k = hoverT[id];
    roundRect(x - 6 - 30 * k, y - 4 - 9 * k, w + 12 + 60 * k, h + 8 + 18 * k, 18 + 6 * k, 0.10f, 0.45f, 1.0f, 0.55f + 0.4f * k);  // blue shape grows on hover
    roundRect(x, y, w, h, 14, 0.07f, 0.08f, 0.11f, 0.95f);
    std::string l = label;
    textMid(cx - textWidthMid(l) * 0.5f, cy + 9.f, l, 1, 1, 1);
    bool click = hov && mouseClicked();
    if (click) au::play(au::SFX_CLICK);
    return click;
}

static int unreadCount() { int n = 0; for (const SMS& m : inbox) if (!m.read) n++; return n; }

static const char* PHONE_APPS[4] = {"LP Media", "Messages", "Calls", "G Files"};
static void drawPhone(float W, float H) {
    float ph = std::min(620.f, H - 30.f), pw = ph * 0.54f, x = W - pw - 24.f, y = (H - ph) * 0.5f;
    roundRect(x - 8, y - 8, pw + 16, ph + 16, 36, 0.02f, 0.02f, 0.03f);
    roundRect(x, y, pw, ph, 30, 0.08f, 0.09f, 0.13f);
    text(x + 20, y + 26, clockStr(), 1, 1, 1);
    text(x + pw - 100, y + 26, "LP-NET 5G", 0.6f, 0.8f, 1.f);
    float top = y + 44;
    static const float COL[4][3] = {{0.55f, 0.3f, 0.9f}, {0.2f, 0.72f, 0.35f}, {0.2f, 0.5f, 0.95f}, {0.95f, 0.6f, 0.15f}};
    if (phone.app < 0) {
        float isz = (pw - 60) / 2;
        for (int i = 0; i < 4; i++) {
            float ix = x + 20 + (i % 2) * (isz + 20), iy = top + 40 + (i / 2) * (isz + 50);
            bool hov = inRect(mouseX(), mouseY(), ix, iy, isz, isz);
            float k = hov ? 1.2f : 1.f;
            roundRect(ix, iy, isz, isz, 24, std::min(1.f, COL[i][0] * k), std::min(1.f, COL[i][1] * k), std::min(1.f, COL[i][2] * k));
            std::string ini(1, PHONE_APPS[i][0]);
            textBig(ix + isz * 0.5f - 14, iy + isz * 0.5f + 18, ini, 1, 1, 1);
            text(ix + (isz - textWidth(PHONE_APPS[i])) * 0.5f, iy + isz + 20, PHONE_APPS[i], 1, 1, 1);
            if (i == 1 && unreadCount() > 0) {
                roundRect(ix + isz - 22, iy - 8, 32, 24, 11, 0.95f, 0.15f, 0.15f);
                text(ix + isz - 11, iy + 9, std::to_string(unreadCount()), 1, 1, 1);
            }
            if (hov && mouseClicked()) {
                phone.app = i; phone.tab = 0; phone.callWho = -1; phone.note.clear();
                au::play(au::SFX_CLICK, 0.7f);
                if (i == 1) for (SMS& m : inbox) m.read = true;
            }
        }
        text(x + 20, y + ph - 22, "J or ESC: close phone", 0.6f, 0.6f, 0.7f);
        return;
    }
    int a = phone.app;
    roundRect(x + 12, top, pw - 24, 34, 10, COL[a][0], COL[a][1], COL[a][2]);
    textMid(x + 24, top + 26, PHONE_APPS[a], 1, 1, 1);
    float cy = top + 52, left = x + 16, wide = pw - 32;
    if (a == 0) {  // ---------------- LP Media
        int st = au::M().station;
        roundRect(left, cy, wide, 92, 12, 0.14f, 0.12f, 0.22f);
        if (st == 0) text(left + 14, cy + 40, "Radio is off", 0.8f, 0.8f, 0.9f);
        else {
            text(left + 14, cy + 26, "NOW PLAYING", 0.6f, 0.7f, 1.f);
            textMid(left + 14, cy + 56, au::STATIONS[st - 1].name, 1, 1, 1);
            text(left + 14, cy + 80, au::STATIONS[st - 1].track, 0.8f, 0.8f, 0.9f);
        }
        const char* names[4] = {"OFF", "LITE FM", "NIGHT DRIVE", "CHILL ROADS"};
        for (int i = 0; i < 4; i++) {
            bool sel = (st == i);
            if (uiBtn(left, cy + 106 + i * 46, wide, 38, names[i], sel ? 0.55f : 0.2f, sel ? 0.3f : 0.2f, sel ? 0.9f : 0.3f)) au::M().station = i;
        }
        float vy = cy + 106 + 4 * 46 + 8;
        text(left, vy + 14, "VOLUME", 1, 1, 1);
        float master = au::M().master;
        if (uiBtn(left + 80, vy - 4, 36, 28, "-", 0.3f, 0.3f, 0.4f)) au::M().master = clampf(master - 0.1f, 0.05f, 1.f);
        if (uiBtn(left + wide - 36, vy - 4, 36, 28, "+", 0.3f, 0.3f, 0.4f)) au::M().master = clampf(master + 0.1f, 0.05f, 1.f);
        rect(left + 124, vy + 4, wide - 170, 12, 0.2f, 0.2f, 0.25f); rect(left + 124, vy + 4, (wide - 170) * master, 12, 0.6f, 0.4f, 1.f);
    } else if (a == 1) {  // ---------------- Messages
        if (inbox.empty()) text(left, cy + 20, "No messages yet.", 0.8f, 0.8f, 0.8f);
        float yy = cy;
        for (int i = (int)inbox.size() - 1; i >= 0; i--) {
            auto lines = wrapText(inbox[i].text, (int)(wide / 8.f) - 3);
            float hh = 34 + lines.size() * 17;
            if (yy + hh > y + ph - 64) break;
            roundRect(left, yy, wide, hh, 10, 0.16f, 0.2f, 0.17f);
            text(left + 10, yy + 20, inbox[i].from, 0.5f, 1.f, 0.6f);
            for (size_t k = 0; k < lines.size(); k++) text(left + 10, yy + 38 + k * 17, lines[k], 1, 1, 1);
            yy += hh + 8;
        }
    } else if (a == 2) {  // ---------------- Calls
        static const char* WHO[3] = {"Marcus", "Jason", "Dante"};
        if (phone.callWho < 0) {
            text(left, cy + 14, "Contacts", 0.8f, 0.9f, 1.f);
            for (int i = 0; i < 3; i++)
                if (uiBtn(left, cy + 30 + i * 56, wide, 46, std::string("Call ") + WHO[i], 0.2f, 0.45f, 0.3f)) {
                    phone.callWho = i; phone.callT = 0; au::play(au::SFX_RING, 0.6f);
                }
        } else {
            textMid(left + 10, cy + 40, WHO[phone.callWho], 1, 1, 1);
            bool connected = phone.callT > 1.6f;
            text(left + 10, cy + 66, connected ? "Connected" : "Calling...", connected ? 0.4f : 0.8f, 1.f, connected ? 0.4f : 0.8f);
            if (connected) {
                std::string reply;
                if (phone.callWho == 0) reply = storyStep < NSTEPS ? std::string("Hint: ") + STEPS[storyStep].obj : "All quiet. Take a job and pay your bills.";
                else if (phone.callWho == 1) reply = jasonUnlocked ? "Press Q and I will cover you." : "Where are you? I am at the supermarket!";
                else reply = "Watch the cops, John. Stay off the main roads.";
                auto lines = wrapText(reply, (int)(wide / 8.f) - 2);
                for (size_t k = 0; k < lines.size(); k++) text(left + 10, cy + 110 + k * 18, lines[k], 1, 1, 1);
            }
            if (uiBtn(left, y + ph - 108, wide, 40, "HANG UP", 0.8f, 0.15f, 0.15f)) phone.callWho = -1;
        }
    } else {  // ---------------- G Files
        const char* tabs[4] = {"MISSION", "STATS", "SAVE", "HELP"};
        float tw = wide / 4.f;
        for (int i = 0; i < 4; i++)
            if (uiBtn(left + i * tw, cy, tw - 4, 30, tabs[i], phone.tab == i ? 0.85f : 0.3f, phone.tab == i ? 0.5f : 0.3f, 0.15f)) { phone.tab = i; phone.note.clear(); }
        float yy = cy + 50;
        if (phone.tab == 0) {
            text(left, yy, "CURRENT OBJECTIVE", 1.f, 0.8f, 0.3f);
            auto lines = wrapText(storyStep < NSTEPS ? STEPS[storyStep].obj : "Chapter 1 complete. Free roam!", (int)(wide / 8.f) - 1);
            for (size_t k = 0; k < lines.size(); k++) text(left, yy + 22 + k * 18, lines[k], 1, 1, 1);
            yy += 40 + lines.size() * 18;
            text(left, yy, "Completed: " + std::to_string(storyStep) + " / " + std::to_string(NSTEPS), 0.6f, 1.f, 0.6f);
            for (int i = 0; i < storyStep && i < NSTEPS; i++) {
                auto l2 = wrapText(std::string("- ") + STEPS[i].obj, (int)(wide / 8.f) - 1);
                for (size_t k = 0; k < l2.size() && yy < y + ph - 90; k++) { yy += 18; text(left, yy + 4, l2[k], 0.6f, 0.7f, 0.6f); }
            }
        } else if (phone.tab == 1) {
            char b[96];
            snprintf(b, sizeof(b), "Character : %s", chars[cur].name); text(left, yy, b, 1, 1, 1);
            snprintf(b, sizeof(b), "Cash      : $%d", g.money); text(left, yy + 24, b, 0.5f, 1.f, 0.5f);
            snprintf(b, sizeof(b), "Health    : %d", (int)g.health); text(left, yy + 48, b, 1, 1, 1);
            snprintf(b, sizeof(b), "Wanted    : %d star(s)", stars()); text(left, yy + 72, b, 1, 1, 1);
            snprintf(b, sizeof(b), "Bills due : $%d", (int)g.billsDue); text(left, yy + 96, b, 1, 0.7f, 0.5f);
            snprintf(b, sizeof(b), "Play time : %d min", (int)(g.uptime / 60.f)); text(left, yy + 120, b, 1, 1, 1);
            snprintf(b, sizeof(b), "Time      : %s", clockStr().c_str()); text(left, yy + 144, b, 1, 1, 1);
        } else if (phone.tab == 2) {
            if (uiBtn(left, yy, wide, 44, "SAVE GAME", 0.2f, 0.5f, 0.3f)) phone.note = saveGame() ? "Saved to sample.sav" : "Save failed";
            if (uiBtn(left, yy + 56, wide, 44, "LOAD GAME", 0.2f, 0.35f, 0.6f)) phone.note = loadGame() ? "Game loaded" : "No save file found";
            if (!phone.note.empty()) text(left, yy + 128, phone.note, 1, 1, 0.6f);
        } else {
            const char* help[] = {"WASD move   SHIFT sprint", "MOUSE look   RIGHT-CLICK aim", "LEFT-CLICK shoot / punch", "R reload   U weapon slots", "F enter or exit car", "I engine on/off   H horn", "E use / talk / shop", "Q switch John/Jason", "J phone   M map", "ESC menu   F2 quality"};
            for (int i = 0; i < 10; i++) text(left, yy + i * 22, help[i], 1, 1, 1);
        }
    }
    if (phone.callWho < 0 || a != 2)
        if (uiBtn(x + 20, y + ph - 52, pw - 40, 36, "< HOME", 0.25f, 0.25f, 0.35f)) { phone.app = -1; phone.callWho = -1; }
}

static void drawDialog(float W, float H) {
    if (!dlg.active || dlg.idx >= dlg.lines.size()) return;
    const DLine& l = dlg.lines[dlg.idx];
    float bw = std::min(W - 80.f, 860.f), bh = 150, bx = (W - bw) / 2, by = H - bh - 40;
    roundRect(bx, by, bw, bh, 16, 0.04f, 0.05f, 0.08f, 0.92f);
    bool john = std::string(l.who) == "John", jason = std::string(l.who) == "Jason";
    float r = john ? 0.4f : jason ? 1.f : 1.f, gg = john ? 0.7f : jason ? 0.4f : 0.85f, b = john ? 1.f : jason ? 0.4f : 0.3f;
    textMid(bx + 24, by + 38, l.who, r, gg, b);
    auto lines = wrapText(l.text, (int)((bw - 60) / 9.f));
    for (size_t k = 0; k < lines.size(); k++) text(bx + 24, by + 74 + k * 22, lines[k], 1, 1, 1);
    text(bx + bw - 200, by + bh - 14, "[E] / click: continue", 0.7f, 0.7f, 0.8f);
}

// ======================================================== new UI layer ======
static float easeOut(float t) { t = clampf(t, 0.f, 1.f); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }
static float smoothS(float a, float b, float t) { float x = clampf((t - a) / (b - a), 0.f, 1.f); return x * x * (3.f - 2.f * x); }
static float fracf(float v) { return v - floorf(v); }
static void glowDisc(float cx, float cy, float R, float r, float gg, float b, float a) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glBegin(GL_TRIANGLE_FAN);
    glColor4f(r, gg, b, a); glVertex2f(cx, cy);
    glColor4f(r, gg, b, 0.f);
    for (int i = 0; i <= 28; i++) glVertex2f(cx + cosf(i * PI / 14.f) * R, cy + sinf(i * PI / 14.f) * R);
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
static void starShape(float cx, float cy, float R, float rot, float r, float gg, float b, float a) {
    glColor4f(r, gg, b, a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    for (int i = 0; i <= 10; i++) { float ang = rot + i * PI / 5.f - PI / 2.f, rad = (i % 2 == 0) ? R : R * 0.42f; glVertex2f(cx + cosf(ang) * rad, cy + sinf(ang) * rad); }
    glEnd();
}

static void drawIntro(float W, float H) {
    float t = introT, cx = W * 0.5f, cy = H * 0.5f, isc = H / 720.f;
    rect(0, 0, W, H, 0, 0, 0, 1);
    if (t < 4.8f) {   // ---- scene 1: engine credit with a rising light, like a console start-up
        float fadeIn = smoothS(0.2f, 1.0f, t), fadeOut = 1.f - smoothS(4.1f, 4.8f, t), a = fadeIn * fadeOut, li = smoothS(0.7f, 2.0f, t) * fadeOut;
        if (t > 0.8f) { float bu = easeOut((t - 0.8f) / 1.6f); glowDisc(cx, cy + 10.f, 60.f + 520.f * bu, 0.45f, 0.65f, 1.f, 0.5f * (1.f - bu * 0.75f) * fadeOut); }
        glowDisc(cx, cy + 20.f, 300.f, 0.3f, 0.55f, 1.f, 0.22f * li);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        for (int k = 0; k < 7; k++) {   // ribbons of light
            glBegin(GL_TRIANGLE_STRIP);
            for (int i = 0; i <= 60; i++) {
                float u = i / 60.f, x = cx + (u - 0.5f) * W * 0.9f, env = sinf(u * PI);
                float yy = cy + sinf(u * 7.f + t * 1.6f + k * 0.9f) * (18.f + k * 9.f) * env - li * (k - 3) * 14.f, aw = 0.3f * li * env, th = 2.5f + (float)(k % 3);
                glColor4f(0.35f, 0.6f, 1.f, aw); glVertex2f(x, yy - th);
                glColor4f(0.65f, 0.85f, 1.f, aw); glVertex2f(x, yy + th);
            }
            glEnd();
        }
        for (int k = 0; k < 70; k++) {  // particles drifting up
            float sd = k * 12.9898f, px = cx + (fracf(sinf(sd) * 43758.5f) - 0.5f) * W * 0.6f, life = fracf(t * 0.3f + fracf(sinf(sd * 1.7f) * 999.f));
            float py = cy + 70.f - life * H * 0.55f, s = 1.5f + 3.f * fracf(sinf(sd * 3.1f) * 555.f);
            rect(px, py, s, s, 0.6f, 0.8f, 1.f, 0.65f * li * (1.f - life));
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        std::string l1 = "Powered By", l2 = "M.hosein's HandMade created engine", l3 = "LITEENGINE";
        drawText(cx - l1.size() * 8.4f * isc * 1.3f * 0.5f, cy - 80 * isc, l1, 8.4f * isc * 1.3f, 0.75f, 0.82f, 1.f, a * 0.9f);
        drawText(cx - l2.size() * 14.f * isc * 1.15f * 0.5f, cy - 32 * isc, l2, 14.f * isc * 1.15f, 1, 1, 1, a);
        drawText(cx - l3.size() * 29.f * isc * 1.5f * 0.5f, cy + 58 * isc, l3, 29.f * isc * 1.5f, 0.85f, 0.93f, 1.f, a);
    } else {          // ---- scene 2: the m.ho* square becomes a star, six stars come out
        float tb = t - 4.9f;
        float appear = smoothS(0.f, 0.8f, tb), mv = easeOut((tb - 1.3f) / 1.5f);
        float sx = cx + (W * 0.8f - cx) * mv, sy = cy + (H * 0.18f - cy) * mv;
        float size = 260.f * isc * (1.f - 0.78f * mv) * (0.7f + 0.3f * appear);
        float sqA = appear * (1.f - smoothS(2.2f, 2.8f, tb)), starA = smoothS(2.0f, 2.8f, tb) * (1.f - smoothS(4.2f, 5.0f, tb));
        if (sqA > 0.01f) {
            roundRect(sx - size * 0.5f, sy - size * 0.5f, size, size, size * (0.12f + 0.38f * mv), 1.0f, 0.62f, 0.06f, sqA);
            float ta = sqA * (1.f - smoothS(1.3f, 1.9f, tb));
            if (ta > 0.01f) {
                drawText(sx - size * 0.5f + size * 0.09f, sy + size * 0.07f, "m.ho", 29.f * isc * (size / (260.f * isc)), 0.02f, 0.02f, 0.02f, ta);
                starShape(sx + size * 0.34f, sy - size * 0.02f, size * 0.12f, 0.f, 0.02f, 0.02f, 0.02f, ta);
            }
        }
        if (starA > 0.01f) {
            float pulse = 1.f + 0.12f * sinf((tb - 2.8f) * 9.f) * smoothS(2.8f, 3.2f, tb);
            float R = (10.f + 60.f * smoothS(2.0f, 3.0f, tb)) * pulse;
            glowDisc(sx, sy, R * 2.4f, 1.f, 0.7f, 0.15f, 0.45f * starA);
            starShape(sx, sy, R, 0.f, 1.f, 0.66f, 0.08f, starA);
        }
        for (int k = 0; k < 6; k++) {   // six stars fly out of the big star and settle in a ring
            float p = easeOut((tb - 3.4f - k * 0.12f) / 1.3f);
            if (p <= 0.f) continue;
            float ang = k * PI / 3.f - PI / 2.f + (tb > 5.2f ? (tb - 5.2f) * 0.35f : 0.f);
            float tx = cx + cosf(ang) * 130.f, ty = cy + sinf(ang) * 130.f;
            float x = sx + (tx - sx) * p, y = sy + (ty - sy) * p, R = 14.f + 24.f * p, rot = (1.f - p) * 6.f + (tb > 5.2f ? (tb - 5.2f) * 0.5f : 0.f);
            glowDisc(x, y, R * 2.4f, 1.f, 0.7f, 0.2f, 0.4f * p);
            starShape(x, y, R, rot, 1.f, 0.72f, 0.12f, 1.f);
        }
        float endFade = smoothS(6.0f, 6.7f, tb);
        if (endFade > 0.f) rect(0, 0, W, H, 0, 0, 0, endFade);
    }
    text(W - 190, H - 16, "Press any key to skip", 0.5f, 0.5f, 0.6f, 0.8f);
}

// ------------------------------------------------------------ widgets -------
static bool uiToggle(float x, float y, float w, const std::string& label, bool& v) {
    text(x, y + 18, label, 1, 1, 1);
    float bx = x + w - 84;
    bool hov = inRect(mouseX(), mouseY(), bx, y, 84, 28);
    roundRect(bx, y, 84, 28, 14, v ? 0.15f : 0.25f, v ? 0.55f : 0.25f, v ? 0.95f : 0.3f, hov ? 1.f : 0.9f);
    roundRect(v ? bx + 54 : bx + 4, y + 3, 26, 22, 11, 1, 1, 1, 1);
    text(v ? bx + 10 : bx + 36, y + 19, v ? "ON" : "OFF", 1, 1, 1);
    if (hov && mouseClicked()) { v = !v; au::play(au::SFX_CLICK, 0.7f); return true; }
    return false;
}
static bool uiSlider(float x, float y, float w, const std::string& label, float& v, float lo, float hi) {
    text(x, y + 18, label, 1, 1, 1);
    float tx = x + w * 0.45f, tw = w * 0.55f - 60.f;
    rect(tx, y + 10, tw, 8, 0.25f, 0.27f, 0.33f, 1.f);
    float k = clampf((v - lo) / (hi - lo), 0.f, 1.f);
    rect(tx, y + 10, tw * k, 8, 0.2f, 0.5f, 0.95f, 1.f);
    roundRect(tx + tw * k - 8, y + 3, 16, 22, 8, 1, 1, 1, 1);
    char b[32]; snprintf(b, sizeof(b), "%.2f", v);
    text(tx + tw + 12, y + 19, b, 0.8f, 0.9f, 1.f);
    bool changed = false;
    if (mouseHeld() && inRect(mouseX(), mouseY(), tx - 10, y - 4, tw + 20, 36)) { v = lo + clampf((mouseX() - tx) / tw, 0.f, 1.f) * (hi - lo); changed = true; }
    return changed;
}
static bool uiChoice(float x, float y, float w, const std::string& label, int& v, const char* const* names, int n) {
    text(x, y + 18, label, 1, 1, 1);
    float cw = (w * 0.62f) / n, cx0 = x + w - cw * n;
    bool ch = false;
    for (int i = 0; i < n; i++) {
        bool hov = inRect(mouseX(), mouseY(), cx0 + i * cw, y, cw - 4, 28), sel = (v == i);
        roundRect(cx0 + i * cw, y, cw - 4, 28, 8, sel ? 0.15f : 0.22f, sel ? 0.5f : 0.24f, sel ? 0.95f : 0.3f, hov ? 1.f : 0.92f);
        text(cx0 + i * cw + (cw - 4 - textWidth(names[i])) * 0.5f, y + 19, names[i], 1, 1, 1);
        if (hov && mouseClicked()) { v = i; ch = true; au::play(au::SFX_CLICK, 0.7f); }
    }
    return ch;
}

static void drawSettings(float W, float H) {
    rect(0, 0, W, H, 0, 0, 0.02f, 0.72f);
    float pw = 780, ph = 590, px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    roundRect(px, py, pw, ph, 18, 0.07f, 0.08f, 0.12f, 0.97f);
    textBig(px + 30, py + 62, "SETTINGS", 1, 1, 1);
    static const char* TABS[4] = {"GRAPHICS", "MUSIC", "SOUND", "DISPLAY"};
    for (int i = 0; i < 4; i++) {
        float tx = px + 30 + i * 180;
        bool sel = settingsTab == i, hov = inRect(mouseX(), mouseY(), tx, py + 84, 170, 38);
        roundRect(tx, py + 84, 170, 38, 10, sel ? 0.1f : 0.16f, sel ? 0.45f : 0.18f, sel ? 1.0f : 0.25f, hov ? 1.f : 0.92f);
        textMid(tx + (170 - textWidthMid(TABS[i])) * 0.5f, py + 110, TABS[i], 1, 1, 1);
        if (hov && mouseClicked()) { settingsTab = i; au::play(au::SFX_CLICK, 0.7f); }
    }
    Settings& c = cfg();
    float x = px + 40, w = pw - 80, y = py + 150, step = 46;
    bool chg = false;
    if (settingsTab == 0) {
        bool hi = c.quality == 1;
        if (!rtAvailable) text(x, y + 18, "Graphics: BASIC only (this PC cannot run the HD renderer)", 1.f, 0.6f, 0.4f);
        else if (uiToggle(x, y, w, "HD graphics (shaders)", hi)) { c.quality = hi ? 1 : 0; chg = true; }
        y += step;
        chg |= uiToggle(x, y, w, "Shadows", c.shadows); y += step;
        { static const char* AA[3] = {"OFF", "2x", "4x"}; int sel = c.msaa == 0 ? 0 : (c.msaa == 2 ? 1 : 2); if (uiChoice(x, y, w, "Anti-aliasing", sel, AA, 3)) { c.msaa = sel == 0 ? 0 : (sel == 1 ? 2 : 4); chg = true; } y += step; }
        chg |= uiToggle(x, y, w, "Bloom glow", c.bloom); y += step;
        chg |= uiToggle(x, y, w, "VSync", c.vsync); y += step;
        chg |= uiSlider(x, y, w, "View distance", c.viewDist, 0.5f, 1.5f); y += step;
        chg |= uiSlider(x, y, w, "Brightness", c.brightness, 0.7f, 1.4f); y += step;
        text(x, y + 20, "Tip: press F2 in game to switch HD / BASIC quickly.", 0.6f, 0.7f, 0.85f);
    } else if (settingsTab == 1) {
        chg |= uiSlider(x, y, w, "Music volume", c.music, 0.f, 1.f); y += step;
        static const char* ST[4] = {"OFF", "LITE FM", "NIGHT DRIVE", "CHILL"};
        int st = c.station; if (uiChoice(x, y, w, "Radio station", st, ST, 4)) { c.station = st; chg = true; } y += step;
        text(x, y + 20, "Now playing:", 0.7f, 0.8f, 1.f);
        text(x + 130, y + 20, c.station == 0 ? "Radio off" : au::STATIONS[c.station - 1].track, 1, 1, 1);
    } else if (settingsTab == 2) {
        chg |= uiSlider(x, y, w, "Master volume", c.master, 0.f, 1.f); y += step;
        chg |= uiSlider(x, y, w, "Effects volume", c.sfx, 0.f, 1.f); y += step;
        chg |= uiSlider(x, y, w, "Engine / vehicle volume", c.engine, 0.f, 1.f); y += step;
        if (uiBtn(x, y, 200, 38, "TEST SOUNDS", 0.2f, 0.45f, 0.3f)) { au::play(au::SFX_HORN, 0.8f); au::play(au::SFX_RIFLE, 0.6f); au::playStart(0.8f); }
        text(x, y + 66, "Your own engine sounds: replace the files in the 'cars sound' folder.", 0.6f, 0.7f, 0.85f);
    } else {
        chg |= uiToggle(x, y, w, "Fullscreen (F11)", c.fullscreen); y += step;
        chg |= uiSlider(x, y, w, "Field of view", c.fov, 50.f, 90.f); y += step;
        chg |= uiSlider(x, y, w, "Mouse sensitivity", c.sens, 0.1f, 1.0f); y += step;
        chg |= uiToggle(x, y, w, "Show FPS", c.showFps); y += step;
        if (uiBtn(x, y + 10, 240, 38, "RESET TO DEFAULTS", 0.5f, 0.2f, 0.2f)) { std::string nm = c.name; c = Settings(); strncpy(c.name, nm.c_str(), 19); chg = true; }
    }
    if (chg) applySettings();
    if (uiBtn(px + pw - 190, py + ph - 62, 150, 40, "BACK", 0.2f, 0.45f, 0.9f)) { settingsOpen = false; saveSettings(); }
}

static void drawNameBox(float W, float H) {
    rect(0, 0, W, H, 0, 0, 0.02f, 0.7f);
    float pw = 520, ph = 250, px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    roundRect(px, py, pw, ph, 18, 0.07f, 0.08f, 0.12f, 0.98f);
    textMid(px + 30, py + 50, "MULTIPLAYER", 1, 1, 1);
    text(px + 30, py + 88, "Enter your player name (shown above your character):", 0.75f, 0.85f, 1.f);
    roundRect(px + 30, py + 104, pw - 60, 46, 10, 0.03f, 0.04f, 0.07f, 1.f);
    std::string nm = cfg().name;
    for (char ch : plat().typed) if (((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' || ch == ' ') && nm.size() < 14) nm.push_back(ch);
    if (tapped(VK_BACK) && !nm.empty()) nm.pop_back();
    strncpy(cfg().name, nm.c_str(), 19);
    bool blink = fmodf(menuTime, 1.f) < 0.5f;
    textMid(px + 44, py + 138, nm + (blink ? "_" : ""), 1, 1, 1);
    bool ok = !nm.empty();
    if (uiBtn(px + 30, py + 182, 200, 42, "CONTINUE", ok ? 0.15f : 0.2f, ok ? 0.55f : 0.2f, ok ? 0.95f : 0.25f) || (tapped(VK_RETURN) && ok)) { if (ok) { nameBox = false; scene = SC_MP; menuMsg.clear(); saveSettings(); } }
    if (uiBtn(px + pw - 230, py + 182, 200, 42, "CANCEL", 0.4f, 0.2f, 0.2f)) nameBox = false;
}

static void drawMenu(float W, float H) {
    rect(0, 0, W, H, 0.0f, 0.0f, 0.04f, 0.42f);
    const std::string title = "SAMPLE";
    float tx = W * 0.5f - textWidthBig(title) * 0.5f;
    textBig(tx + 3, H * 0.19f + 3, title, 0.0f, 0.0f, 0.1f);
    textBig(tx, H * 0.19f, title, 1.f, 1.f, 1.f);
    std::string sub = "built on LiteEngine  -  v0.4";
    text(W * 0.5f - textWidth(sub) * 0.5f, H * 0.19f + 28, sub, 0.7f, 0.8f, 1.f);
    bool blocked = settingsOpen || nameBox;
    if (scene == SC_MENU) {
        float by = H * 0.38f;
        if (menuButton(0, W * 0.5f, by, "SINGLE PLAYER") && !blocked) { resetGame(); scene = SC_GAME; }
        if (menuButton(1, W * 0.5f, by + 84, "MULTIPLAYER") && !blocked) { nameBox = true; }
        if (menuButton(6, W * 0.5f, by + 168, "SETTINGS") && !blocked) { settingsOpen = true; settingsTab = 0; }
        if (menuButton(2, W * 0.5f, by + 252, "QUIT") && !blocked) quit();
        text(W * 0.5f - 150, H - 40, "In game: J phone   M map   U weapons   Q switch character", 0.8f, 0.8f, 0.8f);
        std::string gq = rt::ok() ? std::string("Graphics: HD  (") + std::to_string(rt::S().samples) + "x antialiasing, shadows, bloom)" : "Graphics: BASIC" + std::string(rtAvailable ? "" : "  (see sample_gl_log.txt)");
        text(16, H - 12, gq, rt::ok() ? 0.5f : 1.f, rt::ok() ? 1.f : 0.6f, rt::ok() ? 0.5f : 0.4f);
    } else {
        std::string lab = "Host IP (for JOIN):";
        text(W * 0.5f - 190, H * 0.33f, lab, 0.8f, 0.9f, 1.f);
        roundRect(W * 0.5f - 190, H * 0.33f + 8, 380, 42, 10, 0.05f, 0.06f, 0.09f, 0.95f);
        bool blink = fmodf(menuTime, 1.f) < 0.5f;
        textMid(W * 0.5f - 178, H * 0.33f + 38, ipBuf + (blink ? "_" : ""), 1, 1, 1);
        if (!blocked) {
            for (char c : plat().typed) if ((c >= '0' && c <= '9') || c == '.') { if (ipBuf.size() < 15) ipBuf.push_back(c); }
            if (tapped(VK_BACK) && !ipBuf.empty()) ipBuf.pop_back();
        }
        text(W * 0.5f - 190, H * 0.33f - 20, std::string("Playing as: ") + cfg().name, 0.6f, 1.f, 0.6f);
        if (menuButton(3, W * 0.5f, H * 0.33f + 118, "HOST GAME") && !blocked) { if (net::open(true, "")) { resetGame(); scene = SC_GAME; } else menuMsg = net::N().status; }
        if (menuButton(4, W * 0.5f, H * 0.33f + 202, "JOIN GAME") && !blocked) { if (net::open(false, ipBuf)) { resetGame(); scene = SC_GAME; } else menuMsg = net::N().status; }
        if (menuButton(5, W * 0.5f, H * 0.33f + 286, "BACK") && !blocked) { scene = SC_MENU; menuMsg.clear(); }
        if (!menuMsg.empty()) text(W * 0.5f - textWidth(menuMsg) * 0.5f, H - 50, menuMsg, 1.f, 0.5f, 0.4f);
        std::string hint = "Both players run their own city and see each other. Host: share your IP.";
        text(W * 0.5f - textWidth(hint) * 0.5f, H - 24, hint, 0.7f, 0.7f, 0.7f);
    }
    if (nameBox) drawNameBox(W, H);
    if (settingsOpen) drawSettings(W, H);
}

static void drawPause(float W, float H) {
    rect(0, 0, W, H, 0, 0, 0.03f, 0.6f);
    bool blocked = settingsOpen;
    if (pauseMenu == 1) {
        std::string t = "PAUSED";
        textBig(W * 0.5f - textWidthBig(t) * 0.5f, H * 0.26f, t, 1, 1, 1);
        float by = H * 0.4f;
        if (menuButton(0, W * 0.5f, by, "BACK TO GAME") && !blocked) pauseMenu = 0;
        if (menuButton(6, W * 0.5f, by + 84, "SETTINGS") && !blocked) { settingsOpen = true; settingsTab = 0; }
        if (menuButton(2, W * 0.5f, by + 168, "EXIT") && !blocked) pauseMenu = 2;
    } else if (pauseMenu == 2) {
        std::string t = "EXIT";
        textBig(W * 0.5f - textWidthBig(t) * 0.5f, H * 0.26f, t, 1, 1, 1);
        float by = H * 0.4f;
        if (menuButton(0, W * 0.5f, by, "BACK") && !blocked) pauseMenu = 1;
        if (menuButton(1, W * 0.5f, by + 84, "EXIT TO MAIN MENU") && !blocked) { net::stop(); scene = SC_MENU; pauseMenu = 0; settingsOpen = false; mapOpen = false; phone.open = false; shopUI = 0; menuTime = 0.f; }
        if (menuButton(2, W * 0.5f, by + 168, "EXIT TO THE DESKTOP") && !blocked) quit();
    }
    if (settingsOpen) drawSettings(W, H);
}

// ------------------------------------------------------------ map drawing ---
static const float DCOL[D_COUNT][3] = {{0.36f, 0.43f, 0.34f}, {0.5f, 0.51f, 0.56f}, {0.82f, 0.76f, 0.54f}, {0.5f, 0.46f, 0.4f}, {0.42f, 0.43f, 0.46f}, {0.24f, 0.52f, 0.26f}};

// world-space map shapes; the caller sets a matrix that maps (x, z) to the screen
static void mapContent() {
    rect(-5000, -5000, 10000, 10000, 0.1f, 0.2f, 0.32f);                                  // ocean
    rect(-HALF - 7.f, -HALF - 7.f, 2.f * HALF + 14.f + 300.f, 2.f * HALF + 14.f + 300.f, 0.2f, 0.28f, 0.19f);  // land
    rect(-HALF - 41.f, -HALF - 41.f, 34.f, 2.f * HALF + 300.f, 0.8f, 0.74f, 0.52f);      // west beach
    rect(-HALF - 7.f, -HALF - 41.f, 2.f * HALF + 300.f, 34.f, 0.8f, 0.74f, 0.52f);       // south beach
    rect(-HALF - 7.f, -HALF - 7.f, 2.f * HALF + 14.f, 2.f * HALF + 14.f, 0.17f, 0.18f, 0.2f);   // road network base
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) {
            const float* c = DCOL[districtGrid[i][j]];
            rect(blockC(i) - 24, blockC(j) - 24, 48, 48, c[0], c[1], c[2]);
        }
    {  // runway + pond
        float rx0 = blockC(9) - 28.f, rx1 = blockC(11) + 28.f, rz = blockC(9);
        rect(rx0, rz - 14.f, rx1 - rx0, 28.f, 0.28f, 0.28f, 0.3f);
        rect(rx0, rz - 0.8f, rx1 - rx0, 1.6f, 0.9f, 0.9f, 0.9f);
    }
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) if (districtGrid[i][j] == D_PARK) rect(blockC(i) - 12, blockC(j) - 7, 24, 14, 0.2f, 0.4f, 0.6f);
    for (const Spot& s : spots) rect(s.x - 17.f, s.z - 17.f + (s.type == S_GYM ? 34.f : 0.f), 34, 17, s.r, s.g, s.b);
}
static void gunIcon(int model, float x, float y, float w, float h, float r, float gg, float b, float a) {
    auto R = [&](float ax, float ay, float aw, float ah) { rect(x + ax * w, y + ay * h, aw * w, ah * h, r, gg, b, a); };
    switch (model % 9) {
    case 0: R(.12f, .28f, .68f, .20f); R(.12f, .48f, .22f, .38f); R(.34f, .48f, .14f, .1f); break;
    case 1: R(.1f, .26f, .7f, .22f); R(.12f, .48f, .24f, .42f); R(.36f, .48f, .12f, .08f); break;
    case 2: R(.28f, .30f, .22f, .28f); R(.5f, .32f, .4f, .1f); R(.14f, .5f, .22f, .38f); R(.12f, .3f, .2f, .14f); break;
    case 3: R(.08f, .25f, .82f, .26f); R(.12f, .5f, .26f, .4f); break;
    case 4: R(.1f, .3f, .6f, .22f); R(.4f, .5f, .12f, .4f); R(.16f, .5f, .16f, .3f); R(.7f, .34f, .2f, .07f); break;
    case 5: R(.04f, .38f, .2f, .16f); R(.22f, .3f, .34f, .18f); R(.56f, .33f, .4f, .09f); R(.36f, .46f, .1f, .36f); R(.24f, .46f, .08f, .24f); break;
    case 6: R(.02f, .4f, .22f, .14f); R(.22f, .34f, .2f, .16f); R(.4f, .35f, .55f, .07f); R(.4f, .43f, .4f, .06f); R(.52f, .45f, .16f, .08f); break;
    case 7: R(.04f, .38f, .18f, .14f); R(.2f, .32f, .3f, .2f); R(.5f, .35f, .45f, .08f); R(.3f, .5f, .1f, .3f); break;
    default: R(.02f, .38f, .24f, .14f); R(.24f, .33f, .2f, .14f); R(.42f, .36f, .55f, .05f); R(.3f, .2f, .22f, .1f); break;
    }
}

static void radarBlip(float wx, float wz, float px, float r, float gg, float b, float a) {  // constant pixel size under the current matrix
    float s = px;
    rect(wx - s, wz - s, 2 * s, 2 * s, r, gg, b, a);
}

static void drawRadar(float W, float H) {
    float R = 98.f, cx = 28.f + R, cy = H - 88.f - R;
    float sc = 1.35f;   // pixels per metre
    // circular clip through the stencil buffer
    glClear(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 1); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBegin(GL_TRIANGLE_FAN); glColor4f(1, 1, 1, 1); glVertex2f(cx, cy); for (int i = 0; i <= 40; i++) glVertex2f(cx + cosf(i * PI / 20.f) * R, cy + sinf(i * PI / 20.f) * R); glEnd();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilFunc(GL_EQUAL, 1, 1); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    float yaw = camYaw, fx = sinf(yaw), fz = cosf(yaw), rx = -cosf(yaw), rz = sinf(yaw);
    glPushMatrix();
    glTranslatef(cx, cy, 0);
    float m[16] = {rx * sc, -fx * sc, 0, 0, rz * sc, -fz * sc, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    glMultMatrixf(m);
    glTranslatef(-g.x, -g.z, 0);
    mapContent();
    float px = 1.f / sc;
    for (int i = 0; i < MAXCARS; i++)
        if (cars[i].used && !cars[i].dead && cars[i].kind == 1) { bool bl = sinf(g.uptime * 10.f) > 0; radarBlip(cars[i].x, cars[i].z, 4.f * px, bl ? 1.f : 0.2f, 0.2f, bl ? 0.2f : 1.f, 1.f); }
    if (net::N().active && net::N().remote.seen) radarBlip(net::N().remote.x, net::N().remote.z, 4.5f * px, 0.3f, 1.f, 0.3f, 1.f);
    if (chars[1 - cur].driving < 0 && chars[1 - cur].interior < 0 && (jasonUnlocked || cur == 1)) radarBlip(chars[1 - cur].x, chars[1 - cur].z, 4.f * px, 0.4f, 0.7f, 1.f, 1.f);
    auto edge = [&](float wx, float wz, float r2, float g2, float b2) {
        float dx = wx - g.x, dz = wz - g.z, u = dx * rx + dz * rz, v = dx * fx + dz * fz;
        float d = sqrtf(u * u + v * v) * sc, lim = R - 9.f;
        if (d > lim) { u *= lim / d; v *= lim / d; } else { u *= sc; v *= sc; }
        glPopMatrix(); glPushMatrix();
        float pulse = 0.55f + 0.45f * sinf(g.uptime * 5.f);
        rect(cx + u - 6, cy - v - 6, 12, 12, 0, 0, 0, 0.8f);
        rect(cx + u - 4.5f, cy - v - 4.5f, 9, 9, r2, g2, b2, pulse);
    };
    glPopMatrix();
    glPushMatrix();
    float tx, tz;
    if (g.interior < 0) {
        if (storyTarget(tx, tz)) edge(tx, tz, 1.f, 0.9f, 0.1f);
        if (g.job.active) edge(g.job.x, g.job.z, 0.2f, 1.f, 1.f);
        if (wpOn) edge(wpx, wpz, 1.f, 0.25f, 0.9f);
    }
    glPopMatrix();
    glDisable(GL_STENCIL_TEST);
    // ring + player arrow + north marker
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= 40; i++) { float a = i * PI / 20.f; glColor4f(0.04f, 0.05f, 0.08f, 1.f); glVertex2f(cx + cosf(a) * (R + 5), cy + sinf(a) * (R + 5)); glColor4f(0.85f, 0.88f, 0.95f, 1.f); glVertex2f(cx + cosf(a) * R, cy + sinf(a) * R); }
    glEnd();
    glColor3f(1.f, 0.95f, 0.1f);
    glBegin(GL_TRIANGLES); glVertex2f(cx, cy - 10); glVertex2f(cx - 6.5f, cy + 7); glVertex2f(cx + 6.5f, cy + 7); glEnd();
    float nx = cx + rz * (R - 11.f), ny = cy - fz * (R - 11.f);
    rect(nx - 8, ny - 8, 16, 16, 0, 0, 0, 0.7f);
    text(nx - 4, ny + 4, "N", 1, 1, 1);
    // bars under the radar: health, armor, food (+ stamina line)
    float bx = 28.f, bw = 2.f * R, by = cy + R + 14.f;
    auto bar = [&](float y, float v, const char* lab, float r, float gg, float b) {
        rect(bx - 2, y - 2, bw + 4, 16, 0, 0, 0, 0.75f);
        rect(bx, y, bw, 12, 0.22f, 0.22f, 0.25f, 1.f);
        rect(bx, y, bw * clampf(v, 0.f, 1.f), 12, r, gg, b, 1.f);
        text(bx + 6, y + 10, lab, 1, 1, 1, 0.95f);
    };
    float maxHp = 100.f + g.strength * 0.25f;
    float hp = g.health / maxHp;
    bar(by, hp, "HEALTH", hp > 0.35f ? 0.2f : 0.9f, hp > 0.35f ? 0.75f : 0.15f, hp > 0.35f ? 0.3f : 0.15f);
    bar(by + 18, g.armor / 100.f, "ARMOR", 0.25f, 0.5f, 0.95f);
    bar(by + 36, g.hunger / 100.f, "FOOD", 0.95f, 0.6f, 0.15f);
    rect(bx, by + 54, bw, 3, 0.2f, 0.2f, 0.22f, 1.f);
    rect(bx, by + 54, bw * clampf(g.stamina / (100.f + g.fitness * 0.3f), 0.f, 1.f), 3, 0.95f, 0.9f, 0.3f, 1.f);
}

static void drawBigMap(float W, float H) {
    rect(0, 0, W, H, 0.02f, 0.03f, 0.05f, 0.92f);
    float S = std::min(W - 360.f, H - 80.f), mx = W - S - 36.f, my = (H - S) * 0.5f;
    float ext = HALF + 120.f, sc = (S / (2.f * ext)) * mapZoom;
    // pan / zoom / click for waypoint
    static bool dragging = false, moved = false; static float sx0 = 0, sy0 = 0;
    bool inside = inRect(mouseX(), mouseY(), mx, my, S, S);
    if (inside && wheelDelta() != 0) mapZoom = clampf(mapZoom * powf(1.18f, (float)wheelDelta()), 0.6f, 8.f);
    if (mouseClicked() && inside) { dragging = true; moved = false; sx0 = mouseX(); sy0 = mouseY(); }
    if (dragging && mouseHeld()) {
        float dx = mouseX() - sx0, dy = mouseY() - sy0;
        if (fabsf(dx) + fabsf(dy) > 4.f) moved = true;
        if (moved) { mapCx -= dx / sc; mapCz += dy / sc; sx0 = mouseX(); sy0 = mouseY(); }
    }
    if (dragging && !mouseHeld()) {
        if (!moved && inside) { wpx = mapCx + (mouseX() - (mx + S * 0.5f)) / sc; wpz = mapCz - (mouseY() - (my + S * 0.5f)) / sc; wpOn = true; toast("Waypoint set"); au::play(au::SFX_CLICK, 0.8f); }
        dragging = false;
    }
    rect(mx - 4, my - 4, S + 8, S + 8, 0.3f, 0.36f, 0.48f);
    scissor(mx, my, S, S);
    glPushMatrix();
    glTranslatef(mx + S * 0.5f, my + S * 0.5f, 0);
    glScalef(sc, -sc, 1.f);
    glTranslatef(-mapCx, -mapCz, 0);
    mapContent();
    float px = 1.f / sc;
    glPopMatrix();
    auto toS = [&](float wx, float wz, float& sx, float& sy) { sx = mx + S * 0.5f + (wx - mapCx) * sc; sy = my + S * 0.5f - (wz - mapCz) * sc; };
    float sx, sy;
    // district names
    for (int d = 0; d < D_COUNT; d++) {
        const auto& L = districtLabels[d];
        if (L[2] < 1.f) continue;
        toS(L[0] / L[2], L[1] / L[2], sx, sy);
        float w = textWidthMid(DISTRICT_NAMES[d]);
        textMid(sx - w * 0.5f + 1, sy + 1, DISTRICT_NAMES[d], 0, 0, 0, 0.8f);
        textMid(sx - w * 0.5f, sy, DISTRICT_NAMES[d], 1, 1, 1, 0.85f);
    }
    for (const Spot& s : spots) {
        toS(s.x, s.z, sx, sy);
        rect(sx - 6, sy - 6, 12, 12, 0, 0, 0, 1); rect(sx - 4.5f, sy - 4.5f, 9, 9, s.r, s.g, s.b, 1);
        if (mapZoom > 1.3f) text(sx + 9, sy + 4, s.name, 1, 1, 1);
    }
    float tx, tz;
    auto marker = [&](float wx, float wz, float r, float gg, float b, const char* lab) { toS(wx, wz, sx, sy); rect(sx - 7, sy - 7, 14, 14, 0, 0, 0, 1); rect(sx - 5, sy - 5, 10, 10, r, gg, b, 1); text(sx + 10, sy + 4, lab, r, gg, b); };
    if (storyTarget(tx, tz)) marker(tx, tz, 1.f, 0.9f, 0.1f, "OBJECTIVE");
    if (g.job.active) marker(g.job.x, g.job.z, 0.2f, 1.f, 1.f, "DELIVERY");
    if (wpOn) marker(wpx, wpz, 1.f, 0.25f, 0.9f, "WAYPOINT");
    for (int i = 0; i < MAXCARS; i++) if (cars[i].used && !cars[i].dead && cars[i].kind == 1) { toS(cars[i].x, cars[i].z, sx, sy); bool bl = sinf(g.uptime * 10.f) > 0; rect(sx - 3, sy - 3, 6, 6, bl ? 1.f : 0.2f, 0.2f, bl ? 0.2f : 1.f); }
    if (chars[1 - cur].driving < 0 && chars[1 - cur].interior < 0 && (jasonUnlocked || cur == 1)) { toS(chars[1 - cur].x, chars[1 - cur].z, sx, sy); rect(sx - 4, sy - 4, 8, 8, 0.4f, 0.7f, 1.f); text(sx + 8, sy + 4, chars[1 - cur].name, 0.5f, 0.8f, 1.f); }
    if (net::N().active && net::N().remote.seen) { toS(net::N().remote.x, net::N().remote.z, sx, sy); rect(sx - 4, sy - 4, 8, 8, 0.3f, 1.f, 0.3f); text(sx + 8, sy + 4, net::N().remote.name, 0.4f, 1.f, 0.4f); }
    {  // you: arrow
        float ux = g.interior >= 0 ? g.retX : g.x, uz = g.interior >= 0 ? g.retZ : g.z;
        toS(ux, uz, sx, sy);
        float hx = sinf(g.heading), hy = -cosf(g.heading), qx = -hy, qy = hx;
        glColor3f(1.f, 0.95f, 0.1f);
        glBegin(GL_TRIANGLES); glVertex2f(sx + hx * 12, sy + hy * 12); glVertex2f(sx - hx * 7 + qx * 8, sy - hy * 7 + qy * 8); glVertex2f(sx - hx * 7 - qx * 8, sy - hy * 7 - qy * 8); glEnd();
    }
    noScissor();
    (void)px;
    // legend panel
    roundRect(24, my, 280, S, 14, 0.06f, 0.07f, 0.1f, 0.95f);
    textMid(42, my + 38, "CITY MAP", 1, 1, 1);
    text(42, my + 62, "M or ESC closes", 0.7f, 0.7f, 0.8f);
    text(42, my + 90, "Click: set waypoint", 1.f, 0.6f, 0.9f);
    text(42, my + 110, "Drag: move  Wheel: zoom", 0.85f, 0.85f, 0.9f);
    text(42, my + 130, "X: clear waypoint", 0.8f, 0.6f, 0.8f);
    float ly = my + 168;
    for (int d = 0; d < D_COUNT; d++) { rect(42, ly - 10, 14, 14, DCOL[d][0], DCOL[d][1], DCOL[d][2]); text(66, ly + 2, DISTRICT_NAMES[d], 1, 1, 1); ly += 22; }
    ly += 8;
    for (const Spot& s : spots) { rect(42, ly - 10, 14, 14, s.r, s.g, s.b); text(66, ly + 2, s.name, 1, 1, 1); ly += 20; if (ly > my + S - 30) break; }
    if (tapped('X')) { wpOn = false; toast("Waypoint cleared"); }
}

// --------------------------------------------------------------- HUD --------
static void drawHud(float W, float H, float spd, bool inCar) {
    char buf[160];
    // ---- top right: cash, wanted stars, weapon
    {
        std::string cash = "$ ";
        std::string num = std::to_string(g.money);
        for (int i = (int)num.size() - 3; i > 0; i -= 3) num.insert((size_t)i, ",");
        cash += num;
        textBig(W - 40 - textWidthBig(cash) + 2, 62 + 2, cash, 0, 0, 0, 0.7f);
        textBig(W - 40 - textWidthBig(cash), 62, cash, 0.55f, 1.f, 0.55f);
        int st = stars();
        bool fl = st == 0 || sinf(g.uptime * 10.f) > 0;
        for (int i = 0; i < 5; i++) {
            bool on = i < st;
            starShape(W - 52 - i * 36, 96, 14, 0.f, on ? 1.f : 0.2f, on ? (fl ? 0.85f : 0.3f) : 0.22f, on ? 0.1f : 0.25f, on ? 1.f : 0.55f);
        }
        if (inv.equipped >= 0) {
            const Weapon& w = WEAPONS[inv.equipped];
            gunIcon(w.model, W - 130, 118, 100, 40, 1, 1, 1, 0.95f);
            snprintf(buf, sizeof(buf), "%s", w.name);
            textMid(W - 40 - textWidthMid(buf), 176, buf, 1, 1, 1);
            snprintf(buf, sizeof(buf), "%d / %d%s", inv.clip[inv.equipped], inv.reserve[inv.equipped], g.reload > 0 ? "   RELOADING" : "");
            textMid(W - 40 - textWidthMid(buf), 204, buf, inv.clip[inv.equipped] == 0 ? 1.f : 1.f, inv.clip[inv.equipped] == 0 ? 0.4f : 0.9f, inv.clip[inv.equipped] == 0 ? 0.3f : 0.4f);
        } else text(W - 130, 150, "UNARMED  (U)", 0.8f, 0.8f, 0.85f);
        text(W - 40 - textWidth(clockStr()), 232, clockStr(), 1, 1, 1);
        if (cfg().showFps) { snprintf(buf, sizeof(buf), "%d FPS", (int)g_fps); text(W - 40 - textWidth(buf), 252, buf, 0.8f, 1.f, 0.8f); }
        if (unreadCount() > 0 && sinf(g.uptime * 6.f) > -0.3f) text(W - 40 - textWidth("J: new message"), 272, "J: new message", 0.5f, 1.f, 0.6f);
    }
    // ---- top centre: objective, interior name, mp status, waypoint
    {
        std::string obj = storyStep < NSTEPS ? std::string("OBJECTIVE: ") + STEPS[storyStep].obj : "Free roam: jobs, bills, gym, trouble";
        float w = textWidth(obj) + 28;
        rect(W * 0.5f - w * 0.5f, 10, w, 28, 0.f, 0.f, 0.f, 0.55f);
        text(W * 0.5f - w * 0.5f + 14, 29, obj, 1.f, 0.9f, 0.3f);
        float oy = 46;
        if (g.interior >= 0) { std::string n = ints[g.interior].name; textMid(W * 0.5f - textWidthMid(n) * 0.5f, oy + 22, n, 1, 1, 1); oy += 30; }
        if (net::N().active) { text(W * 0.5f - textWidth(net::N().status) * 0.5f, oy + 12, net::N().status, 0.5f, 1.f, 0.5f); oy += 20; }
        if (wpOn && g.interior < 0) { snprintf(buf, sizeof(buf), "WAYPOINT  %dm  (X clears)", (int)dist2(wpx, wpz, g.x, g.z)); text(W * 0.5f - textWidth(buf) * 0.5f, oy + 12, buf, 1.f, 0.5f, 0.9f); }
    }
    if (g.job.active) {
        float d = dist2(g.job.x, g.job.z, g.x, g.z);
        snprintf(buf, sizeof(buf), "JOB: deliver cargo  %dm  %ds left  reward $%d", (int)d, (int)g.job.time, g.job.reward);
        rect(W - 480, 288, 440, 24, 0, 0, 0, 0.45f);
        text(W - 470, 306, buf, 0.4f, 1.f, 1.f);
    }
    drawRadar(W, H);
    if (inCar) {
        snprintf(buf, sizeof(buf), "%d km/h", (int)(spd * 3.6f));
        textBig(W - 40 - textWidthBig(buf), H - 60, buf, 1, 1, 1);
        float chp = clampf(cars[g.driving].hp / 120.f, 0.f, 1.f);
        rect(W - 260, H - 40, 220, 10, 0.2f, 0.2f, 0.2f, 0.9f); rect(W - 260, H - 40, 220 * chp, 10, 0.95f, 0.6f, 0.1f, 1.f);
        text(W - 260, H - 48, g.engineOn ? "ENGINE ON  (I)" : "ENGINE OFF  (I)", g.engineOn ? 0.6f : 1.f, g.engineOn ? 1.f : 0.5f, 0.5f);
    }
    // ---- crosshair while aiming + reload bar
    if (aiming) {
        float cx = W * 0.5f, cy = H * 0.5f;
        rect(cx - 12, cy - 1, 8, 2, 1, 1, 1, 0.9f); rect(cx + 4, cy - 1, 8, 2, 1, 1, 1, 0.9f); rect(cx - 1, cy - 12, 2, 8, 1, 1, 1, 0.9f); rect(cx - 1, cy + 4, 2, 8, 1, 1, 1, 0.9f);
        rect(cx - 1, cy - 1, 2, 2, 1.f, 0.2f, 0.2f, 1.f);
    }
    if (g.reload > 0) { float cx = W * 0.5f; rect(cx - 50, H * 0.5f + 40, 100, 6, 0.2f, 0.2f, 0.2f, 0.9f); rect(cx - 50, H * 0.5f + 40, 100 * (1.f - g.reload / 1.3f), 6, 1.f, 0.85f, 0.2f, 1.f); }
    if (robAim > 0.01f) { float cx = W * 0.5f; text(cx - 110, H * 0.5f + 70, "HOLD YOUR AIM ON THE SELLER...", 1.f, 0.5f, 0.4f); rect(cx - 80, H * 0.5f + 78, 160, 6, 0.2f, 0.2f, 0.2f, 0.9f); rect(cx - 80, H * 0.5f + 78, 160 * clampf(robAim / 0.9f, 0.f, 1.f), 6, 1.f, 0.3f, 0.2f, 1.f); }
    // ---- gym workout card
    if (ex.on) {
        float cw = 420, cx = W * 0.5f - cw * 0.5f, cy = H - 180;
        roundRect(cx, cy, cw, 120, 14, 0.04f, 0.05f, 0.08f, 0.9f);
        textMid(cx + 20, cy + 34, DEVICES[ex.dev].name, 1, 1, 1);
        snprintf(buf, sizeof(buf), "Reps: %d", ex.reps); textMid(cx + 250, cy + 34, buf, 0.5f, 1.f, 0.5f);
        text(cx + 20, cy + 60, DEVICES[ex.dev].hint, 0.8f, 0.9f, 1.f);
        rect(cx + 20, cy + 74, cw - 40, 10, 0.2f, 0.2f, 0.25f); rect(cx + 20, cy + 74, (cw - 40) * clampf(ex.t / 20.f, 0.f, 1.f), 10, 0.3f, 0.6f, 1.f);
        rect(cx + 20, cy + 90, cw - 40, 6, 0.2f, 0.2f, 0.25f); rect(cx + 20, cy + 90, (cw - 40) * clampf(g.stamina / (100.f + g.fitness * 0.3f), 0.f, 1.f), 6, 0.95f, 0.9f, 0.3f);
        text(cx + 20, cy + 112, "Stamina   (ESC to stop)", 0.7f, 0.7f, 0.8f);
    }
    // ---- prompts
    std::string prompt;
    if (g.state == 0 && !ex.on) {
        if (g.interior >= 0) {
            float d; const ISpot* is = nearestISpot(d);
            if (is) {
                if (is->type == IS_COUNTER && g.interior == INT_SUPER) prompt = (registerOpen && sellerHandsUp > 0.f) ? "[E] Grab the cash" : "[E] Checkout  (or aim a gun at the seller)";
                else if (is->type == IS_SHELF) prompt = std::string("[E] Take ") + FOODS[is->data].name + "  $" + std::to_string(FOODS[is->data].price);
                else prompt = std::string("[E] ") + is->label;
            }
        } else {
            int si = nearestSpot(5.5f);
            if (si >= 0) {
                switch (spots[si].type) {
                case S_SUPER: prompt = "[E] Enter the supermarket"; break;
                case S_AMMO: prompt = "[E] Enter Ammu-Nation"; break;
                case S_JOB: prompt = "[E] Take a delivery job"; break;
                case S_BILLS: prompt = "[E] Enter the Bills House"; break;
                case S_HOSP: prompt = "[E] Full treatment  ($50)"; break;
                case S_GYM: prompt = "[E] Enter the gym"; break;
                }
            } else if (g.driving < 0) {
                for (int i = 0; i < MAXCARS; i++)
                    if (cars[i].used && !cars[i].dead && cars[i].kind != 1 && dist2(cars[i].x, cars[i].z, g.x, g.z) < 5.5f) { prompt = "[F] Enter vehicle"; break; }
            } else if (fabsf(spd) < 9.f) prompt = "[F] Exit vehicle    [H] Horn    [I] Engine";
        }
    }
    if (!prompt.empty() && !uiOpen()) {
        float w = textWidthMid(prompt) + 36;
        roundRect(W * 0.5f - w * 0.5f, H - 120, w, 40, 10, 0, 0, 0, 0.6f);
        textMid(W * 0.5f - w * 0.5f + 18, H - 93, prompt, 1, 1, 0.5f);
    }
    float ty = 128;
    for (const Toast& t : toasts) {
        float w = textWidth(t.s) + 28;
        rect(W * 0.5f - w * 0.5f, ty - 18, w, 26, 0, 0, 0, 0.5f * std::min(1.f, t.t));
        text(W * 0.5f - w * 0.5f + 14, ty, t.s, 1, 1, 1, std::min(1.f, t.t));
        ty += 30;
    }
    if (g.uptime < 25.f) {
        rect(W - 600, H - 150, 560, 118, 0, 0, 0, 0.45f);
        text(W - 590, H - 128, "WASD move  SHIFT sprint  MOUSE look  RIGHT-CLICK aim  LEFT-CLICK fire", 1, 1, 1);
        text(W - 590, H - 108, "E use/enter  F car  I engine  H horn  R reload  U weapons  Q switch", 1, 1, 1);
        text(W - 590, H - 88, "J phone  M map  P pause  ESC menu  F2 quality  F11 fullscreen", 1, 1, 1);
        text(W - 590, H - 62, "Buy guns at Ammu-Nation. Train at the gym. Pay bills. Avoid the cops.", 0.8f, 0.8f, 0.8f);
    }
}

// ---------------------------------------------------- weapon slots (U) -----
static void drawWheel(float W, float H) {
    rect(0, 0, W, H, 0, 0, 0.03f, 0.55f);
    float pw = 900, ph = 470, px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
    roundRect(px, py, pw, ph, 18, 0.06f, 0.07f, 0.1f, 0.94f);
    textMid(px + 30, py + 48, "WEAPONS", 1, 1, 1);
    text(px + 160, py + 46, "Click a slot to equip.  U or ESC closes.  (6 sidearm slots, 2 heavy slots)", 0.7f, 0.8f, 1.f);
    std::vector<int> heavy, normal;
    for (int i = 0; i < NW; i++) if (inv.owns[i]) (WEAPONS[i].cls ? heavy : normal).push_back(i);
    auto slot = [&](float x, float y, float w, float h, int wid, const char* emptyLabel) {
        bool hov = inRect(mouseX(), mouseY(), x, y, w, h);
        bool sel = wid >= 0 && inv.equipped == wid;
        roundRect(x, y, w, h, 12, sel ? 0.45f : (hov && wid >= 0 ? 0.2f : 0.12f), sel ? 0.36f : (hov && wid >= 0 ? 0.24f : 0.13f), sel ? 0.05f : (hov && wid >= 0 ? 0.35f : 0.17f), 1.f);
        if (wid >= 0) {
            gunIcon(WEAPONS[wid].model, x + 8, y + 6, w - 16, h * 0.55f, 1, 1, 1, 1);
            text(x + 10, y + h - 24, WEAPONS[wid].name, 1, 1, 1);
            char b[48]; snprintf(b, sizeof(b), "%d / %d", inv.clip[wid], inv.reserve[wid]); text(x + 10, y + h - 8, b, 0.9f, 0.85f, 0.4f);
            if (hov && mouseClicked()) { inv.equipped = wid; g.reload = 0; au::play(au::SFX_RELOAD, 0.5f); wheelOpen = false; }
        } else text(x + (w - textWidth(emptyLabel)) * 0.5f, y + h * 0.5f + 4, emptyLabel, 0.45f, 0.5f, 0.6f);
    };
    text(px + 40, py + 96, "HEAVY", 1.f, 0.7f, 0.3f);
    for (int k = 0; k < MAX_HEAVY; k++) slot(px + 40, py + 106 + k * 124, 320, 114, k < (int)heavy.size() ? heavy[k] : -1, "EMPTY");
    text(px + 400, py + 96, "SIDEARMS", 0.5f, 0.8f, 1.f);
    for (int k = 0; k < MAX_NORMAL; k++) slot(px + 400 + (k % 3) * 164, py + 106 + (k / 3) * 124, 154, 114, k < (int)normal.size() ? normal[k] : -1, "EMPTY");
    bool hov = inRect(mouseX(), mouseY(), px + 40, py + 366, 320, 70);
    bool sel = inv.equipped < 0;
    roundRect(px + 40, py + 366, 320, 70, 12, sel ? 0.45f : (hov ? 0.2f : 0.12f), sel ? 0.36f : (hov ? 0.24f : 0.13f), sel ? 0.05f : (hov ? 0.35f : 0.17f), 1.f);
    textMid(px + 70, py + 410, "FISTS", 1, 1, 1);
    if (hov && mouseClicked()) { inv.equipped = -1; wheelOpen = false; au::play(au::SFX_CLICK, 0.6f); }
    text(px + 400, py + 372, "Buy weapons and ammo at Ammu-Nation.", 0.7f, 0.75f, 0.85f);
    text(px + 400, py + 394, "R reloads. Shotguns fire 8 pellets. Heavy guns can only", 0.7f, 0.75f, 0.85f);
    text(px + 400, py + 414, "be carried two at a time.", 0.7f, 0.75f, 0.85f);
}

// ---------------------------------------------------------- shop screens ----
static void drawShops(float W, float H) {
    if (shopUI == SH_AMMU) {
        rect(0, 0, W * 0.5f, H, 0.02f, 0.03f, 0.05f, 0.82f);
        float px = 36, py = 30;
        textMid(px, py + 30, "AMMU-NATION", 1.f, 0.6f, 0.2f);
        char b[96]; snprintf(b, sizeof(b), "Cash $%d    Heavy %d/%d    Sidearms %d/%d", g.money, countOwned(1), MAX_HEAVY, countOwned(0), MAX_NORMAL);
        text(px, py + 56, b, 0.6f, 1.f, 0.6f);
        float ry = py + 80, rh = 44;
        for (int i = 0; i <= NW; i++) {
            bool isArmor = (i == NW);
            bool hov = inRect(mouseX(), mouseY(), px, ry, W * 0.5f - 72, rh - 4), sel = (ammuSel == i);
            roundRect(px, ry, W * 0.5f - 72, rh - 4, 8, sel ? 0.4f : 0.12f, sel ? 0.28f : 0.14f, sel ? 0.08f : 0.18f, hov ? 1.f : 0.92f);
            if (isArmor) { text(px + 12, ry + 26, "Body Armor", 1, 1, 1); text(px + 320, ry + 26, "$500", 0.6f, 1.f, 0.6f); }
            else {
                const Weapon& w = WEAPONS[i];
                gunIcon(w.model, px + 8, ry + 4, 70, rh - 14, 0.9f, 0.9f, 0.95f, 1.f);
                text(px + 92, ry + 26, w.name, 1, 1, 1);
                text(px + 262, ry + 26, w.cls ? "HEAVY" : "SIDEARM", w.cls ? 1.f : 0.5f, w.cls ? 0.7f : 0.8f, w.cls ? 0.3f : 1.f);
                if (inv.owns[i]) text(px + 340, ry + 26, "OWNED", 0.5f, 1.f, 0.5f); else { snprintf(b, sizeof(b), "$%d", w.price); text(px + 340, ry + 26, b, 0.6f, 1.f, 0.6f); }
            }
            if (hov && mouseClicked()) { ammuSel = i; au::play(au::SFX_CLICK, 0.6f); }
            ry += rh;
        }
        // detail card
        float cx = W * 0.5f + 40, cy = H - 270, cw = W * 0.5f - 80;
        roundRect(cx, cy, cw, 240, 14, 0.04f, 0.05f, 0.08f, 0.92f);
        if (ammuSel == NW) {
            textMid(cx + 20, cy + 40, "Body Armor", 1, 1, 1);
            text(cx + 20, cy + 70, "Absorbs 70% of all damage until it is used up.", 0.8f, 0.9f, 1.f);
            if (uiBtn(cx + 20, cy + 170, 220, 44, "BUY  $500", 0.15f, 0.55f, 0.3f)) buyArmor();
        } else {
            const Weapon& w = WEAPONS[ammuSel];
            textMid(cx + 20, cy + 40, w.name, 1, 1, 1);
            auto stat = [&](float y, const char* n, float v) { text(cx + 20, y + 10, n, 0.8f, 0.9f, 1.f); rect(cx + 130, y, 200, 10, 0.2f, 0.2f, 0.25f); rect(cx + 130, y, 200 * clampf(v, 0.f, 1.f), 10, 0.95f, 0.6f, 0.15f); };
            stat(cy + 62, "DAMAGE", w.dmg * (float)w.pellets / 160.f); stat(cy + 82, "FIRE RATE", w.rate / 14.f); stat(cy + 102, "RANGE", w.range / 200.f); stat(cy + 122, "MAGAZINE", (float)w.mag / 30.f);
            snprintf(b, sizeof(b), "Ammo pack: %d rounds for $%d", w.pack, w.packPrice); text(cx + 20, cy + 156, b, 0.8f, 0.8f, 0.9f);
            if (!inv.owns[ammuSel]) { snprintf(b, sizeof(b), "BUY  $%d", w.price); if (uiBtn(cx + 20, cy + 176, 200, 44, b, 0.15f, 0.55f, 0.3f)) buyWeapon(ammuSel); }
            else {
                snprintf(b, sizeof(b), "BUY AMMO  $%d", w.packPrice); if (uiBtn(cx + 20, cy + 176, 200, 44, b, 0.15f, 0.4f, 0.7f)) buyWeapon(ammuSel);
                snprintf(b, sizeof(b), "SELL  $%d", w.price / 2); if (uiBtn(cx + 236, cy + 176, 160, 44, b, 0.6f, 0.25f, 0.15f)) sellWeapon(ammuSel);
            }
        }
        if (uiBtn(W - 200, 30, 160, 40, "CLOSE", 0.4f, 0.2f, 0.2f)) shopUI = 0;
    } else if (shopUI == SH_CHECKOUT) {
        rect(0, 0, W, H, 0, 0, 0.03f, 0.55f);
        float pw = 560, ph = 430, px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
        roundRect(px, py, pw, ph, 16, 0.06f, 0.08f, 0.07f, 0.97f);
        textMid(px + 28, py + 46, "SUPERMARKET CHECKOUT", 0.5f, 1.f, 0.5f);
        float y = py + 82;
        bool any = false;
        for (int i = 0; i < 4; i++) {
            if (basket[i] <= 0) continue;
            any = true;
            char b[96]; snprintf(b, sizeof(b), "%dx %s", basket[i], FOODS[i].name); text(px + 28, y + 14, b, 1, 1, 1);
            snprintf(b, sizeof(b), "$%d", basket[i] * FOODS[i].price); text(px + 360, y + 14, b, 0.6f, 1.f, 0.6f);
            if (uiBtn(px + 450, y - 4, 40, 28, "-", 0.5f, 0.2f, 0.2f)) basket[i]--;
            if (uiBtn(px + 496, y - 4, 40, 28, "+", 0.2f, 0.45f, 0.25f)) basket[i]++;
            y += 38;
        }
        if (!any) text(px + 28, y + 14, "Your basket is empty. Take items from the shelves (E).", 0.8f, 0.8f, 0.85f);
        char tb[96]; snprintf(tb, sizeof(tb), "TOTAL  $%d      Your cash  $%d", basketTotal(), g.money);
        textMid(px + 28, py + ph - 130, tb, 1, 1, 1);
        if (uiBtn(px + 28, py + ph - 100, 190, 46, "PAY", 0.15f, 0.55f, 0.3f)) checkoutBasket();
        if (uiBtn(px + 232, py + ph - 100, 150, 46, "CLEAR", 0.4f, 0.3f, 0.15f)) for (int i = 0; i < 4; i++) basket[i] = 0;
        if (uiBtn(px + pw - 168, py + ph - 100, 140, 46, "CLOSE", 0.4f, 0.2f, 0.2f)) shopUI = 0;
        text(px + 28, py + ph - 28, "Tip: put the basket away, pull out a gun, and AIM at the seller to rob the store.", 1.f, 0.7f, 0.4f);
    } else if (shopUI == SH_BILLS) {
        rect(0, 0, W, H, 0, 0, 0.03f, 0.55f);
        float pw = 520, ph = 300, px = (W - pw) * 0.5f, py = (H - ph) * 0.5f;
        roundRect(px, py, pw, ph, 16, 0.08f, 0.08f, 0.05f, 0.97f);
        textMid(px + 28, py + 46, "BILLS HOUSE", 1.f, 0.9f, 0.3f);
        char b[96]; snprintf(b, sizeof(b), "Bills due:   $%d", (int)g.billsDue); textMid(px + 28, py + 100, b, g.billsDue > 0 ? 1.f : 0.5f, g.billsDue > 0 ? 0.6f : 1.f, 0.4f);
        snprintf(b, sizeof(b), "Your cash:   $%d", g.money); textMid(px + 28, py + 140, b, 0.6f, 1.f, 0.6f);
        text(px + 28, py + 176, "A new $100 bill arrives every 75 seconds. At $600 you are evicted.", 0.7f, 0.75f, 0.85f);
        if (uiBtn(px + 28, py + ph - 76, 240, 46, "PAY BILLS", 0.15f, 0.55f, 0.3f)) payBillsNow();
        if (uiBtn(px + pw - 168, py + ph - 76, 140, 46, "CLOSE", 0.4f, 0.2f, 0.2f)) shopUI = 0;
    }
}

// --------------------------------------------------------------- render ----
static float groundY(float x, float z) {  // sidewalk slabs are slightly raised
    if (g.interior >= 0 && z > 2000.f) return 0.f;
    float u = (x + HALF) / PITCH, v = (z + HALF) / PITCH;
    if (u < 0 || v < 0 || u > N || v > N) return 0.f;
    float fu = u - floorf(u), fv = v - floorf(v);
    return (fabsf(fu - 0.5f) < 0.387f && fabsf(fv - 0.5f) < 0.387f) ? 0.15f : 0.f;
}
static void drawHumanAt(float x, float z, float heading, const gfx::HumanLook& look, const gfx::HumanPose& pose, float yOff = 0.f) {
    glPushMatrix();
    glTranslatef(x, groundY(x, z) + yOff, z);
    glRotatef(heading * 180.f / PI, 0, 1, 0);
    gfx::drawHuman(look, pose);
    glPopMatrix();
}
static void drawCarObj(const Car& c, bool night, float t, bool alarm) {
    gfx::CarLook L;
    L.type = c.type; L.r = c.r; L.g = c.g; L.b = c.b;
    L.police = (c.kind == 1); L.dead = c.dead; L.lights = night; L.siren = alarm; L.t = t;
    glPushMatrix();
    glTranslatef(c.x, groundY(c.x, c.z), c.z);
    glRotatef(c.heading * 180.f / PI, 0, 1, 0);
    gfx::drawCar(L);
    glPopMatrix();
}

static gfx::HumanPose playerPose() {
    gfx::HumanPose P;
    P.t = g.uptime; P.phase = g.walk;
    float sp = g_speed;
    P.walk = sp < 0.3f ? 0.f : clampf(sp / 4.2f, 0.f, 1.f);
    P.run = clampf((sp - 4.5f) / 2.7f, 0.f, 1.f);
    P.aim = aimBlend;
    if (inv.equipped >= 0) { P.weapon = WEAPONS[inv.equipped].model; P.twoHanded = WEAPONS[inv.equipped].cls == 1; }
    if (g.state == 1) P.lie = clampf((3.5f - g.deadTimer) * 2.2f, 0.f, 1.f);
    if (g.punch > 0.f && inv.equipped < 0) {
        float k = sinf((1.f - g.punch / 0.3f) * PI);
        P.armOverride = true; P.armR = -85.f * k - 10.f; P.elbowR = -12.f; P.armL = -25.f; P.elbowL = -55.f;
    }
    if (ex.on) {
        float an = ex.rate, s = sinf(an * PI);
        switch (ex.dev) {
        case 0: P.run = 1.f; P.walk = 0.6f; P.phase = an * PI * 2.f; break;
        case 1: P.lie = 1.f; P.bodyY = 0.34f; P.armOverride = true; P.armR = P.armL = -92.f + 18.f * s; P.elbowR = P.elbowL = -(8.f + 55.f * (1.f - s)); break;
        case 2: P.armOverride = true; P.armR = P.armL = -8.f; P.elbowR = -(15.f + 115.f * s); P.elbowL = -(15.f + 115.f * (1.f - s)); break;
        case 3: { bool right = ((int)floorf(an) % 2) == 0; float k = sinf(fracf(an) * PI); P.armOverride = true; P.armR = right ? -88.f * k - 15.f : -40.f; P.armL = right ? -40.f : -88.f * k - 15.f; P.elbowR = P.elbowL = -35.f; break; }
        default: P.armOverride = true; P.armR = P.armL = -172.f; P.elbowR = P.elbowL = -(10.f + 60.f * s); P.bodyY = 0.25f + 0.35f * s; break;
        }
    }
    return P;
}

struct Label { float x, y; std::string s; float r, g, b; };

static void drawActors(float ex, float ez, bool night, float clk, bool alarm, bool playing, std::vector<Label>* labels) {
    glEnable(GL_LIGHTING);
    auto label = [&](float x, float y, float z, const std::string& s, float r, float gg, float b) {
        if (!labels) return;
        float sx, sy;
        if (project(x, y, z, sx, sy)) labels->push_back({sx, sy, s, r, gg, b});
    };
    if (g.interior >= 0) {   // inside a shop: only the room's people and you
        const Interior& I = ints[g.interior];
        for (const Npc& n : I.npcs) {
            gfx::HumanPose P; P.t = clk + n.x;
            if (g.interior == INT_SUPER && n.role == 1 && sellerHandsUp > 0.f) P.handsUp = 1.f;
            if (g.interior == INT_AMMU && shopUI == SH_AMMU) { P.armOverride = true; P.armR = -50.f + 12.f * sinf(clk * 3.f); P.armL = -4.f; P.elbowR = -40.f; P.elbowL = -10.f; }
            drawHumanAt(n.x, n.z, n.heading, n.look, P);
            label(n.x, 2.3f, n.z, n.name, 1.f, 0.9f, 0.4f);
        }
        if (!(g.interior == INT_AMMU && shopUI == SH_AMMU)) { gfx::HumanPose P = playerPose(); drawHumanAt(g.x, g.z, g.heading, chars[cur].look, P); }
        return;
    }
    for (int i = 0; i < MAXCARS; i++)
        if (cars[i].used && dist2(cars[i].x, cars[i].z, ex, ez) < 380.f) drawCarObj(cars[i], night, clk, alarm);
    for (int i = 0; i < MAXPEDS; i++) {
        const Ped& d = peds[i];
        if (!(d.alive || d.timer > 3.f) || dist2(d.x, d.z, ex, ez) > 160.f) continue;
        gfx::HumanPose P;
        P.t = clk + (float)i; P.phase = d.phase;
        if (d.alive) { float sp = d.fear > 0.f ? 1.f : 0.45f; P.walk = d.fear > 0.f ? 0.f : sp; P.run = d.fear > 0.f ? 1.f : 0.f; }
        else P.lie = d.lie;
        drawHumanAt(d.x, d.z, d.heading, d.look, P, d.py);
    }
    for (int i = 0; i < 2; i++) {
        gfx::HumanPose P; P.t = clk + (float)i * 2.f;
        drawHumanAt(friends[i].x, friends[i].z, friends[i].heading, friends[i].look, P);
        if (dist2(friends[i].x, friends[i].z, ex, ez) < 90.f) label(friends[i].x, 2.3f, friends[i].z, friends[i].name, 1.f, 0.9f, 0.4f);
    }
    const Person& other = chars[1 - cur];
    if (other.driving < 0 && other.interior < 0) {
        gfx::HumanPose P; P.t = clk;
        drawHumanAt(other.x, other.z, other.heading, other.look, P);
        label(other.x, 2.3f, other.z, other.name, 0.5f, 0.8f, 1.f);
    }
    if (playing && g.driving < 0) { gfx::HumanPose P = playerPose(); drawHumanAt(g.x, g.z, g.heading, chars[cur].look, P); }
    if (playing && net::N().active && net::N().remote.seen) {  // the other human player
        const net::Remote& r = net::N().remote;
        if (r.inCar) {
            Car rc; rc.used = true; rc.type = r.carType; rc.x = r.x; rc.z = r.z; rc.heading = r.heading; rc.r = r.cr; rc.g = r.cg; rc.b = r.cb; rc.kind = 2;
            drawCarObj(rc, night, clk, false);
        } else {
            gfx::HumanPose P; P.t = clk; P.phase = r.phase; P.walk = clampf(r.speed / 4.2f, 0.f, 1.f); P.run = clampf((r.speed - 4.5f) / 2.7f, 0.f, 1.f);
            drawHumanAt(r.x, r.z, r.heading, chars[r.ch & 1].look, P);
        }
        label(r.x, r.inCar ? 3.f : 2.4f, r.z, std::string(r.name[0] ? r.name : "PLAYER 2"), 0.3f, 1.f, 0.3f);
    }
}

// camera ray against the colliders: how far can the camera back away from `t` toward `e`?
static float camClip(float tx, float tz, float ex, float ez, const std::vector<Building>& cs) {
    float dx = ex - tx, dz = ez - tz, len = sqrtf(dx * dx + dz * dz);
    if (len < 0.01f) return 1.f;
    dx /= len; dz /= len;
    float best = len;
    for (const Building& b : cs) { float t = rayBox(tx, tz, dx, dz, b); if (t > 0.05f && t < best) best = t; }
    return clampf((best - 0.35f) / len, 0.12f, 1.f);
}

static void render() {
    Platform& pl = plat();
    float W = (float)pl.w, H = (float)pl.h;
    if (W < 64 || H < 64) return;  // minimised
    if (scene == SC_INTRO) {
        glViewport(0, 0, pl.w, pl.h);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        begin2D(); drawIntro(W, H); end2D();
        return;
    }
    bool playing = (scene == SC_GAME);
    bool indoors = playing && g.interior >= 0;
    float clk = g.clock;
    float p = fmodf(clk / DAY_LEN, 1.f);
    float sunH = sinf(p * 2.f * PI);
    float day = clampf(sunH * 1.8f + 0.4f, 0.f, 1.f);
    float dusk = clampf(1.f - fabsf(sunH) * 4.f, 0.f, 1.f);
    float sky[4] = {lerpf(0.02f, 0.55f, day) + dusk * 0.35f, lerpf(0.03f, 0.75f, day) + dusk * 0.12f, lerpf(0.08f, 0.95f, day), 1.f};
    for (int i = 0; i < 3; i++) sky[i] = clampf(sky[i], 0.f, 1.f);
    aimBlend += ((aiming ? 1.f : 0.f) - aimBlend) * std::min(1.f, 12.f * g_dt);

    // ---- camera
    bool inCar = playing && g.driving >= 0;
    float spd = inCar ? fabsf(cars[g.driving].speed) : 0.f;
    float ex, ey, ez, lx, ly, lz, fov = cfg().fov;
    if (!playing) {
        float a = menuTime * 0.06f;
        ex = sinf(a) * 400.f; ez = cosf(a) * 400.f; ey = 170.f; lx = 0; ly = 10.f; lz = 0;
    } else if (indoors && shopUI == SH_AMMU) {   // the clerk's counter, with the chosen gun turning on the pedestal
        const Interior& I = ints[g.interior];
        ex = I.cx + 0.5f; ey = 1.8f; ez = I.cz - 0.6f; lx = I.cx + 1.5f; ly = 1.45f; lz = I.cz + 2.6f; fov = 50.f;
    } else {
        float tx = g.x, ty = 1.5f, tz = g.z, dist, pitch = camPitch;
        if (inCar) { dist = 8.6f + spd * 0.08f; ty = 1.3f; pitch = clampf(camPitch * 0.8f + 0.08f, 0.02f, 0.9f); }
        else if (indoors) { dist = lerpf(3.9f, 2.0f, aimBlend); pitch = std::max(pitch, 0.32f); }
        else dist = lerpf(4.2f, 1.9f, aimBlend);
        float yaw = camYaw, cp = cosf(pitch), dx = sinf(yaw) * cp, dz = cosf(yaw) * cp, dy = sinf(pitch);
        float rx = -cosf(yaw), rz = sinf(yaw), sh = 0.6f * aimBlend;
        float wx = tx + rx * sh, wz = tz + rz * sh;
        float ex0 = wx - dx * dist, ez0 = wz - dz * dist;
        float k = camClip(wx, wz, ex0, ez0, indoors ? ints[g.interior].col : blds);
        dist *= k;
        ex = wx - dx * dist; ez = wz - dz * dist; ey = std::max(0.35f, ty + dy * dist);
        if (indoors) { const Interior& I = ints[g.interior]; ey = std::min(ey, I.h - 0.25f); ex = clampf(ex, I.cx - I.hw + 0.3f, I.cx + I.hw - 0.3f); ez = clampf(ez, I.cz - I.hd + 0.3f, I.cz + I.hd - 0.3f); }
        lx = wx + dx * 6.f; ly = ty - dy * 1.5f + (aimBlend > 0.f ? 0.f : 0.f); lz = wz + dz * 6.f;
        fov = cfg().fov * (1.f - 0.25f * aimBlend);
    }

    // ---- lighting parameters
    float sunDir[3] = {0.4f, 0.25f + 0.75f * std::max(sunH, 0.f), 0.5f};
    { float l = sqrtf(sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2]); for (int k = 0; k < 3; k++) sunDir[k] /= l; }
    bool useRT = rt::ok();
    bool night = day < 0.55f && !indoors, alarm = playing && stars() > 0 && !indoors;
    std::vector<Label> labels;
    rt::Params P;
    P.view = rt::lookAt(ex, ey, ez, lx, ly, lz);
    for (int k = 0; k < 3; k++) P.sunDir[k] = sunDir[k];
    if (indoors) {   // warm interior lighting
        P.sunCol[0] = 1.3f; P.sunCol[1] = 1.2f; P.sunCol[2] = 1.05f;
        P.skyCol[0] = 0.95f; P.skyCol[1] = 0.9f; P.skyCol[2] = 0.82f; P.groundCol[0] = 0.55f; P.groundCol[1] = 0.5f; P.groundCol[2] = 0.45f;
        for (int k = 0; k < 3; k++) { P.horizon[k] = 0.55f; P.zenith[k] = 0.4f; P.fogCol[k] = 0.35f; }
        P.fogDen = 0.0008f; P.night = 1.f; P.exposure = 1.25f * cfg().brightness; P.bloom = 0.3f;
    } else {
        float sunK = clampf(sunH * 1.8f + 0.2f, 0.f, 1.f);
        const float dayC[3] = {2.5f, 2.3f, 2.0f}, duskC[3] = {2.6f, 1.35f, 0.65f}, moonC[3] = {0.55f, 0.68f, 1.15f};
        for (int k = 0; k < 3; k++) P.sunCol[k] = lerpf(moonC[k] * 0.8f, lerpf(dayC[k], duskC[k], dusk), sunK);
        P.skyCol[0] = lerpf(0.055f, 0.36f, day) + dusk * 0.10f; P.skyCol[1] = lerpf(0.075f, 0.48f, day) + dusk * 0.04f; P.skyCol[2] = lerpf(0.150f, 0.70f, day);
        P.groundCol[0] = lerpf(0.02f, 0.16f, day); P.groundCol[1] = lerpf(0.022f, 0.15f, day); P.groundCol[2] = lerpf(0.03f, 0.13f, day);
        for (int k = 0; k < 3; k++) { P.horizon[k] = sky[k]; P.fogCol[k] = sky[k]; }
        P.zenith[0] = lerpf(0.01f, 0.14f, day); P.zenith[1] = lerpf(0.015f, 0.34f, day); P.zenith[2] = lerpf(0.05f, 0.78f, day);
        P.fogDen = lerpf(0.0048f, 0.0022f, day) / cfg().viewDist;
        P.night = clampf(1.f - day * 1.8f, 0.f, 1.f);
        P.exposure = lerpf(1.3f, 0.95f, day) * cfg().brightness;
        P.bloom = lerpf(0.9f, 0.30f, day);
    }
    if (!cfg().bloom) P.bloom = 0.f;
    P.focus[0] = playing ? g.x : 0.f; P.focus[1] = 0.f; P.focus[2] = playing ? g.z : 0.f;
    rt::S().shadowDone = false;
    if (useRT && !indoors) rt::shadowPass(P, [&]() { glCallList(cityList); drawActors(ex, ez, night, clk, alarm, playing, nullptr); });
    if (useRT) { rt::beginScene((int)W, (int)H); useRT = rt::ok(); }
    if (indoors) glClearColor(0.12f, 0.12f, 0.14f, 1.f); else glClearColor(sky[0], sky[1], sky[2], 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glEnable(GL_NORMALIZE); glShadeModel(GL_SMOOTH);
    begin3D(fov, 0.2f, 1200.f);
    glLoadMatrixf(P.view.m);
    if (!indoors) { glPushMatrix(); glTranslatef(ex, ey, ez); gfx::drawSky(sky, day, sunDir, clk); glPopMatrix(); }

    if (useRT) {
        rt::bindScene(P);
        glBindTexture(GL_TEXTURE_2D, texWhite);
        glCallList(indoors ? ints[g.interior].list : cityList);
    } else {  // classic fixed-function renderer (fallback)
        glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL);
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        GLfloat lpos[4] = {sunDir[0], sunDir[1], sunDir[2], 0.f};
        GLfloat ldif[4] = {indoors ? 0.9f : lerpf(0.20f, 1.0f, day) + dusk * 0.1f, indoors ? 0.85f : lerpf(0.22f, 0.95f, day), indoors ? 0.75f : lerpf(0.40f, 0.85f, day), 1.f};
        GLfloat lspc[4] = {day * 0.85f, day * 0.82f, day * 0.7f, 1.f}, lamb[4] = {0, 0, 0, 1};
        GLfloat gamb[4] = {indoors ? 0.55f : lerpf(0.10f, 0.38f, day), indoors ? 0.52f : lerpf(0.11f, 0.40f, day), indoors ? 0.48f : lerpf(0.20f, 0.45f, day), 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, lpos); glLightfv(GL_LIGHT0, GL_DIFFUSE, ldif); glLightfv(GL_LIGHT0, GL_SPECULAR, lspc); glLightfv(GL_LIGHT0, GL_AMBIENT, lamb);
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, gamb);
        if (!indoors) { glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_LINEAR); glFogfv(GL_FOG_COLOR, sky); glFogf(GL_FOG_START, lerpf(90.f, 220.f, day)); glFogf(GL_FOG_END, lerpf(380.f, 700.f, day)); }
        glCallList(indoors ? ints[g.interior].list : cityList);
        if (!indoors && cfg().shadows) {   // simple stencil shadows in BASIC mode
            float sly = 0.4f + 0.6f * std::max(sunH, 0.f);
            gfx::shadowBegin(sunDir[0], sly, sunDir[2], 0.16f, 0.10f + 0.28f * day);
            for (const Building& b : blds) { if (dist2(b.x, b.z, ex, ez) > 200.f) continue; gfx::shadowPush(); box(b.x, b.h * 0.5f, b.z, b.hx * 2, b.h, b.hz * 2); gfx::shadowPop(); }
            for (int i = 0; i < MAXCARS; i++) { const Car& c = cars[i]; if (!c.used || dist2(c.x, c.z, ex, ez) > 150.f) continue; gfx::shadowPush(); glTranslatef(c.x, 0, c.z); glRotatef(c.heading * 180.f / PI, 0, 1, 0); box(0, 0.9f, 0, 2.0f, 1.3f, 4.5f); gfx::shadowPop(); }
            gfx::shadowEnd();
        }
    }
    // ---- actors (and the gun on the Ammu-Nation pedestal)
    drawActors(ex, ez, night, clk, alarm, playing, &labels);
    if (indoors && g.interior == INT_AMMU && shopUI == SH_AMMU && ammuSel < NW) {
        const Interior& I = ints[INT_AMMU];
        shopPreviewSpin += g_dt * 55.f;
        const Weapon& w = WEAPONS[ammuSel];
        float mz, my; gfx::gunMuzzle(w.model, mz, my);
        float sc = 1.35f / (mz + 0.25f);
        glPushMatrix(); glTranslatef(I.cx, 1.65f, I.cz + 2.6f); glRotatef(shopPreviewSpin, 0, 1, 0); glScalef(sc, sc, sc); glTranslatef(0, 0, -mz * 0.5f);
        gfx::drawGun(w.model);
        glPopMatrix();
    }
    if (useRT) rt::unbindScene();

    // ---- effects (unlit)
    glDisable(GL_LIGHTING);
    float pulse = 0.5f + 0.5f * sinf(clk * 4.f);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    if (!indoors) {
        for (const Spot& s : spots) {
            if (dist2(s.x, s.z, ex, ez) > 280.f) continue;
            glColor4f(s.r, s.g, s.b, 0.30f + 0.15f * pulse);
            box(s.x, 5.f, s.z, 1.8f, 10.f, 1.8f);
            float sx, sy;
            if (dist2(s.x, s.z, ex, ez) < 150.f && project(s.x, 11.f, s.z, sx, sy)) labels.push_back({sx, sy, s.name, 1.f, 1.f, 1.f});
        }
        if (playing) {
            float tx, tz, sx, sy;
            if (storyTarget(tx, tz)) { glColor4f(1.f, 0.9f, 0.1f, 0.35f + 0.2f * pulse); box(tx, 9.f, tz, 2.6f, 18.f, 2.6f); if (project(tx, 19.f, tz, sx, sy)) labels.push_back({sx, sy, "OBJECTIVE", 1.f, 0.9f, 0.2f}); }
            if (g.job.active) { glColor4f(0.2f, 1.f, 1.f, 0.35f + 0.2f * pulse); box(g.job.x, 7.f, g.job.z, 2.4f, 14.f, 2.4f); if (project(g.job.x, 15.f, g.job.z, sx, sy)) labels.push_back({sx, sy, "DELIVERY", 0.3f, 1.f, 1.f}); }
            if (wpOn) { glColor4f(1.f, 0.2f, 0.9f, 0.35f + 0.2f * pulse); box(wpx, 9.f, wpz, 2.0f, 18.f, 2.0f); if (project(wpx, 19.f, wpz, sx, sy)) labels.push_back({sx, sy, "WAYPOINT", 1.f, 0.4f, 0.9f}); }
        }
    }
    glDepthMask(GL_TRUE);
    if (night && !indoors) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glDepthMask(GL_FALSE);
        float a = (0.55f - day) * 0.55f;
        for (int i = 0; i < MAXCARS; i++) {
            const Car& c = cars[i];
            if (!c.used || c.dead || dist2(c.x, c.z, ex, ez) > 140.f) continue;
            glPushMatrix();
            glTranslatef(c.x, 0.17f, c.z); glRotatef(c.heading * 180.f / PI, 0, 1, 0);
            glBegin(GL_QUADS);
            glColor4f(1.f, 0.95f, 0.7f, a); glVertex3f(-0.9f, 0, 2.3f); glVertex3f(0.9f, 0, 2.3f);
            glColor4f(1.f, 0.95f, 0.7f, 0.f); glVertex3f(5.f, 0, 22.f); glVertex3f(-5.f, 0, 22.f);
            glEnd();
            glPopMatrix();
        }
        float nf = clampf(1.f - day * 1.8f, 0.f, 1.f);
        for (size_t i = 0; i + 3 < lamps.size(); i += 4) {   // warm pools of light under each street lamp
            if (dist2(lamps[i], lamps[i + 1], ex, ez) > 150.f) continue;
            glPushMatrix();
            glTranslatef(lamps[i] - lamps[i + 2] * 1.2f, 0.19f, lamps[i + 1] - lamps[i + 3] * 1.2f);
            glBegin(GL_TRIANGLE_FAN);
            glColor4f(1.f, 0.78f, 0.42f, 0.34f * nf); glVertex3f(0, 0, 0);
            glColor4f(1.f, 0.7f, 0.35f, 0.f);
            for (int k = 0; k <= 16; k++) glVertex3f(cosf(k * PI / 8.f) * 15.f, 0, sinf(k * PI / 8.f) * 15.f);
            glEnd();
            glPopMatrix();
        }
        glDepthMask(GL_TRUE);
        gfx::glowBegin(26.f);
        for (size_t i = 0; i + 3 < lamps.size(); i += 4) { if (dist2(lamps[i], lamps[i + 1], ex, ez) > 170.f) continue; glColor4f(1.f, 0.85f, 0.5f, 0.85f * nf); glVertex3f(lamps[i], 6.9f, lamps[i + 1]); }
        gfx::glowEnd();
        gfx::glowBegin(11.f);
        for (int i = 0; i < MAXCARS; i++) {
            const Car& c = cars[i];
            if (!c.used || c.dead || dist2(c.x, c.z, ex, ez) > 130.f) continue;
            float fx = sinf(c.heading), fz = cosf(c.heading), rx = -cosf(c.heading), rz = sinf(c.heading);
            for (int s = -1; s <= 1; s += 2) {
                glColor4f(1.f, 0.95f, 0.75f, 0.9f); glVertex3f(c.x + fx * 2.3f + rx * s * 0.68f, 0.85f, c.z + fz * 2.3f + rz * s * 0.68f);
                glColor4f(1.f, 0.1f, 0.1f, 0.8f); glVertex3f(c.x - fx * 2.3f + rx * s * 0.7f, 0.85f, c.z - fz * 2.3f + rz * s * 0.7f);
            }
        }
        gfx::glowEnd();
    }
    if (alarm) {
        gfx::glowBegin(30.f);
        bool a = sinf(clk * 14.f) > 0;
        for (int i = 0; i < MAXCARS; i++) {
            const Car& c = cars[i];
            if (!c.used || c.dead || c.kind != 1 || dist2(c.x, c.z, ex, ez) > 150.f) continue;
            float rx = -cosf(c.heading), rz = sinf(c.heading), fx = sinf(c.heading), fz = cosf(c.heading);
            glColor4f(1.f, 0.1f, 0.1f, a ? 0.9f : 0.15f); glVertex3f(c.x - rx * 0.4f - fx * 0.35f, 1.95f, c.z - rz * 0.4f - fz * 0.35f);
            glColor4f(0.1f, 0.2f, 1.f, a ? 0.15f : 0.9f); glVertex3f(c.x + rx * 0.4f - fx * 0.35f, 1.95f, c.z + rz * 0.4f - fz * 0.35f);
        }
        gfx::glowEnd();
    }
    glDisable(GL_BLEND);
    glPointSize(5.f);
    glBegin(GL_POINTS);
    for (const Particle& pt : parts) { float f = pt.life / pt.maxLife; glColor3f(pt.r * f + 0.1f, pt.g * f, pt.b * f); glVertex3f(pt.x, pt.y, pt.z); }
    glEnd();
    // bullets and muzzle flash
    if (!tracers.empty()) {
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glLineWidth(2.5f);
        glBegin(GL_LINES);
        for (const Tracer& t : tracers) { float a = clampf(t.life / 0.07f, 0.f, 1.f); glColor4f(1.f, 0.9f, 0.5f, a); glVertex3f(t.x0, t.y0, t.z0); glColor4f(1.f, 0.7f, 0.3f, a * 0.3f); glVertex3f(t.x1, t.y1, t.z1); }
        glEnd();
        glDisable(GL_BLEND);
    }
    if (playing && g.flash > 0.f && inv.equipped >= 0 && g.driving < 0) {
        float mz, my; gfx::gunMuzzle(WEAPONS[inv.equipped].model, mz, my);
        float yaw = aiming ? camYaw : g.heading;
        float mx = g.x + sinf(yaw) * (0.65f + mz), mzz = g.z + cosf(yaw) * (0.65f + mz);
        gfx::glowBegin(34.f); glColor4f(1.f, 0.85f, 0.4f, 0.95f); glVertex3f(mx, 1.38f, mzz); gfx::glowEnd();
    }
    // ---- finish the 3D picture: resolve MSAA, bloom, colour grade -> window
    if (useRT) rt::endScene((int)W, (int)H, P.bloom);

    // ------------------------------------------------------------ 2D ----
    begin2D();
    if (!playing) { drawMenu(W, H); end2D(); return; }
    for (const Label& l : labels) text(l.x - (float)l.s.size() * 4.2f, l.y, l.s, l.r, l.g, l.b);
    drawHud(W, H, spd, inCar);
    if (g.hurt > 0) rect(0, 0, W, H, 0.8f, 0.f, 0.f, clampf(g.hurt, 0.f, 0.3f));
    if (g.state == 1) { rect(0, 0, W, H, 0.3f, 0, 0, 0.5f); textBig(W * 0.5f - textWidthBig("WASTED") * 0.5f, H * 0.5f, "WASTED", 0.9f, 0.1f, 0.1f); }
    if (g.state == 2) {
        rect(0, 0, W, H, 0, 0, 0, 0.7f);
        std::string a = "EVICTED - GAME OVER";
        textBig(W * 0.5f - textWidthBig(a) * 0.5f, H * 0.5f - 10, a, 1.f, 0.3f, 0.3f);
        std::string b = "You ignored your bills. Press R to start over, ESC for the menu.";
        text(W * 0.5f - textWidth(b) * 0.5f, H * 0.5f + 30, b, 1, 1, 1);
    }
    if (g.paused) { rect(0, 0, W, H, 0, 0, 0, 0.5f); textBig(W * 0.5f - textWidthBig("PAUSED") * 0.5f, H * 0.5f, "PAUSED", 1, 1, 1); }
    drawDialog(W, H);
    if (mapOpen) drawBigMap(W, H);
    if (phone.open) drawPhone(W, H);
    if (wheelOpen) drawWheel(W, H);
    if (shopUI) drawShops(W, H);
    if (pauseMenu) drawPause(W, H);
    else if (settingsOpen) drawSettings(W, H);
    end2D();
}

// ----------------------------------------------------------------- main ----
#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    loadSettings();
    if (!init("Sample", 1280, 720)) {
        MessageBoxA(nullptr, "Could not create an OpenGL window.", "LiteEngine", MB_OK | MB_ICONERROR);
        return 1;
    }
    au::start();
    au::setupCarSounds();   // creates the 'cars sound' folder with start_engine.wav and car_sound.wav
    {
        bool all = loadModernGL([](const char* n) -> void* { return (void*)wglGetProcAddress(n); });
        rt::S().wantSamples = cfg().msaa;
        bool good = all && rt::init();
        if (!good) {
            if (!all) rt::S().log += "Some OpenGL functions are missing (the driver is older than OpenGL 3.0).\n";
            rt::S().ok = false;
            rt::writeLog("sample_gl_log.txt");
        }
        rtAvailable = good;
        gfx::hooks().unlitBegin = &rt::unlitBegin;
        gfx::hooks().unlitEnd = &rt::unlitEnd;
    }
    loadOBJ("assets/car.obj", gfx::carModel(), 4.4f);  // optional: drop your own model here
    buildWorld();
    buildInteriors();
    resetGame();
    scene = SC_INTRO; introT = 0.f;
    applySettings();
    float dt = 0.016f;
    while (pump(dt)) {
        update(dt);
        render();
        present();
    }
    setMouseCapture(false);
    saveSettings();
    au::stop();
    net::stop();
    return 0;
}
#endif  // _WIN32
