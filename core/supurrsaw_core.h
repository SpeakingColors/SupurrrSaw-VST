// SupurrSaw DSP core. No JUCE dependency, header only, so it can be tested on its own.
// Licence: AGPL-3.0-or-later. Author: Studio 87
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <map>
#include <vector>
#include "supurrsaw_space.h"

namespace supurr {

constexpr int kMaxVoices = 32;  // hard limit; Params::polyphony sets how many are used
constexpr int kMaxSaws   = 15;  // unison voices per layer
constexpr int kLayers    = 3;
constexpr float kPi      = 3.14159265358979f;
constexpr double kPiD    = 3.14159265358979323846;

enum class Wave { Off, SuperSaw, SuperSquare, Saw, Pulse, Tri, Sine, Sample, Custom };
// The first six keep their old order (LP12 and LP6 take the earlier taps of the same four pole ladder); the rest are the newer types. Off lets a filter slot pass the signal untouched.
enum class FilterMode { LP24, LP18, HP, BP, LP12, LP6, Off, Moog, Jupiter, MS20, SEM, Acid, HP24, BP24, Notch, CombP, CombM, Formant };
constexpr int kFilterModes = 18;
static const char* const kFilterNames[kFilterModes] = {"LP24", "LP18", "HP", "BP", "LP12", "LP6", "Off", "Moog", "Jupiter", "MS-20", "SEM", "Acid", "HP24", "BP24", "Notch", "Comb+", "Comb-", "Formant"};   // indexed by FilterMode
// the order of the page's filter list (FILTER_MODES in the playground engine)
static const FilterMode kFilterList[kFilterModes] = {FilterMode::Off, FilterMode::LP6, FilterMode::LP12, FilterMode::LP18, FilterMode::LP24, FilterMode::Moog, FilterMode::Jupiter, FilterMode::MS20, FilterMode::SEM, FilterMode::Acid,
  FilterMode::HP, FilterMode::HP24, FilterMode::BP, FilterMode::BP24, FilterMode::Notch, FilterMode::CombP, FilterMode::CombM, FilterMode::Formant};
inline FilterMode filterModeFromName(const char* n) { for (int i = 0; i < kFilterModes; ++i) { const char* a = kFilterNames[i]; const char* b = n; while (*a && *a == *b) { ++a; ++b; } if (!*a && !*b) return (FilterMode)i; } return FilterMode::LP24; }

// Mod matrix: 18 sources x 23 destinations (same order as MX_SRC / MX_DST in the playground engine). Destinations 16 and up are global (effects, clipper, high pass, low pass, width).
constexpr int kMxSrc = 18, kMxDst = 23;
static const char* const kMxSrcNames[kMxSrc] = {"lfo", "fenv", "aenv", "penv", "whl", "key", "vel", "rnd", "men", "lfo2", "lfo3", "fenv2", "fenv3", "men2", "men3", "prs", "sld", "bnd"};
static const char* const kMxDstNames[kMxDst] = {"pitch", "cut", "res", "drv", "pwm", "det", "pan", "vol", "sy1", "sy2", "sy3", "sub", "nz", "lc", "cut2", "cut3", "rvb", "dly", "drs", "clip", "hpf", "lpf", "wid"};
constexpr int kFreeN = 8, kFreeNFx = 45, kFreeDst = 73;   // free mod slots: one source to any knob in the list below, amount 1 = the whole knob range
static const char* const kFreeDstNames[kFreeDst] = {"master","dmMix","dmDrive","dmClip","dmLow","dmMid","dmHigh","widMid","widHi","msMid","msSide","optoAmt","optoRel","optoGain","crushMix","crushBits","crushRate","drvDrive","drvXs","drvFuzz","drvMix","ottDepth","ottMix","ottLow","ottMid","ottHigh","ottTime","chorusMix","chorusDepth","chorusRate","chorusWidth","chorusFb","sqzAmt","sqzAtk","sqzRel","sqzMakeup","delayMix","delayFb","delayDamp","delayPing","reverbMix","reverbWidth","reverbLowCutHz","reverbDamp","dynMix","f2Res","f2Drv","f3Res","f3Drv","f2Env","f3Env","dist","lfoRate","lfoDepth","lfo2Rate","lfo2Depth","lfo3Rate","lfo3Depth","spread","subDetune","subWidth","noiseDetune","noiseWidth","noiseFilt","L0_level","L0_fmAmt","L0_amAmt","L1_level","L1_fmAmt","L1_amAmt","L2_level","L2_fmAmt","L2_amAmt"};

// Built-in procedural samples (made from maths when the engine is prepared; no recorded audio). Index 0 is Off.
constexpr int kSmpCount = 40;
static const char* const kSmpIds[kSmpCount] = {"Off", "click_soft", "click_hard", "click_tok", "kick_punch", "kick_hard", "sub_thump", "snare_crack", "snare_tight", "clap", "rim", "hat_closed", "hat_open", "pluck_soft", "pluck_hard", "pluck_pizz", "pluck_glass", "chime", "zap", "air_puff", "piano_hammer", "piano_tick", "kick_click", "kick_beater", "kick_knock", "bow_bite", "bow_chiff", "breath_chiff", "pick_attack", "mallet_tok", "key_thock", "brass_blat", "vinyl_pop", "tine_ping", "piano_thump", "piano_body", "piano_felt", "pizz_knock", "click_fat", "hammer_thud"};
inline bool smpKeyed(int i) { return (i >= 13 && i <= 17) || i == 21 || i == 26 || i == 28 || i == 33 || i == 34 || i == 35 || i == 37; }   // the plucks and the chime follow the key
inline int smpFromId(const char* n) { for (int i = 0; i < kSmpCount; ++i) { const char* a = kSmpIds[i]; const char* b = n; while (*a && *a == *b) { ++a; ++b; } if (!*a && !*b) return i; } return 0; }

// A loaded sample (WAV data already decoded). Shared between layers and voices, read only while playing.
struct Sample {
  std::vector<float> l, r;
  double sampleRate = 44100.0;
  int rootNote = 60;
  bool loop = false;
  bool oneShot = false;  // plays to the end, key release does not cut it (stabs)
  size_t loopStart = 0, loopEnd = 0;
  double tune = 0.0;     // cents the recording is sharp of its root note (plays slower by this much so the note comes out in tune)
};

// A multisampled instrument: zones with a key range each (a piano, a trumpet, strings). The nearest recorded note is played, pitched to the key.
struct SampleSet {
  struct Zone { std::shared_ptr<const Sample> s; int lo = 0, hi = 127; };
  std::string name;
  std::vector<Zone> zones;
  const Sample* pick(int note) const {
    const Sample* best = nullptr; int bd = 1 << 30;
    for (const auto& z : zones) {
      if (!z.s) continue;
      if (note >= z.lo && note <= z.hi) return z.s.get();
      const int d = note < z.lo ? z.lo - note : note - z.hi;
      if (d < bd) { bd = d; best = z.s.get(); }
    }
    return best;
  }
};

// One imported or drawn cycle, stored as 11 band-limited copies (2048 samples, halving the harmonic count each step) so it never aliases.
// Build it outside the audio thread (setCycle), then share the pointer with the layers.
struct WaveTable {
  static constexpr int N = 2048, kMips = 11;
  std::vector<float> m[kMips];
  static void fft(std::vector<float>& re, std::vector<float>& im, bool inv) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
    for (size_t len = 2; len <= n; len <<= 1) {
      double ang = 2.0 * 3.14159265358979323846 / (double)len * (inv ? 1 : -1); double wr = std::cos(ang), wi = std::sin(ang);
      for (size_t i = 0; i < n; i += len) { double cr = 1, ci = 0;
        for (size_t k = 0; k < len / 2; ++k) { size_t a = i + k, b = i + k + len / 2;
          double tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
          re[b] = (float)(re[a] - tr); im[b] = (float)(im[a] - ti); re[a] = (float)(re[a] + tr); im[a] = (float)(im[a] + ti);
          double nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr; } } }
    if (inv) for (size_t i = 0; i < n; ++i) { re[i] /= (float)n; im[i] /= (float)n; }
  }
  // cyc: any length >= 8 (resampled to N with linear interpolation); DC removed; level set so the RMS matches a saw (0.577).
  void setCycle(const float* cyc, int len) {
    if (len < 8) return;
    std::vector<float> re(N), im(N, 0.f);
    for (int i = 0; i < N; ++i) { double x = (double)i * len / N; int i0 = (int)x; double f = x - i0; re[i] = (float)(cyc[i0 % len] * (1.0 - f) + cyc[(i0 + 1) % len] * f); }
    double dc = 0; for (float v : re) dc += v; dc /= N; double e = 0; for (float& v : re) { v -= (float)dc; e += (double)v * v; }
    float sc = e > 1e-12 ? (float)(0.577 / std::sqrt(e / N)) : 0.f; for (float& v : re) v *= sc;
    fft(re, im, false);
    for (int k = 0; k < kMips; ++k) {
      int H = (N / 2) >> k; if (H < 1) H = 1;   // highest harmonic kept in this copy
      std::vector<float> r2(N, 0.f), i2(N, 0.f);
      for (int h = 1; h <= H && h < N / 2; ++h) { r2[h] = re[h]; i2[h] = im[h]; r2[N - h] = re[N - h]; i2[N - h] = im[N - h]; }
      fft(r2, i2, true); m[k].assign(r2.begin(), r2.end()); m[k].push_back(m[k][0]);   // guard sample for interpolation
    }
  }
  bool ready() const { return !m[0].empty(); }
  // phase 0..1, d = phase increment per sample
  float read(float ph, float d) const {
    int k = 0; float lim = 0.45f / std::max(d, 1e-6f);   // harmonics that fit under Nyquist
    while (k < kMips - 1 && (float)((N / 2) >> k) > lim) ++k;
    const std::vector<float>& t = m[k]; float x = ph * N; int i = (int)x; float f = x - (float)i; if (i >= N) { i = 0; f = 0; }
    return t[i] * (1.f - f) + t[i + 1] * f;
  }
};

// seconds, sustain 0..1. ca/cd/cr bend the attack, decay and release: 0 is a straight line, +1 bulges outward (bell, away from the straight line),
// -1 bends inward (under the line, fast then slow). The decay and release defaults reproduce the earlier exponential feel.
struct Adsr { float a = 0.002f, d = 0.3f, s = 0.8f, r = 0.3f, ca = 0.f, cd = -0.4f, cr = -0.4f; };
// fraction of a move done after fraction f of its time; rising: outward = fast start, falling: outward = stays high longer
inline double envShape(double f, double c, bool rising) {
  if (c == 0.0) return f;
  const double p = 1.0 + 4.0 * std::fabs(c);
  const bool fastStart = rising ? (c >= 0.0) : (c < 0.0);
  return fastStart ? 1.0 - std::pow(1.0 - f, p) : std::pow(f, p);
}

struct LayerParams {
  bool on = true;              // layer switch: off keeps the wave and settings but mutes the layer
  Wave wave = Wave::Off;
  float level = 0.7f;
  int voices = 7;          // 1..15 for the super waves
  float detune = 0.4f;     // 0..1 (0 = one clean oscillator)
  float pwm = 0.5f;        // pulse width 0.05..0.95
  int octave = 0;          // -3..+3
  int semi = 0;            // transpose in semitones, -24..+24 (on top of octave and the fine tune in cents)
  float tune = 0.f;        // cents
  float pan = 0.f;         // -1..1 for the whole layer
  // hard sync (Saw, Pulse, Tri, Sine layers): the master runs at the played pitch and restarts the slave every cycle.
  // The slave runs syncSemis above the master; sweeping it (envelope or LFO) makes the lead "talk".
  bool sync = false;
  float syncSemis = 7.f;       // 0..36 semitones above the master
  float syncEnv = 0.f;         // semitones added by the filter envelope
  float syncLfo = 0.f;         // semitones added by the LFO
  float cents = 0.f;           // > 0: super wave spread in cents (outer voices at +/- this), replaces the detune knob
  float lfoPitchCents = 0.f;   // LFO vibrato on this layer only, in cents
  float syncKey = 0.f;         // semitones added per octave above/below middle C (the sync opens more or less by note)
  float syncWheel = 0.f;       // semitones added at full mod wheel (automate or play it live)
  int fmSrc = 0;               // frequency modulation source: 0 none, 1..3 layer 1..3, 4 sub, 5 noise
  float fmAmt = 0.f;           // 0..1 depth (frequency deviation up to 3x the layer's own frequency)
  int amSrc = 0;               // amplitude modulation source, same list
  float amAmt = 0.f;           // 0..1; 1 is ring modulation, lower keeps some of the carrier
  int smp = 0;                 // built-in sample played with this layer (index into kSmpIds, 0 = off), pitch in semitones, volume
  float smpPitch = 0.f, smpVol = 1.f;
  int smpKey = 0;              // sample pitch: 0 auto (per sample), 1 follows the keys, 2 one pitch
  int dest = 0;                // where this layer goes: 0 = through the filter chain, 1..3 = only filter 1, 2 or 3, 4 = past all filters
  int ampSel = 0;              // which amp envelope shapes this layer when the envelopes are not linked: 0 = its own (layer 1 -> amp, 2 -> amp 2, 3 -> amp 3), 1..3 = amp, amp 2 or amp 3
  std::shared_ptr<const Sample> sample;
  std::shared_ptr<const SampleSet> sampleSet;   // used by Wave::Sample when set (a multisampled instrument); sample is the single-sample fallback
  std::shared_ptr<const WaveTable> table;   // used by Wave::Custom (an imported or drawn cycle, played as a super stack)
};

