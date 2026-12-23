#include "PluginEditor.h"
#include <BinaryData.h>

namespace
{
const char* mimeFor (const juce::String& name)
{
    const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    if (ext == "html") return "text/html; charset=utf-8";
    if (ext == "css") return "text/css; charset=utf-8";
    if (ext == "js") return "text/javascript";
    if (ext == "woff2") return "font/woff2";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "png") return "image/png";
    return "application/octet-stream";
}

juce::var dispToVar (const Display& d)
{
    auto arr = [] (const int* a, int n) { juce::Array<juce::var> out; for (int i = 0; i < n; ++i) out.add (a[i]); return juce::var (out); };
    juce::var o (new juce::DynamicObject());
    auto* x = o.getDynamicObject();
    x->setProperty ("k", d.k); x->setProperty ("z", d.z); x->setProperty ("w", d.w); x->setProperty ("lk", d.lk);
    x->setProperty ("raw", d.raw); x->setProperty ("po", d.po); x->setProperty ("st", d.step);
    x->setProperty ("bpm", d.bpm); x->setProperty ("host", d.host);
    x->setProperty ("bass", arr (d.bass, d.nb)); x->setProperty ("upper", arr (d.upper, d.nu));
    x->setProperty ("notes", arr (d.notes, d.nn)); x->setProperty ("col", arr (d.col, d.ncol)); x->setProperty ("down", arr (d.down, d.nd));
    return o;
}

// Panel diagnostics go to ~/Library/Logs/Chord Monster.log (macOS) so a broken panel can be reported.
void cmLog (const juce::String& msg)
{
    static juce::CriticalSection lock;
    const juce::ScopedLock sl (lock);
    auto f = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                 .getChildFile ("Library/Logs").getChildFile ("Chord Monster.log");
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 512 * 1024) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  " + msg + "\n");
}
}

ChordMonsterEditor::ChordMonsterEditor (ChordMonsterProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    auto options = juce::WebBrowserComponent::Options {}
        .withNativeIntegrationEnabled()
        .withResourceProvider ([this] (const auto& url) { return getResource (url); })
        .withInitialisationData ("state", juce::JSON::toString (proc.initialState(), true))
        .withEventListener ("set", [this] (const juce::var& v) { proc.applyUISet (v); })
        .withEventListener ("g", [this] (const juce::var& v) { proc.applyUIGesture (v); })
        .withEventListener ("style", [this] (const juce::var& v) { proc.applyUIStyle (v); })
        .withEventListener ("ui", [this] (const juce::var& v) { proc.applyUIBlob (v); })
        .withEventListener ("note", [this] (const juce::var& v)
        {
            const int m = juce::jlimit (0, 127, (int) v["m"]);
            if ((int) v["on"] != 0) proc.keyboard.noteOn (1, m, juce::jlimit (.05f, 1.f, (float) (double) v["v"]));
            else proc.keyboard.noteOff (1, m, 0.f);
        })
        .withEventListener ("jserr", [] (const juce::var& v) { cmLog ("panel error: " + v["m"].toString()); })
        .withEventListener ("boot", [] (const juce::var& v) { cmLog ("panel boot: " + juce::JSON::toString (v, true)); })
        .withEventListener ("ready", [this] (const juce::var& v) { jsReady = true; cmLog ("panel ready: " + juce::JSON::toString (v, true)); })
        .withEventListener ("resize", [this] (const juce::var& v)
        {
            proc.uiScale = juce::jlimit (.5f, 1.25f, (float) (double) v["s"]);
            setSize ((int) (baseW * proc.uiScale), (int) (baseH * proc.uiScale));
        });

    cmLog (juce::String ("editor open, Chord Monster ") + JucePlugin_VersionString + ", host " + juce::PluginHostType().getHostDescription()
           + ", " + juce::SystemStats::getOperatingSystemName());
    web = std::make_unique<Browser> (options);
    addAndMakeVisible (*web);
    web->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());

    const float startScale = proc.uiScale;
    setResizable (true, true);
    setResizeLimits (baseW / 2, baseH / 2, (int) (baseW * 1.25), (int) (baseH * 1.25));
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) baseW / baseH);
    setSize ((int) (baseW * startScale), (int) (baseH * startScale));
    startTimerHz (30);
}

ChordMonsterEditor::~ChordMonsterEditor() { stopTimer(); }

void ChordMonsterEditor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff16181a)); }

void ChordMonsterEditor::resized()
{
    web->setBounds (getLocalBounds());
    proc.uiScale = (float) getWidth() / baseW;
}

void ChordMonsterEditor::timerCallback()
{
    // If the panel script has not reported in after 4 seconds, ask the web view what happened.
    if (! jsReady && ! probed && ++ticks > 120)
    {
        probed = true;
        cmLog ("panel did not report ready after 4 s");
        const juce::String probe =
            "(function(){var e=window.__cmErrs||[];"
            "if(!e.length&&window.__cmShow)window.__cmShow('The panel script stopped without an error message (no ready signal).');"
            "return JSON.stringify({boot:typeof window.__cmShow,errs:e,swerve:typeof window.swerve,w:innerWidth,h:innerHeight,"
            "scripts:document.scripts.length,ready:document.readyState})})()";
        web->evaluateJavascript (probe, [] (juce::WebBrowserComponent::EvaluationResult r)
        {
            if (auto* v = r.getResult()) cmLog ("probe: " + v->toString());
            else if (auto* e = r.getError()) cmLog ("probe failed: " + e->message);
        });
    }
    const auto d = juce::JSON::toString (dispToVar (proc.readDisplay()), true);
    if (d != lastDisp)
    {
        lastDisp = d;
        web->emitEventIfBrowserIsVisible ("disp", juce::JSON::parse (d));
    }
    const auto changed = proc.changedParamsForUI();
    if (changed.isObject()) web->emitEventIfBrowserIsVisible ("params", changed);
}

std::optional<juce::WebBrowserComponent::Resource> ChordMonsterEditor::getResource (const juce::String& url)
{
    const auto path = url == "/" ? juce::String ("index.html") : url.fromFirstOccurrenceOf ("/", false, false);
    const auto name = path.fromLastOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("?", false, false);
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        if (name == BinaryData::originalFilenames[i])
        {
            int size = 0;
            const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            std::vector<std::byte> bytes ((size_t) size);
            std::memcpy (bytes.data(), data, (size_t) size);
            return juce::WebBrowserComponent::Resource { std::move (bytes), mimeFor (name) };
        }
    }
    return std::nullopt;
}
