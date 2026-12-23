#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

// Chord logic, ported line for line from the panel prototype so both agree on every chord.
namespace cm::music
{
constexpr int scales[5][7] = {
    { 0, 2, 4, 5, 7, 9, 11 },  // major
    { 0, 2, 3, 5, 7, 8, 10 },  // minor
    { 0, 2, 3, 5, 7, 8, 10 },  // harmonic minor (major V)
    { 0, 2, 3, 5, 7, 9, 10 },  // dorian
    { 0, 2, 4, 5, 7, 9, 10 },  // mixolydian
};
constexpr int minorV = 2;

enum Q { MAJ, MIN, DIM, DOM };

// Out-of-key roots that still get a chord: everything else is a color key.
inline bool allowed (int scale, int pc)
{
    switch (scale)
    {
        case 0: return pc == 3 || pc == 8 || pc == 10;
        case 1: case 2: return pc == 1;
        case 3: return pc == 8;
        case 4: return pc == 3 || pc == 8;
        default: return false;
    }
}

struct Shape { int n; int off[5]; };

// Index = wheel zone + 5 (-5 darkest ... +5 brightest).
constexpr Shape V[4][11] = {
    { { 5, { 0, 10, 16, 20, 27 } }, { 5, { 0, 7, 10, 14, 15 } }, { 4, { -3, 0, 4, 7 } }, { 4, { 0, 7, 12, 14 } }, { 3, { -5, 0, 4 } },
      { 3, { 0, 4, 7 } }, { 4, { 0, 4, 7, 14 } }, { 4, { 0, 7, 11, 16 } }, { 5, { 0, 11, 14, 16, 19 } }, { 5, { 0, 7, 14, 21, 28 } }, { 5, { 0, 7, 11, 16, 18 } } },
    { { 5, { 0, 10, 15, 17, 18 } }, { 5, { 0, 7, 11, 14, 15 } }, { 4, { 0, 2, 3, 7 } }, { 4, { 0, 7, 12, 14 } }, { 3, { -5, 0, 3 } },
      { 3, { 0, 3, 7 } }, { 4, { 0, 3, 7, 14 } }, { 4, { 0, 7, 10, 15 } }, { 5, { 0, 10, 14, 15, 19 } }, { 5, { 0, 5, 10, 15, 19 } }, { 5, { 0, 10, 15, 21, 26 } } },
    { { 5, { 0, 6, 9, 11, 15 } }, { 4, { 0, 6, 11, 15 } }, { 4, { 0, 3, 6, 9 } }, { 4, { 0, 6, 12, 17 } }, { 3, { -6, 0, 3 } },
      { 3, { 0, 3, 6 } }, { 4, { 0, 3, 6, 17 } }, { 4, { 0, 6, 10, 15 } }, { 5, { 0, 10, 15, 17, 18 } }, { 5, { 0, 5, 10, 15, 18 } }, { 5, { 0, 6, 10, 14, 15 } } },
    { { 5, { 0, 10, 16, 20, 27 } }, { 5, { 0, 7, 10, 14, 15 } }, { 4, { -3, 0, 4, 7 } }, { 4, { 0, 7, 12, 14 } }, { 3, { -5, 0, 4 } },
      { 3, { 0, 4, 7 } }, { 4, { 0, 4, 7, 14 } }, { 4, { 0, 7, 10, 16 } }, { 5, { 0, 10, 14, 16, 19 } }, { 5, { 0, 7, 14, 21, 28 } }, { 5, { 0, 10, 16, 18, 21 } } },
};

// Used where the ninth would be a harsh flat ninth.
inline const Shape* no9 (int q, int idx)
{
    static constexpr Shape m6 { 4, { 0, 3, 7, 17 } }, m8 { 5, { 0, 10, 15, 17, 19 } }, m3 { 4, { 0, 7, 12, 17 } }, m2 { 4, { 0, 3, 5, 7 } };
    static constexpr Shape d8 { 5, { 0, 10, 12, 16, 19 } }, d3 { 4, { 0, 7, 12, 17 } };
    if (q == MIN) { if (idx == 6) return &m6; if (idx == 8) return &m8; if (idx == 3) return &m3; if (idx == 2) return &m2; }
    if (q == DOM) { if (idx == 8) return &d8; if (idx == 3) return &d3; }
    return nullptr;
}

inline int mod12 (int x) { return ((x % 12) + 12) % 12; }

inline bool inScale (int k, int key, int scale)
{
    const int pc = mod12 (k - key);
    for (int x : scales[scale]) if (x == pc) return true;
    return false;
}

inline bool isColor (int k, int key, int scale) { return ! inScale (k, key, scale) && ! allowed (scale, mod12 (k - key)); }

struct Chord
{
    int r = 60, rt = 60;   // sounding root, named root
    Shape shape {};
    bool borrowed = false;
};

inline Chord chordOf (int k, int z, int key, int scale)
{
    const int pc = mod12 (k - key);
    const auto& sc = scales[scale];
    int i = -1;
    for (int j = 0; j < 7; ++j) if (sc[j] == pc) i = j;
    int q = MAJ;
    bool b9 = false;
    if (i >= 0)
    {
        auto iv = [&] (int n) { return mod12 (sc[(i + n) % 7] - pc); };
        int th = iv (2), se = iv (6);
        if (scale == minorV && i == 4) { th = 4; se = 10; }
        q = th == 3 ? (iv (4) == 6 ? DIM : MIN) : se == 10 ? DOM : MAJ;
        b9 = iv (1) == 1;
    }
    const int idx = z + 5;
    const Shape* s = b9 ? no9 (q, idx) : nullptr;
    Chord c;
    c.shape = s != nullptr ? *s : V[q][idx];
    int r = k;
    while (r > 64) r -= 12;
    while (r < 43) r += 12;
    const bool rel = (q == MAJ || q == DOM) && idx == 2;
    c.r = r;
    c.rt = rel ? r - 3 : r;
    c.borrowed = i < 0;
    return c;
}

struct Voicing
{
    int nb = 0, nu = 0;
    std::array<int, 2> bass {};
    std::array<int, 8> upper {};
    int set = 0;   // bitmask of pitch classes relative to the named root
};

constexpr int VOI[6][2] = { { 1, 3 }, { 2, 3 }, { 1, 4 }, { 2, 4 }, { 1, 5 }, { 2, 5 } };

// Which tones matter most when there are more chord tones than upper voices.
inline int pri (int i, int s)
{
    auto has = [s] (int x) { return (s >> x) & 1; };
    if (i == 3 || i == 4) return 0;
    if (i == 10 || i == 11 || (i == 9 && has (6) && ! has (7) && ! has (10)) || (i == 6 && ! has (7))) return 1;
    if (i == 7) return 3;
    if (i == 0) return 4;
    return 2;
}

inline Voicing voice (const Chord& c, int voiceMode, bool lead, const int* prev, int prevN)
{
    Voicing v;
    const int nb = VOI[voiceMode][0], nu = VOI[voiceMode][1], sh = c.r - c.rt;
    int rel[5], nr = 0;
    for (int j = 0; j < c.shape.n; ++j)
    {
        const int x = mod12 (c.shape.off[j] + sh);
        bool dup = false;
        for (int q = 0; q < nr; ++q) dup |= rel[q] == x;
        if (! dup) { rel[nr++] = x; v.set |= 1 << x; }
    }
    const int bp = mod12 (c.shape.off[0] + sh);
    int b = c.r + c.shape.off[0];
    while (b >= 48) b -= 12;
    while (b < 36) b += 12;
    v.bass[0] = b;
    v.nb = nb;
    if (nb == 2) v.bass[1] = b + (((v.set >> ((bp + 7) % 12)) & 1) ? 7 : 12);

    int sorted[5];
    std::copy (rel, rel + nr, sorted);
    std::stable_sort (sorted, sorted + nr, [&] (int x, int y) { return pri (x, v.set) < pri (y, v.set); });
    int pcs[8], np = 0;
    for (int j = 0; j < nr && np < nu; ++j) pcs[np++] = sorted[j];
    int fill[12], nf = 0;
    auto addFill = [&] (int x) { if ((v.set >> x) & 1) fill[nf++] = x; };
    addFill (0); addFill (7);
    for (int j = 0; j < nr; ++j) if (pri (rel[j], v.set) == 0) addFill (rel[j]);
    for (int j = 0; j < nr; ++j) addFill (rel[j]);
    for (int n = 0; np < nu && nf > 0; ++n) pcs[np++] = fill[n % nf];

    const int floor = std::max (v.bass[nb - 1] + 3, 52);
    int placed[8], cnt[12] {};
    for (int j = 0; j < np; ++j)
    {
        const int i = pcs[j];
        int p = c.rt + i;
        while (p < floor) p += 12;
        while (p - 12 >= floor) p -= 12;
        p += 12 * cnt[i]++;
        placed[j] = p;
    }
    std::sort (placed, placed + np);
    int best[8];
    std::copy (placed, placed + np, best);
    double bc = 1e9;
    for (int k = -3; k <= 3; ++k)
    {
        int a[8];
        std::copy (placed, placed + np, a);
        for (int j = 0; j < std::abs (k); ++j)
        {
            if (k > 0) { const int lo = a[0]; for (int q = 0; q < np - 1; ++q) a[q] = a[q + 1]; a[np - 1] = lo + 12; }
            else       { const int hi = a[np - 1]; for (int q = np - 1; q > 0; --q) a[q] = a[q - 1]; a[0] = hi - 12; }
            std::sort (a, a + np);
        }
        bool dup = false;
        for (int q = 1; q < np; ++q) dup |= a[q] == a[q - 1];
        if (a[0] < floor || a[np - 1] > 88 || dup) continue;
        double ctr = 0;
        for (int q = 0; q < np; ++q) ctr += a[q];
        ctr /= np;
        double cost;
        if (lead && prev != nullptr && prevN > 0)
        {
            cost = std::abs (ctr - 64) * .3;
            for (int q = 0; q < np; ++q)
            {
                int m = 999;
                for (int w = 0; w < prevN; ++w) m = std::min (m, std::abs (prev[w] - a[q]));
                cost += m;
            }
        }
        else cost = std::abs (ctr - 63) + std::abs (k) * .1;
        if (cost < bc) { bc = cost; std::copy (a, a + np, best); }
    }
    v.nu = np;
    std::copy (best, best + np, v.upper.begin());
    return v;
}

// A color key adds the nearest scale note that is not in the chord, avoiding half-step rubs.
inline int colorOf (int m, const int* base, int nBase, int bassTop, int key, int scale)
{
    auto inSc = [&] (int pc) { for (int x : scales[scale]) if (mod12 (x + key) == pc) return true; return false; };
    auto inChord = [&] (int pc) { for (int j = 0; j < nBase; ++j) if (mod12 (base[j]) == pc) return true; return false; };
    int best = -1;
    double bs = 1e9;
    for (int d : { 1, -1, 2, -2, 3, -3, 4, -4 })
    {
        const int p = m + d, pc = mod12 (p);
        if (! inSc (pc) || inChord (pc)) continue;
        bool rub = false;
        for (int j = 0; j < nBase; ++j) { const int x = mod12 (pc - base[j]); rub |= x == 1 || x == 11; }
        const double s = std::abs (d) + (rub ? 2.5 : 0);
        if (s < bs) { bs = s; best = p; }
    }
    if (best < 0) return -1;
    while (best <= bassTop + 2) best += 12;
    while (best > 96) best -= 12;
    return best;
}
} // namespace cm::music