struct Params {
  LayerParams layer[kLayers];
  // sub oscillator (always mono and centred)
  float subLevel = 0.f;
  int subVoices = 1;           // 1..5 detuned sub oscillators
  float subDetune = 0.f;       // 0..1 spread of the sub voices (up to 30 cents each side)
  float subWidth = 0.f;        // 0..1 stereo spread of the sub voices
  int noiseVoices = 1;         // 1..5 noise streams with spread high-pass points
  float noiseDetune = 0.f;     // 0..1 spread of the noise high-pass points (up to 2 octaves each side)
  float noiseWidth = 0.f;      // 0..1 how different left and right noise are
  Wave subWave = Wave::Sine;   // Sine, Tri, Pulse, Saw
  int subOctave = -1;          // -4..+4 octaves from the note (0 = same pitch)
  // filter
  FilterMode filterMode = FilterMode::LP24;
  float cutoff = 4000.f, reso = 0.2f, drive = 0.f, envAmt = 0.f, keyTrack = 0.f;
  bool subPreFilter = false;   // true: the sub oscillator goes through the filter like the other oscillators
  float glide = 0.f;           // seconds of portamento in mono mode (0 = off)
  bool legato = false;         // mono only: a key played over a held key changes pitch without retriggering the envelopes; letting go of the top key falls back to the key still held
  int glideMode = 0;           // 0 always, 1 only when a key is held (legato glide)
  int glideCurve = 0;          // 0 exponential (glide is the time constant), 1 linear (glide is the full time)
  bool polyGlide = false;      // poly and stack: every new voice slides in from the previous key
  bool mono = false;           // one voice, last note wins, a new note restarts the envelopes without a click
  int stackCount = 1;          // Stack mode (mono off): every key plays this many voices (1..4) spread by stackCents; 1 = plain poly
  float stackCents = 14.f;     // pitch spread of the stacked copies
  float lowCutHz = 20.f;       // high pass on the whole voice after the filters (20 Hz .. 20 kHz); with the filters on HP or HP24 the page shows highCutHz here instead
  float highCutHz = 20000.f;   // low pass on the whole voice after the filters; only active when the first filter is HP or HP24 (so the two make a band), 20 kHz = off
  int auxSlope = 0;            // steepness of lowCutHz / highCutHz: 0 = 6 dB, 1 = 12, 2 = 18, 3 = 24, 4 = 48, 5 = 96 dB per octave
  float dist = 0.f;            // 0..1 distortion (acid, hoover, dirty reese, screech)
  bool distPre = false;        // true: distortion before the filter (the filter shapes the screech), false: after it
  float noiseLevel = 0.f;      // 0..1 white noise added before the filter
  float noiseFilt = 0.764f;    // noise filter, DJ mixer style: 0 off, right of centre high-pass (40 Hz to 12 kHz), left of centre low-pass (20 kHz to 100 Hz)
  int noiseMode = 0;           // 0 plays with the amp envelope, 1 follows the keys (gate), 2 plays all the time
  Adsr amp, fenv;
  Adsr amp2, amp3, fenv2, fenv3;   // amp2 / amp3 are the volume envelopes of layers 2 and 3 when ampLink is off; fenv2 / fenv3 drive filters 2 and 3 and the mod matrix
  bool ampLink = true;             // true: the one amp envelope shapes the whole voice (the old behaviour); false: every layer has its own
  // pitch envelope (hoover dive): starts at +pitchAmt semitones, decays to 0
  float pitchAmt = 0.f, pitchTime = 0.09f, pitchAttack = 0.f;   // attack > 0: the pitch rises to pitchAmt over that time first, then decays
  // pitch fall (slow hoover bend down): drops by pitchFall semitones, reaching about 63% of it after pitchFallTime
  float pitchFall = 0.f, pitchFallTime = 1.f;
  // LFO
  float lfoRate = 6.f, lfoPwm = 0.f, lfoPitch = 0.f, lfoCutoff = 0.f;
  int lfoShape = 0;            // 0 sine, 1 triangle, 2 square
  float lfoPan = 0.f, lfoAmp = 0.f;   // LFO auto-pan (0..1 of the full width) and LFO volume tremolo (0..1 depth)
  float wheelCutoff = 0.f;     // cutoff added at full mod wheel, same units as envAmt (1 = 5 octaves)
  float velCutoff = 0.f;       // cutoff added at full velocity (1 = 5 octaves), 0 = velocity only changes loudness
  float wheelVib = 0.f;        // vibrato depth in cents added at full mod wheel (uses the LFO)
  bool phaseReset = false;     // true: oscillators start at phase 0 on every note (tight, repeatable)
  float lfoDetune = 0.f;       // 0..1: LFO moves the super saw detune (hoover shimmer)
  // analog feel and range
  float drift = 0.f;
  bool osc2x = true;           // HQ: SuperSaw and SuperSquare oscillators and the filter drive stage run at twice the sample rate (less aliasing fizz, more CPU)
  float detuneRange = 1.f;     // 1 = JP-8000 range. Raise it to push further.
  // stereo
  float spread = 0.7f;         // 0 = mono, 1 = full width
  float bassMonoHz = 120.f;    // everything below this is summed to mono
  // effects, all built to stay mono compatible (side-only chorus, mid/side reverb)
  float chorusMix = 0.f, chorusDepth = 0.5f, chorusRate = 0.6f;
  float delayMix = 0.f, delayTime = 0.25f, delayFb = 0.4f;
  float fxMix = 1.f;   // FX knob: dry/wet over chorus family, delay and reverb
  bool delaySync = false;      // true: delay time follows the tempo (bpm) with delayDiv, false: delayTime in seconds
  int delayDiv = 7;            // index into kDelayBeats (7 = 1/8 note, 4 = 1/4 note)
  float bpm = 120.f;           // set by the host
  float reverbMix = 0.f, reverbSize = 0.6f, reverbWidth = 0.8f;   // reverbMix is a real dry/wet crossfade (0.1 = 10% wet)
  float reverbLowCutHz = 150.f;   // gentle 6 dB/oct high-pass on what goes into the reverb
  // dynamics after the effects: opto leveller, OTT three-band squash, glue squeeze, then the output limiter
  float optoAmt = 0.f;         // 0..1 how much the opto compressor works (0 = off)
  float ottDepth = 0.f;        // 0..1 amount of up/down compression in each band
  float ottMix = 0.f;          // 0..1 dry/wet of the OTT stage (0 = off)
  float sqzAmt = 0.f;          // 0..1 gentle one-band squeeze (0 = off)
  // output stage: master is a clean linear gain; a soft limiter and a smooth knee clipper keep peaks under 0 dBFS without harshness
  float master = 1.f;
  float polyNorm = 1.f;        // chord compensation: 0 off, 1 full (gain 1/sqrt(held notes))
  float clipKnee = 0.72f;      // level where the soft clipper starts to bend (linear below it)
  int polyphony = 12;          // voices available (1..kMaxVoices); oldest releasing voice is stolen first
  bool limiter = true;         // slow, smooth peak limiter in front of the clipper
  float limCeil = 0.9f;        // limiter ceiling (linear)
  float modWheel = 0.f;        // 0..1, set by the host (MIDI CC1)
  // Pitch wheel and MPE. pitchBend is -1..1 (live, set by the host); bendRange is semitones up at full wheel and bendDown semitones down. In MPE mode the notes' own channels bend by mpeRange (48 is the MPE default).
  float bendRange = 2.f, bendDown = 2.f, pitchBend = 0.f, mpeRange = 48.f; bool mpe = true;
  float pressure = 0.f, slide = 0.f;   // live, 0..1: channel pressure and CC74 (global); a note's own values come from its MPE channel or polyphonic pressure
  // Mastering: dynMix scales the whole opto/OTT/squeeze chain; dm* is the dance master chain (3 band compressor, clipper, dry/wet)
  float lfoDepth = 1.f, lfoFade = 0.f, lfoStart = 0.f;   // LFO master depth, fade-in time (s) and start phase (0..1); shapes: 0 sine, 1 tri, 2 square, 3 saw, 4 sample and hold
  float pitchHold = 0.f, pitchCurve = 0.f;               // pitch envelope: hold before the fall (s), 0 = exponential fall, 1 = linear fall
  // extra effect controls (defaults reproduce the original sound)
  float chorusDelay = 12.f, chorusWidth = 1.f;               // ms, 0..1
  float delayDamp = 0.7f, delayPing = 1.f;                   // darkness of the repeats, 0 straight .. 1 ping-pong
  float reverbPre = 0.f, reverbDamp = 0.25f;                 // ms, tail darkness
  float optoGain = 0.f, optoRel = 1.f;                       // dB, release scale
  float ottLow = 0.f, ottMid = 0.f, ottHigh = 0.f, ottTime = 1.f;   // band trims in dB, speed scale
  float sqzAtk = 4.f, sqzRel = 90.f, sqzMakeup = 0.f;        // ms, ms, dB
  // 6 band EQ at the end of the chain (before the output gain): low cut, low shelf, two bells, high shelf, high cut
  bool eqBypass = false;   // main EQ bypass: skips all bands, dynamics and saturation
  bool eq1On = false, eq2On = true, eq3On = true, eq4On = true, eq5On = true, eq6On = false;
  float eq1F = 30.f, eq2F = 120.f, eq2G = 0.f, eq3F = 500.f, eq3G = 0.f, eq3Q = 1.f, eq4F = 3000.f, eq4G = 0.f, eq4Q = 1.f, eq5F = 9000.f, eq5G = 0.f, eq6F = 18000.f;
  float drvDrive = 0.f, drvXs = 0.f, drvFuzz = 0.f, drvMix = 1.f;   // colour stack on the voice sum, before the effects (Drive, Transistor, Fuzz)
  float dynMix = 1.f, dmMix = 0.4f, dmDrive = 0.5f, dmClip = 0.35f, dmLow = 0.f, dmMid = 0.f, dmHigh = 0.f;
  // Full mod matrix: mx[source][destination], -1..1. Sources: LFO, filter env, amp env, pitch env, wheel, key, velocity, random, drawn mod envelope.
  // Destinations: pitch(12 st), cutoff(5 oct), reso, drive, pwm, detune, pan, volume, sync1..3 (12 st), sub, noise, low cut(4 oct).
  float mx[kMxSrc][kMxDst] = {};
  int fsSrc[kFreeN] = {}, fsDst[kFreeN] = {}; float fsAmt[kFreeN] = {};   // free mod slots: source 1..18 (0 off), destination 1..kFreeDst (0 off), amount -1..1   // rows 8, 13 and 14 are the drawn mod envelopes 1 to 3
  float menv[64]; float menvTime = 0.5f; bool menvLoop = false, menvInv = false;   // drawn modulation envelope (0..1 over menvTime seconds, one shot or loop)
  float menv2[64], menv3[64]; float menv2Time = 0.5f, menv3Time = 0.5f; bool menvSync = false, menv2Sync = false, menv3Sync = false; int menvDiv = 6, menv2Div = 6, menv3Div = 6; bool menv2Loop = false, menv3Loop = false, menv2Inv = false, menv3Inv = false;
  // filters 2 and 3 (the first filter is filterMode / cutoff / reso / drive / envAmt / keyTrack). Off by default. fRoute 0 = in series, 1 = in parallel. Their envelope is fenv2 / fenv3.
  FilterMode f2Mode = FilterMode::Off, f3Mode = FilterMode::Off; int fRoute = 0;
  float f2LowCut = 5.f, f2HighCut = 20000.f, f3LowCut = 5.f, f3HighCut = 20000.f; int f2Slope = 1, f3Slope = 1;   // own hi pass / lo pass after filter 2 and 3 (5 Hz and 20 kHz = off); slope 0..5 as auxSlope
  float fMix = 1.f, f2Mix = 1.f, f3Mix = 1.f;   // dry/wet of each filter, 1 is fully filtered
  float f2Cut = 4000.f, f2Res = 0.2f, f2Drv = 0.f, f2Env = 0.f, f2Key = 0.f, f3Cut = 4000.f, f3Res = 0.2f, f3Drv = 0.f, f3Env = 0.f, f3Key = 0.f, f2Wheel = 0.f, f3Wheel = 0.f;
  // LFO 2 and 3: rate, shape (0 sine, 1 tri, 2 square, 3 saw, 4 random square, 5 random round, 6 ramp down), depth, fade-in and start phase. They feed the mod matrix only.
  float lfo2Rate = 6.f, lfo3Rate = 6.f, lfo2Depth = 1.f, lfo3Depth = 1.f, lfo2Fade = 0.f, lfo3Fade = 0.f, lfo2Start = 0.f, lfo3Start = 0.f; int lfo2Shape = 0, lfo3Shape = 0;
  // procedural sample on the noise section, and where the samples are mixed in (false: before the filters, true: after them)
  int nzSmp = 0; float nzSmpPitch = 0.f, nzSmpVol = 1.f; int nzSmpKey = 0; bool smpPost = false;
  // build-up macro (0..1): high pass up to about 2.5 kHz, more reverb and delay, harder clipper, narrower highs, a little quieter
  float build = 0.f;
  // mod effect in the chorus slot: 0 chorus, 1 flanger, 2 phaser (chorusMix is the amount); chorusFb is the feedback of the flanger and phaser
  int modFxType = 0; float chorusFb = 0.5f;
  // Stack: when on, the two types that are not picked also run, each with its own knobs (mx0 chorus, mx1 flanger, mx2 phaser)
  bool mfxMulti = false;
  float mx0Mix = 0.f, mx0Depth = 0.5f, mx0Rate = 0.6f, mx0Delay = 12.f, mx0Width = 1.f, mx0Fb = 0.5f;
  float mx1Mix = 0.f, mx1Depth = 0.6f, mx1Rate = 0.25f, mx1Delay = 6.f, mx1Width = 1.f, mx1Fb = 0.6f;
  float mx2Mix = 0.f, mx2Depth = 0.7f, mx2Rate = 0.35f, mx2Delay = 12.f, mx2Width = 1.f, mx2Fb = 0.5f;
  // crusher (bit depth and sample rate reduction) after the colour stack; crushMix 0 = off
  float crushBits = 16.f, crushRate = 1.f, crushMix = 0.f;
  // width: mid/side with separate width below and above 2 kHz, plus mid and side saturation (side only above 2 kHz)
  float widMid = 1.f, widHi = 1.f, msMid = 0.f, msSide = 0.f;
  // EQ bands 2 to 5: Dyn is the dynamic gain range in dB (0 = static), Thr threshold dB, Atk / Rel ms, Below = act when the band is quiet, Sat amount and SatT type (0 warm, 1 soft, 2 hard) of a saturator that only touches that band
  float eq2Dyn = 0.f, eq2Thr = -24.f, eq2Atk = 10.f, eq2Rel = 120.f, eq2Sat = 0.f; bool eq2Below = false; int eq2SatT = 0;
  float eq3Dyn = 0.f, eq3Thr = -24.f, eq3Atk = 10.f, eq3Rel = 120.f, eq3Sat = 0.f; bool eq3Below = false; int eq3SatT = 0;
  float eq4Dyn = 0.f, eq4Thr = -24.f, eq4Atk = 10.f, eq4Rel = 120.f, eq4Sat = 0.f; bool eq4Below = false; int eq4SatT = 0;
  float eq5Dyn = 0.f, eq5Thr = -24.f, eq5Atk = 10.f, eq5Rel = 120.f, eq5Sat = 0.f; bool eq5Below = false; int eq5SatT = 0;
  // Reverb and delay types (from Purrrverb). Type 0 = Classic, the original engine, so old presets sound the same.
  // reverbType: 0 Classic, 1 Plate, 2 Hall, 3 Velvet, 4 Room, 5 Chamber, 6 Arena, 7 Spring, 8 Gated, 9 Reverse, 10 Lexicat. The Size knob (reverbSize) is the decay.
  int reverbType = 0, rvLexMode = 0;          // Lexicat mode: 0 Hall, 1 Random Hall, 2 Plate, 3 Chamber, 4 Room
  float rvLexBlend = 0.f;                      // 0..1: how much Lexicat is added next to the chosen type (type 10 = Lexicat only)
  float rvRoom = 1.f, rvMod = 0.5f, rvColor = 0.f, rvSpecial = 0.5f, reverbHighCutHz = 20000.f;
  float rvBass = 1.f, rvXover = 500.f, rvShape = 0.5f, rvSpread = 0.5f, rvDiff = 0.7f, rvSpin = 0.5f, rvWander = 0.5f, rvEarly = 0.5f;
  float rvShimAmt = 0.f, rvShimSemis = 12.f, rvShim2Amt = 0.f, rvShim2Semis = 7.f;   // shimmer: shifted tail fed back into the reverb (0 = off)
  // delayType: 0 Classic, 1 Studio, 2 Tape, 3 Pong, 4 Modulated, 5 Reverse
  int delayType = 0; bool dlyHold = false;
  float dlyShimAmt = 0.f, dlyShimSemis = 12.f, dlyCross = 0.f, dlyWide = 0.f, dlyTap2 = 0.f, dlyTap2Ratio = 0.5f;
  int dlyVoices = 1; float dlySlope = 0.f, dlyWander = 0.f, dlySpin = 0.5f, dlyDiff = 0.f, dlyDuck = 0.f, dlyDuckThr = 0.3f, dlySmear = 0.f, dlyModDepth = 0.f, dlyModRate = 0.8f, dlyLevel = 1.f;
  Params() { for (int i = 0; i < 64; ++i) menv[i] = menv2[i] = menv3[i] = (float)std::exp(-4.0 * i / 63.0); }
};

struct FreeDst { float Params::* m; float lo, hi; int lg; float LayerParams::* lm = nullptr; int layer = -1; };   // layer >= 0: the knob is that layer's member lm
static const FreeDst kFreeDstTab[kFreeDst] = {
  {&Params::master, 0, 2, 0},
  {&Params::dmMix, 0, 1, 0},
  {&Params::dmDrive, 0, 1, 0},
  {&Params::dmClip, 0, 1, 0},
  {&Params::dmLow, -1, 1, 0},
  {&Params::dmMid, -1, 1, 0},
  {&Params::dmHigh, -1, 1, 0},
  {&Params::widMid, 0, 2, 0},
  {&Params::widHi, 0, 2, 0},
  {&Params::msMid, 0, 1, 0},
  {&Params::msSide, 0, 1, 0},
  {&Params::optoAmt, 0, 1, 0},
  {&Params::optoRel, 0.3, 3, 0},
  {&Params::optoGain, -6, 6, 0},
  {&Params::crushMix, 0, 1, 0},
  {&Params::crushBits, 1, 16, 0},
  {&Params::crushRate, 1, 40, 0},
  {&Params::drvDrive, 0, 1, 0},
  {&Params::drvXs, 0, 1, 0},
  {&Params::drvFuzz, 0, 1, 0},
  {&Params::drvMix, 0, 1, 0},
  {&Params::ottDepth, 0, 1, 0},
  {&Params::ottMix, 0, 1, 0},
  {&Params::ottLow, -9, 9, 0},
  {&Params::ottMid, -9, 9, 0},
  {&Params::ottHigh, -9, 9, 0},
  {&Params::ottTime, 0.3, 3, 0},
  {&Params::chorusMix, 0, 1, 0},
  {&Params::chorusDepth, 0, 1, 0},
  {&Params::chorusRate, 0.05, 5, 1},
  {&Params::chorusWidth, 0, 1, 0},
  {&Params::chorusFb, -0.95, 0.95, 0},
  {&Params::sqzAmt, 0, 1, 0},
  {&Params::sqzAtk, 0.3, 60, 1},
  {&Params::sqzRel, 10, 1000, 1},
  {&Params::sqzMakeup, -6, 6, 0},
  {&Params::delayMix, 0, 1, 0},
  {&Params::delayFb, 0, 0.95, 0},
  {&Params::delayDamp, 0, 1, 0},
  {&Params::delayPing, 0, 1, 0},
  {&Params::reverbMix, 0, 1, 0},
  {&Params::reverbWidth, 0, 1, 0},
  {&Params::reverbLowCutHz, 20, 800, 1},
  {&Params::reverbDamp, 0, 0.9, 0},
  {&Params::dynMix, 0, 1, 0},
  {&Params::f2Res, 0, 1, 0},
  {&Params::f2Drv, 0, 1.5, 0},
  {&Params::f3Res, 0, 1, 0},
  {&Params::f3Drv, 0, 1.5, 0},
  {&Params::f2Env, -1, 1, 0},
  {&Params::f3Env, -1, 1, 0},
  {&Params::dist, 0, 1, 0},
  {&Params::lfoRate, 0.05, 30, 1},
  {&Params::lfoDepth, 0, 1, 0},
  {&Params::lfo2Rate, 0.05, 30, 1},
  {&Params::lfo2Depth, 0, 1, 0},
  {&Params::lfo3Rate, 0.05, 30, 1},
  {&Params::lfo3Depth, 0, 1, 0},
  {&Params::spread, 0, 1, 0},
  {&Params::subDetune, 0, 1, 0},
  {&Params::subWidth, 0, 1, 0},
  {&Params::noiseDetune, 0, 1, 0},
  {&Params::noiseWidth, 0, 1, 0},
  {&Params::noiseFilt, -1, 1, 0},
  {nullptr, 0, 1, 0, &LayerParams::level, 0},
  {nullptr, 0, 1, 0, &LayerParams::fmAmt, 0},
  {nullptr, 0, 1, 0, &LayerParams::amAmt, 0},
  {nullptr, 0, 1, 0, &LayerParams::level, 1},
  {nullptr, 0, 1, 0, &LayerParams::fmAmt, 1},
  {nullptr, 0, 1, 0, &LayerParams::amAmt, 1},
  {nullptr, 0, 1, 0, &LayerParams::level, 2},
  {nullptr, 0, 1, 0, &LayerParams::fmAmt, 2},
  {nullptr, 0, 1, 0, &LayerParams::amAmt, 2}
};

// smooth knee clipper: identity below T, then T + w*tanh((|x|-T)/w); C2-continuous at T, tops out at exactly 1
inline double softClip(double x, double T) {
  double a = std::fabs(x); if (a <= T) return x;
  double w = 1. - T, y = T + w * std::tanh((a - T) / w); return x < 0. ? -y : y;
}

// delay lengths in beats: 1/1, 1/2, 1/2 dotted, 1/2 triplet, 1/4, 1/4 dotted, 1/4 triplet, 1/8, 1/8 dotted, 1/8 triplet, 1/16, 1/16 dotted, 1/16 triplet, 1/32
static const double kDelayBeats[14] = {4., 2., 3., 4. / 3., 1., 1.5, 2. / 3., 0.5, 0.75, 1. / 3., 0.25, 0.375, 1. / 6., 0.125};
inline double delaySeconds(const Params& p) {
  double t = p.delaySync ? kDelayBeats[std::max(0, std::min(13, p.delayDiv))] * 60. / std::max(20., std::min(400., (double)p.bpm)) : (double)p.delayTime;
  return std::max(0.02, std::min(1.9, t));
}

inline double midiToHz(double n) { return 440. * std::exp2((n - 69.) / 12.); }

// JP-8000 detune knob response (Adam Szabo, 2010), same curve as HyperSaw
inline double jpDetune(double x) {
  double y = 10028.7312891634;
  y = y * x - 50818.8652045924;  y = y * x + 111363.4808729368;
  y = y * x - 138150.6761080548; y = y * x + 106649.6679158292;
  y = y * x - 53046.9642751875;  y = y * x + 17019.9518580080;
  y = y * x - 3425.0836591318;   y = y * x + 404.2703938388;
  y = y * x - 24.1878824391;     y = y * x + 0.6717417634;
  y = y * x + 0.0030115596;
  return std::min(1., std::max(0., y));
}
constexpr double kMaxDetune = 0.11;  // outer voice at full detune
static const double kSpread15[15] = {-1., -.78, -.58, -.41, -.26, -.14, -.05, 0.,
                                    .052, .143, .262, .413, .583, .782, 1.};
// spread position of unison voice j of n (n voices, centre voice included when n is odd)
inline double sawSpread(int j, int n) {
  if (n <= 1) return 0.;
  double t = (double)j * 14. / (double)(n - 1);
  int i = std::min(13, (int)t);
  double f = t - (double)i;
  return kSpread15[i] * (1. - f) + kSpread15[i + 1] * f;
}

inline double blep(double t, double dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.; }
  if (t > 1. - dt) { t = (t - 1.) / dt; return t * t + t + t + 1.; }
  return 0.;
}

struct Rng { uint32_t s = 12345u; double next() { s = s * 1664525u + 1013904223u; return (double)(s >> 8) / 16777216.0; } };   // same stream as the playground engine

// The voice path runs in double precision (like the playground engine), so the two stay sample close.
struct EnvState {
  double v = 0.0, v0 = 0.0, n = 0.0; int stage = 0;  // 0 idle 1 attack 2 decay/sustain 3 release; n counts samples in the stage
  void on() { stage = 1; n = 0.0; v0 = v; }
  void off() { if (stage && stage != 3) { stage = 3; n = 0.0; v0 = v; } }
  double tick(const Adsr& e, double sr) {
    switch (stage) {
      case 1: { n += 1.0; double f = n / std::max(1.0, (double)e.a * sr * (1.0 - v0));
        if (f >= 1.0) { v = 1.0; stage = 2; n = 0.0; v0 = 1.0; } else v = v0 + (1.0 - v0) * envShape(f, e.ca, true); break; }
      case 2: { n += 1.0; double f = n / std::max(1.0, (double)e.d * sr); v = f >= 1.0 ? (double)e.s : v0 + ((double)e.s - v0) * envShape(f, e.cd, false); break; }
      case 3: { n += 1.0; double f = n / std::max(1.0, (double)e.r * sr); if (f >= 1.0) { v = 0.0; stage = 0; } else v = v0 * (1.0 - envShape(f, e.cr, false)); break; }
      default: break;
    }
    return v;
  }
};

