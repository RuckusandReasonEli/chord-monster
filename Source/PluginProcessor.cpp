#include "PluginProcessor.h"
#if ! CM_HEADLESS
 #include "PluginEditor.h"
#endif

using namespace cm;

namespace
{
constexpr double RATES[] = { 1.0, .5, 1.0 / 3.0, .25 };
constexpr double SHR[] = { 4, 2, 1, .5, .25, .125 };
constexpr int chunk = 32;
inline float tA (float a) { return .002f + std::pow (a / 100.f, 2.4f) * 4.f; }
inline float tD (float d) { return .03f + std::pow (d / 100.f, 2.2f) * 5.f; }
inline float tR (float r) { return .03f + std::pow (r / 100.f, 2.2f) * 6.f; }
inline float cutHz (float v) { return 40.f * std::exp2 (v / 100.f * 8.6f); }
}

ChordMonsterProcessor::ChordMonsterProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ChordMonster", makeLayout())
{
    p.bind (apvts);
    lastWheelParam = *p.wheel;
    // The panel starts on the Roll style, matching its default preset.
    juce::var roll (new juce::DynamicObject());
    roll.getDynamicObject()->setProperty ("type", "hold");
    roll.getDynamicObject()->setProperty ("mode", "roll");
    style = Style::fromVar (roll);
    styleJson = juce::JSON::toString (roll, true);
    startTimer (100);
}

ChordMonsterProcessor::~ChordMonsterProcessor() { stopTimer(); }

bool ChordMonsterProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void ChordMonsterProcessor::prepareToPlay (double sampleRate, int block)
{
    sr = sampleRate;
    const int maxBlock = std::max (block, 64);
    mods.assign ((size_t) maxBlock + chunk, {});
    for (auto* v : { &mono, &bufL, &bufR, &wetL, &wetR }) v->assign ((size_t) maxBlock + chunk, 0.f);
    fuzz.prepare (sr, maxBlock);
    chorus.prepare (sr);
    trem.prepare (sr);
    for (auto& b : revHP) { b.set (true, sr, 160); b.reset(); }
    for (auto* s : { &sWet, &sDry, &sVol, &sBend }) s->prepare (sr);
    sBend.prepare (sr, .01f);
    sDry.v = 1;
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 2 };
    conv.prepare (spec);
    comp.prepare (spec);
    comp.setThreshold (-9); comp.setRatio (14); comp.setAttack (2); comp.setRelease (160);
    lim.prepare (spec);
    lim.setThreshold (-.5f); lim.setRelease (60);
    synth.reset();
    hpfFreq = -1;
    regenerateIR();
}

