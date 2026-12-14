// ============================================================================
//  LiteEngine characters and weapons
//  * articulated human: lofted torso, tapered rounded limbs, detailed head
//    (eyes, nose, ears, hair styles, beard, cap), clothing, shoes
//  * animation: idle breathing, walk, run, aim (one or two handed), hands up,
//    collapse / lying, plus free arm angles for gym moves and punches
//  * 9 procedural weapons: pistol, glock, revolver, desert hawk, micro smg,
//    ak-47, pump shotgun, combat shotgun, sniper rifle
//  All geometry is code - swap in real models later with model.h if you like.
// ============================================================================
#pragma once
#include "gfx.h"
#include <cmath>

namespace lite {
namespace gfx {

// ------------------------------------------------------------ primitives ---
// tapered limb hanging along -Y from the joint at the origin, rounded at the end
inline void limb(float r0, float r1, float len, int seg = 10) {
    float slope = (r0 - r1) / len;
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= seg; i++) {
        float a = 2 * PI * i / seg, x = cosf(a), z = sinf(a);
        glNormal3f(x, slope, z);
        glVertex3f(r0 * x, 0, r0 * z);
        glVertex3f(r1 * x, -len, r1 * z);
    }
    glEnd();
    glPushMatrix(); glTranslatef(0, -len, 0); sphere(r1, 8, 5); glPopMatrix();
}
inline void cylZ(float r, float len, int seg = 8) {  // cylinder along +Z from z=0 to z=len
    glPushMatrix();
    glRotatef(90.f, 1, 0, 0);
    cylY(r, len, seg);
    glPopMatrix();
}
struct Ring { float y, rx, rz, oz; };
// smooth shape through elliptical cross-sections (torso, pelvis)
inline void loft(const Ring* r, int n, int seg = 14) {
    for (int i = 0; i + 1 < n; i++) {
        glBegin(GL_QUAD_STRIP);
        for (int j = 0; j <= seg; j++) {
            float a = 2 * PI * j / seg, c = cosf(a), s = sinf(a);
            glNormal3f(c, 0.15f, s);
            glVertex3f(r[i].rx * c, r[i].y, r[i].rz * s + r[i].oz);
            glNormal3f(c, 0.15f, s);
            glVertex3f(r[i + 1].rx * c, r[i + 1].y, r[i + 1].rz * s + r[i + 1].oz);
        }
        glEnd();
    }
    // caps
    for (int e = 0; e < 2; e++) {
        const Ring& q = e == 0 ? r[0] : r[n - 1];
        glBegin(GL_TRIANGLE_FAN);
        glNormal3f(0, e == 0 ? -1.f : 1.f, 0);
        glVertex3f(0, q.y, q.oz);
        for (int j = 0; j <= seg; j++) { float a = 2 * PI * j / seg; glVertex3f(q.rx * cosf(a), q.y, q.rz * sinf(a) + q.oz); }
        glEnd();
    }
}

// ------------------------------------------------------------------ guns ---
inline void gunPart(float cx, float cy, float cz, float sx, float sy, float sz, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    box(cx, cy, cz, sx, sy, sz);
}
// muzzle position (z forward, y up) of each gun in its own model space
inline void gunMuzzle(int id, float& z, float& y) {
    static const float Z[9] = {0.19f, 0.19f, 0.20f, 0.27f, 0.22f, 0.74f, 0.72f, 0.62f, 1.02f};
    static const float Y[9] = {0.03f, 0.03f, 0.035f, 0.035f, 0.04f, 0.05f, 0.045f, 0.045f, 0.05f};
    z = Z[id % 9]; y = Y[id % 9];
}
// barrel points along +Z, the grip is at the origin and hangs down (-Y)
inline void drawGun(int id) {
    const float M = 0.28f;  // metal shininess (vertex alpha)
    switch (id % 9) {
    case 0:  // pistol (1911 style)
        gunPart(0, -0.045f, -0.012f, 0.032f, 0.11f, 0.045f, 0.30f, 0.2f, 0.12f, 1.f);   // wooden grip
        gunPart(0, 0.028f, 0.075f, 0.03f, 0.036f, 0.21f, 0.55f, 0.56f, 0.6f, M);          // slide
        gunPart(0, 0.0f, 0.04f, 0.026f, 0.03f, 0.1f, 0.2f, 0.2f, 0.22f, M);               // frame
        gunPart(0, -0.012f, 0.058f, 0.008f, 0.02f, 0.045f, 0.12f, 0.12f, 0.12f, 0.6f);    // trigger guard
        break;
    case 1:  // glock
        gunPart(0, -0.05f, -0.01f, 0.034f, 0.115f, 0.05f, 0.08f, 0.08f, 0.09f, 0.85f);
        gunPart(0, 0.03f, 0.08f, 0.03f, 0.04f, 0.2f, 0.16f, 0.16f, 0.18f, 0.45f);
        gunPart(0, 0.003f, 0.05f, 0.028f, 0.03f, 0.11f, 0.08f, 0.08f, 0.09f, 0.85f);
        gunPart(0, -0.013f, 0.065f, 0.008f, 0.022f, 0.05f, 0.06f, 0.06f, 0.07f, 0.85f);
        break;
    case 2:  // revolver
        gunPart(0, -0.05f, -0.03f, 0.03f, 0.105f, 0.045f, 0.35f, 0.2f, 0.1f, 1.f);
        gunPart(0, 0.02f, 0.0f, 0.03f, 0.055f, 0.09f, 0.5f, 0.5f, 0.55f, M);
        glPushMatrix(); glTranslatef(0, 0.03f, -0.005f); glColor4f(0.45f, 0.45f, 0.5f, M); cylZ(0.036f, 0.06f, 10); glPopMatrix();
        glPushMatrix(); glTranslatef(0, 0.04f, 0.05f); glColor4f(0.5f, 0.5f, 0.55f, M); cylZ(0.012f, 0.15f, 8); glPopMatrix();
        gunPart(0, 0.058f, -0.04f, 0.012f, 0.03f, 0.03f, 0.3f, 0.3f, 0.32f, M);
        break;
    case 3:  // desert hawk
        gunPart(0, -0.05f, -0.01f, 0.038f, 0.12f, 0.055f, 0.1f, 0.1f, 0.1f, 0.8f);
        gunPart(0, 0.033f, 0.1f, 0.038f, 0.05f, 0.27f, 0.72f, 0.73f, 0.78f, 0.15f);
        gunPart(0, 0.003f, 0.05f, 0.034f, 0.03f, 0.12f, 0.6f, 0.6f, 0.64f, 0.2f);
        gunPart(0, 0.063f, 0.1f, 0.012f, 0.012f, 0.25f, 0.25f, 0.25f, 0.27f, 0.3f);
        break;
    case 4:  // micro smg
        gunPart(0, 0.035f, 0.08f, 0.04f, 0.07f, 0.2f, 0.12f, 0.12f, 0.13f, 0.5f);
        gunPart(0, -0.06f, -0.015f, 0.032f, 0.09f, 0.045f, 0.08f, 0.08f, 0.08f, 0.9f);
        gunPart(0, -0.075f, 0.06f, 0.026f, 0.15f, 0.04f, 0.1f, 0.1f, 0.1f, 0.7f);
        glPushMatrix(); glTranslatef(0, 0.04f, 0.18f); glColor4f(0.2f, 0.2f, 0.22f, M); cylZ(0.012f, 0.06f, 8); glPopMatrix();
        gunPart(0, 0.04f, -0.12f, 0.01f, 0.012f, 0.14f, 0.2f, 0.2f, 0.2f, M);
        break;
    case 5:  // AK-47
        gunPart(0, 0.025f, 0.16f, 0.042f, 0.07f, 0.32f, 0.15f, 0.15f, 0.16f, M);              // receiver
        gunPart(0, 0.022f, 0.46f, 0.046f, 0.055f, 0.2f, 0.45f, 0.24f, 0.1f, 1.f);              // wood handguard
        glPushMatrix(); glTranslatef(0, 0.05f, 0.5f); glColor4f(0.2f, 0.2f, 0.22f, M); cylZ(0.011f, 0.24f, 8); glPopMatrix();  // barrel
        glPushMatrix(); glTranslatef(0, 0.075f, 0.35f); glColor4f(0.2f, 0.2f, 0.22f, M); cylZ(0.009f, 0.2f, 8); glPopMatrix();  // gas tube
        gunPart(0, 0.085f, 0.72f, 0.008f, 0.04f, 0.01f, 0.2f, 0.2f, 0.2f, M);                  // front sight
        glPushMatrix(); glTranslatef(0, -0.02f, 0.2f); glRotatef(14.f, 1, 0, 0); gunPart(0, -0.07f, 0, 0.03f, 0.15f, 0.05f, 0.1f, 0.1f, 0.1f, 0.5f); glPopMatrix();  // magazine
        glPushMatrix(); glTranslatef(0, -0.12f, 0.2f); glRotatef(28.f, 1, 0, 0); gunPart(0, -0.03f, 0.01f, 0.03f, 0.08f, 0.05f, 0.1f, 0.1f, 0.1f, 0.5f); glPopMatrix();
        gunPart(0, -0.055f, 0.02f, 0.032f, 0.1f, 0.04f, 0.4f, 0.22f, 0.1f, 1.f);                // pistol grip
        gunPart(0, -0.005f, -0.19f, 0.042f, 0.1f, 0.26f, 0.45f, 0.24f, 0.1f, 1.f);              // wood stock
        break;
    case 6:  // pump shotgun
        gunPart(0, 0.02f, 0.1f, 0.042f, 0.075f, 0.22f, 0.16f, 0.16f, 0.17f, M);
        glPushMatrix(); glTranslatef(0, 0.045f, 0.2f); glColor4f(0.2f, 0.2f, 0.22f, M); cylZ(0.016f, 0.52f, 9); glPopMatrix();
        glPushMatrix(); glTranslatef(0, 0.0f, 0.22f); glColor4f(0.2f, 0.2f, 0.22f, M); cylZ(0.014f, 0.4f, 9); glPopMatrix();
        gunPart(0, -0.002f, 0.36f, 0.05f, 0.045f, 0.17f, 0.42f, 0.22f, 0.1f, 1.f);
        gunPart(0, -0.045f, 0.02f, 0.032f, 0.09f, 0.04f, 0.4f, 0.22f, 0.1f, 1.f);
        gunPart(0, -0.01f, -0.2f, 0.042f, 0.11f, 0.3f, 0.42f, 0.22f, 0.1f, 1.f);
        break;
    case 7:  // combat shotgun
        gunPart(0, 0.025f, 0.1f, 0.046f, 0.085f, 0.28f, 0.09f, 0.09f, 0.1f, 0.5f);
        glPushMatrix(); glTranslatef(0, 0.05f, 0.24f); glColor4f(0.12f, 0.12f, 0.13f, M); cylZ(0.017f, 0.4f, 9); glPopMatrix();
        gunPart(0, -0.012f, 0.4f, 0.05f, 0.05f, 0.14f, 0.1f, 0.1f, 0.1f, 0.8f);
        gunPart(0, -0.06f, 0.04f, 0.034f, 0.11f, 0.045f, 0.08f, 0.08f, 0.08f, 0.9f);
        gunPart(0, -0.075f, 0.2f, 0.04f, 0.13f, 0.09f, 0.08f, 0.08f, 0.08f, 0.8f);
        gunPart(0, 0.0f, -0.17f, 0.036f, 0.09f, 0.2f, 0.09f, 0.09f, 0.1f, 0.8f);
        break;
    default:  // 8: sniper rifle
        gunPart(0, 0.025f, 0.12f, 0.042f, 0.075f, 0.34f, 0.2f, 0.24f, 0.18f, 0.5f);
        glPushMatrix(); glTranslatef(0, 0.05f, 0.3f); glColor4f(0.15f, 0.15f, 0.16f, M); cylZ(0.014f, 0.72f, 9); glPopMatrix();
        glPushMatrix(); glTranslatef(0, 0.11f, 0.05f); glColor4f(0.08f, 0.08f, 0.09f, 0.3f); cylZ(0.03f, 0.26f, 10); glPopMatrix();  // scope
        gunPart(0, 0.075f, 0.065f, 0.012f, 0.04f, 0.012f, 0.1f, 0.1f, 0.1f, 0.5f);
        gunPart(0, 0.075f, 0.25f, 0.012f, 0.04f, 0.012f, 0.1f, 0.1f, 0.1f, 0.5f);
        gunPart(0, -0.06f, 0.15f, 0.028f, 0.1f, 0.04f, 0.08f, 0.08f, 0.08f, 0.9f);
        gunPart(0, -0.005f, -0.2f, 0.045f, 0.12f, 0.3f, 0.22f, 0.26f, 0.2f, 1.f);
        break;
    }
}

// ----------------------------------------------------------------- humans ---
struct HumanLook {
    float shirt[3] = {0.25f, 0.32f, 0.45f}, pants[3] = {0.1f, 0.12f, 0.2f}, hair[3] = {0.08f, 0.06f, 0.05f}, shoe[3] = {0.1f, 0.1f, 0.1f};
    int skin = 0;       // 0..3
    int hairStyle = 0;  // 0 short, 1 long, 2 bald, 3 afro, 4 cap
    bool jacket = false, beard = false;
    float scale = 1.f, bulk = 1.f;  // bulk widens the body (gym strength)
};
struct HumanPose {
    float phase = 0, walk = 0, run = 0, aim = 0, handsUp = 0, lie = 0, lean = 0, t = 0;
    bool armOverride = false;
    float armR = 0, armL = 0, elbowR = 0, elbowL = 0;  // degrees (negative = forward / up)
    int weapon = -1;
    bool twoHanded = false;
    float bodyY = 0;  // lift the body (pull-ups, jumps)
};
static const float SKIN[4][3] = {{0.93f, 0.76f, 0.62f}, {0.80f, 0.58f, 0.42f}, {0.58f, 0.40f, 0.29f}, {0.40f, 0.28f, 0.21f}};

inline void drawHuman(const HumanLook& L, const HumanPose& P) {
    const float* sk = SKIN[L.skin & 3];
    float amp = 36.f * P.walk + 26.f * P.run;
    float sw = sinf(P.phase);
    float thigh[2], knee[2];  // [0] = character's right leg (x<0), [1] = left leg
    thigh[0] = sw * amp; thigh[1] = -sw * amp;
    knee[0] = fmaxf(0.f, -sinf(P.phase + 0.8f)) * (30.f * P.walk + 45.f * P.run);
    knee[1] = fmaxf(0.f, sinf(P.phase + 0.8f)) * (30.f * P.walk + 45.f * P.run);
    if (P.lie > 0.5f) { thigh[0] = 6.f; thigh[1] = -8.f; knee[0] = knee[1] = 8.f; }
    float breathe = 1.f + 0.012f * sinf(P.t * 2.2f);
    float b = L.bulk;

    glPushMatrix();
    glScalef(L.scale, L.scale, L.scale);
    glTranslatef(0, P.bodyY, 0);
    if (P.lie > 0.001f) {  // collapse: pivot about the hips and lower the body to the ground
        glTranslatef(0, -(0.92f - 0.16f) * P.lie, 0);
        glTranslatef(0, 0.92f, 0); glRotatef(-90.f * P.lie, 1, 0, 0); glTranslatef(0, -0.92f, 0);
    }
    // ---- legs
    for (int s = 0; s < 2; s++) {
        float sx = s == 0 ? -0.095f * b : 0.095f * b;
        glPushMatrix();
        glTranslatef(sx, 0.9f, 0);
        glRotatef(thigh[s], 1, 0, 0);
        glColor4f(L.pants[0], L.pants[1], L.pants[2], 1.f);
        limb(0.082f * b, 0.062f * b, 0.44f);
        glTranslatef(0, -0.44f, 0);
        glRotatef(knee[s], 1, 0, 0);
        limb(0.062f * b, 0.048f, 0.42f);
        glTranslatef(0, -0.42f, 0);
        glColor4f(L.shoe[0], L.shoe[1], L.shoe[2], 0.7f);
        box(0, -0.035f, 0.07f, 0.1f, 0.075f, 0.27f);
        glColor4f(0.85f, 0.85f, 0.85f, 1.f);
        box(0, -0.075f, 0.07f, 0.105f, 0.018f, 0.275f);
        glPopMatrix();
    }
    // ---- pelvis
    glColor4f(L.pants[0], L.pants[1], L.pants[2], 1.f);
    { const Ring hips[] = {{0.84f, 0.15f * b, 0.1f * b, 0}, {0.93f, 0.17f * b, 0.115f * b, 0}, {1.02f, 0.155f * b, 0.105f * b, 0}}; loft(hips, 3); }
    // ---- torso (leans forward when running)
    glPushMatrix();
    glTranslatef(0, 0.98f, 0);
    glRotatef(P.lean + 9.f * P.run, 1, 0, 0);
    glScalef(1.f, breathe, 1.f);
    glColor4f(L.shirt[0], L.shirt[1], L.shirt[2], 1.f);
    { const Ring torso[] = {{0.0f, 0.15f * b, 0.1f * b, 0}, {0.16f, 0.155f * b, 0.105f * b, 0}, {0.36f, 0.2f * b, 0.125f * b, 0.005f}, {0.52f, 0.235f * b, 0.115f * b, 0}, {0.6f, 0.2f * b, 0.1f * b, 0}, {0.64f, 0.07f, 0.065f, 0}}; loft(torso, 6); }
    if (L.jacket) {  // jacket trim + collar
        glColor4f(L.shirt[0] * 0.55f, L.shirt[1] * 0.55f, L.shirt[2] * 0.55f, 0.9f);
        box(0, 0.3f, 0.118f * b, 0.035f, 0.5f, 0.012f);
        box(0, 0.62f, 0.0f, 0.2f, 0.035f, 0.17f);
    }
    // neck + head
    glColor3fv(sk);
    glPushMatrix(); glTranslatef(0, 0.62f, 0); cylY(0.045f, 0.1f, 8); glPopMatrix();
    glPushMatrix();
    glTranslatef(0, 0.83f, 0.01f);
    glPushMatrix(); glScalef(1.f, 1.2f, 1.08f); sphere(0.1f, 12, 8); glPopMatrix();
    glPushMatrix(); glTranslatef(0, -0.065f, 0.025f); glScalef(0.9f, 0.7f, 0.9f); sphere(0.075f, 8, 5); glPopMatrix();  // jaw
    glColor3fv(sk); glPushMatrix(); glTranslatef(0, -0.005f, 0.105f); glScalef(0.7f, 1.f, 1.3f); sphere(0.02f, 6, 4); glPopMatrix();  // nose
    for (int s = -1; s <= 1; s += 2) {
        glColor3fv(sk); glPushMatrix(); glTranslatef(s * 0.098f, 0.0f, -0.005f); glScalef(0.4f, 1.f, 0.7f); sphere(0.03f, 6, 4); glPopMatrix();  // ears
        glColor4f(0.96f, 0.96f, 0.96f, 1.f); glPushMatrix(); glTranslatef(s * 0.037f, 0.028f, 0.088f); glScalef(1.f, 0.7f, 0.5f); sphere(0.017f, 6, 4); glPopMatrix();
        glColor4f(0.08f, 0.05f, 0.03f, 1.f); glPushMatrix(); glTranslatef(s * 0.037f, 0.028f, 0.097f); sphere(0.008f, 5, 3); glPopMatrix();
        glColor4f(L.hair[0] * 0.8f, L.hair[1] * 0.8f, L.hair[2] * 0.8f, 1.f); box(s * 0.037f, 0.055f, 0.092f, 0.04f, 0.007f, 0.012f);  // brows
    }
    glColor4f(0.45f, 0.18f, 0.16f, 1.f); box(0, -0.05f, 0.098f, 0.04f, 0.008f, 0.01f);  // mouth
    // hair
    glColor4f(L.hair[0], L.hair[1], L.hair[2], 0.9f);
    if (L.hairStyle == 0 || L.hairStyle == 1) {
        glPushMatrix(); glTranslatef(0, 0.035f, -0.015f); glScalef(1.06f, 0.82f, 1.12f); sphere(0.105f, 10, 6); glPopMatrix();
        if (L.hairStyle == 1) box(0, -0.06f, -0.075f, 0.17f, 0.2f, 0.05f);
    } else if (L.hairStyle == 3) {
        glPushMatrix(); glTranslatef(0, 0.045f, -0.01f); sphere(0.145f, 10, 7); glPopMatrix();
    } else if (L.hairStyle == 4) {
        glColor4f(L.shirt[0] * 0.8f, L.shirt[1] * 0.8f, L.shirt[2] * 0.8f, 1.f);
        glPushMatrix(); glTranslatef(0, 0.045f, -0.01f); glScalef(1.06f, 0.75f, 1.1f); sphere(0.108f, 10, 6); glPopMatrix();
        box(0, 0.04f, 0.12f, 0.15f, 0.012f, 0.09f);
    }
    if (L.beard) { glColor4f(L.hair[0], L.hair[1], L.hair[2], 0.9f); glPushMatrix(); glTranslatef(0, -0.075f, 0.05f); glScalef(1.f, 0.7f, 0.8f); sphere(0.07f, 8, 5); glPopMatrix(); }
    glPopMatrix();  // head
    // ---- arms
    float shR, shL, elR, elL, yawL = 0, yawR = 0;
    float armSw = -sw * 0.95f;
    shR = -thigh[0] * 0.9f * (P.walk + P.run > 0 ? 1.f : 0.f) - 2.f; shL = -thigh[1] * 0.9f * (P.walk + P.run > 0 ? 1.f : 0.f) + 2.f;
    (void)armSw;
    elR = -(12.f + 28.f * P.run); elL = -(12.f + 28.f * P.run);
    if (P.walk + P.run < 0.01f) { shR = -3.f + 2.f * sinf(P.t * 1.6f); shL = 3.f - 2.f * sinf(P.t * 1.6f); elR = elL = -8.f; }
    if (P.aim > 0.001f) {
        float a = P.aim;
        shR = shR * (1 - a) + (-88.f) * a; elR = elR * (1 - a) + (-6.f) * a; yawR = 9.f * a;
        if (P.twoHanded) { shL = shL * (1 - a) + (-78.f) * a; elL = elL * (1 - a) + (-12.f) * a; yawL = -5.f * a; }
    }
    if (P.handsUp > 0.001f) {
        float a = P.handsUp;
        shR = shR * (1 - a) + (-160.f) * a; shL = shL * (1 - a) + (-160.f) * a; elR = elR * (1 - a) + (-18.f) * a; elL = elL * (1 - a) + (-18.f) * a;
    }
    if (P.armOverride) { shR = P.armR; shL = P.armL; elR = P.elbowR; elL = P.elbowL; yawR = yawL = 0; }
    for (int s = 0; s < 2; s++) {
        bool right = (s == 0);
        float sx = right ? -0.245f * b : 0.245f * b;
        glPushMatrix();
        glTranslatef(sx, 0.56f, 0);
        glRotatef(right ? yawR : yawL, 0, 1, 0);
        glRotatef(right ? shR : shL, 1, 0, 0);
        glRotatef(right ? 4.f : -4.f, 0, 0, 1);
        glColor4f(L.shirt[0], L.shirt[1], L.shirt[2], 1.f);
        limb(0.058f * b, 0.046f * b, 0.28f);
        glTranslatef(0, -0.28f, 0);
        glRotatef(right ? elR : elL, 1, 0, 0);
        if (L.jacket) glColor4f(L.shirt[0], L.shirt[1], L.shirt[2], 1.f); else glColor3fv(sk);
        limb(0.046f * b, 0.036f, 0.27f);
        glTranslatef(0, -0.27f, 0);
        glColor3fv(sk);
        glPushMatrix(); glScalef(1.f, 1.2f, 0.8f); sphere(0.042f, 8, 5); glPopMatrix();
        if (right && P.weapon >= 0) {  // gun in the right hand
            glPushMatrix();
            glTranslatef(0, -0.02f, 0.0f);
            glRotatef(90.f, 1, 0, 0);
            drawGun(P.weapon);
            glPopMatrix();
        }
        glPopMatrix();
    }
    glPopMatrix();  // torso
    glPopMatrix();  // character
}

}  // namespace gfx
}  // namespace lite