// Filters. LP24 / LP18 / LP12 / LP6 / Jupiter: four pole ladder (zero delay feedback) with the taps. Moog and Acid: nonlinear four stage ladders, 2x oversampled. MS-20: two pole with hot resonance and clipped state.
// SEM: clean two pole. HP, BP, Notch, HP24, BP24: state variable filters. Comb+ and Comb-: feedback comb tuned by the cutoff. Formant: three vowel resonators, the cutoff sweeps A E I O U.
static const double kFormants[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
struct HalfBand33 { double h[33], o[16];
  HalfBand33() { auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
    for (int j = 0; j < 33; ++j) { double r = 2.0 * j / 32.0 - 1.0, w = i0(8.0 * std::sqrt(1.0 - r * r)) / i0(8.0); int k = j - 16; h[j] = (k == 0 ? 0.5 : std::sin(3.14159265358979323846 * k / 2.0) / (3.14159265358979323846 * k)) * w; }
    for (int k = 0; k < 16; ++k) o[k] = h[2 * k + 1]; } };
inline const HalfBand33& halfBand33() { static const HalfBand33 hb; return hb; }
// push two samples taken at twice the rate, return one sample at the base rate (33 tap half-band, 8 sample delay at the base rate)
inline double dec2(double* s, int& i, double a, double b) {
  const HalfBand33& hb = halfBand33(); i = (i + 1) & 63; s[i] = a; const int p = i;
  double y = 0.5 * s[(p - 16) & 63]; for (int k = 0; k < 16; ++k) y += hb.o[k] * s[(p - 2 * k - 1) & 63];
  i = (i + 1) & 63; s[i] = b; return y;
}
struct Filter {
  double s[4] = {0, 0, 0, 0}, z1 = 0, z2 = 0, z3 = 0, z4 = 0, y[4] = {0, 0, 0, 0}, inE = 0, outE = 0, t[4] = {0, 0, 0, 0}, yy[4] = {0, 0, 0, 0}, fbl = 0, cd = 0, fz[6] = {0, 0, 0, 0, 0, 0}, hp_ = 0, bp_ = 0, lp_ = 0;
  double se = 0, ssr = 0, sa = 0, sl = 0, sm = 0, mi = 0, mo = 0;   // filter Drive: level tracking saturator in front of every filter type
  double hx[32] = {}, hs[64] = {}; int hxi = 0, hsi = 0;   // history of the 2x oversampled drive stage (HQ)
  double lc = -1, lsr = -1, lg = 0; int ci = 0; float* cb = nullptr; bool cbInit = false;   // cb: 4096 floats for the comb modes, lent by the engine
  void svf(double x, double g, double R, bool st) {
    const double a1 = st ? z3 : z1, a2 = st ? z4 : z2;
    const double hp = (x - (2 * R + g) * a1 - a2) / (1 + 2 * R * g + g * g), bp = g * hp + a1, lp = g * bp + a2;
    if (st) { z3 = g * hp + bp; z4 = g * bp + lp; } else { z1 = g * hp + bp; z2 = g * bp + lp; }
    hp_ = hp; bp_ = bp; lp_ = lp;
  }
  // Filter Drive, the same for every filter type: it saturates relative to the signal's own level, so the knob does the same on a quiet or a loud sound; peak shape is kept and the average level is matched in and out.
  double sat(double x, double d, double sr) {
    d = std::min(1.0, d); const double ax = std::fabs(x);
    if (sr != ssr) { ssr = sr; sa = 1 - std::exp(-1 / (0.002 * sr)); sl = 1 - std::exp(-1 / (0.08 * sr)); sm = 1 - std::exp(-1 / (0.06 * sr)); }
    se += (ax > se ? sa : sl) * (ax - se);
    const double e = std::max(1.57 * se, 1e-5), G = 1 + 10 * d * d; double y = e * std::tanh(G * x / e) / std::tanh(G);
    mi += sm * (ax - mi); mo += sm * (std::fabs(y) - mo);
    y *= mo > 1e-7 ? std::min(2.0, mi / mo) : 1.0;
    return x + (y - x) * std::min(1.0, d * 12);
  }
  // HQ: the drive stage runs at twice the sample rate (same 33 tap half-band as the colour stack, 8 samples of delay), so its harmonics do not fold back as fizz
  double satOS(double v, double d, double sr) {
    const HalfBand33& hb = halfBand33(); hx[hxi] = v; const int xc = hxi; hxi = (hxi + 1) & 31;
    const double u0 = hx[(xc - 8) & 31]; double u1 = 0; for (int k = 0; k < 16; ++k) u1 += hb.o[k] * hx[(xc - k) & 31]; u1 *= 2.0;
    hsi = (hsi + 1) & 63; hs[hsi] = sat(u0, d, 2.0 * sr);
    const int p = hsi; double y = 0.5 * hs[(p - 16) & 63]; for (int k = 0; k < 16; ++k) y += hb.o[k] * hs[(p - 2 * k - 1) & 63];
    hsi = (hsi + 1) & 63; hs[hsi] = sat(u1, d, 2.0 * sr);
    return y;
  }
  double process(double x, FilterMode m, double cutoffHz, double reso, double drive, double sr, bool hq = true) {
    if (m == FilterMode::Off) return x;
    if (drive > 0.001) { x = hq ? satOS(x, drive, sr) : sat(x, drive, sr); drive *= (m == FilterMode::Moog || m == FilterMode::Acid) ? 0.15 : 0.4; }   // the ladders keep a little of their own drive on top
    double g; if (cutoffHz == lc && sr == lsr) g = lg; else { const double fc = std::min(cutoffHz, 0.45 * sr); g = std::tan(kPiD * fc / sr); lc = cutoffHz; lsr = sr; lg = g; }
    switch (m) {
      case FilterMode::LP24: case FilterMode::LP18: case FilterMode::LP12: case FilterMode::LP6: case FilterMode::Jupiter: {
        const double G = g / (1 + g), G2 = G * G, G4 = G2 * G2, k = 3.95 * reso, ig = 1 / (1 + g);
        const double S = G2 * G * s[0] * ig + G2 * s[1] * ig + G * s[2] * ig + s[3] * ig;
        const double dg = 0.5 + 3 * drive; double inp = std::tanh(x * dg) / dg; if (m == FilterMode::Jupiter) inp *= 1 + 0.2 * k;
        const double fa = 1 - std::exp(-1 / (0.03 * sr)); inE += fa * (std::fabs(x) - inE); outE += fa * (std::fabs(inp) - outE);
        if (outE > 1e-5 && drive > 0) inp *= std::min(4.0, std::max(1.0, inE / outE));
        const double y4 = (G4 * inp + S) / (1 + k * G4), u = inp - k * y4; double xi = u;
        for (int i = 0; i < 4; ++i) { const double v = G * (xi - s[i]); y[i] = v + s[i]; s[i] = y[i] + v; xi = y[i]; }
        return (m == FilterMode::LP24 || m == FilterMode::Jupiter) ? y[3] : (m == FilterMode::LP18 ? y[2] : (m == FilterMode::LP12 ? y[1] : y[0]));
      }
      case FilterMode::Moog: {
        const double ga = 1 - std::exp(-kPiD * std::min(cutoffHz, 0.45 * sr) / sr), k = 4 * reso, dg = 1 + 3 * drive; double o = 0;
        for (int p = 0; p < 2; ++p) { const double u = std::tanh(x * dg * 0.8 - k * yy[3]);
          yy[0] += ga * (u - t[0]); t[0] = std::tanh(yy[0]); yy[1] += ga * (t[0] - t[1]); t[1] = std::tanh(yy[1]); yy[2] += ga * (t[1] - t[2]); t[2] = std::tanh(yy[2]); yy[3] += ga * (t[2] - t[3]); t[3] = std::tanh(yy[3]); o += yy[3]; }
        return 0.5 * o * (1 + 0.3 * k) / std::sqrt(dg);
      }
      case FilterMode::MS20: {
        const double R = 0.5 * (1 - 0.975 * reso) + 0.012, dg = 1 + 2 * drive; svf(std::tanh(x * dg * 1.2) / dg, g, R, false);
        z1 = std::tanh(z1 * 0.7) / 0.7; z2 = std::tanh(z2 * 0.7) / 0.7; return std::tanh(lp_ * 1.1) * 0.95;
      }
      case FilterMode::SEM: { const double R = 0.5 * (1 - 0.9 * reso) + 0.06; svf(x, g, R, false); return lp_; }
      case FilterMode::Acid: {
        const double ga = 1 - std::exp(-kPiD * std::min(cutoffHz, 0.45 * sr) / sr), k = 4.1 * reso, dg = 1 + 5 * drive; double o = 0;
        for (int p = 0; p < 2; ++p) { const double fbv = yy[3] - fbl; fbl += 0.003 * (yy[3] - fbl);
          const double u = std::tanh(x * dg * 0.9 - k * fbv * 0.97);
          yy[0] += ga * (u - t[0]); t[0] = std::tanh(yy[0]); yy[1] += ga * (t[0] - t[1]); t[1] = std::tanh(yy[1]); yy[2] += ga * (t[1] - t[2]); t[2] = std::tanh(yy[2]); yy[3] += ga * (t[2] - t[3]); t[3] = std::tanh(yy[3]); o += 0.6 * yy[2] + 0.4 * yy[3]; }
        return 0.5 * o * (1 + 0.25 * k) / std::sqrt(dg);
      }
      case FilterMode::CombP: case FilterMode::CombM: {
        if (!cb) return x;
        if (!cbInit) { for (int i = 0; i < 4096; ++i) cb[i] = 0.f; cbInit = true; }
        const double f = std::max(30.0, std::min(0.45 * sr, cutoffHz)), D = std::max(2.0, std::min(4090.0, sr / f)), fb = (m == FilterMode::CombP ? 1.0 : -1.0) * std::min(0.96, reso * 0.96); const int n = 4096;
        double rp = (double)ci - D; if (rp < 0) rp += n; const int i0 = (int)std::floor(rp); const double fr = rp - i0, a = cb[i0 % n], b = cb[(i0 + 1) % n]; double d = a * (1 - fr) + b * fr;
        cd += 0.55 * (d - cd); d = cd;
        const double yv = x + fb * d; cb[ci] = (float)yv; ci = (ci + 1) % n; return yv * (1 - 0.5 * std::fabs(fb)) * 0.8;
      }
      case FilterMode::Formant: {
        const double pos = std::min(0.9999, std::max(0.0, std::log(std::max(20.0, cutoffHz) / 20) / std::log(1000.0))) * 4; const int i = (int)std::floor(pos); const double fr = pos - i, Q = 3 + reso * 20; double o = 0;
        const double* A = kFormants[i]; const double* B = kFormants[i + 1];
        for (int j = 0; j < 3; ++j) { const double f = A[j] + (B[j] - A[j]) * fr, gg = std::tan(kPiD * std::min(f, 0.45 * sr) / sr), R = 0.5 / Q, a1 = fz[j * 2], a2 = fz[j * 2 + 1];
          const double hp = (x - (2 * R + gg) * a1 - a2) / (1 + 2 * R * gg + gg * gg), bp = gg * hp + a1; fz[j * 2] = gg * hp + bp; fz[j * 2 + 1] = gg * bp + (gg * bp + a2); o += bp * (j == 0 ? 1 : (j == 1 ? 0.7 : 0.4)) * 2 * R * Q * 0.5; }
        return o * 1.6;
      }
      default: break;
    }
    const double R = 0.5 * (1 - 0.95 * reso) + 0.02;
    svf(x, g, R, false); const double hp = hp_, bp = bp_, lp = lp_;
    if (m == FilterMode::HP) return hp;
    if (m == FilterMode::BP) return bp * (2 * R);
    if (m == FilterMode::Notch) return hp + lp;
    const double R2 = 0.55;
    if (m == FilterMode::HP24) { svf(hp, g, R2, true); return hp_; }
    svf(bp * (2 * R), g, R2, true); return bp_ * (2 * R2);   // BP24
  }
};

// LFO shapes 0..6: sine, triangle, square, saw up, random square (new value every cycle), random round (glides between random values), ramp down
static const double kMenvBeats[16] = {16, 8, 4, 2, 3, 4. / 3, 1, 1.5, 2. / 3, 0.5, 0.75, 1. / 3, 0.25, 0.375, 1. / 6, 0.125};   // drawn envelope length in beats for menvDiv
inline double lfoWave(int sh, double ph, double cur, double prev) {
  switch (sh) { case 1: return 4 * std::fabs(ph - 0.5) - 1; case 2: return ph < 0.5 ? 1.0 : -1.0; case 3: return 2 * ph - 1; case 4: return cur; case 5: return prev + (cur - prev) * (1 - std::cos(kPiD * ph)) * 0.5; case 6: return 1 - 2 * ph; default: return std::sin(2 * kPiD * ph); }
}

// steep high pass / low pass: Butterworth cascades of biquads (48 dB = 8th order, 96 dB = 16th order)
inline void bwDesign(double* c, int sections, double fc, double sr, bool hp) {
  const int order = sections * 2; const double w = std::tan(kPiD * std::min(fc, 0.45 * sr) / sr);
  for (int k = 0; k < sections; ++k) { const double q = 1.0 / (2.0 * std::cos(kPiD * (2 * k + 1) / (2.0 * order))), n = 1.0 / (1.0 + w / q + w * w); const int o = k * 5;
    if (hp) { c[o] = n; c[o + 1] = -2.0 * n; c[o + 2] = n; } else { c[o] = w * w * n; c[o + 1] = 2.0 * c[o]; c[o + 2] = c[o]; }
    c[o + 3] = 2.0 * (w * w - 1.0) * n; c[o + 4] = (1.0 - w / q + w * w) * n; }
}
inline double bwRun(const double* c, double* z, int sections, double x) {
  for (int k = 0; k < sections; ++k) { const int o = k * 5, zi = 2 * k; const double y = c[o] * x + z[zi]; z[zi] = c[o + 1] * x - c[o + 3] * y + z[zi + 1]; z[zi + 1] = c[o + 2] * x - c[o + 4] * y; x = y; }
  return x;
}
// Butterworth hi pass + lo pass pair, 6..96 dB/oct (orders 1,2,3,4,8,16), stereo. Same as AuxF in the playground engine.
struct AuxF {
  double fh = 0, fl = 0, sr = 0, hg = 0, lg = 0, h[40] = {}, l[40] = {}, hz[32] = {}, lz[32] = {}, ho[2] = {0, 0}, lo[2] = {0, 0}; int sl = -1, nh = 0, nl = 0; bool hOdd = false, lOdd = false, hOn = false, lOn = false;
  static int ord(int s) { static const int o[6] = {1, 2, 3, 4, 8, 16}; return o[std::max(0, std::min(5, s))]; }
  static double des(double* c, int ns, int N, double fc, double sr_, bool hp) {
    const double w = std::tan(kPiD * std::min(fc, 0.45 * sr_) / sr_);
    for (int k = 0; k < ns; ++k) { const double q = 1.0 / (2.0 * std::cos(kPiD * (2 * k + 1) / (2.0 * N))), n = 1.0 / (1.0 + w / q + w * w); const int o = k * 5;
      if (hp) { c[o] = n; c[o + 1] = -2.0 * n; c[o + 2] = n; } else { c[o] = w * w * n; c[o + 1] = 2.0 * c[o]; c[o + 2] = c[o]; }
      c[o + 3] = 2.0 * (w * w - 1.0) * n; c[o + 4] = (1.0 - w / q + w * w) * n; }
    return w / (1.0 + w);
  }
  void set(double fh_, double fl_, int slope, double sr_) {
    if (fh_ == fh && fl_ == fl && slope == sl && sr_ == sr) return;
    fh = fh_; fl = fl_; sl = slope; sr = sr_;
    const int N = ord(slope), ns = N >> 1; hOn = fh_ > 5.5; lOn = fl_ < 19990.0; nh = nl = ns; hOdd = lOdd = (N & 1) == 1;
    if (hOn) hg = des(h, ns, N, fh_, sr_, true); if (lOn) lg = des(l, ns, N, fl_, sr_, false);
  }
  double tick(double x, int c) {
    if (hOn) { double* z = hz + c * 16; for (int k = 0; k < nh; ++k) { const int o = k * 5, zi = 2 * k; const double y = h[o] * x + z[zi]; z[zi] = h[o + 1] * x - h[o + 3] * y + z[zi + 1]; z[zi + 1] = h[o + 2] * x - h[o + 4] * y; x = y; }
      if (hOdd) { const double v = (x - ho[c]) * hg, lp = v + ho[c]; ho[c] = lp + v; x -= lp; } }
    if (lOn) { double* z = lz + c * 16; for (int k = 0; k < nl; ++k) { const int o = k * 5, zi = 2 * k; const double y = l[o] * x + z[zi]; z[zi] = l[o + 1] * x - l[o + 3] * y + z[zi + 1]; z[zi + 1] = l[o + 2] * x - l[o + 4] * y; x = y; }
      if (lOdd) { const double v = (x - lo[c]) * lg, lp = v + lo[c]; lo[c] = lp + v; x = lp; } }
    return x;
  }
};
// Noise filter, DJ mixer style (same maps as the playground): 0 is off, right is a high-pass, left is a low-pass.
inline double nfHp(double f) { return 40.0 * std::pow(300.0, (std::min(1.0, f) - 0.03) / 0.97); }
inline double nfLp(double f) { return 20000.0 * std::pow(0.005, (std::min(1.0, -f) - 0.03) / 0.97); }
inline float nfFromHz(double hz) { return (float)std::max(0.03, std::min(1.0, 0.03 + 0.97 * std::log(std::max(40.0, hz) / 40.0) / std::log(300.0))); }
struct Voice {
  bool active = false; int note = 60; double vel = 1.0; uint64_t age = 0;
  double phase[kLayers][kMaxSaws] = {};
  double samplePos[kLayers] = {};
  double samplePosU[kLayers][kMaxSaws] = {};   // read positions of the extra unison copies of a sample layer
  const Sample* zoneS[kLayers] = {}; int zoneN[kLayers] = {-1, -1, -1};   // chosen zone of a multisampled layer, and the note it was chosen for
  double syncPhase[kLayers] = {}, nzG = 0, gl = 0, glStep = 0, subPh[5] = {}, nzS[20] = {};
  double rnd = 0, sh = 0, sh0 = 0, subPhase = 0, drift[kMaxSaws] = {}, driftT[kMaxSaws] = {};
  double hoL[kLayers][64] = {}, hoR[kLayers][64] = {}; int hoi[kLayers] = {};   // 2x oscillator decimator history
  double lfoPhase = 0, t = 0, stackCents = 0, stackGain = 1;
  int ch = 0; double bend = 0, press = 0, slide = 0;   // MPE: channel of the note, its own bend (semitones), pressure and slide (0..1)
  double lyOut[kLayers] = {}, fmSubPh = 0;
  // control rate values (updated every 4th sample), the second and third LFO, their own random stream (lfoRnd), procedural sample positions and steps
  int ctr = 0; double lfoC = 0, pEnv = 0, pcC[kLayers] = {1, 1, 1}, psC[kLayers] = {0, 0, 0}, fC[kLayers] = {440, 440, 440}, cc[3] = {1000, 1000, 1000}, laC = 0.01, hcC = 0.9;
  double lp2[2] = {0, 0}, sa[2] = {0, 0}, sb[2] = {0, 0}, lc2[2] = {0, 0}; uint32_t rs = 1;
  double sp[4] = {0, 0, 0, 0}, sq[4] = {1, 1, 1, 1}, ax[8] = {0, 0, 0, 0, 0, 0, 0, 0}, svL[kMxSrc] = {}, fzv[kFreeN] = {}, bw[40] = {}, bwz[32] = {}, bwF = -1.0; int bwN = 0; bool bwH = false; AuxF ax2[2];
  EnvState amp, amp2, amp3, fenv, fenv2, fenv3; Filter fl[3], fr[3], fl2[3], fr2[3]; AuxF ax3[2]; double bL[5] = {}, bR[5] = {}; double hpL = 0, hpR = 0; bool oneShot = false;
  double lfoRnd() { rs = rs * 1664525u + 1013904223u; return (double)(rs >> 8) / 16777216.0 * 2.0 - 1.0; }
};


// ---- effects ----
struct DelayLine {
  std::vector<float> b; size_t w = 0;   // float storage, like the playground engine's Float32Array
  void init(size_t n) { b.assign(n + 4, 0.f); w = 0; }
  void push(double x) { b[w] = (float)x; if (++w >= b.size()) w = 0; }
  double read(double d) const {  // d samples back, linear interpolation
    double rp = (double)w - d; while (rp < 0) rp += (double)b.size(); if (rp >= (double)b.size()) rp -= (double)b.size(); size_t i0 = (size_t)rp; double f = rp - (double)i0;
    size_t i1 = i0 + 1 >= b.size() ? 0 : i0 + 1; return b[i0] * (1. - f) + b[i1] * f; }
};
struct Reverb {
  struct Comb { std::vector<float> b; size_t i = 0; double lp = 0; double run(double x, double fb, double damp) { double o = b[i]; lp = o * (1. - damp) + lp * damp; b[i] = (float)(x + lp * fb); if (++i >= b.size()) i = 0; return o; } };
  struct Ap { std::vector<float> b; size_t i = 0; double run(double x) { double o = b[i]; double y = -x + o; b[i] = (float)(x + o * 0.5); if (++i >= b.size()) i = 0; return y; } };
  Comb c[2][8]; Ap a[2][4];
  void init(double sr) {
    const int cl[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, al[4] = {556, 441, 341, 225};
    double k = sr / 44100.;
    for (int ch = 0; ch < 2; ++ch) { for (int j = 0; j < 8; ++j) { c[ch][j].b.assign((size_t)((cl[j] + ch * 23) * k), 0.f); c[ch][j].i = 0; c[ch][j].lp = 0; }
      for (int j = 0; j < 4; ++j) { a[ch][j].b.assign((size_t)((al[j] + ch * 11) * k), 0.f); a[ch][j].i = 0; } }
  }
  // input mono, outputs wet L/R
  void run(double in, double size, double damp, double& wl, double& wr) {
    double fb = 0.70 + 0.27 * size, o[2];
    for (int ch = 0; ch < 2; ++ch) { double s = 0; for (int j = 0; j < 8; ++j) s += c[ch][j].run(in * 0.15, fb, damp); for (int j = 0; j < 4; ++j) s = a[ch][j].run(s); o[ch] = s; }
    wl = o[0]; wr = o[1];
  }
};
// ---- colour stack: Drive, Transistor, Fuzz (PurrOne stages), 2x oversampled with a 33 tap half-band, fixed 16 sample latency ----
inline double sstep(double t) { t = t < 0. ? 0. : t > 1. ? 1. : t; return t * t * (3. - 2. * t); }
inline double asymTanh(double u, double nl) { return u >= 0. ? std::tanh(u) : nl * std::tanh(u / nl); }
inline double purrShaper(double x, double drive, double xs, double fuzz) {
  const double dn = sstep((drive - 0.8) * 5.), xn = sstep((xs - 0.8) * 5.), fn = sstep((fuzz - 0.8) * 5.); double y = x;
  if (drive > 0.001) { y = std::tanh(x * (1. + drive * 5. + dn * 30.)); if (dn > 0.) y += dn * (std::tanh(y * (2. + 10. * dn)) - y); }
  if (xs > 0.001) { const double nl = std::max(0.25, 1. - 0.3 * xs - 0.25 * xn), u = y * (1. + xs * 5. + xn * 30.); y = asymTanh(u, nl); y += (0.3 * xs + 0.25 * xn) * y * y; if (xn > 0.) { const double y2 = asymTanh(y * (2. + 10. * xn) + 0.15 * xn, nl); y += xn * (y2 - y); } }
  if (fuzz > 0.001) { const double fz = 1. + fuzz * 14. + fn * 70., bf = 0.5 * std::min(1., fuzz); y = std::tanh(y * fz + bf) - std::tanh(bf); if (fn > 0.) { const double r = std::sqrt(y * y + 0.02) - 0.1414; y += fn * 0.7 * (r - 0.3); y = std::tanh(y * (1. + 0.8 * fn)); } }
  return y;
}
inline double purrMakeup(double drive, double xs, double fuzz, double ref) { double a = 0., b = 0.; for (int i = 0; i < 64; ++i) { const double x = ref * std::sin(2. * kPiD * (double)i / 64.); a += x * x; const double y = purrShaper(x, drive, xs, fuzz); b += y * y; } const double m = b > 1e-9 ? std::sqrt(a / b) : 1.; return std::min(4., std::max(0.25, m)); }
struct DriveCh {
  double x[32] = {}, s[64] = {}, dd[16] = {}; int xi = 0, si = 0, di = 0; double dc = 0.;
  double run(double v, bool on, double drive, double xs, double fuzz, double mk, double mix) {
    const HalfBand33& hb = halfBand33(); x[xi] = v; const int xc = xi; xi = (xi + 1) & 31;
    const double dry = dd[di]; dd[di] = v; di = (di + 1) & 15;
    if (!on) { si = (si + 1) & 63; s[si] = 0.; si = (si + 1) & 63; s[si] = 0.; dc = 0.; return dry; }
    const double u0 = x[(xc - 8) & 31]; double u1 = 0; for (int k = 0; k < 16; ++k) u1 += hb.o[k] * x[(xc - k) & 31]; u1 *= 2.0;
    si = (si + 1) & 63; s[si] = purrShaper(u0 * 1.5, drive, xs, fuzz) * mk / 1.5;
    const int p = si; double y = 0.5 * s[(p - 16) & 63]; for (int k = 0; k < 16; ++k) y += hb.o[k] * s[(p - 2 * k - 1) & 63];
    si = (si + 1) & 63; s[si] = purrShaper((double)u1 * 1.5, drive, xs, fuzz) * mk / 1.5;
    dc += 0.0005 * ((double)y - dc); return dry * (1. - mix) + ((double)y - dc) * mix; } };
struct DriveStage {
  DriveCh c[2]; double kd = -1., kx = -1., kf = -1., mk = 1.; double sl[16] = {}, sr[16] = {}; int si = 0; double oL = 0., oR = 0., sL = 0., sR = 0.;
  void process(const Params& p, double L, double R, double sbl, double sbr) {
    const double d = p.drvDrive, xs = p.drvXs, fz = p.drvFuzz; const bool on = d > 0.001 || xs > 0.001 || fz > 0.001;
    if (on && (d != kd || xs != kx || fz != kf)) { kd = d; kx = xs; kf = fz; mk = purrMakeup(d, xs, fz, 0.75); }
    oL = c[0].run(L, on, d, xs, fz, mk, p.drvMix); oR = c[1].run(R, on, d, xs, fz, mk, p.drvMix);
    sL = sl[si]; sR = sr[si]; sl[si] = sbl; sr[si] = sbr; si = (si + 1) & 15; } };
// ---- 6 band EQ: low cut, low shelf, 2 bells, high shelf, high cut (RBJ biquads, double precision).
// Bands 2 to 5 can also be dynamic (their gain moves with the level inside the band) and can saturate only their own band. ----
enum class EqType { HP, LS, PK, HS, LP, BP };
inline void eqCoef(EqType type, double f, double g, double q, double sr, double* o) {
  const double w = 2.0 * kPiD * std::min(std::max(f, 10.0), 0.45 * sr) / sr, c = std::cos(w), sn = std::sin(w), al = sn / (2.0 * std::max(0.1, q));
  double b0, b1, b2, a0, a1, a2;
  if (type == EqType::HP) { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
  else if (type == EqType::LP) { b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
  else if (type == EqType::BP) { b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
  else { const double A = std::pow(10.0, g / 40.0);
    if (type == EqType::PK) { b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; }
    else { const double be = 2 * std::sqrt(A) * al;
      if (type == EqType::LS) { b0 = A * ((A + 1) - (A - 1) * c + be); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - be); a0 = (A + 1) + (A - 1) * c + be; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - be; }
      else { b0 = A * ((A + 1) + (A - 1) * c + be); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - be); a0 = (A + 1) - (A - 1) * c + be; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - be; } } }
  o[0] = b0 / a0; o[1] = b1 / a0; o[2] = b2 / a0; o[3] = a1 / a0; o[4] = a2 / a0;
}
inline double lcosh(double x) { const double a = std::fabs(x); return a > 15 ? a - 0.693147 : std::log(std::cosh(x)); }
inline double adaaTanh(double v, double v1) { const double d = v - v1; return std::fabs(d) < 1e-4 ? std::tanh(0.5 * (v + v1)) : (lcosh(v) - lcosh(v1)) / d; }   // antiderivative anti-aliased tanh
// saturation types: 0 Tube, 1 Tape, 2 Fuzz, 3 Soft, 4 Hard clip, 5 Fold, 6 Diode, 7 Warm
static const double kSatDr[8] = {7, 4.5, 16, 3, 6, 5, 5, 2.5}, kSatBias[8] = {0.3, 0, 0.55, 0, 0, 0, 0.8, 0.5}, kSatOut[8] = {1, 1, 0.85, 1, 0.9, 0.9, 0.9, 1};
inline double satF(int t, double v) { return t == 4 ? (v > 1 ? 1.0 : v < -1 ? -1.0 : v) : t == 5 ? std::sin(v) : std::tanh(v); }
inline double satAD(int t, double v, double v1) {
  const double d = v - v1;
  if (t == 4) { auto F = [](double x) { const double a = std::fabs(x); return a <= 1 ? 0.5 * x * x : a - 0.5; }; return std::fabs(d) < 1e-4 ? satF(4, 0.5 * (v + v1)) : (F(v) - F(v1)) / d; }
  if (t == 5) return std::fabs(d) < 1e-4 ? std::sin(0.5 * (v + v1)) : (std::cos(v1) - std::cos(v)) / d;
  return adaaTanh(v, v1); }
struct EqStage {
  double sr = 48000.0, z[24] = {}, co[30] = {}, bz[24] = {}, bco[30] = {}; bool act[6] = {}, any = false, need = false; double oL = 0., oR = 0.;
  std::vector<double> key; unsigned char dyn[6] = {}, satT[6] = {}, below[6] = {}; double sat[6] = {}, nrm[6] = {}, env[6] = {}, gcur[6] = {}, f[6] = {}, g0[6] = {}, q[6] = {}, thr[6] = {}, rng[6] = {}, ac[6] = {}, rc[6] = {}, u1[12] = {}, dc[12] = {}; unsigned ctr = 0;
  void prepare(double s) { sr = s; for (double& v : z) v = 0; for (double& v : bz) v = 0; key.clear(); any = false; need = false; ctr = 0;
    for (int i = 0; i < 6; ++i) { dyn[i] = 0; sat[i] = 0; env[i] = 0; gcur[i] = 0; } for (int i = 0; i < 12; ++i) u1[i] = dc[i] = 0; }
  void update(const Params& p) {
    const bool on[6] = {p.eq1On, p.eq2On, p.eq3On, p.eq4On, p.eq5On, p.eq6On}; const double fr[6] = {p.eq1F, p.eq2F, p.eq3F, p.eq4F, p.eq5F, p.eq6F}, gn[6] = {0, p.eq2G, p.eq3G, p.eq4G, p.eq5G, 0}, qq[6] = {0.7071, 0.7071, p.eq3Q, p.eq4Q, 0.7071, 0.7071};
    const double dy[6] = {0, p.eq2Dyn, p.eq3Dyn, p.eq4Dyn, p.eq5Dyn, 0}, th[6] = {0, p.eq2Thr, p.eq3Thr, p.eq4Thr, p.eq5Thr, 0}, at[6] = {0, p.eq2Atk, p.eq3Atk, p.eq4Atk, p.eq5Atk, 0}, rl[6] = {0, p.eq2Rel, p.eq3Rel, p.eq4Rel, p.eq5Rel, 0};
    const double sa[6] = {0, p.eq2Sat, p.eq3Sat, p.eq4Sat, p.eq5Sat, 0}, st[6] = {0, (double)p.eq2SatT, (double)p.eq3SatT, (double)p.eq4SatT, (double)p.eq5SatT, 0}; const bool bl[6] = {false, p.eq2Below, p.eq3Below, p.eq4Below, p.eq5Below, false};
    std::vector<double> k; k.reserve(48); for (int b = 0; b < 6; ++b) { k.push_back(on[b]); k.push_back(fr[b]); k.push_back(gn[b]); k.push_back(qq[b]); k.push_back(dy[b]); k.push_back(th[b]); k.push_back(at[b]); k.push_back(rl[b]); k.push_back(bl[b]); k.push_back(sa[b]); k.push_back(st[b]); } k.push_back(p.eqBypass);
    if (k == key) return;
    key = k;
    static const EqType t[6] = {EqType::HP, EqType::LS, EqType::PK, EqType::PK, EqType::HS, EqType::LP}; bool anyB = false, needB = false;
    for (int b = 0; b < 6; ++b) { const bool gb = b >= 1 && b <= 4; const double g = gn[b]; const bool dn = gb && on[b] && std::fabs(dy[b]) > 0.01; const double sv = gb && on[b] ? sa[b] : 0;
      dyn[b] = dn ? 1 : 0; sat[b] = sv > 0.001 ? sv : 0; f[b] = fr[b]; g0[b] = g; q[b] = qq[b];
      const bool a = on[b] && !(gb && std::fabs(g) < 0.01 && !dn && !(sv > 0.001)); act[b] = a;
      if (a) { anyB = true; if (!dn) gcur[b] = g; else if (gcur[b] == 0 && !env[b]) gcur[b] = g; eqCoef(t[b], fr[b], gcur[b], qq[b], sr, &co[b * 5]); }
      if (dn || sat[b] > 0) { needB = true; const EqType bt = b == 1 ? EqType::LP : (b == 4 ? EqType::HP : EqType::BP); eqCoef(bt, fr[b], 0, b == 1 || b == 4 ? 0.7071 : std::max(0.5, qq[b]), sr, &bco[b * 5]); }
      if (dn) { thr[b] = th[b]; rng[b] = dy[b]; ac[b] = 1 - std::exp(-1 / std::max(1.0, at[b] * 0.001 * sr)); rc[b] = 1 - std::exp(-1 / std::max(1.0, rl[b] * 0.001 * sr)); below[b] = bl[b] ? 1 : 0; }
      if (sat[b] > 0) { const int ty = std::max(0, std::min(7, (int)st[b])); satT[b] = (unsigned char)ty; const double dr = 1 + sat[b] * kSatDr[ty], r = 0.25, y = satF(ty, dr * r + kSatBias[ty]) - satF(ty, kSatBias[ty]); nrm[b] = y > 1e-6 ? r / y * kSatOut[ty] : 1; } }
    any = anyB && !p.eqBypass; need = needB; }
  double satOne(int b, double c, int ch) { const int t = satT[b]; const double dr = 1 + sat[b] * kSatDr[t], bi = kSatBias[t], v = dr * c + bi; const int i = b * 2 + ch; const double v1 = u1[i]; u1[i] = v;
    double y = (satAD(t, v, v1) - satF(t, bi)) * nrm[b]; const double mix = std::min(1.0, sat[b] * 5); y = c + (y - c) * mix; dc[i] += 0.0008 * (y - dc[i]); return y - dc[i]; }
  void process(double L, double R) {
    if (!any) { oL = L; oR = R; return; }
    double l = L, r = R; const bool tick = need && ((++ctr & 15u) == 0);
    for (int b = 0; b < 6; ++b) { if (!act[b]) continue; const int dy = dyn[b]; const bool st = sat[b] > 0;
      if (dy || st) { const int c = b * 5, i = b * 4; const double b0 = bco[c], b1 = bco[c + 1], b2 = bco[c + 2], a1 = bco[c + 3], a2 = bco[c + 4];
        const double cl = b0 * l + bz[i]; bz[i] = b1 * l - a1 * cl + bz[i + 1]; bz[i + 1] = b2 * l - a2 * cl; const double cr = b0 * r + bz[i + 2]; bz[i + 2] = b1 * r - a1 * cr + bz[i + 3]; bz[i + 3] = b2 * r - a2 * cr;
        if (dy) { const double lv = 0.5 * (std::fabs(cl) + std::fabs(cr)); env[b] += (lv > env[b] ? ac[b] : rc[b]) * (lv - env[b]); }
        if (st) { l += satOne(b, cl, 0) - cl; r += satOne(b, cr, 1) - cr; } }
      if (tick && dy) { const double db = 20 * std::log10(env[b] + 1e-9); double over = below[b] ? thr[b] - db : db - thr[b]; if (over < 0) over = 0; const double rg = rng[b], dg = rg > 0 ? std::min(rg, 0.75 * over) : std::max(rg, -0.75 * over);
        gcur[b] += 0.35 * (g0[b] + dg - gcur[b]); static const EqType t[6] = {EqType::HP, EqType::LS, EqType::PK, EqType::PK, EqType::HS, EqType::LP}; eqCoef(t[b], f[b], gcur[b], q[b], sr, &co[b * 5]); }
      const double* c = &co[b * 5]; double* zz = &z[b * 4];
      double y = c[0] * l + zz[0]; zz[0] = c[1] * l - c[3] * y + zz[1]; zz[1] = c[2] * l - c[4] * y; l = y;
      y = c[0] * r + zz[2]; zz[2] = c[1] * r - c[3] * y + zz[3]; zz[3] = c[2] * r - c[4] * y; r = y; }
    oL = l; oR = r; } };
// ---- crush: bit depth and sample rate reduction ----
struct Crush {
  double h[2] = {0, 0}, c = 0, oL = 0, oR = 0;
  void process(const Params& p, double L, double R) {
    const double mix = p.crushMix, bits = p.crushBits, rate = p.crushRate; if (mix <= 0 || (bits >= 15.99 && rate <= 1.001)) { oL = L; oR = R; return; }
    c += 1; if (c >= rate) { c -= rate; const double q = std::pow(2.0, std::max(1.0, bits) - 1), step = 1 / q; h[0] = js_round(L * q) * step; h[1] = js_round(R * q) * step; }
    oL = L + (h[0] - L) * mix; oR = R + (h[1] - R) * mix; }
  static double js_round(double x) { return std::floor(x + 0.5); }   // Math.round: halves go up
};
// ---- width: mid/side with separate width above and below 2 kHz, plus mid and side saturation (side only above 2 kHz) ----
struct WidthStage {
  double sr = 48000, sl = 0, a = 0, u[2] = {0, 0}, oL = 0, oR = 0;
  void prepare(double s) { sr = s; sl = 0; a = 1 - std::exp(-2 * kPiD * 2000 / s); u[0] = u[1] = 0; }
  double sat(int i, double x, double amt) { const double dr = 1 + amt * 5, v = dr * x, y = adaaTanh(v, u[i]); u[i] = v; const double nrm = 0.25 / std::tanh(dr * 0.25), o = y * nrm; return x + (o - x) * std::min(1.0, amt * 4); }
  void process(const Params& p, double L, double R) {
    const double wm = p.widMid, wh = p.widHi, ms = p.msMid, ss = p.msSide; if (wm == 1 && wh == 1 && ms <= 0 && ss <= 0) { oL = L; oR = R; return; }
    double m = 0.5 * (L + R); const double sd = 0.5 * (L - R); sl += a * (sd - sl); const double sh = sd - sl; double hi = sh;
    if (ss > 0) { hi = sat(1, sh, ss); }
    if (ms > 0) { m = sat(0, m, ms); }
    const double s2 = sl * wm + hi * wh; oL = m + s2; oR = m - s2; } };
// Reverb and delay type settings for the shared engines in supurrsaw_space.h (level of each reverb type is matched to the dry level at mix 1, measured with noise: tools/space_probe.cpp)
static const double kRevLevel[11] = {0.29, 1.652, 1.850, 2.367, 1.849, 1.863, 1.868, 1.797, 1.653, 2.243, 1.655};
inline space::ReverbSettings spaceReverbSettings(const Params& p) {
  space::ReverbSettings st; const int t = std::max(1, std::min(10, p.reverbType));
  st.type = (space::ReverbType)(t == 10 ? 1 : t - 1);
  st.lexBlend = t == 10 ? 1.f : std::max(0.f, std::min(1.f, p.rvLexBlend));
  // the plate loop is nearly closed at the top of its range, so Plate and Gated stop at about 8 s
  auto& r = st.p; r.decay = std::max(0.f, std::min(1.55f, p.reverbSize)) * ((t == 1 || t == 8) ? 0.88f : 1.f); const double dm = std::max(0.0, std::min(0.95, (double)p.reverbDamp));
  r.dampHz = (float)(500. + 17500. * (1. - dm / 0.95) * (1. - dm / 0.95)); r.preDelayMs = 0.f; r.size = p.rvRoom; r.modDepth = p.rvMod; r.color = p.rvColor; r.special = p.rvSpecial;
  r.bass = p.rvBass; r.xoverHz = p.rvXover; r.shape = p.rvShape; r.spread = p.rvSpread; r.diffusion = p.rvDiff; r.spin = p.rvSpin; r.wander = p.rvWander; r.early = p.rvEarly; r.lexMode = p.rvLexMode;
  st.shimmerAmount = p.rvShimAmt; st.shimmerSemis = p.rvShimSemis; st.shimmer2Amount = p.rvShim2Amt; st.shimmer2Semis = p.rvShim2Semis; st.shimmer = true;
  st.wetHpHz = 20.f; st.wetLpHz = p.reverbHighCutHz; st.mix = 1.f; st.level = 1.f; return st;
}
inline space::ShimmerDelayParams spaceDelaySettings(const Params& p, double timeSeconds) {
  space::ShimmerDelayParams q; q.type = std::max(0, std::min(4, p.delayType - 1)); q.timeMs = (float)(timeSeconds * 1000.); q.feedback = std::min(0.95f, p.delayFb);
  const double dm = std::max(0.0, std::min(1.0, (double)p.delayDamp)); q.dampHz = (float)(500. + 17500. * (1. - dm) * (1. - dm));
  q.shimmerAmount = p.dlyShimAmt; q.shiftSemis = p.dlyShimSemis; q.crossFb = p.dlyCross; q.wide = p.dlyWide; q.tap2 = p.dlyTap2; q.tap2Ratio = p.dlyTap2Ratio;
  q.voices = std::max(1, std::min(8, p.dlyVoices)); q.slope = p.dlySlope; q.wander = p.dlyWander; q.spin = p.dlySpin; q.diffusion = p.dlyDiff; q.hold = p.dlyHold; q.duck = p.dlyDuck; q.duckThr = p.dlyDuckThr;
  q.smear = p.dlySmear; q.modDepth = p.dlyModDepth; q.modRate = p.dlyModRate; q.level = p.dlyLevel; q.mix = 1.f; return q;
}
struct Fx {
  double sr = 48000.; DelayLine chor, dl, dr, pre, fl[2]; Reverb rev; space::ReverbUnit srev; space::ShimmerDelay sdel; double lfo = 0., lfoT[3] = {0, 0, 0}, dlp[2] = {0, 0}, rhp = 0., dtSm = -1., ph[2][6] = {}, phFb[2] = {0, 0};
  double wt[8] = {1e9, -1e9, 1e9, -1e9, 1e9, -1e9, 1e9, -1e9};   // min/max of the delay and reverb wet signal, for the live display
  void wetTake(float* o) { for (int i = 0; i < 8; ++i) { o[i] = std::fabs(wt[i]) > 1e8 ? 0.f : (float)wt[i]; wt[i] = (i & 1) ? -1e9 : 1e9; } }
  void prepare(double s) { sr = s; chor.init((size_t)(0.05 * s)); dl.init((size_t)(2. * s)); dr.init((size_t)(2. * s)); rev.init(s); srev.prepare((float)s); sdel.prepare((float)s); pre.init((size_t)(0.26 * s)); fl[0].init((size_t)(0.02 * s)); fl[1].init((size_t)(0.02 * s));
    lfo = 0.; lfoT[0] = lfoT[1] = lfoT[2] = 0.; dlp[0] = dlp[1] = 0.; rhp = 0.; dtSm = -1.; for (auto& a : ph) for (double& v : a) v = 0; phFb[0] = phFb[1] = 0; }
  void process(const Params& p, double& L, double& R) {
    const double m = 0.5 * (L + R); const int mt = p.modFxType;
    static const int kOrder[3] = {1, 2, 0};   // stages run flanger, phaser, chorus; the picked type uses the main knobs, the others only run when Stack is on
    for (int oi = 0; oi < 3; ++oi) {
      const int t = kOrder[oi]; double mix, depth, rate, delay, width, fbk;
      if (t == mt) { mix = p.chorusMix; depth = p.chorusDepth; rate = p.chorusRate; delay = p.chorusDelay; width = p.chorusWidth; fbk = p.chorusFb; }
      else if (p.mfxMulti) {
        switch (t) {
          case 0: mix = p.mx0Mix; depth = p.mx0Depth; rate = p.mx0Rate; delay = p.mx0Delay; width = p.mx0Width; fbk = p.mx0Fb; break;
          case 1: mix = p.mx1Mix; depth = p.mx1Depth; rate = p.mx1Rate; delay = p.mx1Delay; width = p.mx1Width; fbk = p.mx1Fb; break;
          default: mix = p.mx2Mix; depth = p.mx2Depth; rate = p.mx2Rate; delay = p.mx2Delay; width = p.mx2Width; fbk = p.mx2Fb; break;
        }
      } else continue;
      if (!(mix > 0)) continue;
      lfoT[t] += rate / sr; if (lfoT[t] >= 1) lfoT[t] -= 1; const double lf = lfoT[t];
      if (t == 1) {   // flanger: short swept delay with feedback
        const double base = std::max(0.0004, delay * 0.00025), fb = std::max(-0.95, std::min(0.95, fbk)), wd = 0.25 * width; double out[2] = {L, R};
        for (int c = 0; c < 2; ++c) { const double x = c ? R : L, phs = lf + (c ? wd : 0), d = (base * (1 + 0.9 * depth * std::sin(2 * kPiD * phs))) * sr, y = fl[c].read(std::max(1.0, d)); fl[c].push(x + fb * y); out[c] = x + mix * y; }
        L = out[0]; R = out[1];
      } else if (t == 2) {   // phaser: 6 allpass stages swept in frequency, with feedback
        const double fb = std::max(-0.95, std::min(0.95, fbk)), wd = 0.25 * width; double out[2] = {L, R};
        for (int c = 0; c < 2; ++c) { const double x = c ? R : L, phs = lf + (c ? wd : 0), f = std::min(0.45 * sr, 220 * std::pow(2.0, depth * 4.2 * (0.5 + 0.5 * std::sin(2 * kPiD * phs)))), tg = std::tan(kPiD * f / sr), a = (tg - 1) / (tg + 1); double* z = ph[c]; double v = x + fb * phFb[c];
          for (int k = 0; k < 6; ++k) { const double y = a * v + z[k]; z[k] = v - a * y; v = y; } phFb[c] = v; out[c] = x * (1 - 0.5 * mix) + v * 0.5 * mix; }
        L = out[0]; R = out[1];
      } else {   // chorus, side-only: the left and right wet signals are opposite, so they cancel in mono
        chor.push(0.5 * (L + R)); const double cd = delay * 0.001; const double d = (cd + 0.006 * depth * std::sin(2. * kPiD * lf)) * sr;
        const double d2 = (cd + 0.005 + 0.006 * depth * std::sin(2. * kPiD * (lf + 0.5))) * sr;
        const double w = chor.read(d) - chor.read(d2);   // adds width without shifting the left/right balance
        L += mix * w; R -= mix * w * width;
      }
    }
    (void)m;
    if (p.delayMix > 0.) {  // ping-pong, darker on every repeat
      const double tt = delaySeconds(p) * sr;
      if (dtSm < 0.) dtSm = tt; dtSm += (tt - dtSm) * (1. - std::exp(-1. / (0.06 * sr)));   // time changes glide like tape instead of clicking
      const double t = dtSm;
      if (p.delayType > 0) {   // shared delay types: the wet signal only, added like the classic one
        float ol = 0.f, orr = 0.f; sdel.process((float)L, (float)R, ol, orr, spaceDelaySettings(p, dtSm / sr));
        const double x = p.delayMix * ol, y = p.delayMix * orr; L += x; R += y; wt[0] = std::min(wt[0], x); wt[1] = std::max(wt[1], x); wt[2] = std::min(wt[2], y); wt[3] = std::max(wt[3], y);
      } else {
      const double a = dl.read(t), b = dr.read(t);
      const double dc = 1. - 0.93 * p.delayDamp, pg = p.delayPing; dlp[0] += dc * (a - dlp[0]); dlp[1] += dc * (b - dlp[1]);
      dl.push(m + (pg * dlp[1] + (1. - pg) * dlp[0]) * p.delayFb); dr.push((pg * dlp[0] + (1. - pg) * dlp[1]) * p.delayFb + (1. - pg) * m);
      L += p.delayMix * dlp[0]; R += p.delayMix * dlp[1];
      { const double x = p.delayMix * dlp[0], y = p.delayMix * dlp[1]; wt[0] = std::min(wt[0], x); wt[1] = std::max(wt[1], x); wt[2] = std::min(wt[2], y); wt[3] = std::max(wt[3], y); }
      }
    }
    if (p.reverbMix > 0.) {  // mid and side are scaled separately: narrow centre, wide sides
      const double ra = 1. - std::exp(-2. * kPiD * std::max(20., (double)p.reverbLowCutHz) / sr);
      rhp += ra * (m - rhp); const double rin = m - rhp;
      double rin2 = rin; if (p.reverbPre > 0.) { pre.push(rin); rin2 = pre.read(std::max(1., p.reverbPre * 0.001 * sr)); }
      double wl, wr, kLvl = 0.29;
      if (p.reverbType == 0) rev.run(rin2, p.reverbSize, p.reverbDamp, wl, wr);
      else { float ol = 0.f, orr = 0.f; srev.process((float)rin2, (float)rin2, ol, orr, spaceReverbSettings(p)); wl = ol; wr = orr; kLvl = kRevLevel[std::max(1, std::min(10, p.reverbType))]; }
      const double wm = 0.5 * (wl + wr), ws = 0.5 * (wl - wr);
      const double outM = wm * 0.8, outS = ws * (0.4 + 1.2 * p.reverbWidth);
      const double k = kLvl;   // wet level (0.29 for the classic reverb) matches the dry level at mix = 1 (measured with noise), so the knob reads as % wet
      const double mx = std::min(1., (double)p.reverbMix);
      { const double x = mx * (outM + outS) * k, y = mx * (outM - outS) * k; wt[4] = std::min(wt[4], x); wt[5] = std::max(wt[5], x); wt[6] = std::min(wt[6], y); wt[7] = std::max(wt[7], y); }
      L = L * (1. - mx) + mx * (outM + outS) * k; R = R * (1. - mx) + mx * (outM - outS) * k;
    }
  }
};

// ---- dynamics after the effects ----
inline double dbToLin(double d) { return std::pow(10., d * 0.05); }
inline double linToDb(double x) { return 20. * std::log10(std::max(x, 1e-6)); }
// 2nd-order Butterworth section; two in a row give a Linkwitz-Riley 4th-order crossover
struct Bq {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  void set(bool hp, double fc, double sr) {
    double w = std::tan(kPiD * std::min(fc, 0.45 * sr) / sr), q = 0.70710678, n = 1. / (1. + w / q + w * w);
    if (hp) { b0 = n; b1 = -2. * n; b2 = n; } else { b0 = w * w * n; b1 = 2. * b0; b2 = b0; }
    a1 = 2. * (w * w - 1.) * n; a2 = (1. - w / q + w * w) * n;
  }
  double tick(double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
struct Lr4 { Bq a, b; void set(bool hp, double fc, double sr) { a.set(hp, fc, sr); b.set(hp, fc, sr); } double tick(double x) { return b.tick(a.tick(x)); } };

struct Dynamics {
  double sr = 48000.;
  // opto (LA-2A style leveller): peak detector, soft knee 3:1, two release speeds (fast 60 ms, slow 1.5 s) so long compression lets go slowly
  double oEnv = 0., oFast = 0., oSlow = 0.;
  // squeeze: one-band glue compressor
  double sEnv = 0., sGr = 0.;
  double gr[3] = {0., 0., 0.};   // meters: opto, OTT average and squeeze gain reduction in dB (for the interface)
  // OTT: three bands, each with a level follower; crossovers at 120 Hz and 2.5 kHz
  Lr4 lo[2], hiSplit1[2], midLo[2], hiHp[2], apLo1[2], apLo2[2];
  double bEnv[3] = {0, 0, 0}, bGain[3] = {1, 1, 1};
  void prepare(double s) {
    sr = s; oEnv = oFast = oSlow = sEnv = sGr = 0.; for (int i = 0; i < 3; ++i) { bEnv[i] = 0.; bGain[i] = 1.; }
    for (int c = 0; c < 2; ++c) { lo[c] = Lr4(); hiSplit1[c] = Lr4(); midLo[c] = Lr4(); hiHp[c] = Lr4(); apLo1[c] = Lr4(); apLo2[c] = Lr4();
      lo[c].set(false, 120., sr); hiSplit1[c].set(true, 120., sr); midLo[c].set(false, 2500., sr); hiHp[c].set(true, 2500., sr);
      apLo1[c].set(false, 2500., sr); apLo2[c].set(true, 2500., sr); }
  }
  static double coef(double seconds, double sr) { return 1. - std::exp(-1. / std::max(1., seconds * sr)); }
  void process(const Params& p, float& L, float& R) { double l = L, r = R; process(p, l, r); L = (float)l; R = (float)r; }
  void process(const Params& p, double& L, double& R) {
    if (p.optoAmt > 0.) {
      double pk = std::max(std::fabs(L), std::fabs(R));
      oEnv += (pk > oEnv ? coef(0.010, sr) : coef(0.040, sr)) * (pk - oEnv);
      double db = linToDb(oEnv), T = -4. - 26. * p.optoAmt, over = db - T, knee = 12., gr;
      if (over <= -knee * 0.5) gr = 0.; else if (over >= knee * 0.5) gr = over * (1. - 1. / 3.);
      else { double x = over + knee * 0.5; gr = (1. - 1. / 3.) * x * x / (2. * knee); }
      oFast += (gr > oFast ? coef(0.010, sr) : coef(0.060 * p.optoRel, sr)) * (gr - oFast);
      oSlow += (gr > oSlow ? coef(0.300, sr) : coef(1.500 * p.optoRel, sr)) * (gr - oSlow);
      double g = dbToLin(-std::max(oFast, 0.8 * oSlow) + 0.45 * (-T) * (1. - 1. / 3.) + p.optoGain);   // auto makeup
      L *= g; R *= g;
    }
    if (p.ottMix > 0.) {
      double in[2] = {L, R}, band[2][3], depth = p.ottDepth;
      for (int c = 0; c < 2; ++c) {
        double low = lo[c].tick(in[c]), rest = hiSplit1[c].tick(in[c]);
        double mid = midLo[c].tick(rest), high = hiHp[c].tick(rest);
        double lowAp = apLo1[c].tick(low) + apLo2[c].tick(low);   // keep the low band in phase with the other two
        band[c][0] = lowAp; band[c][1] = mid; band[c][2] = high;
      }
      const double atk[3] = {0.0218, 0.0135, 0.0104}, rel[3] = {0.247, 0.132, 0.072}, tm = p.ottTime, trimB[3] = {p.ottLow, p.ottMid, p.ottHigh};   // seconds per band (mine, in the range such pedals use)
      double outL = 0., outR = 0.;
      for (int b = 0; b < 3; ++b) {
        double pk = std::max(std::fabs(band[0][b]), std::fabs(band[1][b]));
        bEnv[b] += (pk > bEnv[b] ? coef(atk[b] * tm, sr) : coef(rel[b] * tm, sr)) * (pk - bEnv[b]);
        double db = linToDb(bEnv[b]), gdb = 0.;
        const double Th = -14., Tl = -38., rD = 1. + 5. * depth, rU = 1. + 3. * depth;
        if (db > Th) gdb = -(db - Th) * (1. - 1. / rD);
        else if (db < Tl) gdb = std::min(18. * depth, (Tl - db) * (1. - 1. / rU)) * std::min(1., std::max(0., (db + 80.) / 20.));   // no boosting of silence
        double tg = dbToLin(gdb + 3. * depth + trimB[b]); bGain[b] += (tg - bGain[b]) * 0.05;
        outL += band[0][b] * bGain[b]; outR += band[1][b] * bGain[b];
      }
      L = L * (1. - p.ottMix) + outL * p.ottMix; R = R * (1. - p.ottMix) + outR * p.ottMix;
    }
    if (p.sqzAmt > 0.) {
      double pk = std::max(std::fabs(L), std::fabs(R));
      sEnv += (pk > sEnv ? coef(p.sqzAtk * 0.001, sr) : coef(p.sqzRel * 0.001, sr)) * (pk - sEnv);
      double db = linToDb(sEnv), T = -8. - 14. * p.sqzAmt, R_ = 1. + 3. * p.sqzAmt, over = db - T, knee = 6., gr;
      if (over <= -knee * 0.5) gr = 0.; else if (over >= knee * 0.5) gr = over * (1. - 1. / R_);
      else { double x = over + knee * 0.5; gr = (1. - 1. / R_) * x * x / (2. * knee); }
      sGr += (gr - sGr) * 0.01;
      double g = dbToLin(-sGr + 0.5 * (-T) * (1. - 1. / R_) + p.sqzMakeup);
      L *= g; R *= g;
    }
    gr[0] = p.optoAmt > 0. ? std::max(oFast, 0.8 * oSlow) : 0.;
    gr[1] = p.ottMix > 0. ? 20. * std::log10((bGain[0] + bGain[1] + bGain[2]) / 3. + 1e-9) : 0.;
    gr[2] = p.sqzAmt > 0. ? sGr : 0.;
  }
};

struct Master {
  double sr = 48000., env[3] = {0, 0, 0}, gn[3] = {1, 1, 1}, gr[3] = {0, 0, 0}, xl = 0., xr = 0., outL = 0., outR = 0.;
  Lr4 lo[2], hi1[2], midLo[2], hiHp[2], ap1[2], ap2[2]; AuxF px; double pxHz = 0.; int pxSl = 0;   // px: second hi pass after the clipper
  void prepare(double s) {
    sr = s; px = AuxF(); for (int i = 0; i < 3; ++i) { env[i] = 0.; gn[i] = 1.; gr[i] = 0.; } xl = xr = 0.;
    for (int c = 0; c < 2; ++c) { lo[c].set(false, 150., sr); hi1[c].set(true, 150., sr); midLo[c].set(false, 3000., sr); hiHp[c].set(true, 3000., sr); ap1[c].set(false, 3000., sr); ap2[c].set(true, 3000., sr); }
  }
  static double coef(double seconds, double sr) { return 1. - std::exp(-1. / std::max(1., seconds * sr)); }
  static double lncosh(double u) { double a = std::fabs(u); return a + std::log1p(std::exp(-2. * a)) - 0.6931471805599453; }
  static double clip(double x, double prev, double c) { double d = x - prev; if (std::fabs(d) < 1e-5) return c * std::tanh(0.5 * (x + prev) / c); return c * c * (lncosh(x / c) - lncosh(prev / c)) / d; }
  void process(const Params& p, double L, double R) {
    const double mix = p.dmMix;
    if (!(mix > 0.)) { gr[0] = gr[1] = gr[2] = 0.; outL = L; outR = R; return; }
    double in[2] = {L, R}, band[2][3];
    for (int c = 0; c < 2; ++c) {
      double low = lo[c].tick(in[c]), rest = hi1[c].tick(in[c]), mid = midLo[c].tick(rest), high = hiHp[c].tick(rest);
      band[c][0] = ap1[c].tick(low) + ap2[c].tick(low); band[c][1] = mid; band[c][2] = high;
    }
    const double atk[3] = {0.014, 0.007, 0.0025}, rel[3] = {0.16, 0.09, 0.05}, T0[3] = {-9., -10., -12.}, trim[3] = {p.dmLow, p.dmMid, p.dmHigh};
    const double R_ = 1.5 + 3.5 * p.dmDrive; double wl = 0., wr = 0.;
    for (int b = 0; b < 3; ++b) {
      double pk = std::max(std::fabs(band[0][b]), std::fabs(band[1][b]));
      env[b] += (pk > env[b] ? coef(atk[b], sr) : coef(rel[b], sr)) * (pk - env[b]);
      double T = T0[b] - 12. * p.dmDrive, over = linToDb(env[b]) - T, knee = 8., g;
      if (over <= -knee * 0.5) g = 0.; else if (over >= knee * 0.5) g = over * (1. - 1. / R_); else { double x = over + knee * 0.5; g = (1. - 1. / R_) * x * x / (2. * knee); }
      gn[b] += (dbToLin(-g + 0.85 * (-T) * (1. - 1. / R_) + trim[b] * 6.) - gn[b]) * 0.2; gr[b] = g;
      wl += band[0][b] * gn[b]; wr += band[1][b] * gn[b];
    }
    const double dl0 = band[0][0] + band[0][1] + band[0][2], dr0 = band[1][0] + band[1][1] + band[1][2];
    const double gc = 1. + p.dmClip * 1.2, c = 0.85, a = wl * gc, b2 = wr * gc;
    const double yl = clip(a, xl, c), yr = clip(b2, xr, c); xl = a; xr = b2;
    outL = dl0 * (1. - mix) + yl * mix; outR = dr0 * (1. - mix) + yr * mix;
    if (pxHz >= 40.) { px.set(pxHz, 20000., pxSl, sr); outL = px.tick(outL, 0); outR = px.tick(outR, 1); }
  }
};

// ---- built-in samples: made from maths when the engine is prepared (no recorded or vendor audio). Same generator as makeSamples() in the playground engine. ----
struct SampleBank { std::vector<float> d[kSmpCount]; };
inline std::shared_ptr<const SampleBank> makeSamples(double sr) {
  auto bank = std::make_shared<SampleBank>();
  uint32_t seed = 987654321u;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (double)(seed >> 8) / 16777216.0 * 2.0 - 1.0; };
  const double TP = 2.0 * kPiD;
  auto N = [&](double sec) { return (int)std::floor(sec * sr); };
  auto sgn = [](double x) { return x > 0 ? 1.0 : (x < 0 ? -1.0 : 0.0); };
  typedef std::vector<float> Buf;
  auto fin = [&](int id, Buf a) { double pk = 1e-9; for (float v : a) pk = std::max(pk, (double)std::fabs(v)); const double g = 0.9 / pk; const int n = std::min(64, (int)a.size() >> 2);
    for (int i = 0; i < n; ++i) { float& v = a[a.size() - 1 - i]; v = (float)(v * ((double)i / n)); } for (float& v : a) v = (float)(v * g); bank->d[id] = std::move(a); };
  auto lpn = [&](Buf& a, double c) -> Buf& { double y = 0; for (float& v : a) { y += c * (v - y); v = (float)y; } return a; };
  auto hpn = [&](Buf& a, double c) -> Buf& { double y = 0; for (float& v : a) { y += c * (v - y); v = (float)(v - y); } return a; };
  auto bpn = [&](Buf& a, double f0, double f1) -> Buf& { lpn(a, 1 - std::exp(-TP * f1 / sr)); return hpn(a, 1 - std::exp(-TP * f0 / sr)); };
  auto sweep = [&](double len, double f0, double f1, double tau, double dec, double sat) { Buf a(N(len), 0.f); double ph = 0; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, f = f1 + (f0 - f1) * std::exp(-t / tau); ph += f / sr; const double v = std::sin(TP * ph) * std::exp(-t / dec); a[i] = (float)(sat != 0 ? std::tanh(v * sat) : v); } return a; };
  auto ks = [&](double len, double f, double damp, double bright) { const int D = std::max(2, (int)std::floor(sr / f + 0.5)); Buf buf(D, 0.f), a(N(len), 0.f); double lp = 0;
    for (int i = 0; i < D; ++i) { lp += bright * (rnd() - lp); const double r2 = rnd(); buf[i] = (float)(lp * 1.5 + r2 * 0.3 * bright); }
    int p = 0; double prev = 0; for (size_t i = 0; i < a.size(); ++i) { const double x = buf[p], y = (x + prev) * 0.5 * (1 - damp) + x * damp; prev = x; buf[p] = (float)(y * 0.9995); a[i] = (float)x; if (++p >= D) p = 0; } return a; };
  { Buf a(N(0.012), 0.f); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.0012)); fin(1, lpn(a, 0.25)); }
  { Buf a(N(0.01), 0.f); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.0007)); a[0] = 1.f; fin(2, hpn(a, 0.06)); }
  { Buf a(N(0.02), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)((std::sin(TP * 1900 * t) * 0.8 + r * 0.4) * std::exp(-t / 0.0022)); } fin(3, a); }
  { Buf a = sweep(0.4, 240, 48, 0.035, 0.12, 0); for (int i = 0; i < N(0.004); ++i) { const double r = rnd(); a[i] = (float)(a[i] + r * 0.3 * (1 - (double)i / N(0.004))); } fin(4, a); }
  fin(5, sweep(0.45, 520, 52, 0.022, 0.16, 3.2));
  fin(6, sweep(0.6, 70, 38, 0.06, 0.22, 0));
  { Buf a(N(0.35), 0.f), t1 = sweep(0.2, 260, 185, 0.02, 0.05, 0), nz(a.size(), 0.f); for (size_t i = 0; i < nz.size(); ++i) nz[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.07)); bpn(nz, 900, 9000); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(nz[i] * 1.1 + (i < t1.size() ? t1[i] * 0.7 : 0.0)); fin(7, a); }
  { Buf a(N(0.2), 0.f), t1 = sweep(0.1, 300, 210, 0.012, 0.03, 0), nz(a.size(), 0.f); for (size_t i = 0; i < nz.size(); ++i) nz[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.035)); bpn(nz, 1200, 8000); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(nz[i] * 1.2 + (i < t1.size() ? t1[i] * 0.5 : 0.0)); fin(8, a); }
  { Buf a(N(0.32), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; double e = 0; for (int k = 0; k < 4; ++k) { const double tk = t - k * 0.011; if (tk >= 0) e += (k < 3 ? std::exp(-tk / 0.003) : std::exp(-tk / 0.09)); } a[i] = (float)(rnd() * e); } fin(9, bpn(a, 800, 3500)); }
  { Buf a(N(0.08), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)((std::sin(TP * 1750 * t) * 0.7 + std::sin(TP * 480 * t) * 0.6 + r * 0.3) * std::exp(-t / 0.012)); } fin(10, a); }
  { Buf a(N(0.12), 0.f); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.016)); hpn(a, 0.55); fin(11, hpn(a, 0.5)); }
  { Buf a(N(0.6), 0.f); const double r6[6] = {1, 1.4471, 1.6170, 1.9265, 2.5028, 2.6637}; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; double v = 0; for (double q : r6) v += sgn(std::sin(TP * 330 * q * t)); const double r = rnd(); a[i] = (float)((v / 6 * 0.7 + r * 0.5) * std::exp(-t / 0.11)); } hpn(a, 0.5); fin(12, hpn(a, 0.45)); }
  fin(13, ks(1.4, 261.63, 0.55, 0.35));
  fin(14, ks(1.6, 261.63, 0.12, 1.0));
  { Buf a = ks(0.5, 261.63, 0.7, 0.8); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(a[i] * std::exp(-(double)i / sr / 0.14)); fin(15, a); }
  { Buf a(N(1.8), 0.f); const double f = 261.63; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, m = std::sin(TP * f * 3.5 * t) * 2.6 * std::exp(-t / 0.18); a[i] = (float)(std::sin(TP * f * t + m) * std::exp(-t / 0.5)); } fin(16, a); }
  { Buf a(N(2.4), 0.f); const double f = 523.25, pr[5] = {1, 2.76, 5.4, 8.93, 11.34}, am[5] = {1, 0.55, 0.3, 0.18, 0.1}, dc[5] = {1.4, 0.7, 0.4, 0.25, 0.15}; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; double v = 0; for (int k = 0; k < 5; ++k) v += am[k] * std::sin(TP * f * pr[k] * t) * std::exp(-t / dc[k]); a[i] = (float)v; } fin(17, a); }
  { Buf a(N(0.22), 0.f); double ph = 0; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, f = 160 + 4200 * std::exp(-t / 0.03); ph += f / sr; a[i] = (float)(sgn(std::sin(TP * ph)) * 0.6 * std::exp(-t / 0.07) + std::sin(TP * ph) * 0.4 * std::exp(-t / 0.07)); } fin(18, a); }
  { Buf a(N(0.5), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; a[i] = (float)(rnd() * std::pow(std::sin(kPiD * std::min(1.0, t / 0.5)), 1.5) * std::exp(-t / 0.3)); } fin(19, bpn(a, 500, 6500)); }
  auto saw = [](double f, double t) { return 2.0 * std::fmod(f * t, 1.0) - 1.0; };
  { Buf a(N(0.05), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)(r * 0.5 * std::exp(-t / 0.004) + std::sin(TP * 180 * t) * std::exp(-t / 0.012)); } fin(20, lpn(a, 0.35)); }
  { Buf a = ks(0.15, 523.25, 0.3, 1.0); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(a[i] * std::exp(-(double)i / sr / 0.03)); fin(21, a); }
  { Buf a(N(0.006), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)((r * 0.5 + std::sin(TP * 3200 * t)) * std::exp(-t / 0.0005)); } fin(22, hpn(a, 0.2)); }
  fin(23, sweep(0.03, 1800, 300, 0.006, 0.012, 1.5));
  fin(24, sweep(0.08, 900, 120, 0.012, 0.04, 2));
  { Buf a(N(0.09), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, env = (1 - std::exp(-t / 0.004)) * std::exp(-t / 0.035); const double r = rnd(); a[i] = (float)((saw(440, t) * 0.6 + r * 0.7) * env); } fin(25, bpn(a, 1500, 7000)); }
  { Buf a(N(0.14), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, env = (1 - std::exp(-t / 0.01)) * std::exp(-t / 0.06); const double r = rnd(); a[i] = (float)((std::sin(TP * 261.63 * t) * 0.5 + std::sin(TP * 523.25 * t) * 0.35 + std::sin(TP * 785 * t) * 0.25 + r * 0.5) * env); } fin(26, a); }
  { Buf a(N(0.15), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, env = (1 - std::exp(-t / 0.006)) * std::exp(-t / 0.05); const double r = rnd(); a[i] = (float)(r * env); } fin(27, bpn(a, 2500, 7000)); }
  { Buf a = ks(0.06, 261.63, 0.4, 1.0); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(a[i] * std::exp(-(double)i / sr / 0.02)); fin(28, a); }
  { Buf a(N(0.04), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)((std::sin(TP * 900 * t) * 0.8 + std::sin(TP * 2400 * t) * 0.5 + r * 0.15) * std::exp(-t / 0.006)); } fin(29, a); }
  { Buf a(N(0.06), 0.f); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.006)); lpn(a, 0.12); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; a[i] = (float)(a[i] + std::sin(TP * 110 * t) * std::exp(-t / 0.02) * 0.8); } fin(30, a); }
  { Buf a(N(0.12), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr, env = (1 - std::exp(-t / 0.01)) * std::exp(-t / 0.04); const double r = rnd(); a[i] = (float)((saw(233, t) * 0.5 + r * 0.6) * env); } fin(31, bpn(a, 500, 5000)); }
  { Buf a(N(0.03), 0.f); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(rnd() * std::exp(-(double)i / sr / 0.002)); fin(32, lpn(a, 0.4)); }
  { Buf a(N(0.2), 0.f); const double f = 1046.5; for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; a[i] = (float)(std::sin(TP * f * t) * std::exp(-t / 0.03) + 0.5 * std::sin(TP * f * 5.4 * t) * std::exp(-t / 0.008)); } fin(33, a); }

  // thicker, longer attacks (added after the originals, so every old preset keeps its sound)
  { Buf a = ks(0.3, 261.63, 0.45, 0.6); for (size_t i = 0; i < a.size(); ++i) a[i] = (float)(a[i] * std::exp(-(double)i / sr / 0.07)); fin(34, lpn(a, 0.5)); }
  { Buf a = ks(0.25, 196, 0.5, 0.5); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; a[i] = (float)(a[i] * std::exp(-t / 0.08) * 0.8 + std::sin(TP * 130 * t) * std::exp(-t / 0.06) * 0.6); } fin(35, a); }
  { Buf a(N(0.14), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)((r * 0.8 + std::sin(TP * 220 * t) * 0.9) * std::exp(-t / 0.03) * std::min(1.0, t / 0.001)); } fin(36, lpn(a, 0.15)); }
  { Buf a = ks(0.25, 329.63, 0.5, 0.45); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; a[i] = (float)(a[i] * std::exp(-t / 0.07) + 0.7 * std::sin(TP * (180 * t + 3 * (1 - std::exp(-t / 0.02)))) * std::exp(-t / 0.05)); } fin(37, a); }
  { Buf a(N(0.08), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)(r * std::exp(-t / 0.012) + 0.8 * std::sin(TP * 150 * t) * std::exp(-t / 0.03)); } fin(38, lpn(a, 0.3)); }
  { Buf a(N(0.15), 0.f); for (size_t i = 0; i < a.size(); ++i) { const double t = (double)i / sr; const double r = rnd(); a[i] = (float)(std::sin(TP * (55 * t + 0.875 * (1 - std::exp(-t / 0.025)))) * std::exp(-t / 0.05) + 0.3 * r * std::exp(-t / 0.004)); } fin(39, lpn(a, 0.35)); }
  return bank;
}
inline std::shared_ptr<const SampleBank> sampleBank(double sr) {   // one bank per sample rate, shared by all engines
  static std::mutex mu; static std::map<int, std::shared_ptr<const SampleBank>> cache; std::lock_guard<std::mutex> lk(mu);
  auto& e = cache[(int)std::lround(sr)]; if (!e) e = makeSamples(sr); return e;
}

