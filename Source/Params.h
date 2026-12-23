#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace cm
{
// Every automatable control. Ids match the keys the panel uses, so values pass straight through.
enum class PK { Float, Int, Bool, Str };

struct PDef
{
    const char* id;
    const char* name;
    PK kind;
    float lo, hi, def;
    std::vector<const char*> values;   // how the panel stores a Str choice
    std::vector<const char*> labels;   // what Logic shows for it
};

inline const std::vector<PDef>& paramDefs()
{
    static const std::vector<PDef> d {
        { "chord",  "Keys play chords", PK::Bool, 0, 1, 1, {}, {} },
        { "mono",   "Mono",             PK::Bool, 0, 1, 0, {}, {} },
        { "voices", "Voices",           PK::Int,  1, 12, 8, {}, {} },
        { "key",    "Key",              PK::Int,  0, 11, 0, {}, {} },
        { "scale",  "Scale",            PK::Str,  0, 4, 0, { "major", "minor", "minorV", "dorian", "mixo" },
                                                           { "Major", "Minor", "Harmonic minor", "Dorian", "Mixolydian" } },
        { "voice",  "Bass and upper",   PK::Int,  0, 5, 0, {}, {} },
        { "winp",   "Wheel input",      PK::Str,  0, 2, 0, { "pitch", "mod", "off" }, { "Pitch wheel", "Mod wheel", "Off" } },
        { "wheel",  "Chord wheel",      PK::Float, -1, 1, 0, {}, {} },
        { "hold",   "Hold",             PK::Bool, 0, 1, 0, {}, {} },
        { "lead",   "Smooth voices",    PK::Bool, 0, 1, 1, {}, {} },
        { "latch",  "Latch",            PK::Bool, 0, 1, 0, {}, {} },
        { "rate",   "Step",             PK::Str,  0, 3, 1, { "1/4", "1/8", "1/8 triplet", "1/16" }, { "1/4", "1/8", "1/8 triplet", "1/16" } },
        { "loose",  "Feel",             PK::Float, 0, 100, 35, {}, {} },
        { "spread", "Stroke",           PK::Float, 0, 100, 45, {}, {} },
        { "saw",    "Saw",              PK::Float, 0, 100, 70, {}, {} },
        { "pulse",  "Pulse",            PK::Float, 0, 100, 35, {}, {} },
        { "width",  "Pulse width",      PK::Float, 50, 100, 50, {}, {} },
        { "pwm",    "PWM",              PK::Float, 0, 100, 35, {}, {} },
        { "sub",    "Sub",              PK::Float, 0, 100, 35, {}, {} },
        { "noise",  "Noise",            PK::Float, 0, 100, 0, {}, {} },
        { "hpf",    "High-pass",        PK::Float, 0, 100, 8, {}, {} },
        { "cut",    "Cutoff",           PK::Float, 0, 100, 52, {}, {} },
        { "res",    "Resonance",        PK::Float, 0, 100, 12, {}, {} },
        { "env",    "Envelope to filter", PK::Float, 0, 100, 30, {}, {} },
        { "lfilt",  "LFO to filter",    PK::Float, 0, 100, 0, {}, {} },
        { "sha",    "S/H to filter",    PK::Float, 0, 100, 0, {}, {} },
        { "A",      "Attack",           PK::Float, 0, 100, 12, {}, {} },
        { "D",      "Decay",            PK::Float, 0, 100, 55, {}, {} },
        { "Su",     "Sustain",          PK::Float, 0, 100, 70, {}, {} },
        { "Re",     "Release",          PK::Float, 0, 100, 48, {}, {} },
        { "lrate",  "LFO rate",         PK::Float, 0, 100, 28, {}, {} },
        { "lpitch", "LFO to pitch",     PK::Float, 0, 100, 0, {}, {} },
        { "shr",    "S/H rate",         PK::Int,  0, 5, 3, {}, {} },
        { "det",    "Detune",           PK::Float, 0, 100, 35, {}, {} },
        { "fat",    "Fat",              PK::Float, 0, 100, 0, {}, {} },
        { "glide",  "Glide",            PK::Float, 0, 100, 0, {}, {} },
        { "chorus", "Chorus",           PK::Int,  0, 3, 1, {}, {} },
        { "vol",    "Volume",           PK::Float, 0, 100, 70, {}, {} },
        { "fuzz",   "Fuzz on",          PK::Bool, 0, 1, 0, {}, {} },
        { "drive",  "Fuzz drive",       PK::Float, 0, 100, 50, {}, {} },
        { "blend",  "Fuzz blend",       PK::Float, 0, 100, 45, {}, {} },
        { "tone",   "Fuzz tone",        PK::Float, 0, 100, 50, {}, {} },
        { "flev",   "Fuzz level",       PK::Float, 0, 100, 55, {}, {} },
        { "trem",   "Tremolo on",       PK::Bool, 0, 1, 0, {}, {} },
        { "tsync",  "Tremolo sync",     PK::Bool, 0, 1, 0, {}, {} },
        { "tpan",   "Tremolo pan",      PK::Bool, 0, 1, 0, {}, {} },
        { "tshape", "Tremolo shape",    PK::Str,  0, 2, 0, { "Smooth", "Ramp", "Chop" }, { "Smooth", "Ramp", "Chop" } },
        { "trate",  "Tremolo rate",     PK::Float, 0, 100, 42, {}, {} },
        { "tdep",   "Tremolo depth",    PK::Float, 0, 100, 60, {}, {} },
        { "rev",    "Reverb on",        PK::Bool, 0, 1, 1, {}, {} },
        { "rmix",   "Reverb mix",       PK::Float, 0, 100, 28, {}, {} },
        { "rdec",   "Reverb length",    PK::Float, 0, 100, 40, {}, {} },
        { "rspr",   "Spring character", PK::Float, 0, 100, 55, {}, {} },
    };
    return d;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& p : paramDefs())
    {
        const juce::ParameterID pid { p.id, 1 };
        switch (p.kind)
        {
            case PK::Float: layout.add (std::make_unique<juce::AudioParameterFloat> (pid, p.name, juce::NormalisableRange<float> (p.lo, p.hi), p.def)); break;
            case PK::Int:   layout.add (std::make_unique<juce::AudioParameterInt> (pid, p.name, (int) p.lo, (int) p.hi, (int) p.def)); break;
            case PK::Bool:  layout.add (std::make_unique<juce::AudioParameterBool> (pid, p.name, p.def > 0.5f)); break;
            case PK::Str:
            {
                juce::StringArray labels;
                for (auto* l : p.labels) labels.add (juce::String::fromUTF8 (l));
                layout.add (std::make_unique<juce::AudioParameterChoice> (pid, p.name, labels, (int) p.def));
                break;
            }
        }
    }
    return layout;
}