void ChordMonsterProcessor::regenerateIR()
{
    irDec = *p.rdec;
    irSpr = *p.rspr;
    juce::Random r (1234);
    conv.loadImpulseResponse (makeSpringIR (sr, irDec, irSpr, r), sr, juce::dsp::Convolution::Stereo::yes,
                              juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
}

void ChordMonsterProcessor::timerCallback()
{
    // Rebuild the reverb shortly after its knobs stop moving.
    if (*p.rdec != irDec || *p.rspr != irSpr)
    {
        if (! irPending) { irPending = true; irChangedAt = juce::Time::getMillisecondCounter(); }
        else if (juce::Time::getMillisecondCounter() - irChangedAt > 220) { irPending = false; regenerateIR(); }
    }
    else irPending = false;
}

int ChordMonsterProcessor::activeVoices() const
{
    int n = 0;
    for (auto& v : synth.voices) n += v.active && ! v.dead ? 1 : 0;
    return n;
}

//==============================================================================
// Scheduling

void ChordMonsterProcessor::schedOn (double t, juce::uint32 id, int m, float v)
{
    if (nev >= (int) evs.size()) return;
    // Glide starts from the nearest note of the last chord, or the last pattern note.
    const float gt = std::pow (*p.glide / 100.f, 2.f) * 1.5f;
    int src = -1;
    if (style.pat) src = lastM;
    else if (ngl > 0) { src = gl[0]; for (int j = 1; j < ngl; ++j) if (std::abs (gl[j] - m) < std::abs (src - m)) src = gl[j]; }
    const float k = gt > .004f && src >= 0 ? std::exp2 ((src - m) / 12.f) : 1.f;
    lastM = m;
    evs[(size_t) nev++] = { std::max (t, tnow()), id, m, v, k, gt, true };
}

void ChordMonsterProcessor::schedOff (double t, juce::uint32 id)
{
    if (nev >= (int) evs.size()) return;
    evs[(size_t) nev++] = { t, id, 0, 0, 1, 0, false };
}

juce::uint32 ChordMonsterProcessor::hit (int m, float v, double t, double d)
{
    const auto id = nextId++;
    schedOn (t, id, m, v);
    schedOff (std::max (t + d, t + .03), id);
    return id;
}

void ChordMonsterProcessor::runEvents (double until)
{
    const int cap = chordMode() ? 16 : (*p.mono > .5f ? 1 : (int) *p.voices);
    // Note-ons first so a note and its release in the same chunk still sound.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < nev;)
        {
            auto& e = evs[(size_t) i];
            if (e.t < until && e.on == (pass == 0))
            {
                if (e.on)
                {
                    synth.enforceCap (cap);
                    synth.allocate()->start (e.id, e.note, e.vel, tA (*p.A), tD (*p.D), *p.Su / 100.f, e.glK, e.glT);
                }
                else if (auto* v = synth.find (e.id)) v->release (tR (*p.Re) / 3.f);
                evs[(size_t) i] = evs[(size_t) --nev];
            }
            else ++i;
        }
}

//==============================================================================
// Chord brain, ported from the panel

void ChordMonsterProcessor::releaseHeld (int idx)
{
    const auto& h = held[(size_t) idx];
    schedOff (std::max (tnow(), h.t + .03), h.id);
}

void ChordMonsterProcessor::silence()
{
    for (int i = 0; i < nHeld; ++i) releaseHeld (i);
    nHeld = 0;
    pat.on = false;
    cur.valid = false;
}

float ChordMonsterProcessor::hum()
{
    const float l = *p.loose / 100.f;
    drift = drift * .82f + (R() - .5f) * .022f * l;
    return drift + (R() - .5f) * .012f * l;
}

float ChordMonsterProcessor::hv (float v, float a)
{
    return juce::jlimit (.08f, 1.f, v * a * (1.f + (R() - .5f) * .5f * *p.loose / 100.f));
}

float ChordMonsterProcessor::span (float v)
{
    return *p.spread / 100.f * .16f * (1.35f - .75f * v) * (1.f + (R() - .5f) * .5f * *p.loose / 100.f);
}

void ChordMonsterProcessor::sound (const int* ns, int n, bool again)
{
    const double t0 = tnow() + .004;
    if (style.pat)
    {
        for (int i = 0; i < nHeld; ++i) releaseHeld (i);
        nHeld = 0;
        if (! pat.on) { pat.on = true; pat.n = 0; pat.ac = 0; pat.bc = 0; pat.t = t0 + .02; }
        return;
    }
    auto inNs = [&] (int m) { for (int j = 0; j < n; ++j) if (ns[j] == m) return true; return false; };
    for (int i = 0; i < nHeld;)
    {
        if (again || ! inNs (held[(size_t) i].note)) { releaseHeld (i); held[(size_t) i] = held[(size_t) --nHeld]; }
        else ++i;
    }
    int add[32], na = 0;
    for (int j = 0; j < n; ++j)
    {
        bool has = false;
        for (int i = 0; i < nHeld; ++i) has |= held[(size_t) i].note == ns[j];
        if (! has && na < 32) add[na++] = ns[j];
    }
    const int mode = style.mode;
    for (int i = 0; i < na; ++i)
    {
        double o;
        if (mode == 1 || mode == 2)
        {
            const double T = mode == 1 ? *p.spread / 100.0 * .3 : span (vel);
            o = na < 2 ? 0 : T * std::pow ((double) i / (na - 1), .85) + std::max (0.0, (double) hum() * .3);
        }
        else o = std::max (0.0, (R() - .3) * .022 * *p.loose / 100.0);
        const auto id = nextId++;
        const double t = t0 + o;
        schedOn (t, id, add[i], hv (vel, i == 0 && mode != 0 ? 1.05f : 1.f));
        if (nHeld < (int) held.size()) held[(size_t) nHeld++] = { add[i], id, t };
    }
}

void ChordMonsterProcessor::refresh (int why)
{
    using namespace cm::music;
    if (cur.valid) { ngl = cur.n; std::copy (cur.notes, cur.notes + cur.n, gl); }
    const int k = nDown > 0 ? down[nDown - 1] : (holdEff() ? lastKey : -1);
    if (! chordMode())
    {
        if (k < 0 || (nDown == 0 && ! holdEff())) { silence(); return; }
        int ns[32], n = 0;
        if (nDown > 0)
        {
            const int limit = *p.mono > .5f ? 1 : (int) *p.voices;
            for (int i = nDown - 1; i >= 0 && n < limit; --i)
            {
                bool dup = false;
                for (int j = 0; j < n; ++j) dup |= ns[j] == down[i];
                if (! dup) ns[n++] = down[i];
            }
            std::sort (ns, ns + n);
        }
        else if (cur.valid && cur.raw) { n = cur.n; std::copy (cur.notes, cur.notes + n, ns); }
        else ns[n++] = k;
        cur.valid = true; cur.raw = true; cur.k = k; cur.n = n; cur.ncol = 0;
        std::copy (ns, ns + n, cur.notes);
        sound (ns, n, false);
        return;
    }
    if (k < 0) { silence(); return; }
    const auto c = chordOf (k, zone, keyI(), scaleI());
    Voicing v;
    if (why == 2 && cur.valid && ! cur.raw && cur.k == k && cur.z == zone) v = cur.v;
    else
    {
        const bool lead = *p.lead > .5f;
        const int* prev = nullptr;
        int prevN = 0;
        if (lead)
        {
            if (cur.valid && ! cur.raw) { prev = cur.v.upper.data(); prevN = cur.v.nu; }
            else if (nLastUp > 0) { prev = lastUp; prevN = nLastUp; }
        }
        v = voice (c, (int) *p.voice, lead, prev, prevN);
        nLastUp = v.nu;
        std::copy (v.upper.begin(), v.upper.begin() + v.nu, lastUp);
    }
    int base[16], nb = 0;
    for (int j = 0; j < v.nb; ++j) base[nb++] = v.bass[(size_t) j];
    for (int j = 0; j < v.nu; ++j) base[nb++] = v.upper[(size_t) j];
    int notes[32], n = 0;
    for (int j = 0; j < nb; ++j) notes[n++] = base[j];
    int col[16], ncol = 0;
    for (int m = 0; m < 128; ++m)
        if (colors[m] && ncol < 16)
        {
            col[ncol++] = m;
            const int pnote = colorOf (m, base, nb, v.bass[(size_t) v.nb - 1], keyI(), scaleI());
            bool dup = pnote < 0;
            for (int j = 0; j < n && ! dup; ++j) dup |= notes[j] == pnote;
            if (! dup && n < 32) notes[n++] = pnote;
        }
    std::sort (notes, notes + n);
    const bool same = cur.valid && cur.k == k;
    cur.valid = true; cur.raw = false; cur.k = k; cur.z = zone; cur.c = c; cur.v = v; cur.n = n; cur.ncol = ncol;
    std::copy (notes, notes + n, cur.notes);
    std::copy (col, col + ncol, cur.col);
    sound (notes, n, why == 0 && (same || style.mode == 2));
}

void ChordMonsterProcessor::press (int m, float v)
{
    if (isColorKey (m))
    {
        colors[m] = holdEff() && colors[m] ? false : true;
        refresh (2);
        return;
    }
    for (int i = 0; i < nDown; ++i) if (down[i] == m) return;
    vel = v;
    if (nDown < 32) down[nDown++] = m;
    lastKey = m;
    refresh (0);
}

void ChordMonsterProcessor::lift (int m)
{
    if (colors[m] && isColorKey (m))
    {
        if (! holdEff()) { colors[m] = false; refresh (2); }
        return;
    }
    int at = -1;
    for (int i = 0; i < nDown; ++i) if (down[i] == m) at = i;
    if (at < 0) return;
    const bool top = at == nDown - 1;
    for (int i = at; i < nDown - 1; ++i) down[i] = down[i + 1];
    --nDown;
    if (nDown > 0 && ! top && chordMode()) return;
    if (nDown == 0 && holdEff()) return;
    refresh (nDown > 0 ? 0 : 3);
}

void ChordMonsterProcessor::setWheel (float v)
{
    wheelNow = juce::jlimit (-1.f, 1.f, v);
    const float x = wheelNow * 5;
    const int rx = (int) std::lround (x);
    if (std::abs (x - (float) zone) > .62f || (rx == 0 && std::abs (x) < .3f))
    {
        if (rx != zone)
        {
            zone = rx;
            if (chordMode() && cur.valid) refresh (1);
        }
    }
}

void ChordMonsterProcessor::restyle()
{
    for (int i = 0; i < nHeld; ++i) releaseHeld (i);
    nHeld = 0;
    pat.on = false;
    if (cur.valid && (nDown > 0 || holdEff())) { cur.valid = false; refresh (3); }
}

//==============================================================================
// Pattern styles: rows pick which notes, lanes set loudness, chance and repeats, macros add feel or glitches

int ChordMonsterProcessor::arpNote (const int* c, int L)
{
    const int a = pat.ac++;
    int j;
    switch (style.dir)
    {
        case 0: j = a % L; break;
        case 1: j = L - 1 - a % L; break;
        case 3: pat.w = juce::jlimit (0, L - 1, pat.w + (R() < .5f ? -1 : 1)); j = pat.w; break;
        case 4: j = std::min (L - 1, (int) (R() * L)); break;
        default: { const int per = std::max (1, 2 * L - 2), x = a % per; j = x < L ? x : per - x; }
    }
    return c[j];
}

void ChordMonsterProcessor::step (juce::int64 n, double t, double d)
{
    const auto& st = style;
    const int L = st.len, i = (int) (n % L);
    const int* c = cur.notes;
    const int nc = cur.n;
    if (nc == 0) return;
    int bs[2], nbs;
    if (! cur.raw) { nbs = cur.v.nb; bs[0] = cur.v.bass[0]; bs[1] = cur.v.bass[1]; }
    else { nbs = 1; bs[0] = c[0]; }
    int U[32], nU = 0;
    for (int j = 0; j < nc; ++j)
    {
        bool isBass = false;
        for (int b = 0; b < nbs; ++b) isBass |= bs[b] == c[j];
        if (! isBass) U[nU++] = c[j];
    }
    if (nU == 0) { nU = nc; std::copy (c, c + nc, U); }
    const float l = *p.loose / 100.f;
    const double now0 = tnow() + .003;
    double tt = t + hum() + st.behind / 100.0 * .06 + (i % 2 ? st.swing / 100.0 * d * .5 : 0)
                + st.rubato / 100.0 * (.07 * std::sin ((double) n / L * juce::MathConstants<double>::pi) + (R() - .5) * .03);
    tt = std::max (now0, tt);
    phq[(size_t) (phN++ % (int) phq.size())] = { tt, i };
    if (st.tape > 0 && i == L - 2 && R() < st.tape / 100.f * .6f)
    {
        diveStart = tt; diveEnd = tt + 2 * d; diveDepth = 300.f + R() * 900.f;
    }
    if (R() > st.prob[i] || R() < st.drop / 100.f * .55f) return;
    if (st.stut > 0 && nLastEv > 0 && R() < st.stut / 100.f * .5f)
    {
        const int k = 2 + (int) (R() * 3);
        for (int e = 0; e < nLastEv; ++e)
            for (int r = 0; r < k; ++r) hit (lastEvM[e], lastEvV[e] * (1.f - r * .15f), tt + r * d / k, d / k * .7);
        return;
    }
    struct E { int m; float v; double off, dur; };
    E ev[64];
    int ne = 0;
    const float V = st.vel[i];
    const double g = st.gate * d * (1 + (R() - .5) * .5 * l);
    auto oc = [&] (int m) { return st.oct > 0 && R() < st.oct / 100.f * .5f ? juce::jlimit (36, 96, m + (R() < .5f ? 12 : -12)) : m; };
    auto add = [&] (int m, float v, double off = 0, double dur = -1) { if (ne < 64) ev[ne++] = { oc (m), v, off, dur < 0 ? g : dur }; };
    const auto& rw = st.rows;
    if (rw[0][i]) add (bs[pat.bc++ % nbs], hv (vel, V * 1.05f), 0, g * 2);
    if (rw[1][i]) add (U[0], hv (vel, V));
    if (rw[2][i]) add (U[(nU - 1) / 2], hv (vel, V * .95f));
    if (rw[3][i]) add (U[nU - 1], hv (vel, V));
    if (rw[4][i]) { const double T = *p.spread / 100.0 * .04; for (int k = 0; k < nU; ++k) add (U[k], hv (vel, V * .92f), k * T * (.5 + R())); }
    if (rw[5][i]) { const double T = span (vel * V); for (int k = 0; k < nc; ++k) add (c[k], hv (vel, V * (1.f - k * .04f)), T * k / std::max (1, nc - 1)); }
    if (rw[6][i])
    {
        const int na = std::min (4, nc);
        const double T = span (vel * V) * .7;
        for (int k = 0; k < na; ++k) add (c[nc - 1 - k], hv (vel, V * .75f * (1.f - k * .04f)), T * k / std::max (1, na - 1));
    }
    if (rw[7][i]) add (arpNote (c, nc), hv (vel, V));
    if (ne == 0)
    {
        if (st.ghost > 0 && R() < st.ghost / 100.f * .6f) add (U[std::min (nU - 1, (int) (R() * nU))], juce::jlimit (.08f, .35f, vel * .28f), 0, d * .4);
    }
    else if (st.grace > 0 && (rw[3][i] || rw[4][i] || rw[5][i]) && R() < st.grace / 100.f * .7f)
    {
        if (ne < 64) ev[ne++] = { U[nU - 1] - (R() < .5f ? 1 : 2), hv (vel, V * .5f), -.05, .06 };
    }
    if (st.scat > 0 && R() < st.scat / 100.f)
    {
        const int k = 1 + (int) (R() * 3);
        for (int j = 0; j < k && ne < 64; ++j)
            ev[ne++] = { juce::jlimit (36, 96, c[std::min (nc - 1, (int) (R() * nc))] + 12 * (int) std::floor (R() * 3 - .5)), hv (vel, .5f), R() * d * .9, d * .15 };
    }
    int rt = st.rat[i];
    if (st.rnd > 0 && R() < st.rnd / 100.f * .5f) rt = 2 + (int) (R() * 3);
    for (int e = 0; e < ne; ++e)
        for (int r = 0; r < rt; ++r)
            hit (ev[e].m, ev[e].v * (1.f - r * .12f), std::max (now0, tt + ev[e].off + r * d / rt), rt > 1 ? std::min (ev[e].dur, d / rt * .8) : ev[e].dur);
    if (ne > 0)
    {
        nLastEv = ne;
        for (int e = 0; e < ne; ++e) { lastEvM[e] = ev[e].m; lastEvV[e] = ev[e].v; }
    }
}

//==============================================================================

void ChordMonsterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int N = buffer.getNumSamples();
    if ((int) mono.size() < N + chunk) { buffer.clear(); return; }
    keyboard.processNextMidiBuffer (midi, 0, N, true);

    // tempo
    hostTempo = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) { bpm = *b; hostTempo = true; }
    if (! hostTempo) bpm = testTempo.load();

    // a new style from the panel
    {
        const juce::SpinLock::ScopedTryLockType lock (styleLock);
        if (lock.isLocked() && styleDirty) { style = pendingStyle; styleDirty = false; restyle(); }
    }

    // changes made on the panel or by automation
    const int key = keyI(), scale = scaleI(), voiceM = (int) *p.voice, chordM = chordMode() ? 1 : 0, monoM = *p.mono > .5f ? 1 : 0;
    if (prevChord >= 0 && (chordM != prevChord || monoM != prevMono)) { silence(); nDown = 0; std::fill (std::begin (colors), std::end (colors), false); }
    else if (prevKey >= 0 && (key != prevKey || scale != prevScale)) { std::fill (std::begin (colors), std::end (colors), false); if (cur.valid && chordM) refresh (3); }
    else if (prevVoice >= 0 && voiceM != prevVoice && cur.valid && chordM) refresh (3);
    prevKey = key; prevScale = scale; prevVoice = voiceM; prevChord = chordM; prevMono = monoM;
    if (*p.wheel != lastWheelParam) { lastWheelParam = *p.wheel; setWheel (lastWheelParam); }
    if (holdPrev && ! holdEff())
    {
        std::fill (std::begin (colors), std::end (colors), false);
        refresh (nDown == 0 ? 3 : 2);
    }
    holdPrev = holdEff();

    // per-block values
    knobs.saw = *p.saw / 100.f * .8f; knobs.pulse = *p.pulse / 100.f * .8f; knobs.width = *p.width / 100.f;
    knobs.pwm = *p.pwm / 100.f; knobs.sub = *p.sub / 100.f * .7f; knobs.noise = *p.noise / 100.f * .5f;
    knobs.fat = *p.fat / 100.f * .75f; knobs.fatCents = 3.f + *p.det * .4f;
    knobs.cutBase = cutHz (*p.cut);
    knobs.q1k = 1.f / std::pow (10.f, -5.3f / 20.f);
    knobs.q2k = 1.f / std::pow (10.f, (*p.res / 100.f * 24.f - 1.f) / 20.f);
    knobs.envCents = *p.env * 60.f;
    knobs.lfiltCents = *p.lfilt * 24.f;
    knobs.shCents = *p.sha * 26.f;
    knobs.lpitchCents = std::pow (*p.lpitch / 100.f, 1.6f) * 80.f;
    const double lfoHz = .1 * std::exp2 (*p.lrate / 100.0 * 7.3);
    const double stepD = 60.0 / bpm * RATES[juce::jlimit (0, 3, (int) *p.rate)];
    const double shStep = 60.0 / bpm * SHR[juce::jlimit (0, 5, (int) *p.shr)];

    std::fill (mono.begin(), mono.begin() + N, 0.f);
    auto midiIt = midi.cbegin();
    for (int s0 = 0; s0 < N; s0 += chunk)
    {
        const int n = std::min (chunk, N - s0);
        // MIDI that lands in this chunk
        for (; midiIt != midi.cend() && (*midiIt).samplePosition < s0 + n; ++midiIt)
        {
            const auto msg = (*midiIt).getMessage();
            if (msg.isNoteOn()) press (msg.getNoteNumber(), msg.getFloatVelocity());
            else if (msg.isNoteOff()) lift (msg.getNoteNumber());
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) { nDown = 0; std::fill (std::begin (colors), std::end (colors), false); silence(); }
            else if (msg.isSustainPedalOn()) pedal = true;
            else if (msg.isSustainPedalOff()) pedal = false;
            else
            {
                const int winp = (int) *p.winp;
                float v = 2;
                if (winp == 0 && msg.isPitchWheel()) v = (msg.getPitchWheelValue() - 8192) / 8192.f;
                if (winp == 1 && msg.isController() && msg.getControllerNumber() == 1) v = (msg.getControllerValue() - 64) / 63.f;
                if (v < 2)
                {
                    const bool latch = *p.latch > .5f;
                    if (! latch || std::abs (v) >= std::abs (wheelNow) || v * wheelNow < -.02f) setWheel (std::abs (v) < .02f ? 0 : v);
                }
            }
            if (holdPrev && ! holdEff()) { std::fill (std::begin (colors), std::end (colors), false); refresh (nDown == 0 ? 3 : 2); }
            holdPrev = holdEff();
        }
        const double t0 = tnow(), t1 = t0 + n / sr;
        // pattern steps due soon
        if (pat.on && cur.valid)
        {
            if (pat.t < t0 - .2) pat.t = t0 + .01;
            while (pat.t < t1 + .02) { step (pat.n++, pat.t, stepD); pat.t += stepD; }
        }
        runEvents (t1);
        // shared modulation
        const float bendT = chordMode() ? 0.f : wheelNow * 200.f;
        for (int i = 0; i < n; ++i)
        {
            const double ts = t0 + i / sr;
            lfoPh += lfoHz / sr;
            if (lfoPh >= 1) lfoPh -= 1;
            auto& m = mods[(size_t) i];
            m.lfo = (float) (lfoPh < .5 ? 4 * lfoPh - 1 : 3 - 4 * lfoPh);
            if (*p.sha > 0) { if (shNext < ts - 1) shNext = ts; while (ts >= shNext) { shVal = R() * 2 - 1; shNext += shStep; } }
            m.sh = shVal;
            float dive = 0;
            if (diveStart >= 0 && ts >= diveStart)
            {
                if (ts <= diveEnd) dive = -diveDepth * (float) ((ts - diveStart) / (diveEnd - diveStart));
                else diveStart = -1;
            }
            m.bendCents = sBend.next (bendT) + dive;
        }
        synth.render (mono.data() + s0, n, sr, knobs, mods.data());
        now += n;
    }

    // effects
    const float hf = 20.f * std::exp2 (*p.hpf / 100.f * 5.6f);
    if (hf != hpfFreq) { hpf.set (true, sr, hf); hpfFreq = hf; }
    for (int i = 0; i < N; ++i) mono[(size_t) i] = hpf.tick (mono[(size_t) i]);
    fuzz.process (mono.data(), N, *p.fuzz > .5f, *p.drive, *p.blend, *p.tone, *p.flev);
    chorus.process (mono.data(), bufL.data(), bufR.data(), N, juce::jlimit (0, 3, (int) *p.chorus));
    double tHz = .5 * std::exp2 (*p.trate / 100.0 * 4.6);
    if (*p.tsync > .5f)
    {
        const double b = bpm / 60.0;
        double best = 1;
        for (double x : { .25, .5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0 })
            if (std::abs (std::log (x * b / tHz)) < std::abs (std::log (best * b / tHz))) best = x;
        tHz = b * best;
    }
    trem.process (bufL.data(), bufR.data(), N, *p.trem > .5f, *p.tdep, *p.tpan > .5f, (int) *p.tshape, (float) tHz);
    for (int i = 0; i < N; ++i) { wetL[(size_t) i] = revHP[0].tick (bufL[(size_t) i]); wetR[(size_t) i] = revHP[1].tick (bufR[(size_t) i]); }
    {
        float* ch[] = { wetL.data(), wetR.data() };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) N);
        conv.process (juce::dsp::ProcessContextReplacing<float> (blk));
    }
    const float r = *p.rev > .5f ? *p.rmix / 100.f : 0.f, tVol = std::pow (*p.vol / 100.f, 1.6f) * 2.1f;
    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getWritePointer (1);
    for (int i = 0; i < N; ++i)
    {
        const float dry = sDry.next (1.f - r * .35f), wet = sWet.next (r * 1.5f), vol = sVol.next (tVol);
        outL[i] = (bufL[(size_t) i] * dry + wetL[(size_t) i] * wet) * vol;
        outR[i] = (bufR[(size_t) i] * dry + wetR[(size_t) i] * wet) * vol;
    }
    juce::dsp::AudioBlock<float> out (buffer);
    juce::dsp::ProcessContextReplacing<float> ctx (out);
    comp.process (ctx);
    buffer.applyGain (.85f);
    lim.process (ctx);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, N);
    writeDisplay();
}

