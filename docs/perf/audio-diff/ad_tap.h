// Test builds only: append float32 samples to $AD_TAPS/<name>.f32. instrument.py puts the calls in.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
inline void ad_tap(const std::string& name, const float* data, size_t count) {
    static const char* const dir = std::getenv("AD_TAPS");
    static std::map<std::string, FILE*> files;
    static const char* const only = std::getenv("AD_ONLY");   // one tap name: write no other
    if (!dir || (only && name != only)) return;
    FILE*& f = files[name];
    if (!f) f = std::fopen((std::string(dir) + "/" + name + ".f32").c_str(), "wb");
    if (f) std::fwrite(data, sizeof(float), count, f);
}
inline void ad_tap1(const std::string& name, float v) { ad_tap(name, &v, 1); }
