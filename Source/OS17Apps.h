#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <functional>

// ==============================================================================
// 1. Stocks App (Live LUFS, 808 Sub, Width & Clipping Candlestick Ticker)
// ==============================================================================
class StocksApp : public juce::Component
{
public:
    struct Candle
    {
        float open = 0.5f, high = 0.6f, low = 0.4f, close = 0.55f;
        bool healthy = true; // green = breathing dynamics, red = brickwalled/clipping
    };

    explicit StocksApp(OS14State& s) : st(s)
    {
        const char* names[4] = { "$LUFS", "$808", "$WIDE", "$CLIP" };
        for (int i = 0; i < 4; ++i)
        {
            tickerBtns[i].setButtonText(names[i]);
            tickerBtns[i].onClick = [this, i] { activeTicker = i; resetCandles(); repaint(); };
            addAndMakeVisible(tickerBtns[i]);
        }
        resetCandles();
    }

    void resetCandles()
    {
        candles.clear();
        for (int i = 0; i < 24; ++i)
            candles.push_back({ 0.45f, 0.52f, 0.38f, 0.48f, true });
        curCandle = { 0.48f, 0.48f, 0.48f, 0.48f, true };
        subTick = 0;
    }

    void tick()
    {
        const float lufs  = st.liveLufs.load(std::memory_order_relaxed);
        const float sub   = st.liveSubEnergy.load(std::memory_order_relaxed);
        const float width = st.liveStereoWidth.load(std::memory_order_relaxed);
        const float clip  = st.liveClipRate.load(std::memory_order_relaxed);

        float normVal = 0.5f;
        bool isHealthy = true;

        if (activeTicker == 0) // $LUFS (-48..-2 dB)
        {
            normVal = juce::jlimit(0.05f, 0.98f, (lufs + 48.0f) / 46.0f);
            isHealthy = (lufs < -6.5f && clip < 0.02f);
        }
        else if (activeTicker == 1) // $808 (Sub energy)
        {
            normVal = juce::jlimit(0.05f, 0.98f, sub * 1.4f);
            isHealthy = (sub < 0.78f && clip < 0.02f);
        }
        else if (activeTicker == 2) // $WIDE (Stereo width)
        {
            normVal = juce::jlimit(0.05f, 0.98f, width);
            isHealthy = (width >= 0.15f && width <= 0.92f);
        }
        else // $CLIP (Brickwall stress — higher = red crash)
        {
            normVal = juce::jlimit(0.05f, 0.98f, 1.0f - clip * 2.5f);
            isHealthy = (clip < 0.015f);
        }

        curCandle.high  = std::max(curCandle.high, normVal);
        curCandle.low   = std::min(curCandle.low,  normVal);
        curCandle.close = normVal;
        curCandle.healthy = isHealthy && (curCandle.close >= curCandle.open - 0.08f);

        if (++subTick >= 6)
        {
            subTick = 0;
            candles.push_back(curCandle);
            if (candles.size() > 28) candles.pop_front();
            curCandle = { normVal, normVal, normVal, normVal, isHealthy };
        }
        repaint();
    }