//==============================================================================
// The panel

void ChordMonsterProcessor::writeDisplay()
{
    const juce::SpinLock::ScopedTryLockType lock (dispLock);
    if (! lock.isLocked()) return;
    auto& d = disp;
    d.k = cur.valid ? cur.k : -1; d.z = zone; d.w = wheelNow; d.lk = lastKey; d.raw = cur.raw; d.po = pat.on;
    d.bpm = (float) bpm; d.host = hostTempo;
    d.nb = cur.valid && ! cur.raw ? cur.v.nb : 0;
    d.nu = cur.valid && ! cur.raw ? cur.v.nu : 0;
    for (int j = 0; j < d.nb; ++j) d.bass[j] = cur.v.bass[(size_t) j];
    for (int j = 0; j < d.nu; ++j) d.upper[j] = cur.v.upper[(size_t) j];
    d.nn = cur.valid ? cur.n : 0;
    std::copy (cur.notes, cur.notes + d.nn, d.notes);
    d.ncol = 0;
    for (int m = 0; m < 128 && d.ncol < 16; ++m) if (colors[m]) d.col[d.ncol++] = m;
    d.nd = nDown;
    std::copy (down, down + nDown, d.down);
    d.step = -1;
    double best = -1;
    const double t = tnow();
    for (int j = 0; j < std::min (phN, (int) phq.size()); ++j)
        if (phq[(size_t) j].t <= t && phq[(size_t) j].t > best) { best = phq[(size_t) j].t; d.step = phq[(size_t) j].i; }
}

