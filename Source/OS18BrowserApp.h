#pragma once
#include "OS14Core.h"
#include "ChromeDino.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <memory>

// ==============================================================================
// Googol Pro Browser (Real Embedded Chromium Edge WebView2 + Full Video Playback
// + Google Search + YouTube + Widescreen Landscape Toggle + Offline Dino Game)
// ==============================================================================
class OS18BrowserApp : public juce::Component
{
public:
    OS18BrowserApp(std::function<void()> onFlapCb,
                   std::function<void()> onScoreCb,
                   std::function<void()> onCrashCb,
                   std::function<void(bool)> onToggleLandscapeCb)
        : dinoGame(std::move(onFlapCb), std::move(onScoreCb), std::move(onCrashCb)),
          onToggleLandscape(std::move(onToggleLandscapeCb))
    {
        backBtn.setButtonText("<");
        backBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        backBtn.onClick = [this]
        {
           #if JUCE_WEB_BROWSER
            if (webView) webView->goBack();
           #endif
        };

        fwdBtn.setButtonText(">");
        fwdBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        fwdBtn.onClick = [this]
        {
           #if JUCE_WEB_BROWSER
            if (webView) webView->goForward();
           #endif
        };

        reloadBtn.setButtonText("R");
        reloadBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        reloadBtn.onClick = [this]
        {
           #if JUCE_WEB_BROWSER
            if (webView) webView->refresh();
           #endif
        };

        urlBar.setText("https://www.google.com", false);
        urlBar.setTextToShowWhenEmpty("Search Google or enter URL...", juce::Colours::white.withAlpha(0.45f));
        urlBar.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0b101b));
        urlBar.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        urlBar.onReturnKey = [this] { navigateToInput(urlBar.getText()); };

        goBtn.setButtonText("Go");
        goBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        goBtn.onClick = [this] { navigateToInput(urlBar.getText()); };

        googleBtn.setButtonText("Google");
        googleBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1d4ed8));
        googleBtn.onClick = [this] { showDino = false; syncMode(); navigateToUrl("https://www.google.com"); };

        ytBtn.setButtonText("YouTube");
        ytBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        ytBtn.onClick = [this]
        {
            showDino = false; syncMode();
            navigateToUrl(mobileAgent ? "https://m.youtube.com" : "https://www.youtube.com");
        };

        scBtn.setButtonText("SoundCloud");
        scBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffea580c));
        scBtn.onClick = [this] { showDino = false; syncMode(); navigateToUrl("https://soundcloud.com"); };

        wideBtn.setButtonText("Wide");
        wideBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c3aed));
        wideBtn.onClick = [this]
        {
            landscapeMode = !landscapeMode;
            wideBtn.setButtonText(landscapeMode ? "Port" : "Wide");
            if (onToggleLandscape) onToggleLandscape(landscapeMode);
        };

        uaBtn.setButtonText("iPhone");
        uaBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        uaBtn.onClick = [this]
        {
            mobileAgent = !mobileAgent;
            uaBtn.setButtonText(mobileAgent ? "iPhone" : "Desktop");
            rebuildBrowser(currentUrl);
        };

        dinoBtn.setButtonText("Dino");
        dinoBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
        dinoBtn.onClick = [this]
        {
            showDino = !showDino;
            syncMode();
            if (showDino) dinoGame.grabKeyboardFocus();
        };

        for (auto* c : std::initializer_list<juce::Component*>{
            &backBtn, &fwdBtn, &reloadBtn, &urlBar, &goBtn,
            &googleBtn, &ytBtn, &scBtn, &wideBtn, &uaBtn, &dinoBtn })
            addAndMakeVisible(*c);

        addChildComponent(dinoGame);
        syncMode();
    }

    ~OS18BrowserApp() override
    {
       #if JUCE_WEB_BROWSER
        // Deterministic teardown before child components unload (prevents FL Studio exit crash)
        webView.reset();
       #endif
    }

    bool isLandscapeRequested() const { return landscapeMode; }

    void setAppActive(bool active)
    {
        appActive = active;
        if (active && !showDino)
            ensureBrowserCreated();
       #if JUCE_WEB_BROWSER
        if (webView) webView->setVisible(active && !showDino);
       #endif
    }

    void stopAndReset()
    {
        landscapeMode = false;
        wideBtn.setButtonText("Wide");
       #if JUCE_WEB_BROWSER
        if (webView)
        {
            webView->stop();
            webView->goToURL("about:blank");
            webView.reset();
        }
       #endif
        currentUrl = "https://www.google.com";
        urlBar.setText(currentUrl, false);
    }

    void tick()
    {
        if (showDino) dinoGame.tick();
    }

    void resized() override
    {
        const int w = getWidth(), p = 6;
        // Row 1: Navigation + Address Bar
        backBtn.setBounds(p, 6, 26, 28);
        fwdBtn.setBounds(p + 30, 6, 26, 28);
        reloadBtn.setBounds(p + 60, 6, 26, 28);
        urlBar.setBounds(p + 90, 6, std::max(60, w - p * 2 - 130), 28);
        goBtn.setBounds(w - p - 36, 6, 36, 28);

        // Row 2: Bookmarks + Widescreen Video + User-Agent + Dino
        const int bw = (w - p * 2 - 20) / 6;
        googleBtn.setBounds(p,                  38, bw, 24);
        ytBtn.setBounds    (p + (bw + 4) * 1,   38, bw, 24);
        scBtn.setBounds    (p + (bw + 4) * 2,   38, bw, 24);
        wideBtn.setBounds  (p + (bw + 4) * 3,   38, bw, 24);
        uaBtn.setBounds    (p + (bw + 4) * 4,   38, bw, 24);
        dinoBtn.setBounds  (p + (bw + 4) * 5,   38, w - p - (p + (bw + 4) * 5), 24);

        auto contentArea = juce::Rectangle<int>(4, 68, w - 8, std::max(40, getHeight() - 72));
        dinoGame.setBounds(contentArea);
       #if JUCE_WEB_BROWSER
        if (webView) webView->setBounds(contentArea);
       #endif
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        OS14Glass::fillGlassPanel(g, b, 16.0f, juce::Colour(0xff0b101b), 0.92f);

        auto contentArea = juce::Rectangle<float>(4.0f, 68.0f, static_cast<float>(getWidth()) - 8.0f,
                                                  static_cast<float>(getHeight()) - 72.0f);
        g.setColour(juce::Colour(0xff06090f));
        g.fillRoundedRectangle(contentArea, 10.0f);

       #if !JUCE_WEB_BROWSER
        if (!showDino)
        {
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
            g.drawFittedText("Enable JUCE_WEB_BROWSER=1 + WebView2 in CMakeLists.txt to browse Google & YouTube!\n\nTap 'Dino' above to play offline Chrome Dino.",
                             contentArea.reduced(18.0f).toNearestInt(), juce::Justification::centred, 5);
        }
       #else
        if (!showDino && !webView)
        {
            g.setColour(juce::Colour(0xff38bdf8));
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText("Booting Chromium WebView2 Engine...", contentArea.toNearestInt(), juce::Justification::centred);
        }
       #endif
    }