    void resized() override
    {
        const int bw = (getWidth() - 28 - 18) / 4;
        for (int i = 0; i < 4; ++i)
            tickerBtns[i].setBounds(14 + i * (bw + 6), 44, bw, 28);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.fillAll(juce::Colour(0xff06080f));

        const float lufs  = st.liveLufs.load(std::memory_order_relaxed);
        const float sub   = st.liveSubEnergy.load(std::memory_order_relaxed);
        const float width = st.liveStereoWidth.load(std::memory_order_relaxed);
        const float clip  = st.liveClipRate.load(std::memory_order_relaxed);

        for (int i = 0; i < 4; ++i)
            tickerBtns[i].setColour(juce::TextButton::buttonColourId,
                                    i == activeTicker ? juce::Colour(0xff2563eb) : juce::Colour(0xff141824));

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        g.drawText("STOCKS — LIVE MIX TICKER", 14, 12, getWidth() - 28, 22, juce::Justification::centred);

        // Big ticker readout
        juce::String readout, sentiment;
        bool bull = true;
        if (activeTicker == 0)
        {
            readout = juce::String(lufs, 1) + " LUFS";
            bull = (lufs < -6.5f && clip < 0.02f);
            sentiment = bull ? "BULLISH DYNAMICS  (+BREATHING)" : "CRASH WARNING  (BRICKWALLED!)";
        }
        else if (activeTicker == 1)
        {
            readout = juce::String(static_cast<int>(sub * 100.0f)) + "% SUB";
            bull = (sub < 0.78f);
            sentiment = bull ? "CLEAN 808 HEADROOM" : "SUB OVERLOAD  (CHECK MONO)";
        }
        else if (activeTicker == 2)
        {
            readout = juce::String(static_cast<int>(width * 100.0f)) + "% WIDE";
            bull = (width >= 0.15f && width <= 0.92f);
            sentiment = bull ? "BALANCED STEREO FIELD" : (width < 0.15f ? "NARROW MONO" : "PHASE RISK (TOO WIDE)");
        }
        else
        {
            readout = juce::String(clip * 100.0f, 1) + "% CLIP";
            bull = (clip < 0.015f);
            sentiment = bull ? "ZERO CLIPPING  (CLEAN)" : "REDLINE CRASH  (LIMITER HIT!)";
        }

        const auto accent = bull ? juce::Colour(0xff22c55e) : juce::Colour(0xffef4444);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(28.0f, juce::Font::bold));
        g.drawText(readout, 16, 84, getWidth() - 32, 34, juce::Justification::left);
        g.setColour(accent);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(sentiment, 16, 118, getWidth() - 32, 18, juce::Justification::left);

        // Liquid Glass Candlestick Chart Box
        auto chart = juce::Rectangle<float>(14.0f, 146.0f, b.getWidth() - 28.0f, b.getHeight() - 252.0f);
        OS14Glass::fillGlassPanel(g, chart, 16.0f, juce::Colour(0xff0b1220), 0.78f);

        g.setColour(juce::Colours::white.withAlpha(0.07f));
        for (int i = 1; i < 4; ++i)
            g.drawHorizontalLine(static_cast<int>(chart.getY() + chart.getHeight() * i / 4.0f), chart.getX() + 6.0f, chart.getRight() - 6.0f);

        const int total = static_cast<int>(candles.size()) + 1;
        const float slotW = (chart.getWidth() - 20.0f) / static_cast<float>(std::max(1, total));
        const float bodyW = std::max(4.0f, slotW * 0.62f);

        auto drawCandle = [&](int idx, const Candle& c)
        {
            const float x = chart.getX() + 10.0f + idx * slotW + slotW * 0.5f;
            const float yHigh  = chart.getBottom() - 12.0f - c.high  * (chart.getHeight() - 24.0f);
            const float yLow   = chart.getBottom() - 12.0f - c.low   * (chart.getHeight() - 24.0f);
            const float yOpen  = chart.getBottom() - 12.0f - c.open  * (chart.getHeight() - 24.0f);
            const float yClose = chart.getBottom() - 12.0f - c.close * (chart.getHeight() - 24.0f);

            const auto col = c.healthy ? juce::Colour(0xff22c55e) : juce::Colour(0xffef4444);
            g.setColour(col.withAlpha(0.85f));
            g.drawVerticalLine(static_cast<int>(x), yHigh, yLow);

            const float topY = std::min(yOpen, yClose);
            const float bh = std::max(3.0f, std::abs(yClose - yOpen));
            g.setColour(col);
            g.fillRoundedRectangle(x - bodyW * 0.5f, topY, bodyW, bh, 2.0f);
        };

        for (int i = 0; i < static_cast<int>(candles.size()); ++i)
            drawCandle(i, candles[static_cast<size_t>(i)]);
        drawCandle(static_cast<int>(candles.size()), curCandle);