class Engine {
 public:
  Params p;
  void prepare(double sampleRate) { sr = sampleRate; for (auto& v : voices) v = Voice(); drv = DriveStage(); crush = Crush(); wid = WidthStage(); wid.prepare(sr); eq.prepare(sr); bl = br = 0.0; bl2 = br2 = 0.0; limEnv = 0.0; limAtk = 1.0 - std::exp(-1.0 / (0.0004 * sr)); limRel = 1.0 - std::exp(-1.0 / (0.12 * sr));
    fx.prepare(sr); dyn.prepare(sr); dm.prepare(sr); bank = sampleBank(sr); if (combPool.size() != (size_t)kMaxVoices * 6 * 4096) combPool.assign((size_t)kMaxVoices * 6 * 4096, 0.f); for (double& g : mgS) g = 0; }
  void envsOn(Voice& v) { v.amp.on(); v.amp2.on(); v.amp3.on(); v.fenv.on(); v.fenv2.on(); v.fenv3.on(); }
  void envsOff(Voice& v) { v.amp.off(); v.amp2.off(); v.amp3.off(); v.fenv.off(); v.fenv2.off(); v.fenv3.off(); }
  double chBend[16] = {}, chPress[16] = {}, chSlide[16] = {};   // last values per MIDI channel (MPE member channels), applied to a note when it starts
  double bendSt(const Voice& v) const { const double w = p.pitchBend; return w * (double)(w >= 0.0 ? p.bendRange : p.bendDown) + v.bend; }
  int held[16] = {}, nHeld = 0, lastNote = -1;   // keys currently down, newest last; the key before the newest
  void setGl(Voice& v, int d, bool on) { if (on) { v.gl += (double)d; v.glStep = std::fabs(v.gl) / (std::max(0.001, (double)p.glide) * sr); } else v.gl = 0.0; }
  void heldRemove(int note) { for (int i = 0; i < nHeld; ++i) if (held[i] == note) { for (int j = i; j + 1 < nHeld; ++j) held[j] = held[j + 1]; --nHeld; return; } }
  void noteOn(int note, float vel, int ch = 0) {
    Voice* cur = nullptr;
    for (auto& c : voices) if (c.active) { if (!cur || c.age > cur->age) cur = &c; }
    if (!cur) nHeld = 0;   // nothing sounds, so no key can still be down
    const bool anyHeld = nHeld > 0, gOn = p.glide > 0.f && (p.glideMode == 0 || anyHeld);
    heldRemove(note); if (nHeld == 16) { for (int j = 0; j + 1 < nHeld; ++j) held[j] = held[j + 1]; --nHeld; } held[nHeld++] = note;
    const int last = lastNote; lastNote = note;
    if (p.mono && cur) {  // reuse the one sounding voice so tails never pile up
      Voice* v = cur; for (auto& c : voices) if (&c != v) c.active = false;
      const bool lg = p.legato && anyHeld && v->amp.stage != 3;   // legato: the envelopes keep going
      setGl(*v, v->note - note, gOn); v->note = note; v->age = ++clock;
      if (!lg) { v->vel = vel; v->t = 0.0; v->rnd = 2.0 * rng.next() - 1.0; v->sh = v->rnd; envsOn(*v); v->sp[0] = v->sp[1] = v->sp[2] = v->sp[3] = 0.0; }
      return;
    }
    const int n = p.mono ? 1 : std::max(1, std::min(4, p.stackCount));   // Stack mode plays several detuned copies per key
    for (int k = 0; k < n; ++k) {
      Voice* v = allocVoice();
      *v = Voice(); v->active = true; v->note = note; v->vel = vel; v->rnd = 2.0 * rng.next() - 1.0; v->sh = v->rnd; v->sh0 = 0.0; v->age = ++clock;
      v->rs = ((uint32_t)(note + 1) * 2654435761u) ^ ((uint32_t)v->age * 40503u); v->sa[0] = v->lfoRnd(); v->sa[1] = v->lfoRnd(); v->sb[0] = v->sb[1] = 0.0;   // each voice has its own random stream for LFO 2 and 3
      v->stackCents = n > 1 ? ((double)k / (double)(n - 1) * 2.0 - 1.0) * p.stackCents : 0.0; v->stackGain = 1.0 / std::sqrt((double)n);
      if (p.polyGlide && gOn && last >= 0) setGl(*v, last - note, true);   // poly glide: slide in from the previous key
      v->ch = ch & 15; if (ch > 0) { v->bend = chBend[ch & 15]; v->press = chPress[ch & 15]; v->slide = chSlide[ch & 15]; }
      for (int l = 0; l < kLayers; ++l) for (int j = 0; j < kMaxSaws; ++j) v->phase[l][j] = p.phaseReset ? 0.0 : rng.next();
      envsOn(*v);
      for (int l = 0; l < kLayers; ++l) if (p.layer[l].wave == Wave::Sample && p.layer[l].sample && p.layer[l].sample->oneShot) v->oneShot = true;
    }
  }
  void noteOff(int note, int ch = -1) {
    heldRemove(note);
    if (p.mono && p.legato && nHeld > 0) {   // legato mono: letting go of the top key falls back to the key still held, no retrigger
      for (auto& v : voices) if (v.active && v.note == note && (ch < 0 || v.ch == (ch & 15)) && v.amp.stage != 3 && !v.oneShot) { const int t = held[nHeld - 1]; setGl(v, v.note - t, p.glide > 0.f); v.note = t; lastNote = t; return; }
    }
    for (auto& v : voices) if (v.active && v.note == note && (ch < 0 || v.ch == (ch & 15)) && v.amp.stage != 3 && !v.oneShot) envsOff(v); }
  // MPE member channels: bend in semitones, pressure and slide 0..1, for the note sounding on that channel (and the next one that starts on it)
  void setChanBend(int ch, double semis) { ch &= 15; chBend[ch] = semis; for (auto& v : voices) if (v.active && v.ch == ch && v.amp.stage != 3) v.bend = semis; }
  void setChanPress(int ch, double x) { ch &= 15; chPress[ch] = x; for (auto& v : voices) if (v.active && v.ch == ch && v.amp.stage != 3) v.press = x; }
  void setChanSlide(int ch, double x) { ch &= 15; chSlide[ch] = x; for (auto& v : voices) if (v.active && v.ch == ch && v.amp.stage != 3) v.slide = x; }
  void setNotePress(int note, double x) { for (auto& v : voices) if (v.active && v.note == note && v.amp.stage != 3) v.press = x; }   // polyphonic key pressure
  void allOff() { for (auto& v : voices) v.active = false; nHeld = 0; }
  void releaseAll() { for (auto& v : voices) if (v.active && v.amp.stage != 3 && !v.oneShot) envsOff(v); }   // like every key let go: tails ring out
  struct Meters { float l = 0.f, r = 0.f, lim = 0.f; int active = 0, trips = 0; float gr[3] = {0, 0, 0}, dm[3] = {0, 0, 0}, lph[3] = {-1.f, -1.f, -1.f}; };
  void wetTake(float* o) { fx.wetTake(o); }
  Meters meters() const { Meters m = mtr; m.lim = (float)limEnv; m.trips = trips; if (const Voice* nv = newestVoice()) { m.lph[0] = (float)nv->lfoPhase; m.lph[1] = (float)nv->lp2[0]; m.lph[2] = (float)nv->lp2[1]; } for (int i = 0; i < 3; ++i) { m.gr[i] = (float)dyn.gr[i]; m.dm[i] = (float)dm.gr[i]; } return m; }
  void reserve(int maxBlock) { if ((int)subBusL.size() < maxBlock) { subBusL.assign(maxBlock, 0.0); subBusR.assign(maxBlock, 0.0); } }
  const Voice* newestVoice() const { const Voice* v = nullptr; for (const auto& c : voices) if (c.active && (!v || c.age > v->age)) v = &c; return v; }   // for tests and meters
  const Params& effective() const { return pe; }   // the settings the effects really used in the last block (base plus modulation)
  int activeVoices() const { int n = 0; for (const auto& v : voices) if (v.active) ++n; return n; }

