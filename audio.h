// ============================================================================
//  LiteEngine audio - everything is synthesized in code (no sound files needed)
//  * software mixer (mono, 22050 Hz, 16-bit)
//  * one-shot sound effects, engine hum, police siren, 3 music "radio stations"
//  * Windows output through waveOut (winmm) on a background thread
// ============================================================================
#pragma once
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include <cstdio>
#include <cstring>
#include <string>
#ifdef _WIN32
#else
#include <sys/stat.h>
#endif
#ifdef _WIN32
#include "engine.h"
#include <mmsystem.h>
#ifdef _MSC_VER
#pragma comment(lib, "winmm.lib")
#endif
#endif

namespace lite {
namespace audio {

const int RATE = 22050;
const float TAU = 6.2831853f;

enum Sfx { SFX_SHOT, SFX_HIT, SFX_EXPLODE, SFX_HORN, SFX_CLICK, SFX_HOVER, SFX_RING, SFX_MSG, SFX_CASH, SFX_DOOR,
           SFX_RIFLE, SFX_SHOTGUN, SFX_RELOAD, SFX_EMPTY, SFX_PUNCH, SFX_REGISTER, SFX_EAT, SFX_CLANK, SFX_CHIME, SFX_COUNT };

struct Voice { const std::vector<short>* s = nullptr; size_t pos = 0; float vol = 1.f; volatile bool active = false; };

struct Mixer {
    std::vector<short> sfx[SFX_COUNT];
    Voice voices[16];
    // live parameters (written by the game thread, read by the audio thread)
    volatile float engineVol = 0.f, enginePitch = 0.f, sirenVol = 0.f;
    volatile int station = 1;  // 0 = off
    volatile float musicVol = 0.35f, master = 0.85f, sfxVol = 1.f, engineGain = 0.7f;
    std::vector<short> engineLoop, startSnd;  // loaded from the 'cars sound' folder
    float loopPos = 0.f;
    float enginePhase = 0.f, sirenPhase = 0.f, sirenLfo = 0.f;
    double musicT = 0.0;
    float oscPhase[4] = {0, 0, 0, 0};
    uint32_t rng = 12345u;
    bool ready = false;
};
inline Mixer& M() { static Mixer m; return m; }

inline float noise() {
    Mixer& m = M();
    m.rng = m.rng * 1664525u + 1013904223u;
    return ((m.rng >> 8) & 0xFFFF) / 32768.f - 1.f;
}
inline short toS(float v) {
    if (v > 1.f) v = 1.f;
    if (v < -1.f) v = -1.f;
    return (short)(v * 32000.f);
}

// ---------------------------------------------------------------- sfx ----
inline void makeSfx() {
    Mixer& m = M();
    auto gen = [&](Sfx id, float secs, float (*fn)(float t, float n)) {
        int n = (int)(secs * RATE);
        m.sfx[id].resize(n);
        for (int i = 0; i < n; i++) m.sfx[id][i] = toS(fn(i / (float)RATE, secs));
    };
    gen(SFX_SHOT, 0.30f, [](float t, float) { float e = expf(-t * 18.f); return (noise() * 0.8f + sinf(TAU * 90.f * t) * 0.6f) * e; });
    gen(SFX_HIT, 0.12f, [](float t, float) { float e = expf(-t * 35.f); return (noise() * 0.7f + sinf(TAU * 140.f * t) * 0.3f) * e; });
    gen(SFX_EXPLODE, 1.4f, [](float t, float) {
        static float lp = 0.f;
        lp += (noise() - lp) * 0.08f;
        return (lp * 2.4f + sinf(TAU * 45.f * t) * 0.5f) * expf(-t * 2.6f);
    });
    gen(SFX_HORN, 0.55f, [](float t, float d) {
        float e = (t < 0.03f ? t / 0.03f : 1.f) * (t > d - 0.08f ? (d - t) / 0.08f : 1.f);
        return (sinf(TAU * 392.f * t) + 0.7f * sinf(TAU * 494.f * t) + 0.3f * sinf(TAU * 784.f * t)) * 0.3f * e;
    });
    gen(SFX_CLICK, 0.05f, [](float t, float) { return sinf(TAU * 1100.f * t) * expf(-t * 70.f) * 0.7f; });
    gen(SFX_HOVER, 0.04f, [](float t, float) { return sinf(TAU * 700.f * t) * expf(-t * 90.f) * 0.35f; });
    gen(SFX_RING, 1.0f, [](float t, float) {
        float on = (fmodf(t, 0.5f) < 0.38f) ? 1.f : 0.f;
        return (sinf(TAU * 440.f * t) + sinf(TAU * 480.f * t)) * 0.25f * on;
    });
    gen(SFX_MSG, 0.5f, [](float t, float) {
        float f = t < 0.18f ? 880.f : 1175.f;
        float lt = t < 0.18f ? t : t - 0.18f;
        return sinf(TAU * f * t) * expf(-lt * 9.f) * 0.5f;
    });
    gen(SFX_CASH, 0.35f, [](float t, float) {
        float f = t < 0.1f ? 1200.f : 1800.f;
        float lt = t < 0.1f ? t : t - 0.1f;
        return sinf(TAU * f * t) * expf(-lt * 12.f) * 0.45f;
    });
    gen(SFX_DOOR, 0.15f, [](float t, float) { return (noise() * 0.5f + sinf(TAU * 110.f * t) * 0.5f) * expf(-t * 30.f); });
    gen(SFX_RIFLE, 0.28f, [](float t, float) { float e = expf(-t * 22.f); return (noise() * 0.9f + sinf(TAU * 140.f * t) * 0.5f + sinf(TAU * 55.f * t) * 0.5f) * e; });
    gen(SFX_SHOTGUN, 0.55f, [](float t, float) { float e = expf(-t * 8.f); return (noise() * 1.0f + sinf(TAU * 70.f * t) * 0.8f) * e; });
    gen(SFX_RELOAD, 0.4f, [](float t, float) {
        float c1 = (t > 0.02f && t < 0.06f) ? 1.f : 0.f, c2 = (t > 0.22f && t < 0.27f) ? 1.f : 0.f;
        return (noise() * 0.5f + sinf(TAU * 1700.f * t) * 0.35f) * (c1 * expf(-(t - 0.02f) * 60.f) + c2 * expf(-(t - 0.22f) * 50.f));
    });
    gen(SFX_EMPTY, 0.07f, [](float t, float) { return sinf(TAU * 1300.f * t) * expf(-t * 80.f) * 0.5f + noise() * 0.1f * expf(-t * 90.f); });
    gen(SFX_PUNCH, 0.16f, [](float t, float) { return (sinf(TAU * 95.f * t) * 0.8f + noise() * 0.4f) * expf(-t * 28.f); });
    gen(SFX_REGISTER, 0.8f, [](float t, float) {
        float click = (t < 0.05f) ? noise() * 0.5f * (1.f - t / 0.05f) : 0.f;
        float bell = (t > 0.08f) ? (sinf(TAU * 2093.f * t) + 0.6f * sinf(TAU * 3135.f * t)) * expf(-(t - 0.08f) * 6.f) * 0.35f : 0.f;
        return click + bell;
    });
    gen(SFX_EAT, 0.45f, [](float t, float) {
        float b = fmodf(t, 0.15f);
        return noise() * 0.6f * expf(-b * 45.f) * (t < 0.42f ? 1.f : 0.f);
    });
    gen(SFX_CLANK, 0.45f, [](float t, float) { return (sinf(TAU * 620.f * t) + 0.7f * sinf(TAU * 1180.f * t) + 0.4f * sinf(TAU * 1730.f * t)) * expf(-t * 12.f) * 0.35f; });
    gen(SFX_CHIME, 0.9f, [](float t, float) {
        float f = t < 0.35f ? 659.f : 523.f;
        float lt = t < 0.35f ? t : t - 0.35f;
        return sinf(TAU * f * t) * expf(-lt * 5.f) * 0.45f;
    });
    m.ready = true;
}

inline void play(Sfx id, float vol = 1.f) {
    Mixer& m = M();
    if (!m.ready) return;
    for (int i = 0; i < 16; i++)
        if (!m.voices[i].active) {
            Voice& v = m.voices[i];
            v.s = &m.sfx[id]; v.pos = 0; v.vol = vol * m.sfxVol; v.active = true;
            return;
        }
}

// ------------------------------------------------------------- music -----
// Three stations. Each: bpm, 4 chord roots (MIDI), 32-step lead pattern (semitones above root, -99 = rest)
struct Station { const char* name; const char* track; float bpm; int roots[4]; int lead[32]; int kick; int minor; };
static const Station STATIONS[3] = {
    {"LITE FM", "Downtown Rush - The Blocks", 124.f, {57, 53, 48, 55},
     {12, -99, 16, -99, 19, -99, 16, 12, 14, -99, 17, -99, 21, -99, 17, 14, 12, -99, 16, -99, 19, 24, 19, 16, 14, -99, 12, -99, 11, -99, 14, -99}, 1, 0},
    {"NIGHT DRIVE", "Neon Overpass - Kora", 100.f, {57, 53, 60, 55},
     {12, -99, -99, 15, -99, 19, -99, -99, 17, -99, -99, 14, -99, 17, -99, -99, 15, -99, -99, 19, -99, 22, -99, 19, 17, -99, 15, -99, 14, -99, -99, -99}, 1, 1},
    {"CHILL ROADS", "Slow Lane - Moon Cafe", 78.f, {60, 57, 53, 55},
     {16, -99, 12, -99, 14, -99, -99, -99, 12, -99, 9, -99, 11, -99, -99, -99, 14, -99, 16, -99, 19, -99, -99, -99, 16, -99, 14, -99, 12, -99, -99, -99}, 0, 0}};

inline float midiHz(int n) { return 440.f * powf(2.f, (n - 69) / 12.f); }
inline float saw(float ph) { return 2.f * (ph - floorf(ph)) - 1.f; }
inline float tri(float ph) { return fabsf(4.f * (ph - floorf(ph)) - 2.f) - 1.f; }
inline float sqr(float ph) { return (ph - floorf(ph)) < 0.5f ? 1.f : -1.f; }

inline float musicSample(Mixer& m, int st) {
    const Station& S = STATIONS[st - 1];
    double beat = m.musicT * S.bpm / 60.0;
    int step = (int)(beat * 2.0);        // eighth notes
    float within = (float)(beat * 2.0 - step);  // 0..1 inside the step
    int bar = (step / 8) % 4;
    int root = S.roots[bar];
    float stepSec = 30.f / S.bpm;
    float tin = within * stepSec;
    float out = 0.f;
    // bass: root note, octave down, plucked on every 2nd eighth
    {
        float f = midiHz(root - 24);
        m.oscPhase[0] += f / RATE;
        float env = expf(-tin * 4.f) * ((step % 2 == 0) ? 1.f : 0.f);
        out += (sqr(m.oscPhase[0]) * 0.5f + saw(m.oscPhase[0]) * 0.3f) * env * 0.35f;
    }
    // pad chord (root, third, fifth)
    {
        int third = S.minor ? 3 : 4;
        float fa = midiHz(root), fb = midiHz(root + third), fc = midiHz(root + 7);
        m.oscPhase[1] += fa / RATE;
        m.oscPhase[2] += fb / RATE;
        m.oscPhase[3] += fc / RATE;
        out += (tri(m.oscPhase[1]) + tri(m.oscPhase[2]) + tri(m.oscPhase[3])) * 0.07f;
    }
    // lead
    {
        int n = S.lead[step % 32];
        static float lph = 0.f;
        if (n > -90) {
            lph += midiHz(root + n) / RATE;
            float env = expf(-tin * 5.5f);
            out += tri(lph) * env * 0.22f + sinf(TAU * lph * 2.f) * env * 0.05f;
        }
    }
    // drums
    if (S.kick) {
        float bt = (float)(beat - floor(beat)) * (60.f / S.bpm);
        out += sinf(TAU * (55.f + 90.f * expf(-bt * 30.f)) * bt) * expf(-bt * 9.f) * 0.55f;
        if (step % 2 == 1) out += noise() * expf(-tin * 40.f) * 0.12f;  // hat
    } else {
        if (step % 4 == 2) out += noise() * expf(-tin * 25.f) * 0.10f;  // soft snare-ish
    }
    m.musicT += 1.0 / RATE;
    return out;
}

// ------------------------------------------------------------- mixing ----
inline void mix(short* out, int frames) {
    Mixer& m = M();
    for (int i = 0; i < frames; i++) {
        float acc = 0.f;
        for (int v = 0; v < 16; v++) {
            Voice& vo = m.voices[v];
            if (!vo.active) continue;
            if (vo.pos >= vo.s->size()) { vo.active = false; continue; }
            acc += (*vo.s)[vo.pos++] / 32768.f * vo.vol;
        }
        float ev = m.engineVol;
        if (ev > 0.001f && !m.engineLoop.empty()) {  // engine sound from 'cars sound/car_sound.wav', pitched by speed
            size_t n = m.engineLoop.size();
            m.loopPos += 0.55f + m.enginePitch * 1.9f;
            while (m.loopPos >= (float)n) m.loopPos -= (float)n;
            size_t i0 = (size_t)m.loopPos;
            float fr = m.loopPos - (float)i0, s0 = m.engineLoop[i0], s1 = m.engineLoop[(i0 + 1) % n];
            acc += (s0 + (s1 - s0) * fr) / 32768.f * ev * m.engineGain;
        } else if (ev > 0.001f) {
            float f = 38.f + m.enginePitch * 95.f;
            m.enginePhase += f / RATE;
            float ph = m.enginePhase;
            acc += (saw(ph) * 0.5f + sqr(ph * 2.f) * 0.25f + sinf(TAU * ph * 3.f) * 0.2f) * ev * 0.35f;
        }
        float sv = m.sirenVol;
        if (sv > 0.001f) {
            m.sirenLfo += 0.9f / RATE;
            float f = 700.f + 450.f * (0.5f + 0.5f * sinf(TAU * m.sirenLfo));
            m.sirenPhase += f / RATE;
            acc += sinf(TAU * m.sirenPhase) * sv * 0.22f;
        }
        int st = m.station;
        if (st >= 1 && st <= 3) acc += musicSample(m, st) * m.musicVol;
        out[i] = toS(acc * m.master);
    }
}

// --------------------------------------------- car sounds + WAV files -------
inline void makeEngineSounds(std::vector<short>& loop, std::vector<short>& start) {
    const int n = (int)(1.6f * RATE);  // 1.6 s = 48 engine cycles at 30 Hz, so it loops seamlessly
    loop.resize(n);
    for (int i = 0; i < n; i++) {
        float t = i / (float)RATE, ph = t * 30.f;
        float p = ph - floorf(ph);
        float pulse = expf(-p * 7.f);
        float v = 0.50f * sinf(TAU * ph) + 0.32f * sinf(TAU * ph * 2.f) + 0.20f * sinf(TAU * ph * 3.f) + 0.16f * sinf(TAU * ph * 5.f) + 0.30f * pulse * sinf(TAU * ph * 4.f);
        v *= 0.85f + 0.15f * sinf(TAU * ph * 0.25f);
        loop[i] = toS(v * 0.55f);
    }
    const int m = (int)(1.5f * RATE);
    start.resize(m);
    float phase = 0.f;
    for (int i = 0; i < m; i++) {
        float t = i / (float)RATE, v;
        if (t < 0.75f) {  // starter motor cranking: slow chugs getting faster
            float f = 8.f + 14.f * (t / 0.75f);
            phase += f / RATE;
            float cyc = phase - floorf(phase);
            v = (0.55f * saw(cyc) + 0.35f * sinf(TAU * phase * 3.f)) * expf(-cyc * 4.f) + noise() * 0.05f;
            v *= 0.9f;
        } else {  // engine catches, revs up and settles at idle
            float k = (t - 0.75f) / 0.75f;
            float f = 30.f + 38.f * expf(-k * 4.f);
            phase += f / RATE;
            float ph = phase;
            v = 0.5f * sinf(TAU * ph) + 0.32f * sinf(TAU * ph * 2.f) + 0.2f * sinf(TAU * ph * 3.f) + 0.16f * sinf(TAU * ph * 5.f);
            v *= (0.55f + 0.45f * (1.f - k * 0.4f));
        }
        float fade = (i > m - 2000) ? (m - i) / 2000.f : 1.f;
        start[i] = toS(v * 0.6f * fade);
    }
}
inline bool writeWav(const std::string& path, const std::vector<short>& d) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    unsigned int dataLen = (unsigned int)(d.size() * 2), riff = 36 + dataLen, rate = RATE, byteRate = RATE * 2, fmtLen = 16;
    unsigned short pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byteRate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&dataLen, 4, 1, f); fwrite(d.data(), 2, d.size(), f);
    fclose(f);
    return true;
}
// reads 16-bit PCM WAV (mono or stereo, any rate) and converts it to mono 22050 Hz
inline bool loadWav(const std::string& path, std::vector<short>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char id[4];
    unsigned int sz;
    if (fread(id, 1, 4, f) != 4 || memcmp(id, "RIFF", 4)) { fclose(f); return false; }
    fread(&sz, 4, 1, f);
    if (fread(id, 1, 4, f) != 4 || memcmp(id, "WAVE", 4)) { fclose(f); return false; }
    unsigned short fmtTag = 0, ch = 1, bits = 16;
    unsigned int rate = RATE;
    std::vector<short> raw;
    bool haveData = false;
    while (fread(id, 1, 4, f) == 4 && fread(&sz, 4, 1, f) == 1) {
        if (!memcmp(id, "fmt ", 4)) {
            unsigned int br; unsigned short al;
            fread(&fmtTag, 2, 1, f); fread(&ch, 2, 1, f); fread(&rate, 4, 1, f); fread(&br, 4, 1, f); fread(&al, 2, 1, f); fread(&bits, 2, 1, f);
            if (sz > 16) fseek(f, (long)(sz - 16), SEEK_CUR);
        } else if (!memcmp(id, "data", 4)) {
            raw.resize(sz / 2);
            size_t got = fread(raw.data(), 2, raw.size(), f);
            raw.resize(got);
            haveData = true;
            break;
        } else fseek(f, (long)sz + (long)(sz & 1), SEEK_CUR);
    }
    fclose(f);
    if (!haveData || fmtTag != 1 || bits != 16 || ch < 1 || ch > 2 || rate < 4000 || raw.empty()) return false;
    size_t frames = raw.size() / ch;
    std::vector<float> mono(frames);
    for (size_t i = 0; i < frames; i++) mono[i] = ch == 2 ? (raw[i * 2] + raw[i * 2 + 1]) * 0.5f : (float)raw[i];
    size_t outN = (size_t)((double)frames * RATE / rate);
    if (outN < 16) return false;
    out.resize(outN);
    for (size_t i = 0; i < outN; i++) {
        double pos = (double)i * rate / RATE;
        size_t i0 = (size_t)pos, i1 = i0 + 1 < frames ? i0 + 1 : i0;
        float fr = (float)(pos - (double)i0);
        out[i] = (short)(mono[i0] + (mono[i1] - mono[i0]) * fr);
    }
    return true;
}
inline bool fileExists(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (f) { fclose(f); return true; } return false; }
inline void makeDir(const char* d) {
#ifdef _WIN32
    CreateDirectoryA(d, nullptr);
#else
    mkdir(d, 0755);
#endif
}
// creates the folder "cars sound" with start_engine.wav and car_sound.wav (if missing) and loads them.
// Replace the files with your own sounds any time: any 16-bit WAV works.
inline void setupCarSounds(const char* dir = "cars sound") {
    Mixer& m = M();
    makeDir(dir);
    std::string a = std::string(dir) + "/start_engine.wav", b = std::string(dir) + "/car_sound.wav";
    std::vector<short> loop, start;
    makeEngineSounds(loop, start);
    if (!fileExists(a)) writeWav(a, start);
    if (!fileExists(b)) writeWav(b, loop);
    if (!loadWav(a, m.startSnd)) m.startSnd = start;
    if (!loadWav(b, m.engineLoop)) m.engineLoop = loop;
}
inline void playStart(float vol = 0.9f) {
    Mixer& m = M();
    if (m.startSnd.empty()) return;
    for (int i = 0; i < 16; i++)
        if (!m.voices[i].active) {
            Voice& v = m.voices[i];
            v.s = &m.startSnd; v.pos = 0; v.vol = vol * m.engineGain * 1.4f; v.active = true;
            return;
        }
}