        // Bottom 4-Ticker Mini Portfolio Strip
        auto strip = juce::Rectangle<float>(14.0f, chart.getBottom() + 12.0f, b.getWidth() - 28.0f, 82.0f);
        OS14Glass::fillGlassPanel(g, strip, 14.0f, juce::Colour(0xff0f172a), 0.72f);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        const float hw = strip.getWidth() * 0.5f;
        auto drawRow = [&](float rx, float ry, const juce::String& k, const juce::String& v, bool ok)
        {
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.drawText(k, static_cast<int>(rx), static_cast<int>(ry), 70, 20, juce::Justification::left);
            g.setColour(ok ? juce::Colour(0xff4ade80) : juce::Colour(0xfff87171));
            g.drawText(v, static_cast<int>(rx + 56), static_cast<int>(ry), 86, 20, juce::Justification::right);
        };
        drawRow(strip.getX() + 12.0f,      strip.getY() + 14.0f, "$LUFS", juce::String(lufs, 1) + " dB", lufs < -6.5f);
        drawRow(strip.getX() + hw + 6.0f,  strip.getY() + 14.0f, "$808",  juce::String(static_cast<int>(sub * 100.0f)) + "%", sub < 0.78f);
        drawRow(strip.getX() + 12.0f,      strip.getY() + 46.0f, "$WIDE", juce::String(static_cast<int>(width * 100.0f)) + "%", width >= 0.15f);
        drawRow(strip.getX() + hw + 6.0f,  strip.getY() + 46.0f, "$CLIP", juce::String(clip * 100.0f, 1) + "%", clip < 0.015f);
    }

private:
    OS14State& st;
    juce::TextButton tickerBtns[4];
    int activeTicker = 0, subTick = 0;
    std::deque<Candle> candles;
    Candle curCandle;
};

