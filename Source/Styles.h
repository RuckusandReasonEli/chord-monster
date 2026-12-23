#pragma once
#include <juce_core/juce_core.h>

// A playing style as the panel describes it. Hold styles play while keys are down;
// pattern styles run a step grid at the host tempo.
namespace cm
{
struct Style
{
    bool pat = false;
    int mode = 0;          // hold styles: 0 block, 1 roll, 2 strum
    int len = 16;
    float gate = .8f;
    int dir = 0;           // 0 up, 1 down, 2 up/down, 3 wander, 4 random
    bool rows[8][16] {};   // bass, low, mid, top, chord, down, up, arp
    float vel[16], prob[16];
    int rat[16];
    float swing = 0, behind = 0, rubato = 0, ghost = 0, grace = 0, rnd = 0, oct = 0, drop = 0, stut = 0, scat = 0, tape = 0;

    Style()
    {
        for (int i = 0; i < 16; ++i) { vel[i] = .8f; prob[i] = 1; rat[i] = 1; }
    }

    static Style fromVar (const juce::var& v)
    {
        Style s;
        if (! v.isObject()) return s;
        s.pat = v["type"].toString() == "pat";
        const auto mode = v["mode"].toString();
        s.mode = mode == "roll" ? 1 : mode == "strum" ? 2 : 0;
        if (! s.pat) return s;
        s.len = juce::jlimit (1, 16, (int) v["len"]);
        s.gate = (float) (double) v["gate"];
        const auto dir = v["dir"].toString();
        const char* dirs[] = { "Up", "Down", "Up/dn", "Wander", "Random" };
        for (int i = 0; i < 5; ++i) if (dir == dirs[i]) s.dir = i;
        const char* rowKeys = "blmtcdua";
        for (int r = 0; r < 8; ++r)
        {
            const auto row = v["rows"][juce::Identifier (juce::String::charToString (rowKeys[r]))];
            for (int i = 0; i < 16; ++i) s.rows[r][i] = row.isArray() && i < row.size() && (int) row[i] != 0;
        }
        for (int i = 0; i < 16; ++i)
        {
            if (v["vel"].isArray() && i < v["vel"].size()) s.vel[i] = (float) (double) v["vel"][i];
            if (v["prob"].isArray() && i < v["prob"].size()) s.prob[i] = (float) (double) v["prob"][i];
            if (v["rat"].isArray() && i < v["rat"].size()) s.rat[i] = juce::jlimit (1, 4, (int) v["rat"][i]);
        }
        auto m = [&v] (const char* k) { return (float) (double) v[k]; };
        s.swing = m ("swing"); s.behind = m ("behind"); s.rubato = m ("rubato"); s.ghost = m ("ghost"); s.grace = m ("grace");
        s.rnd = m ("rnd"); s.oct = m ("oct"); s.drop = m ("drop"); s.stut = m ("stut"); s.scat = m ("scat"); s.tape = m ("tape");
        return s;
    }
};
} // namespace cm