  // adds nothing, overwrites outL/outR
  void render(float* outL, float* outR, int n) {
    for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.f;
    if ((int)subBusL.size() < n) { subBusL.assign(n, 0.0); subBusR.assign(n, 0.0); }
    std::fill(subBusL.begin(), subBusL.begin() + n, 0.0); std::fill(subBusR.begin(), subBusR.begin() + n, 0.0); sbL = subBusL.data(); sbR = subBusR.data();
    if (combPool.empty()) combPool.assign((size_t)kMaxVoices * 6 * 4096, 0.f);
    if (!bank) bank = sampleBank(sr);
    mxn = 0; for (int a = 0; a < kMxSrc; ++a) for (int b = 0; b < kMxDst; ++b) if (p.mx[a][b] != 0.f) { mxs[mxn] = a; mxd[mxn] = b; mxv[mxn] = p.mx[a][b]; ++mxn; }
    for (int i = 0; i < kFreeN; ++i) if (p.fsSrc[i] > 0 && p.fsSrc[i] <= kMxSrc && p.fsDst[i] > 0 && p.fsDst[i] <= kFreeDst && p.fsAmt[i] != 0.f) { mxs[mxn] = p.fsSrc[i] - 1; mxd[mxn] = 0; mxv[mxn] = 0.0; ++mxn; }   // forces the source value to be computed; the amount is applied in freeMods
    { const bool vm = mxn > 0 && voiceSlotsOn(); VSave sv[kFreeN];
      for (int vi = 0; vi < kMaxVoices; ++vi) if (voices[vi].active) { const int ns = vm ? voiceMods(voices[vi], sv) : 0; renderVoice(voices[vi], vi, outL, outR, n); for (int k = ns - 1; k >= 0; --k) *sv[k].ptr = sv[k].old; } }
    mtr.active = activeVoices();
    { // poly normalise: a chord of N held notes is about sqrt(N) louder than one note, so take that off (single notes keep their level)
      double ne = 0; for (auto& v : voices) if (v.active) ne += v.amp.stage == 3 ? 0.0 : 1.0;
      ne /= std::max(1, std::min(4, p.stackCount));
      const double tg = ne > 1.0 ? std::pow(ne, -0.5 * p.polyNorm) : 1.0, g0 = pnG; const double g1 = tg < g0 ? g0 + (tg - g0) * 0.6 : g0 + (tg - g0) * 0.04; pnG = g1;
      if (std::fabs(g1 - 1.0) > 1e-4 || std::fabs(g0 - 1.0) > 1e-4) for (int i = 0; i < n; ++i) { const double g = g0 + (g1 - g0) * (i + 1) / n; outL[i] = (float)(outL[i] * g); outR[i] = (float)(outR[i] * g); subBusL[i] *= g; subBusR[i] *= g; } }
    if (p.noiseMode == 2 && p.noiseLevel > 0.f) { const double gl = p.noiseLevel * 0.45; for (int i = 0; i < n; ++i) { noiseOut(gnz); outL[i] = (float)(outL[i] + gl * nL); outR[i] = (float)(outR[i] + gl * nR); } }   // mode 2: noise that plays all the time
    globals();
    { // effective voice hi pass (series: the highest, parallel: the lowest branch) -> half of it again after DYN
      const bool on2 = p.f2Mode != FilterMode::Off, on3 = p.f3Mode != FilterMode::Off; const double h2 = on2 ? p.f2LowCut : 0., h3 = on3 ? p.f3LowCut : 0.;
      double hz = p.lowCutHz; int sl = p.auxSlope;
      if (p.fRoute == 1) { double br = 1e9; int bs = sl; bool any = false;
        if (p.filterMode != FilterMode::Off) { br = 0.; bs = p.auxSlope; any = true; }
        if (on2 && (!any || h2 < br)) { br = h2; bs = p.f2Slope; any = true; } if (on3 && (!any || h3 < br)) { br = h3; bs = p.f3Slope; any = true; }
        if (!any) br = 0.; if (br > hz) { hz = br; sl = bs; } }
      else { if (h2 > hz) { hz = h2; sl = p.f2Slope; } if (h3 > hz) { hz = h3; sl = p.f3Slope; } }
      dm.pxHz = hz >= 80. ? 0.5 * hz : 0.; dm.pxSl = sl;
    }
    // bass mono: sum everything below bassMonoHz, keep the rest stereo
    eq.update(pe); const double a = 1.0 - std::exp(-2.0 * kPiD * std::max(10.0, (double)p.bassMonoHz) / sr); bool bad = false;
    for (int i = 0; i < n; ++i) {
      drv.process(pe, outL[i], outR[i], sbL[i], sbR[i]); crush.process(pe, drv.oL, drv.oR); const double sbl = drv.sL, sbr = drv.sR;
      double fl = crush.oL, fr = crush.oR; fx.process(pe, fl, fr);
      double dl = fl, dr = fr;
      dyn.process(pe, dl, dr);
      dl = fl + (dl - fl) * pe.dynMix; dr = fr + (dr - fr) * pe.dynMix;
      bl += a * (dl - bl); bl2 += a * (bl - bl2);
      br += a * (dr - br); br2 += a * (br - br2);
      const double m = 0.5 * (bl2 + br2);
      wid.process(pe, dl - bl2 + m, dr - br2 + m);
      dm.process(pe, wid.oL, wid.oR);
      eq.process(dm.outL + sbl, dm.outR + sbr); double xl = eq.oL * pe.master, xr = eq.oR * pe.master;
      if (p.limiter) {   // feed-forward peak limiter, 0.4 ms attack, 120 ms release; overshoots are caught by the smooth clipper
        const double pk = std::max(std::fabs(xl), std::fabs(xr));
        limEnv += (pk > limEnv ? limAtk : limRel) * (pk - limEnv);
        if (limEnv > p.limCeil) { const double g = p.limCeil / limEnv; xl *= g; xr *= g; }
      }
      outL[i] = (float)softClip(xl, p.clipKnee); outR[i] = (float)softClip(xr, p.clipKnee);
      if (!std::isfinite(outL[i] + outR[i])) bad = true;
    }
    if (bad) {   // safety guard: a bad value anywhere resets the engine instead of blasting or hanging the host
      ++trips; for (auto& v : voices) v = Voice(); drv = DriveStage(); crush = Crush(); wid = WidthStage(); wid.prepare(sr); eq.prepare(sr); fx.prepare(sr); dyn.prepare(sr); dm.prepare(sr); bl = br = bl2 = br2 = limEnv = 0.0; for (double& g : mgS) g = 0;
      for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.f;
    }
    { float pl = 0.f, pr = 0.f; for (int i = 0; i < n; ++i) { pl = std::max(pl, std::fabs(outL[i])); pr = std::max(pr, std::fabs(outR[i])); } mtr.l = pl; mtr.r = pr; }
  }