// ==============================================================================
// 2. Swipable Liquid Glass Home Screen Widget Stack (Macros / Spectrum / Clout)
// ==============================================================================
class OS17HomeWidgetStack : public juce::Component
{
public:
    OS17HomeWidgetStack(juce::AudioProcessorValueTreeState& state,
                        OS14State& osState,
                        std::function<int()> followersCb,
                        std::function<juce::String()> tierCb,
                        std::function<void(float*, int)> scopeMonoCb,
                        std::function<std::pair<float, float>()> peaksCb,
                        std::function<void()> openInstaCb,
                        std::function<void()> openPorkiCb)
        : apvts(state), st(osState),
          getFollowers(std::move(followersCb)), getTier(std::move(tierCb)),
          fetchScopeMono(std::move(scopeMonoCb)), getPeaks(std::move(peaksCb)),
          onOpenInsta(std::move(openInstaCb)), onOpenPorki(std::move(openPorkiCb))
    {
        auto setupMiniKnob = [this](juce::Slider& s, const juce::String& name, juce::Colour col, double minV, double maxV, double defV)
        {
            s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            s.setRange(minV, maxV, 0.01);
            s.setValue(defV, juce::dontSendNotification);
            s.setColour(juce::Slider::rotarySliderFillColourId, col);
            s.setTooltip(name);
            addChildComponent(s);
        };

        // 4 Custom Global Macro Knobs right on the Home Screen
        setupMiniKnob(driveKnob, "DRIVE", juce::Colour(0xfff97316), 0.0, 1.0, 0.0);
        driveKnob.onValueChange = [this]
        {
            const float v = static_cast<float>(driveKnob.getValue());
            if (auto* onP = apvts.getParameter("sat_on")) onP->setValueNotifyingHost(v > 0.03f ? 1.0f : 0.0f);
            if (auto* dP  = apvts.getParameter("sat_drive")) dP->setValueNotifyingHost(dP->convertTo0to1(v));
        };

        setupMiniKnob(spaceKnob, "SPACE", juce::Colour(0xff38bdf8), 0.0, 1.0, 0.0);
        spaceKnob.onValueChange = [this]
        {
            const float v = static_cast<float>(spaceKnob.getValue());
            if (auto* onP = apvts.getParameter("sm_on")) onP->setValueNotifyingHost(v > 0.03f ? 1.0f : 0.0f);
            if (auto* mP  = apvts.getParameter("sm_mix")) mP->setValueNotifyingHost(mP->convertTo0to1(v));
        };

        setupMiniKnob(mixKnob, "MIX", juce::Colour(0xff22c55e), 0.0, 1.0, 1.0);
        mixKnob.onValueChange = [this]
        {
            st.parallelMix.store(static_cast<float>(mixKnob.getValue()));
        };

        setupMiniKnob(airKnob, "AIR", juce::Colour(0xffc084fc), 0.0, 1.0, 0.5);
        airKnob.onValueChange = [this]
        {
            st.brightness.store(static_cast<float>(airKnob.getValue()));
        };

        prevBtn.setButtonText("<");
        prevBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.10f));
        prevBtn.onClick = [this] { setWidgetPage((widgetPage + 2) % 3); };
        addAndMakeVisible(prevBtn);

        nextBtn.setButtonText(">");
        nextBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white.withAlpha(0.10f));
        nextBtn.onClick = [this] { setWidgetPage((widgetPage + 1) % 3); };
        addAndMakeVisible(nextBtn);

        porkiBtn.setButtonText("Hey Porki");
        porkiBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0x88a855f7));
        porkiBtn.onClick = [this] { if (onOpenPorki) onOpenPorki(); };
        addChildComponent(porkiBtn);

        instaBtn.setButtonText("Open InstaMix");
        instaBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0x88dd2a7b));
        instaBtn.onClick = [this] { if (onOpenInsta) onOpenInsta(); };
        addChildComponent(instaBtn);

        setWidgetPage(0);
    }

    int getWidgetPage() const { return widgetPage; }

    void syncFromState()
    {
        const bool satOn = apvts.getRawParameterValue("sat_on")->load() > 0.5f;
        driveKnob.setValue(satOn ? apvts.getRawParameterValue("sat_drive")->load() : 0.0f, juce::dontSendNotification);
        const bool smOn = apvts.getRawParameterValue("sm_on")->load() > 0.5f;
        spaceKnob.setValue(smOn ? apvts.getRawParameterValue("sm_mix")->load() : 0.0f, juce::dontSendNotification);
        mixKnob.setValue(st.parallelMix.load(), juce::dontSendNotification);
        airKnob.setValue(st.brightness.load(), juce::dontSendNotification);
    }

    void setWidgetPage(int p)
    {
        widgetPage = juce::jlimit(0, 2, p);
        const bool isMacro = (widgetPage == 0);
        const bool isClout = (widgetPage == 2);
        driveKnob.setVisible(isMacro); spaceKnob.setVisible(isMacro);
        mixKnob.setVisible(isMacro);   airKnob.setVisible(isMacro);
        porkiBtn.setVisible(isClout);  instaBtn.setVisible(isClout);
        if (isMacro) syncFromState();
        repaint();
    }

    void tickSpectrum()
    {
        if (widgetPage != 1) return;
        std::array<float, 64> mono {};
        if (fetchScopeMono) fetchScopeMono(mono.data(), 64);
        for (int b = 0; b < 20; ++b)
        {
            float sum = 0.0f;
            for (int k = 0; k < 3; ++k) sum += std::abs(mono[static_cast<size_t>((b * 3 + k) % 64)]);
            const float target = juce::jlimit(0.05f, 1.0f, (sum / 3.0f) * 2.2f);
            bars[static_cast<size_t>(b)] = bars[static_cast<size_t>(b)] * 0.65f + target * 0.35f;
        }
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override { swipeStartX = e.position.x; }
    void mouseUp(const juce::MouseEvent& e) override
    {
        const float dx = e.position.x - swipeStartX;
        if (dx < -35.0f) setWidgetPage((widgetPage + 1) % 3);
        else if (dx > 35.0f) setWidgetPage((widgetPage + 2) % 3);
    }

    void resized() override
    {
        prevBtn.setBounds(6, getHeight() / 2 - 12, 18, 24);
        nextBtn.setBounds(getWidth() - 24, getHeight() / 2 - 12, 18, 24);

        const int kw = 54, kh = 46, startX = 34, gap = (getWidth() - 68 - kw * 4) / 3;
        driveKnob.setBounds(startX, 18, kw, kh);
        spaceKnob.setBounds(startX + (kw + gap), 18, kw, kh);
        mixKnob.setBounds(startX + (kw + gap) * 2, 18, kw, kh);
        airKnob.setBounds(startX + (kw + gap) * 3, 18, kw, kh);

        instaBtn.setBounds(getWidth() - 124, 16, 94, 24);
        porkiBtn.setBounds(getWidth() - 124, 44, 94, 24);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        OS14Glass::fillGlassPanel(g, b, 20.0f, juce::Colour(0xff111827), 0.62f);

        if (widgetPage == 0)
        {
            g.setColour(juce::Colours::white.withAlpha(0.70f));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("MACRO WIDGET  (SWIPE FOR SPECTRUM / CLOUT)", 24, 4, getWidth() - 48, 14, juce::Justification::centred);
            const char* lbls[4] = { "DRIVE", "SPACE", "MIX", "AIR" };
            const int kw = 54, startX = 34, gap = (getWidth() - 68 - kw * 4) / 3;
            g.setColour(juce::Colours::white.withAlpha(0.88f));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            for (int i = 0; i < 4; ++i)
                g.drawText(lbls[i], startX + i * (kw + gap), 62, kw, 14, juce::Justification::centred);
        }
        else if (widgetPage == 1)
        {
            g.setColour(juce::Colour(0xff38bdf8));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("LIVE SPECTRUM  •  " + juce::String(st.liveLufs.load(), 1) + " LUFS", 26, 6, getWidth() - 52, 14, juce::Justification::centred);

            const float sx = 30.0f, sw = b.getWidth() - 60.0f, bw = sw / 20.0f;
            for (int i = 0; i < 20; ++i)
            {
                const float bh = bars[static_cast<size_t>(i)] * 42.0f;
                const auto col = juce::Colour::fromHSV(0.55f - i * 0.02f, 0.78f, 0.96f, 0.92f);
                g.setColour(col);
                g.fillRoundedRectangle(sx + i * bw, 66.0f - bh, bw - 3.0f, bh, 2.0f);
            }
            auto [pL, pR] = getPeaks ? getPeaks() : std::make_pair(0.0f, 0.0f);
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.fillRoundedRectangle(30.0f, 70.0f, sw, 4.0f, 2.0f);
            g.setColour(std::max(pL, pR) > 0.98f ? juce::Colour(0xffef4444) : juce::Colour(0xff22c55e));
            g.fillRoundedRectangle(30.0f, 70.0f, sw * juce::jlimit(0.0f, 1.0f, std::max(pL, pR)), 4.0f, 2.0f);
        }
        else
        {
            g.setColour(juce::Colour(0xfff472b6));
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText("INSTAMIX CLOUT TRACKER", 28, 8, 175, 14, juce::Justification::left);
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
            g.drawText(juce::String(getFollowers ? getFollowers() : 12) + " Followers", 28, 24, 180, 24, juce::Justification::left);
            g.setColour(juce::Colour(0xff38bdf8));
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("Tier: " + (getTier ? getTier() : juce::String("ROOKIE")), 28, 50, 180, 16, juce::Justification::left);
        }

        // Mini page dots at bottom center
        const float dcx = b.getCentreX();
        for (int i = 0; i < 3; ++i)
        {
            g.setColour(juce::Colours::white.withAlpha(i == widgetPage ? 0.95f : 0.28f));
            g.fillEllipse(dcx - 10.0f + i * 8.0f, b.getBottom() - 7.5f, 4.5f, 4.5f);
        }
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    OS14State& st;
    std::function<int()> getFollowers;
    std::function<juce::String()> getTier;
    std::function<void(float*, int)> fetchScopeMono;
    std::function<std::pair<float, float>()> getPeaks;
    std::function<void()> onOpenInsta, onOpenPorki;

    int widgetPage = 0;
    float swipeStartX = 0.0f;
    std::array<float, 20> bars {};
    juce::Slider driveKnob, spaceKnob, mixKnob, airKnob;
    juce::TextButton prevBtn, nextBtn, porkiBtn, instaBtn;
};
