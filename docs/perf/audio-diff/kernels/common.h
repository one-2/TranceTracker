// Raw float32 output and a small deterministic generator, shared by the kernel harnesses.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
inline std::vector<float> g_out;
inline uint32_t g_seed = 1;
inline uint32_t rnd() { g_seed = g_seed * 1664525u + 1013904223u; return g_seed >> 8; }
inline int write_out(const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return 1;
    std::fwrite(g_out.data(), sizeof(float), g_out.size(), f);
    std::fclose(f);
    return 0;
}
