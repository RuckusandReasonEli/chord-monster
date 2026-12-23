#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "Music.h"
#include "Styles.h"
#include "Synth.h"
#include "Effects.h"

// What the panel shows: the chord being played, the wheel and the step playhead.
struct Display
{
    int k = -1, z = 0, lk = -1, step = -1, nb = 0, nu = 0, nn = 0, ncol = 0, nd = 0;
    int bass[2] {}, upper[8] {}, notes[32] {}, col[16] {}, down[32] {};
    float w = 0, bpm = 120;
    bool raw = false, po = false, host = false;
};

class ChordMonsterProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ChordMonsterProcessor();
    ~ChordMonsterProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Chord Monster"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Called from the panel, on the message thread.
    void applyUISet (const juce::var& obj);
    void applyUIGesture (const juce::var& obj);
    void applyUIStyle (const juce::var& obj);
    void applyUIBlob (const juce::var& obj);
    juce::var initialState();
    juce::var changedParamsForUI();   // values changed by Logic since the panel last heard
    Display readDisplay();

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboard;
    float uiScale = .75f;

    // Test hooks
    void regenerateIR();
    int activeVoices() const;

private:
    void timerCallback() override;

    // engine
    cm::P p;
    double sr = 44100;
    juce::int64 now = 0;
    double tnow() const { return (double) now / sr; }
    juce::Random rng;
    float R() { return rng.nextFloat(); }

    cm::Synth synth;
    cm::VoiceKnobs knobs;
    std::vector<cm::Mods> mods;
    std::vector<float> mono, bufL, bufR, wetL, wetR;
    cm::Biquad hpf;
    float hpfFreq = -1;
    cm::Fuzz fuzz;
    cm::Chorus chorus;
    cm::Tremolo trem;
    juce::dsp::Convolution conv;
    cm::Biquad revHP[2];
    cm::Smooth sWet, sDry, sVol, sBend;
    juce::dsp::Compressor<float> comp;
    juce::dsp::Limiter<float> lim;
    double lfoPh = 0, shNext = 0;
    float shVal = 0;
    double diveStart = -1, diveEnd = -1;
    float diveDepth = 0;

    // scheduled notes
    struct Ev { double t; juce::uint32 id; int note; float vel, glK, glT; bool on; };
    std::array<Ev, 4096> evs;
    int nev = 0;
    juce::uint32 nextId = 1;
    void schedOn (double t, juce::uint32 id, int m, float v);
    void schedOff (double t, juce::uint32 id);
    juce::uint32 hit (int m, float v, double t, double d);
    void runEvents (double until);

    // chord brain
    int down[32] {}, nDown = 0;
    bool colors[128] {};
    int lastKey = -1;
    float vel = .7f;
    struct Cur
    {
        bool valid = false, raw = false;
        int k = -1, z = 0;
        cm::music::Chord c;
        cm::music::Voicing v;
        int notes[32] {}, n = 0, col[16] {}, ncol = 0;
    } cur;
    int lastUp[8] {}, nLastUp = 0;
    struct Held { int note; juce::uint32 id; double t; };
    std::array<Held, 32> held;
    int nHeld = 0;
    int gl[32] {}, ngl = 0, lastM = -1;
    int zone = 0;
    float wheelNow = 0, lastWheelParam = 0;
    bool pedal = false, holdPrev = false;
    int prevKey = -1, prevScale = -1, prevVoice = -1, prevChord = -1, prevMono = -1;

    bool holdEff() const { return *p.hold > .5f || pedal; }
    bool chordMode() const { return *p.chord > .5f; }
    int keyI() const { return (int) *p.key; }
    int scaleI() const { return (int) *p.scale; }
    bool isColorKey (int m) const { return chordMode() && cm::music::isColor (m, keyI(), scaleI()); }

    void press (int m, float v);
    void lift (int m);
    void refresh (int why);   // 0 key, 1 wheel, 2 color, 3 set
    void sound (const int* ns, int n, bool again);
    void silence();
    void releaseHeld (int idx);
    void setWheel (float v);

    // patterns
    cm::Style style;
    cm::Style pendingStyle;
    bool styleDirty = false;
    juce::SpinLock styleLock;
    struct Pat { bool on = false; juce::int64 n = 0; double t = 0; int ac = 0, bc = 0, w = 0; } pat;
    float drift = 0;
    int lastEvM[64] {}, nLastEv = 0;
    float lastEvV[64] {};
    struct PH { double t; int i; };
    std::array<PH, 64> phq;
    int phN = 0;
    double bpm = 120;
    bool hostTempo = false;
    std::atomic<float> testTempo { 84 };

    float hum();
    float hv (float v, float a = 1);
    float span (float v);
    void step (juce::int64 n, double t, double d);
    int arpNote (const int* c, int L);
    void restyle();

    // shared with the panel
    juce::SpinLock dispLock;
    Display disp;
    void writeDisplay();
    juce::var uiS { new juce::DynamicObject() };
    juce::var uiBlob;
    juce::String styleJson;
    std::map<juce::String, juce::var> lastSent;
    juce::var paramToJS (const cm::PDef&) const;

    // reverb impulse
    float irDec = -1, irSpr = -1;
    juce::uint32 irChangedAt = 0;
    bool irPending = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordMonsterProcessor)
};
