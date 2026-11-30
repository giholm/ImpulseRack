// Standalone check for IRAlign: g++ -std=c++17 -O2 tests/align_test.cpp -o align_test && ./align_test
#include "../Source/IRAlign.h"
#include <cstdio>
#include <random>
int main() {
  const double sr = 48000; int fails = 0;
  std::mt19937 rng(1); std::normal_distribution<float> nd(0,1);
  std::vector<float> base(4800, 0.f);
  for (int i = 100; i < 4800; ++i) base[i] = nd(rng) * std::exp(-(i-100)/400.0f);
  base[100] = 1.0f;
  struct Case { int off; bool inv; } cases[] = {{37,true},{37,false},{-120,true},{0,false},{-5,false},{400,true}};
  for (auto c : cases) {
    std::vector<float> b(base.size() + 600, 0.f);
    for (size_t i = 0; i < base.size(); ++i) { int j = (int)i + c.off + 200; if (j>=0 && j<(int)b.size()) b[j] = (c.inv?-1.f:1.f)*base[i]*0.7f; }
    std::vector<float> a(base.size() + 600, 0.f);
    for (size_t i = 0; i < base.size(); ++i) a[i+200] = base[i];
    auto r = IRAlign::findAlignment(a, b, sr);
    bool ok = r.valid && r.lagSamples == c.off && ((r.correlation < 0) == c.inv);
    std::printf("offset %4d inv %d -> lag %4d corr %+.3f %s\n", c.off, c.inv, r.lagSamples, r.correlation, ok?"OK":"FAIL");
    fails += !ok;
  }
  std::vector<float> silent(1000, 0.f);
  auto r = IRAlign::findAlignment(base, silent, sr);
  std::printf("silent -> valid %d %s\n", r.valid, !r.valid?"OK":"FAIL"); fails += r.valid;
  return fails;
}
