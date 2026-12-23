#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

// The plug-in window: the Chord Monster panel running in a web view, wired to the processor.
class ChordMonsterEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ChordMonsterEditor (ChordMonsterProcessor&);
    ~ChordMonsterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int baseW = 1440, baseH = 886;

private:
    void timerCallback() override;
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url);

    struct Browser : juce::WebBrowserComponent
    {
        using WebBrowserComponent::WebBrowserComponent;
        bool pageAboutToLoad (const juce::String& url) override { return url.startsWith (getResourceProviderRoot()); }
    };

    ChordMonsterProcessor& proc;
    juce::String lastDisp;
    bool jsReady = false, probed = false;
    int ticks = 0;
    std::unique_ptr<Browser> web;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordMonsterEditor)
};