// ----------------------------------------------------- Windows output ----
#ifdef _WIN32
struct WaveOut {
    HWAVEOUT hwo = nullptr;
    WAVEHDR hdr[4];
    short buf[4][1024];
    bool queued[4] = {false, false, false, false};
    HANDLE thread = nullptr;
    volatile bool run = false;
};
inline WaveOut& WO() { static WaveOut w; return w; }

inline DWORD WINAPI audioThread(LPVOID) {
    WaveOut& w = WO();
    while (w.run) {
        for (int i = 0; i < 4; i++) {
            if (!w.queued[i] || (w.hdr[i].dwFlags & WHDR_DONE)) {
                mix(w.buf[i], 1024);
                waveOutWrite(w.hwo, &w.hdr[i], sizeof(WAVEHDR));
                w.queued[i] = true;
            }
        }
        Sleep(4);
    }
    return 0;
}

inline bool start() {
    makeSfx();
    WaveOut& w = WO();
    WAVEFORMATEX fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = RATE;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 2;
    fmt.nAvgBytesPerSec = RATE * 2;
    if (waveOutOpen(&w.hwo, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return false;
    for (int i = 0; i < 4; i++) {
        memset(&w.hdr[i], 0, sizeof(WAVEHDR));
        w.hdr[i].lpData = (LPSTR)w.buf[i];
        w.hdr[i].dwBufferLength = sizeof(w.buf[i]);
        waveOutPrepareHeader(w.hwo, &w.hdr[i], sizeof(WAVEHDR));
    }
    w.run = true;
    w.thread = CreateThread(nullptr, 0, audioThread, nullptr, 0, nullptr);
    return w.thread != nullptr;
}
inline void stop() {
    WaveOut& w = WO();
    w.run = false;
    if (w.thread) { WaitForSingleObject(w.thread, 500); }
    if (w.hwo) waveOutReset(w.hwo);
}
#else
inline bool start() { makeSfx(); return true; }
inline void stop() {}
#endif

}  // namespace audio
}  // namespace lite
