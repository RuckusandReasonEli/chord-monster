#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

// The Juno-style voice: saw, pulse with PWM, sub, noise and a detuned second saw,
// through a 24 dB low-pass, shaped by one envelope.
namespace cm
{
inline float blep (float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}
inline float wrap1 (float x) { return x - std::floor (x); }
inline float sawB (float ph, float dt) { return 2.f * ph - 1.f - blep (ph, dt); }
inline float sqrB (float ph, float dt) { return (ph < .5f ? 1.f : -1.f) + blep (ph, dt) - blep (wrap1 (ph + .5f), dt); }

struct SVF
{
    float ic1 = 0, ic2 = 0;
    inline float lp (float x, float g, float k)
    {
        const float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        return v2;
    }
};

// Values read from the panel once per block.
struct VoiceKnobs
{
    float saw = .56f, pulse = .28f, width = .5f, pwm = .35f, sub = .245f, noise = 0, fat = 0, fatCents = 17,
          cutBase = 800, q1k = 1.f / .543f, q2k = 1.f, envCents = 1800, lfiltCents = 0, shCents = 0, lpitchCents = 0;
};

// Values that change every sample and are shared by all voices.
struct Mods { float lfo = 0, sh = 0, bendCents = 0; };

struct Voice
{
    bool active = false, released = false, dead = false;
    juce::uint32 id = 0;
    int note = 60;
    float vel = .7f, freq = 440, detCents = 0;
    double age = 0, relAt = 0;              // seconds
    float A = .01f, D = 1, Sv = .7f, relTau = .1f;
    float env = 0, relStart = 0;
    float glideK = 1, glideT = 0;
    float ph = 0, phF = 0, phS = 0;
    SVF f1, f2;
    float gCut = .1f;
    int ctr = 0;
    juce::Random rnd;

    void start (juce::uint32 newId, int m, float v, float a, float d, float sus, float glideFromRatio, float glideTime)
    {
        active = true; released = false; dead = false; id = newId; note = m; vel = v;
        freq = 440.f * std::pow (2.f, (m - 69) / 12.f);
        detCents = (rnd.nextFloat() - .5f) * 4.f;
        age = 0; A = a; D = d; Sv = sus; env = 0;
        glideK = glideFromRatio; glideT = glideTime;
        ph = rnd.nextFloat(); phF = rnd.nextFloat(); phS = rnd.nextFloat();
        f1 = {}; f2 = {}; ctr = 0;
    }

    void release (float tau)
    {
        if (released || ! active) return;
        released = true; relAt = age; relStart = env; relTau = tau;
    }

    void kill() { dead = true; released = true; relAt = age; relStart = env; relTau = .004f; }

    // Adds this voice into out[0..n).
    void render (float* out, int n, double sr, const VoiceKnobs& k, const Mods* mods)
    {
        const double dt = 1.0 / sr;
        const float keyTrack = std::pow (2.f, (note - 60) / 12.f * .45f);
        const float base = std::min (18000.f, k.cutBase * keyTrack);
        const float ampVel = .25f + .75f * vel * vel, envAmt = k.envCents * (.6f + .5f * vel);
        const float cd = std::exp (-1.f / (std::max (D / 3.f, 1e-4f) * (float) sr));
        const float w0 = .5f + (k.width * 100.f - 50.f) / 50.f * .45f, pwDepth = k.pwm * std::min (.42f, .97f - w0);
        const float nyq = (float) sr * .45f;
        for (int i = 0; i < n; ++i)
        {
            const auto& m = mods[i];
            // envelope
            if (released)
            {
                env = relStart * std::exp (-(float) (age - relAt) / relTau);
                if (age - relAt > relTau * 7.f + .02f) { active = false; return; }
            }
            else if (age < A) env = (float) (age / A);
            else env = Sv + (env - Sv) * cd;
            if (! released && age >= A && env > 1.f) env = 1.f;

            // pitch
            float ratio = 1.f;
            if (glideK != 1.f && age < glideT) ratio = std::pow (glideK, 1.f - (float) (age / glideT));
            const float cents = m.bendCents + m.lfo * k.lpitchCents;
            const float f = freq * ratio * std::exp2 ((cents + detCents) / 1200.f);
            const float fFat = freq * ratio * std::exp2 ((cents + k.fatCents) / 1200.f);
            const float d = std::min (f * (float) dt, .45f), dF = std::min (fFat * (float) dt, .45f), dS = d * .5f;

            const float s1 = sawB (ph, d);
            const float w = juce::jlimit (.03f, .97f, w0 + m.lfo * pwDepth);
            const float ph2 = wrap1 (ph - w);
            const float pulse = s1 - sawB (ph2, d);
            float x = s1 * k.saw + pulse * k.pulse + sqrB (phS, dS) * k.sub + sawB (phF, dF) * k.fat;
            if (k.noise > 0) x += (rnd.nextFloat() * 2.f - 1.f) * k.noise;
            ph = wrap1 (ph + d); phF = wrap1 (phF + dF); phS = wrap1 (phS + dS);

            // filter, coefficients refreshed every 8 samples
            if ((ctr++ & 7) == 0)
            {
                const float fc = juce::jlimit (20.f, nyq, base * std::exp2 ((env * envAmt + m.lfo * k.lfiltCents + m.sh * k.shCents) / 1200.f));
                gCut = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
            }
            x = f2.lp (f1.lp (x, gCut, k.q1k), gCut, k.q2k);
            out[i] += x * env * ampVel * .2f;
            age += dt;
        }
    }
};

struct Synth
{
    static constexpr int poolSize = 48;
    std::array<Voice, poolSize> voices;

    Voice* find (juce::uint32 id)
    {
        for (auto& v : voices) if (v.active && v.id == id) return &v;
        return nullptr;
    }

    // Steals the oldest released voice first, as the panel does.
    void enforceCap (int cap)
    {
        for (;;)
        {
            int count = 0;
            Voice* victim = nullptr;
            Voice* oldest = nullptr;
            for (auto& v : voices)
            {
                if (! v.active || v.dead) continue;
                ++count;
                if (v.released && (victim == nullptr || v.age > victim->age)) victim = &v;
                if (oldest == nullptr || v.age > oldest->age) oldest = &v;
            }
            if (count < cap) return;
            (victim != nullptr ? victim : oldest)->kill();
        }
    }

    Voice* allocate()
    {
        for (auto& v : voices) if (! v.active) return &v;
        Voice* q = &voices[0];
        for (auto& v : voices) if (v.age > q->age) q = &v;
        return q;
    }

    void render (float* out, int n, double sr, const VoiceKnobs& k, const Mods* mods)
    {
        for (auto& v : voices) if (v.active) v.render (out, n, sr, k, mods);
    }

    void releaseAll (float tau) { for (auto& v : voices) if (v.active) v.release (tau); }
    void reset() { for (auto& v : voices) v.active = false; }
};
} // namespace cm
