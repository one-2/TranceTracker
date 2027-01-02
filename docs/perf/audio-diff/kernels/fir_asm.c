/* The two decimator loops without headers, so that clang can print aarch64 assembly with no cross toolchain:
 * clang --target=aarch64-linux-gnu -O3 -S -o - fir_asm.c */
float before(const float* h, const float* p, int taps) {
    float acc = 0;
    for (int i = 0; i < taps; ++i) acc += h[i] * p[i];
    return acc;
}
float after(const float* h, const float* p, int taps) {
    float acc[16] = {0};
    for (int i = 0; i < taps; i += 16)
        for (int k = 0; k < 16; ++k) acc[k] += h[i + k] * p[i + k];
    float sum = 0;
    for (int k = 0; k < 16; ++k) sum += acc[k];
    return sum;
}
