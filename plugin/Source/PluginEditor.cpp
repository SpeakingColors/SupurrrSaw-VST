#include "PluginEditor.h"
#include "Diagnostics.h"
#include "BinaryData.h"
#if JUCE_LINUX
 #include <dlfcn.h>
#endif

namespace s87 {

/** Empty when the page can be shown, else the reason and the way out in plain words. */
static juce::String webKitProblem()
{
#if JUCE_LINUX
    if (juce::SystemStats::getEnvironmentVariable ("S87_NO_WEBKIT", {}).isEmpty())      // for tests
        for (auto* n : { "libwebkit2gtk-4.1.so.0", "libwebkit2gtk-4.0.so.37" })
            if (dlopen (n, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE) != nullptr) return {};      // GTK must never be unloaded again
    if (juce::File ("/.flatpak-info").existsAsFile())
        return "This DAW is a Flatpak, and Flatpak DAWs do not include WebKit, which draws this window.\n"
               "The sound, your projects and automation keep working.\n\n"
               "To see and edit the sound, use the SupurrSaw app, or a DAW that is installed without Flatpak.";
    return "This window needs WebKitGTK 4.1, which is not installed. The sound keeps working without it.\n\n"
           "Install it, then open your DAW again:\n"
           "Ubuntu, Debian, Mint:   sudo apt install libwebkit2gtk-4.1-0\n"
           "Fedora:   sudo dnf install webkit2gtk4.1\n"
           "Bazzite, Silverblue:   rpm-ostree install webkit2gtk4.1   (then restart)\n"
           "Arch:   sudo pacman -S webkit2gtk-4.1\n\n"
           "Or use the SupurrSaw app (Flatpak), it brings its own.";
#else
    return {};
#endif
}

static constexpr int kBaseW = 1500, kBaseH = 890;

juce::String SupurrEditor::safeName (const juce::String& s)
{
    return s.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. ").replace ("..", "_").trim();
}

// db paths look like "presets/my_patch"; collections map to folders, documents to .json files
juce::File SupurrEditor::dbFile (const juce::String& path)
{
    auto parts = juce::StringArray::fromTokens (path, "/", "");
    parts.removeEmptyStrings();
    if (parts.size() != 2) return {};
    const auto col = safeName (parts[0]), id = safeName (parts[1]);
    if (col.isEmpty() || id.isEmpty()) return {};
    return Diagnostics::folder (col).getChildFile (id + ".json");
}

std::optional<juce::WebBrowserComponent::Resource> SupurrEditor::serve (const juce::String& path)
{
    if (path == "/" || path == "/index.html" || path.isEmpty())
        return juce::WebBrowserComponent::Resource {
            std::vector<std::byte> (reinterpret_cast<const std::byte*> (BinaryData::index_html),
                                    reinterpret_cast<const std::byte*> (BinaryData::index_html) + BinaryData::index_htmlSize),
            "text/html; charset=utf-8" };
    return std::nullopt;
}

SupurrEditor::SupurrEditor (SupurrProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    using Opt = juce::WebBrowserComponent::Options;
    using Completion = juce::WebBrowserComponent::NativeFunctionCompletion;

    auto init = proc.getInitState();
    auto opts = Opt()
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withInitialisationData ("sampleRate", proc.currentSampleRate())
        .withInitialisationData ("state", juce::JSON::toString (init, true))
        .withInitialisationData ("version", juce::String (JucePlugin_VersionString))
        .withInitialisationData ("dataDir", Diagnostics::root().getFullPathName())
        .withInitialisationData ("instruments", juce::JSON::toString (juce::var (proc.instrumentNames()), true))
        .withResourceProvider ([this] (const juce::String& path) { return serve (path); })
        .withEventListener ("msg", [this] (juce::var m) { proc.handleUiMessage (m); })
        .withEventListener ("vol", [this] (juce::var m) { proc.setOutputVolume ((float) (double) m["v"]); })
        .withEventListener ("mute", [this] (juce::var m) { proc.setMuted ((bool) m["on"]); Diagnostics::log (((bool) m["on"]) ? "audio stopped from the page" : "audio started from the page"); })
        .withEventListener ("uistate", [this] (juce::var m) { proc.setUiState (m); })
        .withNativeFunction ("dbSet", [] (const juce::Array<juce::var>& a, Completion done)
        {
            bool ok = false;
            if (a.size() >= 2) { auto f = dbFile (a[0].toString()); if (f != juce::File()) ok = f.replaceWithText (a[1].toString()); }
            done (ok);
        })
        .withNativeFunction ("dbDelete", [] (const juce::Array<juce::var>& a, Completion done)
        {
            bool ok = false;
            if (a.size() >= 1) { auto f = dbFile (a[0].toString()); if (f != juce::File()) ok = f.deleteFile(); }
            done (ok);
        })
        .withNativeFunction ("dbList", [] (const juce::Array<juce::var>& a, Completion done)
        {
            juce::Array<juce::var> out;
            if (a.size() >= 1)
            {
                auto col = safeName (a[0].toString());
                if (col.isNotEmpty())
                    for (auto& f : Diagnostics::folder (col).findChildFiles (juce::File::findFiles, false, "*.json"))
                    {
                        auto* o = new juce::DynamicObject();
                        o->setProperty ("id", f.getFileNameWithoutExtension());
                        o->setProperty ("json", f.loadFileAsString());
                        out.add (juce::var (o));
                    }
            }
            done (juce::var (out));
        })
        .withNativeFunction ("saveFile", [] (const juce::Array<juce::var>& a, Completion done)
        {
            // args: filename, base64 data
            juce::String result;
            if (a.size() >= 2)
            {
                auto name = safeName (a[0].toString());
                if (name.isEmpty()) name = "export";
                auto f = Diagnostics::folder ("exports").getNonexistentChildFile (name.upToLastOccurrenceOf (".", false, false),
                                                                                   name.containsChar ('.') ? "." + name.fromLastOccurrenceOf (".", false, false) : "", false);
                juce::MemoryOutputStream out;
                if (juce::Base64::convertFromBase64 (out, a[1].toString()) && f.replaceWithData (out.getData(), out.getDataSize()))
                {
                    result = f.getFullPathName();
                    Diagnostics::log ("saved " + result);
                }
            }
            done (result);
        })
        .withNativeFunction ("openFolder", [] (const juce::Array<juce::var>& a, Completion done)
        {
            auto which = a.size() ? a[0].toString() : juce::String();
            juce::File f = which == "log" ? Diagnostics::folder ("logs") : Diagnostics::folder (safeName (which).isEmpty() ? "exports" : safeName (which));
            f.revealToUser(); done (true);
        })
        .withNativeFunction ("copyDiagnostics", [sp = juce::Component::SafePointer<SupurrEditor> (this)] (const juce::Array<juce::var>&, Completion done)
        {
            auto text = Diagnostics::report();
            if (sp != nullptr)   // current settings and host inputs, so a report says what the instance really plays
            {
                text << "\nCurrent state:\n" << juce::JSON::toString (sp->proc.getInitState(), true) << "\n";
                text << "\n" << sp->proc.midiLogText();
            }
            juce::SystemClipboard::copyTextToClipboard (text);
            done (true);
        })
        .withNativeFunction ("releaseFocus", [sp = juce::Component::SafePointer<SupurrEditor> (this)] (const juce::Array<juce::var>&, Completion done)
        {
            // hand keyboard focus back to the host so Space, arrows and other DAW shortcuts keep working after a click on the plugin
            juce::MessageManager::callAsync ([sp]
            {
               #if JUCE_WINDOWS
                if (sp == nullptr) return;
                if (auto* peer = sp->getPeer())
                {
                    static juce::DynamicLibrary user32 ("user32.dll");
                    using GetParentFn = void* (__stdcall*) (void*);
                    using SetFocusFn = void* (__stdcall*) (void*);
                    auto getParent = (GetParentFn) user32.getFunction ("GetParent");
                    auto setFocus = (SetFocusFn) user32.getFunction ("SetFocus");
                    if (getParent != nullptr && setFocus != nullptr)
                        if (void* parent = getParent (peer->getNativeHandle()))
                            setFocus (parent);
                }
               #else
                juce::ignoreUnused (sp);
               #endif
            });
            done (true);
        })
        .withNativeFunction ("resetSize", [sp = juce::Component::SafePointer<SupurrEditor> (this)] (const juce::Array<juce::var>&, Completion done)
        {
            juce::MessageManager::callAsync ([sp] { if (sp != nullptr) sp->setSize (juce::jmin (kBaseW, 1180), (int) (juce::jmin (kBaseW, 1180) * (double) kBaseH / kBaseW)); });
            done (true);
        })
        .withNativeFunction ("setScale", [sp = juce::Component::SafePointer<SupurrEditor> (this)] (const juce::Array<juce::var>& a, Completion done)
        {
            const double sc = a.size() ? juce::jlimit (0.34, 2.0, (double) a[0]) : 1.0;
            juce::MessageManager::callAsync ([sp, sc] { if (sp != nullptr) sp->setSize ((int) (kBaseW * sc), (int) (kBaseH * sc)); });
            done (true);
        })
        .withNativeFunction ("log", [] (const juce::Array<juce::var>& a, Completion done)
        {
            if (a.size() >= 1) Diagnostics::log ("page: " + a[0].toString().substring (0, 600));
            done (true);
        });

#if JUCE_WINDOWS
    opts = opts.withBackend (Opt::Backend::webview2)
               .withWinWebView2Options (Opt::WinWebView2()
                                            .withUserDataFolder (Diagnostics::folder ("webview"))
                                            .withStatusBarDisabled());
#endif

    noWindow = webKitProblem();
    if (noWindow.isEmpty())
    {
        web = std::make_unique<juce::WebBrowserComponent> (opts);
        addAndMakeVisible (*web);
        web->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
    }
    else Diagnostics::log ("no WebKit: " + noWindow.upToFirstOccurrenceOf ("\n", false, false));

    setResizable (true, false);
    setResizeLimits (kBaseW / 3, kBaseH / 3, kBaseW * 2, kBaseH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kBaseW / kBaseH);
    setSize (juce::jmin (kBaseW, 1180), (int) (juce::jmin (kBaseW, 1180) * (double) kBaseH / kBaseW));
    edges = std::make_unique<juce::ResizableBorderComponent> (this, getConstrainer());
    edges->setBorderThickness (juce::BorderSize<int> (6));
    addAndMakeVisible (*edges);
    tripsSeen = proc.takeMeters().trips;
    startTimerHz (30);
}

SupurrEditor::~SupurrEditor() { stopTimer(); }

void SupurrEditor::paint (juce::Graphics& g)
{
    if (noWindow.isEmpty()) return;
    g.fillAll (juce::Colour (0xff15161a));
    auto r = getLocalBounds().toFloat().reduced ((float) getWidth() * 0.12f, (float) getHeight() * 0.1f);
    const float s = (float) getWidth() / 1180.f;
    g.setColour (juce::Colour (0xff02ebba));
    g.setFont (juce::FontOptions (44.f * s, juce::Font::bold));
    g.drawText ("SupurrSaw", r.removeFromTop (60.f * s), juce::Justification::left);
    r.removeFromTop (20.f * s);
    juce::AttributedString t;
    t.append (noWindow, juce::FontOptions (22.f * s), juce::Colour (0xfff4f5f7));
    t.setLineSpacing (8.f * s);
    t.draw (g, r);
}

void SupurrEditor::resized()
{
    if (web) web->setBounds (getLocalBounds());
    if (edges) { edges->setBounds (getLocalBounds()); edges->toFront (false); }
}

void SupurrEditor::timerCallback()
{
    if (! web) return;
#if JUCE_LINUX
    // the page is its own X11 window and is not told when the window around it moves it (the app's title bar): place it again
    if (const auto at = getTopLevelComponent()->getLocalPoint (this, juce::Point<int>()); at != placedAt)
    {
        placedAt = at;
        web->setBounds (getLocalBounds().withTrimmedBottom (1));
        web->setBounds (getLocalBounds());
    }
#endif
    const auto m = proc.takeMeters();
    juce::Array<juce::var> arr;
    arr.add (m.l); arr.add (m.r); arr.add (m.active); arr.add (m.lim);
    for (int i = 0; i < 3; ++i) arr.add (m.gr[i]);
    for (int i = 0; i < 3; ++i) arr.add (m.dm[i]);
    arr.add (m.trips);
    arr.add (proc.engineLoad()); arr.add (0.f);          // measured engine load; voice cap (page default)
    for (int i = 0; i < 4; ++i) arr.add (0.f);           // EQ live (page computes its own here)
    for (int i = 0; i < 8; ++i) arr.add (m.wet[i]);
    for (int i = 0; i < 3; ++i) arr.add (m.lph[i]);        // newest voice LFO phases, -1 when no voice
    arr.add (m.lphAge);                                    // seconds since the audio thread took them
    web->emitEventIfBrowserIsVisible ("meters", juce::var (arr));
    if (m.trips > tripsSeen) { tripsSeen = m.trips; Diagnostics::log ("safety guard reset the engine (count " + juce::String (m.trips) + ")"); }

    // scope: new mono samples as Int16, base64
    static float buf[8192];
    const int n = proc.readScope (buf, 8192);
    if (n > 0 && web->isShowing())
    {
        juce::Array<juce::int16> s; s.resize (n);
        for (int i = 0; i < n; ++i) s.set (i, (juce::int16) juce::jlimit (-32767, 32767, (int) std::lround (buf[i] * 32767.f)));
        web->emitEventIfBrowserIsVisible ("scope", juce::Base64::toBase64 (s.getRawDataPointer(), (size_t) n * 2));
    }
}

} // namespace s87
