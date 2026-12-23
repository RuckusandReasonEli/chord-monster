#pragma once
#include <juce_dsp/juce_dsp.h>
#include <cmath>

// Fuzz, chorus, tremolo and the spring-style reverb impulse, ported from the panel prototype.
namespace cm
{
// RBJ biquad. Q is given in dB to match the prototype's Web Audio filters.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (bool high, double fs, double f, double qDb = .7)
    {
        const double q = std::pow (10.0, qDb / 20.0), w = 2 * juce::MathConstants<double>::pi * juce::jlimit (10.0, fs * .49, f) / fs;
        const double cw = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        const double b0d = high ? (1 + cw) / 2 : (1 - cw) / 2, b1d = high ? -(1 + cw) : 1 - cw;
        b0 = (float) (b0d / a0); b1 = (float) (b1d / a0); b2 = b0; a1 = (float) (-2 * cw / a0); a2 = (float) ((1 - al) / a0);
    }
    inline float tick (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

// One-pole smoother standing in for the prototype's 20 ms parameter glides.
struct Smooth
{
    float v = 0, c = .001f;
    void prepare (double fs, float seconds = .02f) { c = 1.f - std::exp (-1.f / (seconds * (float) fs)); }
    inline float next (float target) { v += (target - v) * c; return v; }
};

inline float hardClip (float x)
{
    x = juce::jlimit (-1.f, 1.f, x);
    const float a = std::abs (x), s = x < 0 ? -1.f : 1.f;
    return s * (a < .35f ? a : .35f + .2f * std::tanh ((a - .35f) * 5.f)) * 1.6f;
}

inline float canFuzz (float x)
{
    x = juce::jlimit (-1.f, 1.f, x);
    const float a = std::abs (x);
    if (a < .012f) return 0;
    const float y = a - .012f;
    return x > 0 ? 1.f - std::exp (-5.f * y) : -.62f * (1.f - std::exp (-11.f * y));
}

// Hard clipping blended with a gated, lopsided fuzz, run at twice the sample rate.
struct Fuzz
{
    juce::dsp::Oversampling<float> os { 1, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true };
    Biquad pre, lp420, hp900, hp45, ct, lp7500;
    Smooth sDry, sWet, sDrv, sGa, sGb, sTl, sTh;
    double fs2 = 88200;
    float lastTone = -1;

    void prepare (double fs, int block)
    {
        os.initProcessing ((size_t) block);
        fs2 = fs * 2;
        pre.set (true, fs2, 75); lp420.set (false, fs2, 420); hp900.set (true, fs2, 900); hp45.set (true, fs2, 45); lp7500.set (false, fs2, 7500);
        for (auto* s : { &sDry, &sWet, &sDrv, &sGa, &sGb, &sTl, &sTh }) s->prepare (fs2);
        sDry.v = 1;
    }

    void process (float* x, int n, bool on, float drive, float blend, float tone, float level)
    {
        if (tone != lastTone) { ct.set (false, fs2, 700.0 * std::pow (2.0, tone / 100.0 * 3.3)); lastTone = tone; }
        const float tDry = on ? 0.f : 1.f, tWet = on ? std::pow (level / 100.f, 1.3f) * .62f : 0.f;
        const float tDrv = 2.f * std::exp2 (drive / 100.f * 5.2f), b = blend / 100.f;
        const float tGa = std::cos (b * 1.571f), tGb = std::sin (b * 1.571f) * .75f;
        const float tTl = 1.5f * (1.f - tone / 100.f) + .1f, tTh = 1.3f * tone / 100.f + .05f;
        if (! on && sWet.v < 1e-5f) { for (int i = 0; i < n; ++i) x[i] *= sDry.next (tDry); return; }
        float* chans[] = { x };
        juce::dsp::AudioBlock<float> blk (chans, 1, (size_t) n);
        auto up = os.processSamplesUp (blk);
        float* u = up.getChannelPointer (0);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            const float in = u[i], d = pre.tick (in) * sDrv.next (tDrv), h = hardClip (d);
            const float a = lp420.tick (h) * sTl.next (tTl) + hp900.tick (h) * sTh.next (tTh);
            const float c = ct.tick (hp45.tick (canFuzz (d)));
            const float wet = lp7500.tick (a * sGa.next (tGa) + c * sGb.next (tGb)) * sWet.next (tWet);
            u[i] = in * sDry.next (tDry) + wet;
        }
        os.processSamplesDown (blk);
    }
};

// Two short delays swept in opposite directions, after the Juno's chorus.
struct Chorus
{
    std::vector<float> buf;
    int w = 0;
    double fs = 44100, ph = 0;
    Biquad lpL, lpR;
    Smooth sDepth, sWet, sBase;

    void prepare (double s)
    {
        fs = s; buf.assign ((size_t) (fs * .05) + 4, 0.f); w = 0;
        lpL.set (false, fs, 9000); lpR.set (false, fs, 9000);
        for (auto* q : { &sDepth, &sWet, &sBase }) q->prepare (fs);
        sBase.v = .0036f;
    }

    inline float read (float delaySec) const
    {
        const double pos = w - delaySec * fs;
        const int sz = (int) buf.size();
        double p = pos;
        while (p < 0) p += sz;
        const int i0 = (int) p % sz, i1 = (i0 + 1) % sz;
        const float fr = (float) (p - std::floor (p));
        return buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * fr;
    }