 private:
  Voice* allocVoice() {
    Voice* v = nullptr; const int np = std::max(1, std::min(p.polyphony, kMaxVoices));
    for (int i = 0; i < np; ++i) if (!voices[i].active) { v = &voices[i]; break; }
    if (!v) {   // steal: the oldest voice that is already releasing, else the oldest of all
      for (int i = 0; i < np; ++i) if (voices[i].amp.stage == 3 && (!v || voices[i].age < v->age)) v = &voices[i];
      if (!v) { v = &voices[0]; for (int i = 0; i < np; ++i) if (voices[i].age < v->age) v = &voices[i]; }
    }
    return v;
  }
  double sr = 48000.0; Voice voices[kMaxVoices]; Rng rng; DriveStage drv; Crush crush; WidthStage wid; EqStage eq; Fx fx; Dynamics dyn; Master dm; uint64_t clock = 0;
  int trips = 0;   // how many times the safety guard reset the engine
  Meters mtr; Params pe;   // pe: the settings the effects really use this block (p plus global modulation and the Build macro)
  std::shared_ptr<const SampleBank> bank; std::vector<float> combPool;
  double nL = 0, nR = 0; double gnz[20] = {};
  static double nzF(double* z, int o, double x, double a, bool lp) { z[o] += a * (x - z[o]); if (lp) { z[o + 1] += a * (z[o] - z[o + 1]); return z[o + 1]; } const double h = x - z[o]; z[o + 1] += a * (h - z[o + 1]); return h - z[o + 1]; }
  void noiseOut(double* z) {   // one sample of filtered noise into nL / nR (level and envelope applied by the caller)
    const double f = p.noiseFilt; const bool none = std::fabs(f) < 0.03, lp = f < 0; const double base = none ? 0.0 : (lp ? nfLp(f) : nfHp(f)); const int nvz = std::max(1, std::min(5, p.noiseVoices));
    if (nvz == 1 && p.noiseWidth <= 0.f && p.noiseDetune <= 0.f) {
      const double nz = 2.0 * rng.next() - 1.0;
      if (none) { nL = nR = nz * 0.5; return; }
      nL = nR = 0.5 * nzF(z, 0, nz, 1.0 - std::exp(-2.0 * kPiD * std::min(0.45 * sr, base) / sr), lp); return;
    }
    const double w = std::min(1.0, (double)p.noiseWidth), nrm = 0.5 / std::sqrt((double)nvz); double sl = 0.0, srr = 0.0;
    for (int k = 0; k < nvz; ++k) {
      const double x = nvz > 1 ? 2.0 * k / (nvz - 1) - 1.0 : 0.0, c = 2.0 * rng.next() - 1.0, nl = c * (1.0 - w) + w * (2.0 * rng.next() - 1.0), nr = c * (1.0 - w) + w * (2.0 * rng.next() - 1.0);
      if (none) { sl += nl; srr += nr; continue; }
      const double a = 1.0 - std::exp(-2.0 * kPiD * std::min(0.45 * sr, std::max(20.0, base * std::pow(2.0, x * p.noiseDetune * 2.0))) / sr);
      sl += nzF(z, k * 4, nl, a, lp); srr += nzF(z, k * 4 + 2, nr, a, lp);
    }
    nL = nrm * sl; nR = nrm * srr;
  }
  double pnG = 1.0;
  std::vector<double> subBusL, subBusR; double* sbL = nullptr; double* sbR = nullptr;
  double bl = 0, br = 0, bl2 = 0, br2 = 0, limEnv = 0, limAtk = 0.05, limRel = 0.0002;
  int mxs[kMxSrc * kMxDst + kFreeN], mxd[kMxSrc * kMxDst + kFreeN], mxn = 0; double mxv[kMxSrc * kMxDst + kFreeN]; double fzS[kFreeN] = {}; double mgS[kMxDst] = {};

