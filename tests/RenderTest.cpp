// Renders Chord Monster offline with a few chords and styles, writes WAV files and
// fails if the output is silent, clipped or contains NaN.
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"

namespace
{
struct Stats { float peak = 0; double rms = 0; int bad = 0; };

Stats render (ChordMonsterProcessor& p, const juce::String& name, std::function<void (int block, juce::MidiBuffer&)> play, int blocks, const juce::File& dir)
{
    const int bs = 512;
    juce::AudioBuffer<float> all (2, bs * blocks), buf (2, bs);
    Stats s;
    double sum = 0;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        play (b, midi);
        buf.clear();
        p.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
        {
            all.copyFrom (c, b * bs, buf, c, 0, bs);
            for (int i = 0; i < bs; ++i)
            {
                const float x = buf.getSample (c, i);
                if (! std::isfinite (x)) ++s.bad;
                s.peak = std::max (s.peak, std::abs (x));
                sum += (double) x * x;
            }
        }
    }
    s.rms = std::sqrt (sum / (2.0 * bs * blocks));
    juce::WavAudioFormat wav;
    auto file = dir.getChildFile (name + ".wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream());
    if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16)))
        w->writeFromAudioSampleBuffer (all, 0, all.getNumSamples());
    std::printf ("%-14s peak %.3f  rms %.4f  bad %d  voices %d\n", name.toRawUTF8(), s.peak, s.rms, s.bad, p.activeVoices());
    return s;
}

void set (ChordMonsterProcessor& p, const char* id, float v)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

juce::var styleVar (const char* json) { return juce::JSON::parse (juce::String (json)); }
}

int compareMain (const juce::File&);
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto dir = juce::File (argc > 1 ? argv[1] : ".");
    dir.createDirectory();
    if (argc > 2) return compareMain (dir);
    int failures = 0;
    auto check = [&] (const Stats& s, float minRms)
    {
        if (s.bad > 0 || s.peak > 1.0f || s.rms < minRms) { ++failures; std::printf ("   ^ FAILED\n"); }
    };

    auto make = [] { auto p = std::make_unique<ChordMonsterProcessor>(); p->prepareToPlay (48000, 512); return p; };

    {   // C major chord, then the wheel up to Warm, then F
        auto p = make();
        auto s = render (*p, "chord_roll", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
            if (b == 90) set (*p, "wheel", .4f);
            if (b == 180) { m.addEvent (juce::MidiMessage::noteOff (1, 48), 0); m.addEvent (juce::MidiMessage::noteOn (1, 53, (juce::uint8) 90), 10); }
            if (b == 280) m.addEvent (juce::MidiMessage::noteOff (1, 53), 0);
        }, 400, dir);
        check (s, .01f);
    }
    {   // color key added to a held chord
        auto p = make();
        auto s = render (*p, "color_key", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
            if (b == 60) m.addEvent (juce::MidiMessage::noteOn (1, 49, (juce::uint8) 100), 0);
            if (b == 200) { m.addEvent (juce::MidiMessage::noteOff (1, 49), 0); m.addEvent (juce::MidiMessage::noteOff (1, 48), 0); }
        }, 300, dir);
        check (s, .01f);
    }
    {   // pattern style with fuzz, tremolo and glitches
        auto p = make();
        p->applyUIStyle (styleVar (R"({"type":"pat","len":16,"gate":0.5,"dir":"Random","rows":{"a":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1],"b":[1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0]},"vel":[0.9,0.6,0.8,0.6,0.9,0.6,0.8,0.6,0.9,0.6,0.8,0.6,0.9,0.6,0.8,0.6],"prob":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1],"rat":[1,1,2,1,1,1,3,1,1,1,1,1,4,1,1,1],"oct":45,"drop":25,"rnd":25,"scat":10,"stut":30,"tape":60,"swing":0,"behind":0,"rubato":0,"ghost":0,"grace":0})"));
        set (*p, "rate", 3); set (*p, "fuzz", 1); set (*p, "trem", 1); set (*p, "tsync", 1);
        auto s = render (*p, "glitch_arp", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            if (b == 350) m.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
        }, 450, dir);
        check (s, .01f);
    }
    {   // human gospel pattern with swing and ghosts
        auto p = make();
        p->applyUIStyle (styleVar (R"({"type":"pat","len":16,"gate":0.9,"dir":"Up","rows":{"b":[1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0],"c":[1,0,0,1,0,0,1,0,0,0,0,0,1,0,0,1],"t":[0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,0]},"vel":[1,0.8,0.8,0.7,0.8,0.5,0.8,0.8,0.9,0.8,0.8,0.5,0.8,0.8,0.8,0.9],"prob":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1],"rat":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1],"swing":55,"behind":25,"ghost":45,"grace":35,"rubato":10,"rnd":0,"oct":0,"drop":0,"stut":0,"scat":0,"tape":0})"));
        auto s = render (*p, "gospel", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 90), 0);
            if (b == 300) m.addEvent (juce::MidiMessage::noteOff (1, 50), 0);
        }, 400, dir);
        check (s, .01f);
    }
    {   // notes mode, mono with glide
        auto p = make();
        set (*p, "chord", 0); set (*p, "mono", 1); set (*p, "glide", 40);
        auto s = render (*p, "mono_glide", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            if (b == 40) m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
            if (b == 80) m.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
            if (b == 120) m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        }, 200, dir);
        check (s, .005f);
        if (p->activeVoices() > 1) { ++failures; std::printf ("   ^ mono left %d voices\n", p->activeVoices()); }
    }
    {   // poly limit of 3
        auto p = make();
        set (*p, "chord", 0); set (*p, "voices", 3);
        int maxV = 0;
        auto s = render (*p, "poly3", [&] (int b, juce::MidiBuffer& m)
        {
            if (b == 0) for (int n : { 48, 52, 55, 59, 62, 65 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 90), 0);
            if (b == 100) for (int n : { 48, 52, 55, 59, 62, 65 }) m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            if (b > 2 && b < 100) maxV = std::max (maxV, p->activeVoices());
        }, 160, dir);
        check (s, .005f);
        std::printf ("   max voices while held: %d\n", maxV);
        if (maxV != 3) ++failures;
    }
    {   // save and restore state
        auto p = make();
        set (*p, "cut", 77); set (*p, "scale", 3);
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        auto q = make();
        q->setStateInformation (mb.getData(), (int) mb.getSize());
        const auto cut = q->apvts.getRawParameterValue ("cut")->load(), sc = q->apvts.getRawParameterValue ("scale")->load();
        std::printf ("state restore: cut %.1f scale %.0f\n", cut, sc);
        if (std::abs (cut - 77) > .5f || sc != 3) ++failures;
    }
    std::printf (failures ? "FAILED: %d\n" : "All render tests passed\n", failures);
    return failures ? 1 : 0;
}
// Plain C chord, block style, for comparison with the browser prototype.
int compareMain (const juce::File& dir)
{
    auto p = std::make_unique<ChordMonsterProcessor>();
    p->prepareToPlay (48000, 512);
    p->applyUIStyle (juce::JSON::parse (juce::String (R"({"type":"hold","mode":"block"})")));
    render (*p, "compare_block", [&] (int b, juce::MidiBuffer& m)
    {
        if (b == 1) m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 102), 0);
    }, 260, dir);
    return 0;
}