    void process (const float* in, float* L, float* R, int n, int mode)
    {
        static constexpr float rates[] = { .5f, .51f, .86f, 7.5f }, depths[] = { 0, .00185f, .00185f, .0003f }, wets[] = { 0, .8f, .8f, .75f };
        const float rate = rates[mode], tDepth = depths[mode], tWet = wets[mode], tBase = mode == 3 ? .0035f : .0036f;
        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) w] = in[i];
            ph += rate / fs; if (ph >= 1) ph -= 1;
            const float tri = (float) (ph < .5 ? 4 * ph - 1 : 3 - 4 * ph);
            const float dep = sDepth.next (tDepth), wet = sWet.next (tWet), base = sBase.next (tBase);
            L[i] = in[i] + lpL.tick (read (base + tri * dep)) * wet;
            R[i] = in[i] + lpR.tick (read (base - tri * dep)) * wet;
            w = (w + 1) % (int) buf.size();
        }
    }
};

// Volume pulse after the chorus; pan swings it side to side.
struct Tremolo
{
    double fs = 44100, ph = 0;
    Biquad smooth;
    Smooth sDepth;
    void prepare (double s) { fs = s; smooth.set (false, fs, 28, .5); sDepth.prepare (fs); }
    void process (float* L, float* R, int n, bool on, float depth, bool pan, int shape, float hz)
    {
        const float tD = on ? depth / 100.f / 2.f : 0.f;
        for (int i = 0; i < n; ++i)
        {
            ph += hz / fs; if (ph >= 1) ph -= 1;
            float o = shape == 0 ? std::sin ((float) ph * juce::MathConstants<float>::twoPi)
                    : shape == 1 ? (float) (ph < .5 ? 4 * ph - 1 : 3 - 4 * ph)
                    : (ph < .5 ? 1.f : -1.f);
            o = smooth.tick (o);
            const float d = sDepth.next (tD);
            L[i] *= 1.f - d + d * o;
            R[i] *= 1.f - d + d * (pan ? -o : o);
        }
    }
};

// Spring echoes are repeated chirps: each bounce passes through more all-pass filters.
inline juce::AudioBuffer<float> makeSpringIR (double sr, float rdec, float rspr, juce::Random& R)
{
    const double T = .5 + rdec / 100.0 * 3.5;
    const int n = (int) (sr * T);
    const float k = rspr / 100.f;
    juce::AudioBuffer<float> b (2, n);
    for (int c = 0; c < 2; ++c)
    {
        auto* o = b.getWritePointer (c);
        std::vector<float> sp ((size_t) n, 0.f), nz ((size_t) n, 0.f);
        const double msList[2][2] = { { 33.9, 45.3 }, { 36.7, 43.1 } };
        for (double ms : msList[c])
        {
            const int L = 2600;
            std::vector<float> e ((size_t) L, 0.f), x ((size_t) L, 0.f);
            e[0] = 1;
            const int D = (int) (ms * sr / 1000);
            const double g = std::pow (10.0, -3 * ms / 1000 / T);
            double a = 1;
            for (int r = 1; (long) r * D < n && r < 40; ++r)
            {
                a *= g;
                if (r < 9)
                    for (int s = 0; s < 14; ++s)
                    {
                        for (int i = 0; i < L; ++i) x[(size_t) i] = .62f * e[(size_t) i] + (i > 2 ? e[(size_t) i - 3] - .62f * x[(size_t) i - 3] : 0.f);
                        std::swap (e, x);
                    }
                for (int i = 0; i < L && r * D + i < n; ++i) sp[(size_t) (r * D + i)] += e[(size_t) i] * (float) a * ((r & 1) ? 1.f : -1.f);
            }
        }
        double l1 = 0, l2 = 0, e1 = 0, e2 = 0;
        for (int i = 0; i < n; ++i) { l1 += .42 * (sp[(size_t) i] - l1); l2 += .42 * (l1 - l2); e1 += l2 * l2; }
        l1 = 0;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / n;
            l1 += (.6 - .45 * t) * ((R.nextFloat() * 2 - 1) * std::exp (-6.9 * t) * std::min (1.0, i / (.012 * sr)) - l1);
            nz[(size_t) i] = (float) l1; e2 += l1 * l1;
        }
        const double gs = std::sqrt (k / (e1 + 1e-9)), gn = std::sqrt ((1.08 - k) / (e2 + 1e-9));
        l1 = l2 = 0;
        for (int i = 0; i < n; ++i) { l1 += .42 * (sp[(size_t) i] - l1); l2 += .42 * (l1 - l2); o[i] = (float) (l2 * gs + nz[(size_t) i] * gn); }
    }
    // Same loudness scaling a browser convolver applies, so the mix matches the prototype.
    double power = 0;
    for (int c = 0; c < 2; ++c) { auto* o = b.getReadPointer (c); for (int i = 0; i < n; ++i) power += (double) o[i] * o[i]; }
    power = std::sqrt (power / (2.0 * n));
    if (! std::isfinite (power) || power < .000125) power = .000125;
    const float scale = (float) (1.0 / power * .00125 * 44100.0 / sr * .5);
    b.applyGain (scale);
    return b;
}
} // namespace cm