  // drawn modulation envelope k (0..2) at time t
  double menvAt(int k, double t) const {
    const float* m = k == 0 ? p.menv : (k == 1 ? p.menv2 : p.menv3); const bool sy = k == 0 ? p.menvSync : (k == 1 ? p.menv2Sync : p.menv3Sync); const int dv = std::max(0, std::min(15, k == 0 ? p.menvDiv : (k == 1 ? p.menv2Div : p.menv3Div)));
    const double T = std::max(0.02, sy ? kMenvBeats[dv] * 60. / std::max(20., std::min(400., (double)p.bpm)) : (double)(k == 0 ? p.menvTime : (k == 1 ? p.menv2Time : p.menv3Time))); const bool lp = k == 0 ? p.menvLoop : (k == 1 ? p.menv2Loop : p.menv3Loop);
    double x = t / T; if (lp) x -= std::floor(x); else if (x > 1) x = 1; const double f = x * 63; const int i = std::min(62, (int)f); return m[i] + (m[i + 1] - m[i]) * (f - i);
  }
  // global modulation (reverb, delay, drive, clipper, high pass, low pass, width) comes from the newest sounding voice; the Build macro adds to it
  void globals() {
    pe = p; double mg[kMxDst] = {}; const double b = std::max(0.0, std::min(1.0, (double)p.build));
    const Voice* y = nullptr; if (mxn) { for (const auto& v : voices) if (v.active && (!y || v.age > y->age)) y = &v; }
    if (y) for (int k = 0; k < mxn; ++k) { const int d = mxd[k]; if (d >= 16) mg[d] += y->svL[mxs[k]] * mxv[k]; }
    for (int d = 16; d < kMxDst; ++d) mgS[d] += 0.35 * (mg[d] - mgS[d]);
    const double* g = mgS; auto c01 = [](double x) { return x < 0 ? 0.0 : x > 1 ? 1.0 : x; };
    const double hpB = b <= 0 ? 0 : (b < 0.5 ? 20 + 130 * std::pow(2 * b, 2.0) : 150 * std::pow(2500.0 / 150.0, (b - 0.5) * 2));
    pe.reverbMix = (float)c01(p.reverbMix + g[16] + 0.5 * b); pe.delayMix = (float)c01(p.delayMix + g[17] + 0.2 * b);
    pe.reverbLowCutHz = (float)(b > 0 ? p.reverbLowCutHz + std::max(0.0, 500.0 - p.reverbLowCutHz) * b : (double)p.reverbLowCutHz);
    pe.drvDrive = (float)c01(p.drvDrive + g[18]); pe.dmClip = (float)c01(p.dmClip + g[19] + 0.5 * std::log10(1 + 9 * b));
    const double hm = g[20], f1 = p.eq1F * std::pow(2.0, 6 * hm); pe.eq1On = p.eq1On || hm > 0.002 || b > 0.001;
    pe.eq1F = (float)std::min(20000.0, std::max(20.0, b > 0.001 ? std::max((p.eq1On || hm > 0.002) ? f1 : 0.0, hpB) : f1));
    const double lm = g[21]; pe.eq6On = p.eq6On || lm < -0.002; pe.eq6F = (float)std::min(20000.0, std::max(20.0, p.eq6F * std::pow(2.0, 6 * std::min(0.0, lm))));
    pe.widHi = (float)(std::min(2.0, std::max(0.0, p.widHi + g[22])) * (1 - 0.3 * b)); pe.widMid = (float)(std::min(2.0, std::max(0.0, p.widMid + 0.5 * g[22])) * (1 - 0.15 * b));
    pe.master = (float)(p.master * std::pow(10.0, -2.5 * b / 20));
    freeMods(y);
    {   // FX knob: one dry/wet over the chorus family, delay and reverb (after the free slots, so it scales their result too)
      const float f = std::min(1.f, std::max(0.f, p.fxMix));
      pe.chorusMix *= f; pe.mx0Mix *= f; pe.mx1Mix *= f; pe.mx2Mix *= f; pe.delayMix *= f; pe.reverbMix *= f;
    }
  }
  // voice slots: for one voice, move the voice knobs of the free slots by that voice's own source values (last sample of its previous block), render, then put the base values back
  struct VSave { float* ptr; float old; };
  int voiceMods(Voice& v, VSave* sv) {
    int n = 0;
    for (int i = 0; i < kFreeN; ++i) {
      const int sr_ = p.fsSrc[i], di = p.fsDst[i]; const double am = p.fsAmt[i];
      const bool on = sr_ > 0 && sr_ <= kMxSrc && di > kFreeNFx && di <= kFreeDst && am != 0.0;
      v.fzv[i] += 0.35 * ((on ? v.svL[sr_ - 1] : 0.0) - v.fzv[i]);
      if (!on || std::fabs(v.fzv[i]) < 1e-6) continue;
      const FreeDst& d = kFreeDstTab[di - 1]; float* ptr = d.layer >= 0 ? &(p.layer[d.layer].*(d.lm)) : &(p.*(d.m));
      const double base = *ptr, lo = d.lo, hi = d.hi;
      double u = d.lg ? std::log(std::max(base, lo) / lo) / std::log(hi / lo) : (base - lo) / (hi - lo);
      u = std::min(1.0, std::max(0.0, u + am * v.fzv[i]));
      sv[n++] = {ptr, *ptr}; *ptr = (float)(d.lg ? lo * std::pow(hi / lo, u) : lo + u * (hi - lo));
    }
    return n;
  }
  bool voiceSlotsOn() const { for (int i = 0; i < kFreeN; ++i) if (p.fsDst[i] > kFreeNFx && p.fsAmt[i] != 0.f && p.fsSrc[i] > 0) return true; return false; }
  // free slots: source value of the newest voice, smoothed, moves the chosen knob by amount x its whole range (log knobs move in octaves of their range)
  void freeMods(const Voice* y) {
    for (int i = 0; i < kFreeN; ++i) {
      const int sr_ = p.fsSrc[i], di = p.fsDst[i]; const double am = p.fsAmt[i];
      const bool on = sr_ > 0 && sr_ <= kMxSrc && di > 0 && di <= kFreeNFx && am != 0.0;
      const double tg = (on && y) ? y->svL[sr_ - 1] : 0.0; fzS[i] += 0.35 * (tg - fzS[i]);
      if (!on || std::fabs(fzS[i]) < 1e-6) continue;
      const FreeDst& d = kFreeDstTab[di - 1]; const double v = pe.*(d.m), lo = d.lo, hi = d.hi;
      double u = d.lg ? std::log(std::max(v, lo) / lo) / std::log(hi / lo) : (v - lo) / (hi - lo);
      u = std::min(1.0, std::max(0.0, u + am * fzS[i]));
      pe.*(d.m) = (float)(d.lg ? lo * std::pow(hi / lo, u) : lo + u * (hi - lo));
    }
  }

  // sub oscillator (mono, centred). After the filter by default so the low end stays solid; before it when subPreFilter is set.
  void addSub(Voice& v, double& L, double& R, double invSr, double lvl) {
    if (lvl <= 0.0) return;
    const int nv = std::max(1, std::min(5, p.subVoices));
    if (nv > 1) {   // several detuned sub oscillators, spread across the stereo field
      const double sf0 = 440.0 * std::pow(2.0, ((double)(v.note - 69) + (double)p.subOctave * 12.0 + bendSt(v)) / 12.0); double sl = 0.0, srr = 0.0;
      for (int k = 0; k < nv; ++k) {
        const double x = 2.0 * k / (nv - 1) - 1.0, sdt = sf0 * std::pow(2.0, x * p.subDetune * 30.0 / 1200.0) * invSr; if (sdt > 0.45) continue; double sp = v.subPh[k], s;
        switch (p.subWave) {
          case Wave::Tri: s = 4.0 * std::fabs(sp - 0.5) - 1.0; break;
          case Wave::Pulse: s = (sp < 0.5 ? 1.0 : -1.0) + blep(sp, sdt) - blep(sp < 0.5 ? sp + 0.5 : sp - 0.5, sdt); s *= 0.8; break;
          case Wave::Saw: s = (2.0 * sp - 1.0) - blep(sp, sdt); break;
          default: s = std::sin(2.0 * kPiD * sp); break;
        }
        sp += sdt; if (sp >= 1.0) sp -= 1.0; v.subPh[k] = sp;
        const double pa = (x * p.subWidth + 1.0) * kPiD / 4.0; sl += s * 1.41421356 * std::cos(pa); srr += s * 1.41421356 * std::sin(pa);
      }
      const double nrm = lvl * 0.7 / std::sqrt((double)nv); L += sl * nrm; R += srr * nrm; return;
    }
    const double sf = 440.0 * std::pow(2.0, ((double)(v.note - 69) + (double)p.subOctave * 12.0 + bendSt(v)) / 12.0), sdt = sf * invSr; if (sdt > 0.45) return; double sp = v.subPhase, s;
    switch (p.subWave) {
      case Wave::Tri: s = 4.0 * std::fabs(sp - 0.5) - 1.0; break;
      case Wave::Pulse: s = (sp < 0.5 ? 1.0 : -1.0) + blep(sp, sdt) - blep(sp < 0.5 ? sp + 0.5 : sp - 0.5, sdt); s *= 0.8; break;
      case Wave::Saw: s = (2.0 * sp - 1.0) - blep(sp, sdt); break;
      default: s = std::sin(2.0 * kPiD * sp); break;
    }
    sp += sdt; if (sp >= 1.0) sp -= 1.0; v.subPhase = sp;
    L += lvl * s * 0.7; R += lvl * s * 0.7;
  }