// Raw parameter values, looked up once.
struct P
{
    std::atomic<float> *chord, *mono, *voices, *key, *scale, *voice, *winp, *wheel, *hold, *lead, *latch, *rate,
                       *loose, *spread, *saw, *pulse, *width, *pwm, *sub, *noise, *hpf, *cut, *res, *env, *lfilt, *sha,
                       *A, *D, *Su, *Re, *lrate, *lpitch, *shr, *det, *fat, *glide, *chorus, *vol,
                       *fuzz, *drive, *blend, *tone, *flev, *trem, *tsync, *tpan, *tshape, *trate, *tdep, *rev, *rmix, *rdec, *rspr;

    void bind (juce::AudioProcessorValueTreeState& s)
    {
        auto g = [&s] (const char* id) { auto* p = s.getRawParameterValue (id); jassert (p != nullptr); return p; };
        chord = g ("chord"); mono = g ("mono"); voices = g ("voices"); key = g ("key"); scale = g ("scale"); voice = g ("voice");
        winp = g ("winp"); wheel = g ("wheel"); hold = g ("hold"); lead = g ("lead"); latch = g ("latch"); rate = g ("rate");
        loose = g ("loose"); spread = g ("spread"); saw = g ("saw"); pulse = g ("pulse"); width = g ("width"); pwm = g ("pwm");
        sub = g ("sub"); noise = g ("noise"); hpf = g ("hpf"); cut = g ("cut"); res = g ("res"); env = g ("env"); lfilt = g ("lfilt");
        sha = g ("sha"); A = g ("A"); D = g ("D"); Su = g ("Su"); Re = g ("Re"); lrate = g ("lrate"); lpitch = g ("lpitch");
        shr = g ("shr"); det = g ("det"); fat = g ("fat"); glide = g ("glide"); chorus = g ("chorus"); vol = g ("vol");
        fuzz = g ("fuzz"); drive = g ("drive"); blend = g ("blend"); tone = g ("tone"); flev = g ("flev"); trem = g ("trem");
        tsync = g ("tsync"); tpan = g ("tpan"); tshape = g ("tshape"); trate = g ("trate"); tdep = g ("tdep"); rev = g ("rev");
        rmix = g ("rmix"); rdec = g ("rdec"); rspr = g ("rspr");
    }
};
} // namespace cm
