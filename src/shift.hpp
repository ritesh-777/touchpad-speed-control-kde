// SPDX-License-Identifier: GPL-3.0-or-later
// Finds how far content moved between two pictures of a window. The window is
// split into upright strips, because a page often sits next to a sidebar that
// does not move. Each row of a strip becomes a few brightness values, and the
// shift that best maps one picture onto the other is searched.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace shift {
constexpr int strips = 5, samples = 24;
using Row = std::array<float, samples>;
using Strip = std::vector<Row>;
using Picture = std::array<Strip, strips>;

// pixels: 4 bytes each, the first three being the colours.
inline Picture reduce(const uint8_t *pixels, int width, int height, int stride) {
    Picture p;
    const int from = height / 5, to = height * 9 / 10; // below header bars
    if (width < strips * samples)
        return p;
    for (int s = 0; s < strips; ++s)
        for (int y = from; y < to; ++y) {
            Row row{};
            for (int i = 0; i < samples; ++i) {
                const int k = s * samples + i, a = k * width / (strips * samples), b = (k + 1) * width / (strips * samples);
                for (int x = a; x < b; ++x) {
                    const uint8_t *c = pixels + y * stride + x * 4;
                    row[size_t(i)] += float(c[0] + 2 * c[1] + c[2]) / 4;
                }
                row[size_t(i)] /= float(b - a);
            }
            p[size_t(s)].push_back(row);
        }
    return p;
}

inline float difference(const Row &a, const Row &b) {
    float sum = 0;
    for (size_t i = 0; i < a.size(); ++i)
        sum += std::abs(a[i] - b[i]);
    return sum / float(a.size());
}

// Mean difference between before[y] and after[y - d]; infinite once above limit.
inline float meanError(const Strip &before, const Strip &after, int d, float limit) {
    const int n = int(before.size()), from = std::max(0, d), to = std::min(n, n + d);
    const float budget = limit * float(to - from);
    float sum = 0;
    for (int y = from; y < to; ++y)
        if ((sum += difference(before[size_t(y)], after[size_t(y - d)])) > budget)
            return std::numeric_limits<float>::infinity();
    return sum / float(to - from);
}

// The same over the best three quarters: the rest may change by itself.
inline float matchingError(const Strip &before, const Strip &after, int d) {
    std::vector<float> all;
    const int n = int(before.size());
    for (int y = std::max(0, d); y < std::min(n, n + d); ++y)
        all.push_back(difference(before[size_t(y)], after[size_t(y - d)]));
    std::sort(all.begin(), all.end());
    all.resize(std::max<size_t>(1, all.size() * 3 / 4));
    float sum = 0;
    for (const float v : all)
        sum += v;
    return sum / float(all.size());
}

struct Found {
    int rows;
    float error;
};

// Positive when the content moved up. Nothing if no shift matches clearly.
inline std::optional<Found> find(const Strip &before, const Strip &after) {
    const int n = int(before.size());
    if (n < 40 || after.size() != before.size())
        return {};
    float detail = 0;
    for (int y = 1; y < n; ++y)
        detail += difference(before[size_t(y)], before[size_t(y - 1)]);
    if (detail / float(n) < 0.3f)
        return {}; // blank
    const int most = n * 13 / 20;
    int best = 0;
    float error = std::numeric_limits<float>::infinity();
    for (int d = -most; d <= most; ++d)
        if (const float e = meanError(before, after, d, error); e < error)
            error = e, best = d;
    const float match = matchingError(before, after, best);
    float others = std::numeric_limits<float>::infinity();
    for (int d = -most; d <= most; d += std::max(1, most / 40))
        if (std::abs(d - best) > 4)
            others = std::min(others, matchingError(before, after, d));
    if (match > others / 2)
        return {};
    return Found{best, match};
}

// Of all strips, the clearest one that moved; 0 if none moved.
inline std::optional<int> moved(const Picture &before, const Picture &after) {
    std::optional<Found> best;
    bool still = false;
    for (size_t s = 0; s < before.size(); ++s) {
        const auto f = find(before[s], after[s]);
        if (f && f->rows == 0)
            still = true;
        else if (f && (!best || f->error < best->error))
            best = f;
    }
    return best ? std::optional(best->rows) : still ? std::optional(0) : std::nullopt;
}
} // namespace shift