  void renderVoice(Voice& v, int vi, float* oL, float* oR, int n) {
    const double invSr = 1.0 / sr; const bool link = p.ampLink, hasMx = mxn > 0;
    double sv[kMxSrc] = {}, md[kMxDst] = {};
    for (int q = 0; q < 3; ++q) { v.fl[q].cb = &combPool[((size_t)vi * 6 + q * 2) * 4096]; v.fr[q].cb = &combPool[((size_t)vi * 6 + q * 2 + 1) * 4096]; }
    bool usedAsSrc[kLayers] = {}, anyFmSub = false, anyFmNz = false;
    for (int ly = 0; ly < kLayers; ++ly) { const LayerParams& q = p.layer[ly]; if (!q.on || q.wave == Wave::Off || q.level <= 0.f) continue;
      if (q.fmAmt > 0.f && q.fmSrc >= 1 && q.fmSrc <= 3) usedAsSrc[q.fmSrc - 1] = true; if (q.amAmt > 0.f && q.amSrc >= 1 && q.amSrc <= 3) usedAsSrc[q.amSrc - 1] = true;
      if ((q.fmAmt > 0.f && q.fmSrc == 4) || (q.amAmt > 0.f && q.amSrc == 4)) anyFmSub = true; if ((q.fmAmt > 0.f && q.fmSrc == 5) || (q.amAmt > 0.f && q.amSrc == 5)) anyFmNz = true; }
    // per-block tables for the supersaw layers (pan law and spread depend only on settings, so they are not recomputed per sample)
    double tSp[kLayers][kMaxSaws], tCl[kLayers][kMaxSaws], tCr[kLayers][kMaxSaws]; bool tOn[kLayers][kMaxSaws];
    for (int ly = 0; ly < kLayers; ++ly) { const LayerParams& q = p.layer[ly];
      if (!(q.wave == Wave::SuperSaw || q.wave == Wave::SuperSquare || q.wave == Wave::Sample || (q.wave == Wave::Custom && q.table && q.table->ready()))) continue;
      const int nv = std::max(1, std::min(kMaxSaws, q.voices)); const double sideFade = q.cents > 0.f ? 1.0 : std::min(1.0, q.detune * 20.0), norm = 1.0 / (1.0 + (double)(nv - 1) * 0.62 * sideFade);
      for (int j = 0; j < nv; ++j) { const double sp = sawSpread(j, nv); const bool centre = (nv % 2 == 1 && j == nv / 2); double g = centre ? 1.0 : 0.62 * sideFade; g *= norm;
        const double ang = (sp * p.spread + 1.0) * kPiD * 0.25; tSp[ly][j] = sp; tOn[ly][j] = g > 0.0; tCl[ly][j] = g * std::cos(ang) * 1.414; tCr[ly][j] = g * std::sin(ang) * 1.414; } }
    int usedD = 0; for (int ly = 0; ly < kLayers; ++ly) { const LayerParams& q = p.layer[ly]; if (q.dest != 0 && q.on && (q.wave != Wave::Off || q.smp != 0)) usedD |= 1 << std::max(0, std::min(4, q.dest)); }
    const double dk = 1.0 + p.dist * 14.0, dnm = 1.0 / std::tanh(dk * 0.6);
    const FilterMode modes[3] = {p.filterMode, p.f2Mode, p.f3Mode}; const bool parallel = p.fRoute == 1, post = p.smpPost; const int lfoS[3] = {p.lfoShape, p.lfo2Shape, p.lfo3Shape};
    const double rr[3] = {0, p.f2Res, p.f3Res}, dd[3] = {0, p.f2Drv, p.f3Drv}; double srcV[6];
    for (int i = 0; i < n; ++i) {
      const double ampE = v.amp.tick(p.amp, sr); double aE2 = ampE, aE3 = ampE;
      if (!link) { aE2 = v.amp2.tick(p.amp2, sr); aE3 = v.amp3.tick(p.amp3, sr); }
      const double fE = v.fenv.tick(p.fenv, sr), fE2 = v.fenv2.tick(p.fenv2, sr), fE3 = v.fenv3.tick(p.fenv3, sr);
      if (v.amp.stage == 0 && (link || ((!p.layer[1].on || p.layer[1].wave == Wave::Off || v.amp2.stage == 0) && (!p.layer[2].on || p.layer[2].wave == Wave::Off || v.amp3.stage == 0) && (!p.layer[0].on || p.layer[0].wave == Wave::Off || v.amp.stage == 0)))) { v.active = false; return; }
      const bool ctl = (v.ctr++ & 3) == 0;
      v.lfoPhase += p.lfoRate * invSr; if (v.lfoPhase >= 1.0) { v.lfoPhase -= 1.0; v.sh0 = v.sh; v.sh = 2.0 * rng.next() - 1.0; }
      for (int k = 0; k < 2; ++k) { v.lp2[k] += (k ? p.lfo3Rate : p.lfo2Rate) * invSr; if (v.lp2[k] >= 1.0) { v.lp2[k] -= 1.0; v.sb[k] = v.sa[k]; v.sa[k] = v.lfoRnd(); } }
      double lfo, lfo2, lfo3;
      if (ctl) {
        double lph = v.lfoPhase + p.lfoStart; if (lph >= 1.0) lph -= 1.0;
        lfo = lfoWave(lfoS[0], lph, v.sh, v.sh0) * p.lfoDepth * (p.lfoFade > 0.f ? std::min(1.0, v.t / p.lfoFade) : 1.0); v.lfoC = lfo;
        double q2 = v.lp2[0] + p.lfo2Start; if (q2 >= 1.0) q2 -= 1.0; lfo2 = lfoWave(lfoS[1], q2, v.sa[0], v.sb[0]) * p.lfo2Depth * (p.lfo2Fade > 0.f ? std::min(1.0, v.t / p.lfo2Fade) : 1.0); v.lc2[0] = lfo2;
        double q3 = v.lp2[1] + p.lfo3Start; if (q3 >= 1.0) q3 -= 1.0; lfo3 = lfoWave(lfoS[2], q3, v.sa[1], v.sb[1]) * p.lfo3Depth * (p.lfo3Fade > 0.f ? std::min(1.0, v.t / p.lfo3Fade) : 1.0); v.lc2[1] = lfo3;
      } else { lfo = v.lfoC; lfo2 = v.lc2[0]; lfo3 = v.lc2[1]; }
      double pitchEnv;
      if (ctl) {
        const double pAtt = p.pitchAttack > 0.f ? std::min(1.0, v.t / p.pitchAttack) : 1.0;
        const double pd = std::max(0.0, v.t - p.pitchAttack - p.pitchHold), pt = std::max(0.001, (double)p.pitchTime);
        pitchEnv = p.pitchAmt * pAtt * ((1.0 - p.pitchCurve) * std::exp(-pd / pt) + p.pitchCurve * std::max(0.0, 1.0 - pd / (3.0 * pt))) - p.pitchFall * (1.0 - std::exp(-v.t / std::max(0.01, (double)p.pitchFallTime)));
        v.pEnv = pitchEnv;
      } else pitchEnv = v.pEnv;
      v.t += invSr;
      if (v.gl != 0.0) { if (p.glideCurve == 1) { if (std::fabs(v.gl) <= v.glStep) v.gl = 0.0; else v.gl -= v.gl > 0.0 ? v.glStep : -v.glStep; } else { v.gl *= std::exp(-invSr / std::max(0.001, (double)p.glide)); if (std::fabs(v.gl) < 1e-4) v.gl = 0.0; } }
      if ((long long)std::floor(v.t * sr) % 512 == 0)
        for (int j = 0; j < kMaxSaws; ++j) v.driftT[j] = p.drift * 0.004 * (2.0 * rng.next() - 1.0);
      if (ctl) for (int j = 0; j < kMaxSaws; ++j) v.drift[j] += 0.002 * (v.driftT[j] - v.drift[j]);

      if (hasMx) {
        for (int k = 0; k < kMxDst; ++k) md[k] = 0.0;
        sv[0] = lfo; sv[1] = fE; sv[2] = ampE; sv[3] = std::max(-2.0, std::min(2.0, pitchEnv / 12.0)); sv[4] = p.modWheel;
        sv[5] = std::max(-2.0, std::min(2.0, (double)(v.note - 60) / 24.0)); sv[6] = v.vel; sv[7] = v.rnd; sv[15] = std::min(1.0, std::max(0.0, (double)p.pressure + v.press)); sv[16] = std::min(1.0, std::max(0.0, (double)p.slide + v.slide)); sv[17] = std::max(-2.0, std::min(2.0, bendSt(v) / 12.0));
        sv[8] = p.menvInv ? 1.0 - menvAt(0, v.t) : menvAt(0, v.t); sv[9] = lfo2; sv[10] = lfo3; sv[11] = fE2; sv[12] = fE3;
        sv[13] = p.menv2Inv ? 1.0 - menvAt(1, v.t) : menvAt(1, v.t); sv[14] = p.menv3Inv ? 1.0 - menvAt(2, v.t) : menvAt(2, v.t);
        for (int k = 0; k < mxn; ++k) md[mxd[k]] += sv[mxs[k]] * mxv[k];
        if (i == n - 1) for (int k = 0; k < kMxSrc; ++k) v.svL[k] = sv[k];
      }
      double L = 0.0, R = 0.0, smL = 0.0, smR = 0.0; if (usedD & 30) { for (int q = 0; q < 5; ++q) v.bL[q] = v.bR[q] = 0.0; }
      srcV[0] = 0.0; srcV[1] = v.lyOut[0]; srcV[2] = v.lyOut[1]; srcV[3] = v.lyOut[2]; srcV[4] = 0.0; srcV[5] = 0.0;
      if (anyFmSub) { srcV[4] = std::sin(2.0 * kPiD * v.fmSubPh); v.fmSubPh += 440.0 * std::pow(2.0, ((double)(v.note - 69) + (double)p.subOctave * 12.0 + bendSt(v)) / 12.0) * invSr; if (v.fmSubPh >= 1.0) v.fmSubPh -= 1.0; }
      if (anyFmNz) srcV[5] = 2.0 * rng.next() - 1.0;
      for (int ly = 0; ly < kLayers; ++ly) {
        const LayerParams& lp = p.layer[ly]; const int asel = lp.ampSel == 0 ? ly : std::max(0, std::min(2, lp.ampSel - 1)), dlt = std::max(0, std::min(4, lp.dest)); const double le = link ? 1.0 : (asel == 0 ? ampE : (asel == 1 ? aE2 : aE3));
        if (ctl) { const double pg = (std::min(1.0, std::max(-1.0, lp.pan + p.lfoPan * lfo + md[6])) + 1.0) * kPiD * 0.25; v.pcC[ly] = std::cos(pg) * 1.414; v.psC[ly] = std::sin(pg) * 1.414; }
        if (lp.on && lp.smp != 0 && bank) { const std::vector<float>& d = bank->d[lp.smp]; if (!d.empty()) {
          if (ctl) v.sq[ly] = std::pow(2.0, (lp.smpPitch + (lp.smpKey == 1 || (lp.smpKey != 2 && smpKeyed(lp.smp)) ? v.note - 60 + v.gl : 0.0)) / 12.0);
          const double pos = v.sp[ly]; const int i0 = (int)pos;
          if (i0 < (int)d.size() - 1) { const double f = pos - i0, sm = (d[i0] * (1.0 - f) + d[i0 + 1] * f) * lp.smpVol * le; v.sp[ly] = pos + v.sq[ly]; if (dlt != 0 && !post) { v.bL[dlt] += sm * v.pcC[ly]; v.bR[dlt] += sm * v.psC[ly]; } else { smL += sm * v.pcC[ly]; smR += sm * v.psC[ly]; } } } }
        if (!lp.on || lp.wave == Wave::Off || (lp.level <= 0.f && !usedAsSrc[ly])) { v.lyOut[ly] = 0.0; continue; }
        double f;
        if (ctl) { const double semis = (double)(v.note - 69) + v.gl + (double)lp.octave * 12.0 + (double)lp.semi + lp.tune * 0.01 + pitchEnv + p.lfoPitch * lfo * 0.3 + lp.lfoPitchCents * 0.01 * lfo + v.stackCents * 0.01 + bendSt(v) + p.wheelVib * p.modWheel * 0.01 * lfo + md[0] * 12.0;
          f = 440.0 * std::pow(2.0, semis / 12.0); v.fC[ly] = f; } else f = v.fC[ly];
        double fmF = 1.0; if (lp.fmAmt > 0.f && lp.fmSrc >= 1 && lp.fmSrc <= 5 && lp.fmSrc != ly + 1) fmF = std::max(0.02, 1.0 + lp.fmAmt * 3.0 * srcV[lp.fmSrc]);
        const double dt = std::min(0.45, f * invSr * fmF);
        double lL = 0.0, lR = 0.0;
        if (lp.wave == Wave::SuperSaw || lp.wave == Wave::SuperSquare || (lp.wave == Wave::Custom && lp.table && lp.table->ready())) {
          const int nv = std::max(1, std::min(kMaxSaws, lp.voices));
          const double det = lp.cents > 0.f ? std::pow(2.0, std::max(0.0, lp.cents + md[5] * 50.0) / 1200.0) - 1.0 : jpDetune(std::min(1.0, std::max(0.0, lp.detune * (1.0 + p.lfoDetune * lfo) + md[5] * 0.5))) * kMaxDetune * p.detuneRange;
          const double pw = std::min(0.95, std::max(0.05, lp.pwm + p.lfoPwm * lfo * 0.45 + md[4] * 0.45));
          if (p.osc2x && lp.wave != Wave::Custom) {
            double aL = 0.0, aR = 0.0, bL = 0.0, bR = 0.0;
            for (int j = 0; j < nv; ++j) {
              if (!tOn[ly][j]) continue;
              const double dh = 0.5 * std::min(0.45, dt * (1.0 + det * tSp[ly][j] + v.drift[j]));
              double x = v.phase[ly][j];
              for (int h = 0; h < 2; ++h) {
                double s;
                if (lp.wave == Wave::SuperSaw) s = (2.0 * x - 1.0) - blep(x, dh);
                else { s = (x < pw ? 1.0 : -1.0) + blep(x, dh); double t2 = x - pw; if (t2 < 0.0) t2 += 1.0; s -= blep(t2, dh); s *= 0.8; }
                x += dh; if (x >= 1.0) x -= 1.0;
                if (h == 0) { aL += tCl[ly][j] * s; aR += tCr[ly][j] * s; } else { bL += tCl[ly][j] * s; bR += tCr[ly][j] * s; }
              }
              v.phase[ly][j] = x;
            }
            int hi = v.hoi[ly]; const int hi0 = hi; lL = dec2(v.hoL[ly], hi, aL, bL); hi = hi0; lR = dec2(v.hoR[ly], hi, aR, bR); v.hoi[ly] = hi;
          } else {
          for (int j = 0; j < nv; ++j) {
            if (!tOn[ly][j]) continue;
            const double d = std::min(0.45, dt * (1.0 + det * tSp[ly][j] + v.drift[j]));
            double x = v.phase[ly][j], s;
            if (lp.wave == Wave::SuperSaw) s = (2.0 * x - 1.0) - blep(x, d);
            else if (lp.wave == Wave::Custom) s = lp.table->read((float)x, (float)d);
            else {
              s = (x < pw ? 1.0 : -1.0) + blep(x, d);
              double t2 = x - pw; if (t2 < 0.0) t2 += 1.0;
              s -= blep(t2, d);
              s *= 0.8;
            }
            x += d; if (x >= 1.0) x -= 1.0; v.phase[ly][j] = x;
            lL += tCl[ly][j] * s; lR += tCr[ly][j] * s;
          }
          }
        } else if (lp.wave == Wave::Sample && (lp.sampleSet || (lp.sample && !lp.sample->l.empty()))) {
          const Sample* smp = lp.sample.get();
          if (lp.sampleSet) {
            if (v.zoneN[ly] != v.note) { const Sample* z = lp.sampleSet->pick(v.note); if (z != v.zoneS[ly]) { v.zoneS[ly] = z; v.samplePos[ly] = 0.0; for (int u = 0; u < kMaxSaws; ++u) v.samplePosU[ly][u] = 0.0; } v.zoneN[ly] = v.note; }
            smp = v.zoneS[ly];
          }
          if (!smp || smp->l.empty()) { v.lyOut[ly] = 0.0; continue; }
          const Sample& sm = *smp;
          const double baseRate = (double)(f / midiToHz((double)sm.rootNote)) * sm.sampleRate / sr * std::pow(2.0, -sm.tune / 1200.0);
          // Voices and Detune also work on samples: several copies of the sample, each a little off in pitch, spread across the stereo field
          const int nvS = std::max(1, std::min(kMaxSaws, lp.voices)); const bool uni = nvS > 1;
          double det = 0.0;
          if (uni) det = lp.cents > 0.f ? std::pow(2.0, std::max(0.0, lp.cents + md[5] * 50.0) / 1200.0) - 1.0 : jpDetune(std::min(1.0, std::max(0.0, lp.detune * (1.0 + p.lfoDetune * lfo) + md[5] * 0.5))) * kMaxDetune * p.detuneRange;
          double uc = 1.0; if (uni) { const double sf = lp.cents > 0.f ? 1.0 : std::min(1.0, (double)lp.detune * 20.0), nm = 1.0 / (1.0 + (double)(nvS - 1) * 0.62 * sf); uc = 1.0 / (nm * std::sqrt(1.0 + (double)(nvS - 1) * 0.3844 * sf * sf)); }   // the copies add up incoherently, so lift the sum to keep the level steady
          const size_t N = sm.l.size();
          for (int j = 0; j < nvS; ++j) {
            if (uni && !tOn[ly][j]) continue;
            double& pos = uni ? v.samplePosU[ly][j] : v.samplePos[ly];
            const double rate = uni ? baseRate * (1.0 + det * tSp[ly][j] + v.drift[j]) : baseRate;
            if (sm.loop && sm.loopEnd > sm.loopStart && pos >= (double)sm.loopEnd) pos -= (double)(sm.loopEnd - sm.loopStart);
            if (pos < (double)N - 2) {
              size_t i0 = (size_t)pos; float fr = (float)(pos - (double)i0);
              auto h = [&](const std::vector<float>& a) {  // cubic hermite
                float y0 = a[i0 ? i0 - 1 : 0], y1 = a[i0], y2 = a[i0 + 1], y3 = a[std::min(N - 1, i0 + 2)];
                float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                return ((c3 * fr + c2) * fr + c1) * fr + y1;
              };
              float sl = h(sm.l), sr_ = h(sm.r.empty() ? sm.l : sm.r);
              // width control also applies to samples (mid/side)
              double mid = 0.5 * (sl + sr_), side = 0.5 * (sl - sr_) * p.spread;
              const double oL = mid + side, oR = mid - side;
              if (uni) { lL += uc * tCl[ly][j] * oL; lR += uc * tCr[ly][j] * oR; } else { lL = oL; lR = oR; }
              pos += rate;
            }
          }
        } else if (lp.wave == Wave::Sample) {
          lL = lR = 0.0;   // no instrument or sample loaded: silent, not a stray oscillator
        } else {
          const double pw = std::min(0.95, std::max(0.05, lp.pwm + p.lfoPwm * lfo * 0.45 + md[4] * 0.45));
          double odt = dt;
          if (lp.sync) {   // with sync on, the slave oscillator makes the sound and the master only restarts it
            const double sem = std::min(48.0, std::max(0.0, lp.syncSemis + lp.syncEnv * fE + lp.syncLfo * lfo + lp.syncKey * (double)(v.note - 60) / 12.0 + lp.syncWheel * p.modWheel + md[8 + ly] * 12.0));
            odt = std::min(0.45, dt * std::pow(2.0, sem / 12.0));
          }
          auto shape = [&](double x, double d) {
            double w = 0.0;
            switch (lp.wave) {
              case Wave::Saw:   w = (2.0 * x - 1.0) - blep(x, d); break;
              case Wave::Pulse: { w = (x < pw ? 1.0 : -1.0) + blep(x, d); double t2 = x - pw; if (t2 < 0) t2 += 1.0; w -= blep(t2, d); w *= 0.8; } break;
              case Wave::Tri:   w = 4.0 * std::fabs(x - 0.5) - 1.0; break;
              default:          w = std::sin(2.0 * kPiD * x); break;
            }
            return w;
          };
          double& ph0 = v.phase[ly][0]; const double op = lp.sync ? v.syncPhase[ly] : ph0;
          double s = shape(op, odt); bool wrapped = false; ph0 += dt; if (ph0 >= 1.0) { ph0 -= 1.0; wrapped = true; }
          if (lp.sync) {
            const double before = s; double sph = v.syncPhase[ly] + odt;
            if (wrapped) { const double frac = ph0 / dt; sph = frac * odt; const double after = shape(sph, odt); s = before * frac + after * (1.0 - frac); }   // short crossfade over the step: first-order band limiting
            else if (sph >= 1.0) sph -= 1.0;
            v.syncPhase[ly] = sph;
          }
          lL = lR = s;
        }
        v.lyOut[ly] = 0.5 * (lL + lR);
        if (lp.amAmt > 0.f && lp.amSrc >= 1 && lp.amSrc <= 5 && lp.amSrc != ly + 1) { const double am = 1.0 - lp.amAmt + lp.amAmt * srcV[lp.amSrc]; lL *= am; lR *= am; }
        if (dlt == 0) { L += lp.level * lL * v.pcC[ly] * le; R += lp.level * lR * v.psC[ly] * le; } else { v.bL[dlt] += lp.level * lL * v.pcC[ly] * le; v.bR[dlt] += lp.level * lR * v.psC[ly] * le; }
      }
      const double nzl = std::max(0.0, p.noiseLevel + md[12] * 0.5), subL = std::max(0.0, p.subLevel + md[11] * 0.7), en = link ? 1.0 : ampE;
      if (nzl > 0.0 && p.noiseMode != 2) {  // mode 0 follows the amp envelope, mode 1 follows the keys (gate), mode 2 is the global generator in render
        double g = en;
        if (p.noiseMode == 1) { v.nzG += ((v.amp.stage == 3 ? 0.0 : 1.0) - v.nzG) * 0.02; g = v.nzG; }
        noiseOut(v.nzS); L += nzl * nL * g; R += nzl * nR * g;
      }
      if (p.nzSmp != 0 && bank) { const std::vector<float>& d = bank->d[p.nzSmp]; if (!d.empty()) {
        if (ctl) v.sq[3] = std::pow(2.0, (p.nzSmpPitch + (p.nzSmpKey == 1 || (p.nzSmpKey != 2 && smpKeyed(p.nzSmp)) ? v.note - 60 + v.gl : 0.0)) / 12.0);
        const double pos = v.sp[3]; const int i0 = (int)pos;
        if (i0 < (int)d.size() - 1) { const double f = pos - i0, sm = (d[i0] * (1.0 - f) + d[i0 + 1] * f) * p.nzSmpVol * en; v.sp[3] = pos + v.sq[3]; smL += sm; smR += sm; } } }
      if (!post) { L += smL; R += smR; }
      auto distort = [&]() { if (p.dist <= 0.f) return; L = std::tanh(dk * L + 0.15 * p.dist) * dnm * 0.8; R = std::tanh(dk * R + 0.15 * p.dist) * dnm * 0.8; };
      if (p.subPreFilter) addSub(v, L, R, invSr, subL * en);
      if (p.distPre) distort();
      if (ctl) {
        const double cut = p.cutoff * std::pow(2.0, p.envAmt * fE * 5.0 + p.keyTrack * (double)(v.note - 60) / 12.0 + p.lfoCutoff * lfo * 2.0 + p.wheelCutoff * p.modWheel * 5.0 + p.velCutoff * v.vel * 5.0 + md[1] * 5.0); v.cc[0] = std::min(18000.0, std::max(20.0, cut));
        v.cc[1] = std::min(18000.0, std::max(20.0, p.f2Cut * std::pow(2.0, p.f2Env * fE2 * 5.0 + p.f2Key * (double)(v.note - 60) / 12.0 + p.f2Wheel * p.modWheel * 5.0 + md[14] * 5.0)));
        v.cc[2] = std::min(18000.0, std::max(20.0, p.f3Cut * std::pow(2.0, p.f3Env * fE3 * 5.0 + p.f3Key * (double)(v.note - 60) / 12.0 + p.f3Wheel * p.modWheel * 5.0 + md[15] * 5.0)));
        v.laC = 1.0 - std::exp(-2.0 * kPiD * std::max(5.0, std::min(0.45 * sr, p.lowCutHz * std::pow(2.0, md[13] * 4.0))) / sr); v.hcC = 1.0 - std::exp(-2.0 * kPiD * std::max(20.0, std::min(0.45 * sr, (double)p.highCutHz)) / sr);
        { const int ns0 = p.auxSlope; if (ns0 >= 4) { const bool hp0 = modes[0] == FilterMode::HP || modes[0] == FilterMode::HP24; const double f0 = hp0 ? std::max(20.0, std::min(0.45 * sr, (double)p.highCutHz)) : std::max(5.0, std::min(0.45 * sr, p.lowCutHz * std::pow(2.0, md[13] * 4.0))); const int sec0 = ns0 == 4 ? 4 : 8; if (f0 != v.bwF || sec0 != v.bwN || hp0 != v.bwH) { v.bwF = f0; v.bwN = sec0; v.bwH = hp0; bwDesign(v.bw, sec0, f0, sr, !hp0); } } }
      }
      const double rs0 = std::min(1.0, std::max(0.0, p.reso + md[2] * 0.5)), dv = std::min(1.0, std::max(0.0, p.drive + md[3] * 0.75));
      const double rrr[3] = {rs0, rr[1], rr[2]}, ddd[3] = {dv, dd[1], dd[2]}, mxF[3] = {p.fMix, p.f2Mix, p.f3Mix};
      AuxF* axA[3] = {nullptr, (p.f2LowCut > 5.5f || p.f2HighCut < 19990.f) ? &v.ax2[0] : nullptr, (p.f3LowCut > 5.5f || p.f3HighCut < 19990.f) ? &v.ax2[1] : nullptr};
      if (axA[1]) axA[1]->set(p.f2LowCut, p.f2HighCut, p.f2Slope, sr); if (axA[2]) axA[2]->set(p.f3LowCut, p.f3HighCut, p.f3Slope, sr);
      if (!parallel) { for (int q = 0; q < 3; ++q) { if (modes[q] == FilterMode::Off) continue; { const double iL = L, iR = R; L = v.fl[q].process(L, modes[q], v.cc[q], rrr[q], ddd[q], sr, p.osc2x); R = v.fr[q].process(R, modes[q], v.cc[q], rrr[q], ddd[q], sr, p.osc2x); if (mxF[q] < 1.0) { L = iL + (L - iL) * mxF[q]; R = iR + (R - iR) * mxF[q]; } } if (axA[q]) { L = axA[q]->tick(L, 0); R = axA[q]->tick(R, 1); } } }
      else { double al = 0.0, ar = 0.0; int cn = 0; for (int q = 0; q < 3; ++q) { if (modes[q] == FilterMode::Off) continue; double bl = v.fl[q].process(L, modes[q], v.cc[q], rrr[q], ddd[q], sr, p.osc2x), brr = v.fr[q].process(R, modes[q], v.cc[q], rrr[q], ddd[q], sr, p.osc2x); if (mxF[q] < 1.0) { bl = L + (bl - L) * mxF[q]; brr = R + (brr - R) * mxF[q]; } if (axA[q]) { bl = axA[q]->tick(bl, 0); brr = axA[q]->tick(brr, 1); } al += bl; ar += brr; ++cn; } if (cn) { const double k = 1.0 / std::sqrt((double)cn); L = al * k; R = ar * k; } }
      if (usedD & 30) {   // layers sent to one filter only (1..3) or past all filters (4)
        const bool dpre = p.distPre && p.dist > 0.f;
        for (int q = 1; q <= 3; ++q) { if (!(usedD & (1 << q))) continue; double xl = v.bL[q], xr = v.bR[q]; const FilterMode m = modes[q - 1];
          if (dpre) { xl = std::tanh(dk * xl + 0.15 * p.dist) * dnm * 0.8; xr = std::tanh(dk * xr + 0.15 * p.dist) * dnm * 0.8; }
          if (m != FilterMode::Off) { const double x0l = xl, x0r = xr; xl = v.fl2[q - 1].process(xl, m, v.cc[q - 1], rrr[q - 1], ddd[q - 1], sr, p.osc2x); xr = v.fr2[q - 1].process(xr, m, v.cc[q - 1], rrr[q - 1], ddd[q - 1], sr, p.osc2x);
            if (mxF[q - 1] < 1.0) { xl = x0l + (xl - x0l) * mxF[q - 1]; xr = x0r + (xr - x0r) * mxF[q - 1]; }
            if (q > 1) { const float lo = q == 2 ? p.f2LowCut : p.f3LowCut, hi = q == 2 ? p.f2HighCut : p.f3HighCut; const int sl = q == 2 ? p.f2Slope : p.f3Slope;
              if (lo > 5.5f || hi < 19990.f) { AuxF& a3 = v.ax3[q - 2]; a3.set(lo, hi, sl, sr); xl = a3.tick(xl, 0); xr = a3.tick(xr, 1); } } }
          L += xl; R += xr; }
        if (usedD & 16) { double xl = v.bL[4], xr = v.bR[4]; if (dpre) { xl = std::tanh(dk * xl + 0.15 * p.dist) * dnm * 0.8; xr = std::tanh(dk * xr + 0.15 * p.dist) * dnm * 0.8; } L += xl; R += xr; }
      }
      if (post) { L += smL; R += smR; }
      if (!p.distPre) distort();   // distortion first, so the low cut that follows also removes the bass the distortion would rebuild
      { // high pass (and, next to a highpass filter, a low pass) on the whole voice
        const double la = v.laC; const bool hpT = modes[0] == FilterMode::HP || modes[0] == FilterMode::HP24; const int ns = std::max(0, std::min(5, p.auxSlope));
        if (ns >= 4) {
          const int sec = ns == 4 ? 4 : 8;
          if (!hpT) { L = bwRun(v.bw, v.bwz, sec, L); R = bwRun(v.bw, v.bwz + 16, sec, R); }
          else { v.hpL += la * (L - v.hpL); v.hpR += la * (R - v.hpR); L -= v.hpL; R -= v.hpR; if (p.highCutHz < 19990.f) { L = bwRun(v.bw, v.bwz, sec, L); R = bwRun(v.bw, v.bwz + 16, sec, R); } }
        } else {
        v.hpL += la * (L - v.hpL); v.hpR += la * (R - v.hpR); L -= v.hpL; R -= v.hpR;
        if (!hpT) { if (ns > 0) { double* ax = v.ax; for (int s2 = 0; s2 < ns; ++s2) { ax[s2] += la * (L - ax[s2]); L -= ax[s2]; ax[4 + s2] += la * (R - ax[4 + s2]); R -= ax[4 + s2]; } } }
        else if (p.highCutHz < 19990.f) { double* ax = v.ax; const double hc = v.hcC; for (int s2 = 0; s2 <= ns; ++s2) { ax[s2] += hc * (L - ax[s2]); L = ax[s2]; ax[4 + s2] += hc * (R - ax[4 + s2]); R = ax[4 + s2]; } }
        }
      }
      double subS = 0.0, subSR = 0.0; if (!p.subPreFilter && subL > 0.0) { double t2l = 0.0, t2r = 0.0; addSub(v, t2l, t2r, invSr, subL * en); subS = t2l; subSR = t2r; }
      const double g = (link ? ampE : 1.0) * (0.4 + 0.6 * v.vel) * 1.3 * v.stackGain * (1.0 - p.lfoAmp * 0.5 * (1.0 - lfo)) * (hasMx ? std::max(0.0, 1.0 + md[7]) : 1.0);
      oL[i] += (float)(L * g); oR[i] += (float)(R * g); if (subS != 0.0 || subSR != 0.0) { sbL[i] += subS * g; sbR[i] += subSR * g; }
    }
  }
};


// Drum kit mode: every pad is its own small Engine, so each drum keeps its own sound and effects. Keys map to pads,
// a pad can cut another pad short (closed hat cuts open hat) and a key can play several pads at once (layers).
// Mirrors the JS engine in the playground (setKit / renderKit).
class KitEngine {
 public:
  struct Def { std::vector<int> n, ch; int play = -1; float g = 1.f; Params p; };   // play < 0: the pad plays at the key itself
  void build(const std::vector<Def>& defs, double sampleRate, int maxBlock) {
    sr = sampleRate; slots.clear(); block = std::max(64, maxBlock);
    for (const auto& d : defs) {
      if (d.n.empty()) continue;
      Slot s; s.n = d.n; s.ch = d.ch; s.play = d.play; s.g = d.g; s.e.reset(new Engine()); s.e->p = d.p; s.e->prepare(sr); s.e->reserve(block);
      slots.push_back(std::move(s));
    }
    kL.assign((size_t)block, 0.f); kR.assign((size_t)block, 0.f); aL.assign((size_t)block, 0.0); aR.assign((size_t)block, 0.0);
  }
  bool empty() const { return slots.empty(); }
  int pads() const { return (int)slots.size(); }
  void noteOn(int note, float vel) {
    for (auto& s : slots) {
      if (std::find(s.n.begin(), s.n.end(), note) == s.n.end()) continue;
      for (auto& t : slots) if (&t != &s && !s.ch.empty() && std::find(s.ch.begin(), s.ch.end(), t.n[0]) != s.ch.end()) t.e->allOff();
      s.e->noteOn(s.play < 0 ? note : s.play, vel); s.hot = (long long)(4.0 * sr);
    }
  }
  void noteOff(int) {}   // drums are one shots
  void allOff() { for (auto& s : slots) { s.e->allOff(); s.hot = 0; } }
  int activePads() const { return act; }
  // master and knee come from the main patch, like the JS engine
  void render(float* outL, float* outR, int n, float master, float knee) {
    act = 0; bool bad = false;
    for (int pos = 0; pos < n; pos += block) {
      const int m = std::min(block, n - pos);
      std::fill(aL.begin(), aL.begin() + m, 0.0); std::fill(aR.begin(), aR.begin() + m, 0.0);
      for (auto& s : slots) {
        if (s.hot <= 0) continue;
        s.e->render(kL.data(), kR.data(), m); s.hot -= m; if (s.e->activeVoices() > 0) ++act;
        for (int i = 0; i < m; ++i) { aL[(size_t)i] += (double)kL[(size_t)i] * s.g; aR[(size_t)i] += (double)kR[(size_t)i] * s.g; }
      }
      for (int i = 0; i < m; ++i) {
        const float l = (float)softClip(aL[(size_t)i] * master, knee), r = (float)softClip(aR[(size_t)i] * master, knee);
        outL[pos + i] = l; outR[pos + i] = r; if (!std::isfinite(l + r)) bad = true;
      }
    }
    if (bad) { allOff(); for (int i = 0; i < n; ++i) outL[i] = outR[i] = 0.f; }
  }
 private:
  struct Slot { std::vector<int> n, ch; int play = -1; float g = 1.f; std::unique_ptr<Engine> e; long long hot = 0; };
  std::vector<Slot> slots; std::vector<float> kL, kR; std::vector<double> aL, aR; double sr = 48000.0; int block = 8192; int act = 0;
};

}  // namespace supurr