Display ChordMonsterProcessor::readDisplay()
{
    const juce::SpinLock::ScopedLockType lock (dispLock);
    return disp;
}

juce::var ChordMonsterProcessor::paramToJS (const PDef& d) const
{
    const float v = apvts.getRawParameterValue (d.id)->load();
    switch (d.kind)
    {
        case PK::Float: return std::abs (d.hi - d.lo) > 2 ? juce::var ((int) std::lround (v)) : juce::var (std::round (v * 1000.f) / 1000.f);
        case PK::Int:
        case PK::Bool: return (int) std::lround (v);
        case PK::Str: return juce::String (d.values[(size_t) juce::jlimit (0, (int) d.values.size() - 1, (int) std::lround (v))]);
    }
    return {};
}

void ChordMonsterProcessor::applyUISet (const juce::var& obj)
{
    auto* o = obj.getDynamicObject();
    if (o == nullptr) return;
    for (auto& prop : o->getProperties())
    {
        const auto k = prop.name.toString();
        const auto& val = prop.value;
        const PDef* def = nullptr;
        for (auto& d : paramDefs()) if (k == d.id) def = &d;
        if (def == nullptr)
        {
            uiS.getDynamicObject()->setProperty (prop.name, val);
            if (k == "tempo") testTempo = (float) (double) val;
            continue;
        }
        float v = 0;
        if (def->kind == PK::Str)
        {
            for (size_t i = 0; i < def->values.size(); ++i) if (val.toString() == def->values[i]) v = (float) i;
        }
        else v = (float) (double) val;
        if (auto* prm = apvts.getParameter (def->id))
        {
            const float norm = prm->convertTo0to1 (v);
            if (std::abs (prm->getValue() - norm) > 1e-6f) prm->setValueNotifyingHost (norm);
        }
        lastSent[k] = paramToJS (*def);
    }
}

