// Build against the configured browser runtime with em++ -O3 -msimd128.
#include <cassert>
#include <cstdio>
#include "gte.cpp"

static int16_t sample() {
    static uint32_t seed = 19;
    seed = 1664525u * seed + 1013904223u;
    return (int16_t)(seed >> 16);
}

int main() {
    int16_t matrix[3][3], vertex[3];
    for (unsigned n = 0; n < 65536; ++n) {
        for (auto& row : matrix)
            for (auto& value : row) value = sample();
        for (auto& value : vertex) value = sample();
        // Deliberately trigger each lane's two-product overflow case.
        if (n % 4 < 3) {
            matrix[n % 4][0] = matrix[n % 4][1] = INT16_MIN;
            vertex[0] = vertex[1] = INT16_MIN;
        }
        int64_t result[3];
        PSXRecomp::GTE::web_transform(matrix, vertex, result[0], result[1], result[2]);
        for (int row = 0; row < 3; ++row) {
            int64_t sum = 0;
            for (int i = 0; i < 3; ++i) sum += (int64_t)matrix[row][i] * vertex[i];
            assert(sum == result[row]);
        }
    }
    puts("65,536 SIMD matrix transforms matched 64-bit scalar arithmetic.");
}
