// Measures the shared reverb and delay types in the SupurrSaw core.
// Build: g++ -std=c++17 -O2 -DCORE='"../core/supurrsaw_core.h"' tools/space_probe.cpp -o space_probe
// Usage: space_probe ident | level | rt60 | cpu | stable | delay
#include CORE
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
using namespace supurr;
static const char* kRevNames[11] = {"Classic","Plate","Hall","Velvet","Room","Chamber","Arena","Spring","Gated","Reverse","Lexicat"};
static const char* kDlyNames[6] = {"Classic","Studio","Tape","Pong","Modulated","Reverse"};
static Params revP(int type, double size) { Params p; p.reverbMix = 1.f; p.reverbType = type; p.reverbSize = (float)size; return p; }
int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "level"; const double sr = 48000.; std::mt19937 rng(1); std::uniform_real_distribution<double> U(-1., 1.);
  if (!strcmp(mode, "ident")) {   // classic reverb and delay: checksum over noise (compare against the core from before the types were added)
    Fx f; f.prepare(sr); Params p; p.reverbMix = 0.3f; p.delayMix = 0.35f; p.delaySync = true; p.chorusMix = 0.2f; p.crushMix = 0.f; double s = 0, a = 0;
    for (int i = 0; i < (int)(10 * sr); ++i) { double L = U(rng) * 0.5, R = U(rng) * 0.5; if (i == 20000) p.delayFb = 0.7f; f.process(p, L, R); s += L - 0.37 * R; a += std::fabs(L) + std::fabs(R); }
    printf("classic checksum sum=%.9f abs=%.6f\n", s, a); return 0; }
  if (!strcmp(mode, "level")) {   // wet level at mix 1 against the dry level, 20 s of noise, default size and damping
    for (int t = 0; t <= 10; ++t) { Fx f; f.prepare(sr); Params p = revP(t, 0.6); p.reverbWidth = 0.8f; double din = 0, dout = 0; const int n = (int)(20 * sr);
      for (int i = 0; i < n; ++i) { double L = U(rng) * 0.3, R = L; double x = L; f.process(p, L, R); if (i > n / 4) { din += x * x; dout += 0.5 * (L * L + R * R); } }
      const double r = std::sqrt(din / dout); printf("%-8s out/in rms %.3f  suggested kRevLevel %.3f\n", kRevNames[t], 1. / r, kRevLevel[t] * r); }
    return 0; }
  if (!strcmp(mode, "rt60")) {   // time for the tail energy to fall by 60 dB (backward integration, T30 doubled), per size
    printf("size:"); const double sz[] = {0.2, 0.4, 0.6, 0.7, 0.8, 0.9, 1.0}; for (double z : sz) printf("  %.1f", z); printf("\n");
    for (int t = 0; t <= 10; ++t) { printf("%-8s", kRevNames[t]);
      for (double z : sz) { Fx f; f.prepare(sr); Params p = revP(t, z); p.reverbLowCutHz = 20; const int n = (int)(40 * sr); std::vector<double> e(n);
        for (int i = 0; i < n; ++i) { double L = i == 0 ? 1. : 0., R = L; f.process(p, L, R); e[i] = 0.5 * (L * L + R * R); }
        std::vector<double> c(n); double acc = 0; for (int i = n - 1; i >= 0; --i) { acc += e[i]; c[i] = acc; }
        auto at = [&](double db) { const double th = c[0] * std::pow(10., db / 10.); for (int i = 0; i < n; ++i) if (c[i] < th) return i / sr; return 40.; };
        printf("  %5.2f", 2. * (at(-35.) - at(-5.))); }
      printf("\n"); }
    return 0; }
  if (!strcmp(mode, "cpu")) {
    for (int t = 0; t <= 10; ++t) { Fx f; f.prepare(sr); Params p = revP(t, 0.7); p.rvShimAmt = 0.f; const int n = (int)(10 * sr); double sink = 0; auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < n; ++i) { double L = U(rng) * 0.3, R = L; f.process(p, L, R); sink += L; }
      const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); printf("%-8s %.1fx realtime, %.2f %% of one core (FX only, one instance) %g\n", kRevNames[t], 10. / sec, 100. * sec / 10., sink * 0); }
    for (int t = 0; t <= 5; ++t) { Fx f; f.prepare(sr); Params p; p.delayMix = 0.5f; p.delayType = t; p.delayFb = 0.6f; const int n = (int)(10 * sr); double sink = 0; auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < n; ++i) { double L = U(rng) * 0.3, R = L; f.process(p, L, R); sink += L; }
      const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); printf("delay %-9s %.1fx realtime, %.2f %% of one core %g\n", kDlyNames[t], 10. / sec, 100. * sec / 10., sink * 0); }
    return 0; }
  if (!strcmp(mode, "stable")) {   // 40 s of loud noise, longest size, full shimmer: the peak must stay bounded
    for (int t = 1; t <= 10; ++t) { Fx f; f.prepare(sr); Params p = revP(t, 1.0); p.rvShimAmt = 1.f; p.rvShim2Amt = 1.f; p.reverbWidth = 1.f; double pk = 0; bool bad = false; const int n = (int)(40 * sr);
      for (int i = 0; i < n; ++i) { double L = U(rng), R = L; f.process(p, L, R); pk = std::max(pk, std::max(std::fabs(L), std::fabs(R))); if (!std::isfinite(L) || !std::isfinite(R)) bad = true; }
      printf("%-8s peak %.2f %s\n", kRevNames[t], pk, bad ? "NOT FINITE" : "ok"); }
    for (int t = 1; t <= 5; ++t) { Fx f; f.prepare(sr); Params p; p.delayMix = 1.f; p.delayType = t; p.delayFb = 0.95f; p.dlyShimAmt = 1.f; p.dlyHold = false; double pk = 0; bool bad = false; const int n = (int)(40 * sr);
      for (int i = 0; i < n; ++i) { double L = U(rng), R = L; f.process(p, L, R); pk = std::max(pk, std::max(std::fabs(L), std::fabs(R))); if (!std::isfinite(L) || !std::isfinite(R)) bad = true; }
      printf("delay %-9s peak %.2f %s\n", kDlyNames[t], pk, bad ? "NOT FINITE" : "ok"); }
    return 0; }
  if (!strcmp(mode, "delay")) {   // first repeats of a click, per type: time of the first and second peak and their level
    for (int t = 0; t <= 5; ++t) { Fx f; f.prepare(sr); Params p; p.delayMix = 1.f; p.delayType = t; p.delaySync = false; p.delayTime = 0.25f; p.delayFb = 0.5f; p.delayDamp = 0.f; const int n = (int)(2 * sr); std::vector<double> o(n);
      for (int i = 0; i < n; ++i) { double L = i == 0 ? 1. : 0., R = L; f.process(p, L, R); o[i] = std::fabs(L) + std::fabs(R); }
      printf("%-9s", kDlyNames[t]); int found = 0; for (int i = 100; i < n && found < 3; ++i) if (o[i] > 0.15 && o[i] >= o[i - 1] && o[i] >= o[i + 1]) { printf("  peak at %.0f ms (%.2f)", 1000. * i / sr, o[i]); ++found; i += (int)(0.05 * sr); } printf("\n"); }
    return 0; }
  return 1; }