void ChordMonsterProcessor::applyUIGesture (const juce::var& obj)
{
    if (auto* prm = apvts.getParameter (obj["k"].toString()))
    {
        if ((int) obj["on"] != 0) prm->beginChangeGesture();
        else prm->endChangeGesture();
    }
}

void ChordMonsterProcessor::applyUIStyle (const juce::var& obj)
{
    styleJson = juce::JSON::toString (obj, true);
    const auto s = Style::fromVar (obj);
    const juce::SpinLock::ScopedLockType lock (styleLock);
    pendingStyle = s;
    styleDirty = true;
}

void ChordMonsterProcessor::applyUIBlob (const juce::var& obj) { uiBlob = obj; }

juce::var ChordMonsterProcessor::changedParamsForUI()
{
    juce::var out (new juce::DynamicObject());
    bool any = false;
    for (auto& d : paramDefs())
    {
        const auto v = paramToJS (d);
        auto it = lastSent.find (d.id);
        if (it == lastSent.end() || it->second != v)
        {
            lastSent[d.id] = v;
            out.getDynamicObject()->setProperty (d.id, v);
            any = true;
        }
    }
    return any ? out : juce::var();
}

juce::var ChordMonsterProcessor::initialState()
{
    juce::var S (new juce::DynamicObject());
    for (auto& prop : uiS.getDynamicObject()->getProperties()) S.getDynamicObject()->setProperty (prop.name, prop.value);
    for (auto& d : paramDefs())
    {
        const auto v = paramToJS (d);
        S.getDynamicObject()->setProperty (d.id, v);
        lastSent[d.id] = v;
    }
    juce::var st (new juce::DynamicObject());
    st.getDynamicObject()->setProperty ("S", S);
    if (auto* b = uiBlob.getDynamicObject())
        for (auto& prop : b->getProperties()) st.getDynamicObject()->setProperty (prop.name, prop.value);
    st.getDynamicObject()->setProperty ("styleObj", juce::JSON::parse (styleJson));
    return st;
}

void ChordMonsterProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto st = apvts.copyState();
    st.setProperty ("uiS", juce::JSON::toString (uiS, true), nullptr);
    st.setProperty ("uiBlob", juce::JSON::toString (uiBlob, true), nullptr);
    st.setProperty ("style", styleJson, nullptr);
    st.setProperty ("uiScale", uiScale, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void ChordMonsterProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto st = juce::ValueTree::fromXml (*xml);
    apvts.replaceState (st);
    const auto s = juce::JSON::parse (st.getProperty ("uiS").toString());
    uiS = s.isObject() ? s : juce::var (new juce::DynamicObject());
    if (uiS["tempo"].isDouble() || uiS["tempo"].isInt()) testTempo = (float) (double) uiS["tempo"];
    uiBlob = juce::JSON::parse (st.getProperty ("uiBlob").toString());
    uiScale = (float) (double) st.getProperty ("uiScale", .75);
    const auto sj = st.getProperty ("style").toString();
    if (sj.isNotEmpty()) applyUIStyle (juce::JSON::parse (sj));
    lastSent.clear();
}

juce::AudioProcessorEditor* ChordMonsterProcessor::createEditor()
{
#if CM_HEADLESS
    return nullptr;
#else
    return new ChordMonsterEditor (*this);
#endif
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChordMonsterProcessor(); }