private:
   #if JUCE_WEB_BROWSER
    class TrapWebView : public juce::WebBrowserComponent
    {
    public:
        TrapWebView(const juce::WebBrowserComponent::Options& opts,
                    std::function<void(const juce::String&)> onUrlChangedCb)
            : juce::WebBrowserComponent(opts), onUrlChanged(std::move(onUrlChangedCb)) {}

        bool pageAboutToLoad(const juce::String& newURL) override
        {
            if (newURL.startsWithIgnoreCase("http://") || newURL.startsWithIgnoreCase("https://"))
                if (onUrlChanged) onUrlChanged(newURL);
            return true;
        }

        void newWindowAttemptingToLoad(const juce::String& newURL) override
        {
            // Keep links & video popups inside the TrapPhone screen!
            if (newURL.isNotEmpty()) goToURL(newURL);
        }

    private:
        std::function<void(const juce::String&)> onUrlChanged;
    };

    static juce::WebBrowserComponent::Options makeWebOptions(bool useMobileAgent)
    {
        auto dataDir = juce::File::getSpecialLocation(juce::File::SpecialLocationType::tempDirectory)
                           .getChildFile("TrapPhone_WebView2_Profile");
        dataDir.createDirectory();

        auto opts = juce::WebBrowserComponent::Options{}
            .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withWinWebView2Options(
                juce::WebBrowserComponent::Options::WinWebView2{}
                    .withUserDataFolder(dataDir)
                    .withStatusBarDisabled()
                    .withBackgroundColour(juce::Colour(0xff06090f)));

        if (useMobileAgent)
            opts = opts.withUserAgent("Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Mobile/15E148 Safari/604.1");

        return opts;
    }

    void ensureBrowserCreated()
    {
        if (!webView) rebuildBrowser(currentUrl);
    }

    void rebuildBrowser(const juce::String& startUrl)
    {
        webView.reset();
        webView = std::make_unique<TrapWebView>(
            makeWebOptions(mobileAgent),
            [this](const juce::String& u)
            {
                currentUrl = u;
                if (!urlBar.hasKeyboardFocus(true))
                    urlBar.setText(u, false);
            });
        addAndMakeVisible(*webView);
        webView->setVisible(appActive && !showDino);
        resized();
        webView->goToURL(startUrl.isNotEmpty() ? startUrl : juce::String("https://www.google.com"));
    }
   #else
    void ensureBrowserCreated() {}
    void rebuildBrowser(const juce::String&) {}
   #endif

    void navigateToInput(const juce::String& raw)
    {
        auto t = raw.trim();
        if (t.isEmpty()) return;

        juce::String target;
        if (t.startsWithIgnoreCase("http://") || t.startsWithIgnoreCase("https://"))
            target = t;
        else if (t.containsChar('.') && !t.containsChar(' '))
            target = "https://" + t;
        else
            target = "https://www.google.com/search?q=" + juce::URL::addEscapeChars(t, true);

        showDino = false;
        syncMode();
        navigateToUrl(target);
    }

    void navigateToUrl(const juce::String& url)
    {
        currentUrl = url;
        urlBar.setText(url, false);
        ensureBrowserCreated();
       #if JUCE_WEB_BROWSER
        if (webView) webView->goToURL(url);
       #endif
    }

    void syncMode()
    {
        dinoGame.setVisible(showDino);
       #if JUCE_WEB_BROWSER
        if (webView) webView->setVisible(appActive && !showDino);
       #endif
        dinoBtn.setColour(juce::TextButton::buttonColourId, showDino ? juce::Colour(0xfff59e0b) : juce::Colour(0xff16a34a));
        repaint();
    }

    GoogolDinoApp dinoGame;
    std::function<void(bool)> onToggleLandscape;
   #if JUCE_WEB_BROWSER
    std::unique_ptr<TrapWebView> webView;
   #endif

    juce::String currentUrl = "https://www.google.com";
    bool appActive = false, showDino = false, landscapeMode = false, mobileAgent = true;

    juce::TextButton backBtn, fwdBtn, reloadBtn, goBtn;
    juce::TextButton googleBtn, ytBtn, scBtn, wideBtn, uaBtn, dinoBtn;
    juce::TextEditor urlBar;
};
