#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <functional>

// ==============================================================================
// Porq-Q 4 Pro - Flagship FabFilter Pro-Q 4 Studio Replica (Zero-Lag Cached UI)
// Exact Pro-Q 4 Dark Charcoal Aesthetic, Dual Pre/Post + Tilt FFT, Freeze,
// Piano Keyboard Ruler, Exact Analytical Biquad Curves, Curve-Click Band Creation,
// Mouse-Wheel Q Control, & Authentic Floating Bottom Band HUD Pill.
// ==============================================================================
class PorqQ4ProComponent : public juce::Component
{
public:
    static constexpr int NumBands = 8;
    static constexpr int FftN     = 1024;
    static constexpr int HalfN    = FftN / 2;

    PorqQ4ProComponent(juce::AudioProcessorValueTreeState& state,
                       std::function<void(float*, float*)> copyPrePostFftCb,
                       std::function<std::pair<float, float>()> getPeaksCb,
                       std::function<double()> getSampleRateCb,
                       std::function<void()> onBackCb)
        : apvts(state),
          copyPrePostFft(std::move(copyPrePostFftCb)),
          getPeaks(std::move(getPeaksCb)),
          getSampleRate(std::move(getSampleRateCb)),
          onBack(std::move(onBackCb))
    {
        for (int i = 0; i < FftN; ++i)
            hannWin[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(FftN - 1)));

        smoothPreDb.fill(-96.0f);
        smoothPostDb.fill(-96.0f);
        peakHoldDb.fill(-96.0f);
    }

    void tick()
    {
        if (!isVisible()) return;
        if (!analyzerFrozen && copyPrePostFft)
        {
            copyPrePostFft(rawPre.data(), rawPost.data());
            computeSpectrum(rawPre, smoothPreDb, false);
            computeSpectrum(rawPost, smoothPostDb, true);
        }
        if (getPeaks)
        {
            auto [pL, pR] = getPeaks();
            meterL = std::max(pL, meterL * 0.86f);
            meterR = std::max(pR, meterR * 0.86f);
        }
        repaint();
    }

    void resized() override
    {
        bgCacheValid = false;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        hoverPos = e.position;
        hoverBand = findNodeNear(e.position, 18.0f);
        if (hoverBand >= 0) setMouseCursor(juce::MouseCursor::PointingHandCursor);
        else if (plotRect().contains(e.position)) setMouseCursor(juce::MouseCursor::CrosshairCursor);
        else setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hoverBand = -1;
        hoverPos = { -100.0f, -100.0f };
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto pos = e.position;

        // 1. Bottom Status Bar Controls
        if (handleBottomBarClick(pos)) return;

        // 2. Floating Band HUD Controls (if a band is selected)
        if (selectedBand >= 0 && getBandEnabled(selectedBand) && hudRect().contains(pos))
        {
            if (handleHudMouseDown(pos)) return;
        }

        // 3. Band Node Hit Test
        const int hit = findNodeNear(pos, 18.0f);
        if (hit >= 0)
        {
            selectedBand = hit;
            if (e.mods.isRightButtonDown())
            {
                const int nextShape = (getBandShape(hit) + 1) % 7;
                setParamChoice("eq_t" + juce::String(hit), nextShape);
                repaint();
                return;
            }
            dragMode = DragNode;
            dragStartPos = pos;
            repaint();
            return;
        }

        // 4. Piano Keyboard Click -> Jump selected band frequency to exact musical note!
        if (showPiano && pianoRect().contains(pos) && selectedBand >= 0 && getBandEnabled(selectedBand))
        {
            const float freq = xToFreq(pos.x);
            setParamFloat("eq_f" + juce::String(selectedBand), freq);
            repaint();
            return;
        }

        // 5. Click on Plot Canvas: Spawn band if clicking near the master EQ curve, or deselect
        if (plotRect().contains(pos))
        {
            const float curveY = dbToY(evalTotalDbAt(xToFreq(pos.x), getSafeSr()));
            if (std::abs(pos.y - curveY) < 16.0f)
            {
                spawnOrMoveBandAt(pos);
                return;
            }
            selectedBand = -1;
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (plotRect().contains(e.position) && !(selectedBand >= 0 && hudRect().contains(e.position)))
            spawnOrMoveBandAt(e.position);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragMode == DragNode && selectedBand >= 0)
        {
            const float freq = juce::jlimit(20.0f, 20000.0f, xToFreq(e.position.x));
            const float gain = juce::jlimit(-30.0f, 30.0f, yToDb(e.position.y));
            const juce::String idx(selectedBand);
            setParamFloat("eq_f" + idx, freq);
            setParamFloat("eq_g" + idx, gain);
            repaint();
        }
        else if (dragMode == DragHudGain && selectedBand >= 0)
        {
            const float delta = (dragStartPos.y - e.position.y) * 0.22f;
            setParamFloat("eq_g" + juce::String(selectedBand), juce::jlimit(-30.0f, 30.0f, dragStartVal + delta));
            repaint();
        }
        else if (dragMode == DragHudFreq && selectedBand >= 0)
        {
            const float delta = (dragStartPos.y - e.position.y) * 0.014f;
            const float newFreq = juce::jlimit(20.0f, 20000.0f, dragStartVal * std::pow(2.0f, delta));
            setParamFloat("eq_f" + juce::String(selectedBand), newFreq);
            repaint();
        }
        else if (dragMode == DragHudQ && selectedBand >= 0)
        {
            const float delta = (dragStartPos.y - e.position.y) * 0.018f;
            const float newQ = juce::jlimit(0.1f, 18.0f, dragStartVal * std::pow(2.0f, delta));
            setParamFloat("eq_q" + juce::String(selectedBand), newQ);
            repaint();
        }
        else if (dragMode == DragOutputGain)
        {
            const float delta = (dragStartPos.y - e.position.y) * 0.18f;
            setParamFloat("eq_out", juce::jlimit(-24.0f, 24.0f, dragStartVal + delta));
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragMode = DragNone;
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        (void)e;
        const int target = (hoverBand >= 0) ? hoverBand : selectedBand;
        if (target >= 0 && getBandEnabled(target))
        {
            const float curQ = getBandQ(target);
            const float nextQ = juce::jlimit(0.1f, 18.0f, curQ * std::pow(1.18f, wheel.deltaY * 4.0f));
            setParamFloat("eq_q" + juce::String(target), nextQ);
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        if (!bgCacheValid || bgCache.getWidth() != getWidth() || bgCache.getHeight() != getHeight())
            rebuildBgCache();

        // 1. Instant blit of cached charcoal Pro-Q 4 grid + piano keyboard (0% CPU!)
        g.drawImageAt(bgCache, 0, 0);

        const auto plot = plotRect();
        const double sr = getSafeSr();
        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;

        {
            juce::Graphics::ScopedSaveState clipState(g);
            g.reduceClipRegion(plot.toNearestInt());

            // 2. Real-Time Dual Pre & Post FFT Spectrum Analyzer (+4.5 dB/oct Pro-Q 4 Tilt)
            if (showPreSpec)  drawSpectrumPath(g, plot, smoothPreDb, juce::Colour(0x3864748b), juce::Colour(0x6694a3b8), false);
            if (showPostSpec) drawSpectrumPath(g, plot, smoothPostDb, juce::Colour(0x40d97706), juce::Colour(0xccfbbf24), true);
            if (showPostSpec) drawPeakHoldTrace(g, plot, peakHoldDb, juce::Colour(0x66fde047));

            // 3. Per-Band Translucent Colored Response Fills & Master Golden-Yellow Pro-Q 4 Curve
            const int numSteps = 220;
            std::array<float, 221> totalDb {};
            totalDb.fill(0.0f);

            const float zeroY = dbToY(0.0f);

            for (int b = 0; b < NumBands; ++b)
            {
                if (!getBandEnabled(b)) continue;
                const auto bCol = bandColour(b);
                const bool isSel = (b == selectedBand);

                juce::Path bandFill, bandLine;
                bandFill.startNewSubPath(plot.getX(), zeroY);
                for (int i = 0; i <= numSteps; ++i)
                {
                    const float frac = static_cast<float>(i) / static_cast<float>(numSteps);
                    const float x = plot.getX() + frac * plot.getWidth();
                    const float freq = 20.0f * std::pow(1000.0f, frac);
                    const float db = evalBandDb(b, freq, sr);
                    totalDb[static_cast<size_t>(i)] += db;
                    const float y = dbToY(db);
                    bandFill.lineTo(x, y);
                    if (i == 0) bandLine.startNewSubPath(x, y); else bandLine.lineTo(x, y);
                }
                bandFill.lineTo(plot.getRight(), zeroY);
                bandFill.closeSubPath();

                g.setColour(bCol.withAlpha(isSel ? 0.24f : 0.11f));
                g.fillPath(bandFill);
                if (isSel)
                {
                    g.setColour(bCol.withAlpha(0.75f));
                    g.strokePath(bandLine, juce::PathStrokeType(1.4f));
                }
            }

            // Master Golden-Yellow Summation Curve (Iconic Pro-Q 4 Glow!)
            juce::Path masterCurve, masterFill;
            masterFill.startNewSubPath(plot.getX(), zeroY);
            for (int i = 0; i <= numSteps; ++i)
            {
                const float frac = static_cast<float>(i) / static_cast<float>(numSteps);
                const float x = plot.getX() + frac * plot.getWidth();
                const float y = dbToY(eqOn ? totalDb[static_cast<size_t>(i)] : 0.0f);
                masterFill.lineTo(x, y);
                if (i == 0) masterCurve.startNewSubPath(x, y); else masterCurve.lineTo(x, y);
            }
            masterFill.lineTo(plot.getRight(), zeroY);
            masterFill.closeSubPath();

            const auto curveCol = eqOn ? juce::Colour(0xfffacc15) : juce::Colour(0xff64748b);
            g.setColour(curveCol.withAlpha(0.11f));
            g.fillPath(masterFill);
            g.setColour(curveCol.withAlpha(0.26f));
            g.strokePath(masterCurve, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(curveCol);
            g.strokePath(masterCurve, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Hover Ghost Preview Dot on Master Curve
            if (hoverBand < 0 && plot.contains(hoverPos) && !(selectedBand >= 0 && hudRect().contains(hoverPos)))
            {
                const float hf = xToFreq(hoverPos.x);
                const float cy = dbToY(eqOn ? evalTotalDbAt(hf, sr) : 0.0f);
                if (std::abs(hoverPos.y - cy) < 18.0f)
                {
                    g.setColour(juce::Colour(0xfffacc15).withAlpha(0.35f));
                    g.fillEllipse(hoverPos.x - 9.0f, cy - 9.0f, 18.0f, 18.0f);
                    g.setColour(juce::Colours::white);
                    g.fillEllipse(hoverPos.x - 3.5f, cy - 3.5f, 7.0f, 7.0f);
                }
            }

            // 4. Band Nodes (Glowing Pro-Q 4 Numbered Discs + Q-Width Halo)
            for (int b = 0; b < NumBands; ++b)
            {
                if (!getBandEnabled(b)) continue;
                const float nx = freqToX(getBandFreq(b));
                const float ny = dbToY(getBandGain(b));
                const auto col = bandColour(b);
                const bool isSel = (b == selectedBand);
                const bool isHov = (b == hoverBand);

                if (isSel || isHov)
                {
                    g.setColour(col.withAlpha(isSel ? 0.30f : 0.18f));
                    g.fillEllipse(nx - 17.0f, ny - 17.0f, 34.0f, 34.0f);
                    g.setColour(juce::Colours::white.withAlpha(0.75f));
                    g.drawEllipse(nx - 11.5f, ny - 11.5f, 23.0f, 23.0f, 1.4f);
                }

                g.setColour(juce::Colours::black.withAlpha(0.65f));
                g.fillEllipse(nx - 9.0f, ny - 8.0f, 18.0f, 18.0f);
                g.setColour(eqOn ? col : juce::Colour(0xff475569));
                g.fillEllipse(nx - 8.5f, ny - 8.5f, 17.0f, 17.0f);
                g.setColour(juce::Colours::white.withAlpha(isSel ? 0.98f : 0.65f));
                g.drawEllipse(nx - 8.5f, ny - 8.5f, 17.0f, 17.0f, isSel ? 1.8f : 1.0f);

                g.setColour(juce::Colour(0xff090b10));
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                g.drawText(juce::String(b + 1), static_cast<int>(nx - 8), static_cast<int>(ny - 8), 16, 16, juce::Justification::centred);

                // Floating Tooltip for Dragged/Hovered Node
                if (isHov || (isSel && dragMode == DragNode))
                {
                    const float f = getBandFreq(b);
                    const float gd = getBandGain(b);
                    const float qv = getBandQ(b);
                    const auto fStr = (f >= 1000.0f) ? (juce::String(f * 0.001f, 2) + " kHz") : (juce::String(static_cast<int>(f)) + " Hz");
                    const auto tip = fStr + "  " + (gd >= 0.0f ? "+" : "") + juce::String(gd, 1) + " dB  Q " + juce::String(qv, 2) + "  " + freqToNote(f);
                    const float tw = 196.0f, th = 22.0f;
                    const float tx = juce::jlimit(plot.getX() + 6.0f, plot.getRight() - tw - 6.0f, nx - tw * 0.5f);
                    const float ty = (ny > plot.getY() + 34.0f) ? (ny - 34.0f) : (ny + 18.0f);
                    g.setColour(juce::Colour(0xe80d111a));
                    g.fillRoundedRectangle(tx, ty, tw, th, 6.0f);
                    g.setColour(col.withAlpha(0.8f));
                    g.drawRoundedRectangle(tx, ty, tw, th, 6.0f, 1.0f);
                    g.setColour(juce::Colours::white);
                    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                    g.drawText(tip, static_cast<int>(tx), static_cast<int>(ty), static_cast<int>(tw), static_cast<int>(th), juce::Justification::centred);
                }
            }
        }

        // 5. Floating Pro-Q 4 Bottom Band HUD Capsule
        if (selectedBand >= 0 && getBandEnabled(selectedBand))
            drawFloatingBandHud(g, selectedBand);

        // 6. Right-Edge Vertical Stereo Output Peak Meter
        drawStereoMeter(g);

        // 7. Authentic Pro-Q 4 Bottom Status Bar
        drawBottomBar(g);
    }

private:
    enum DragMode { DragNone, DragNode, DragHudGain, DragHudFreq, DragHudQ, DragOutputGain };

    juce::Rectangle<float> plotRect() const
    {
        const float pianoH = showPiano ? 22.0f : 0.0f;
        return juce::Rectangle<float>(8.0f, 26.0f, static_cast<float>(getWidth()) - 34.0f,
                                      static_cast<float>(getHeight()) - 60.0f - pianoH);
    }

    juce::Rectangle<float> pianoRect() const
    {
        const auto p = plotRect();
        return juce::Rectangle<float>(p.getX(), p.getBottom(), p.getWidth(), 22.0f);
    }

    juce::Rectangle<float> hudRect() const
    {
        const auto p = plotRect();
        const float w = std::min(436.0f, p.getWidth() - 24.0f);
        return juce::Rectangle<float>(p.getCentreX() - w * 0.5f, p.getBottom() - 88.0f, w, 78.0f);
    }

    double getSafeSr() const { return getSampleRate ? std::max(8000.0, getSampleRate()) : 44100.0; }

    float freqToX(float freq) const
    {
        const auto p = plotRect();
        const float norm = std::log10(juce::jlimit(20.0f, 20000.0f, freq) / 20.0f) / 3.0f;
        return p.getX() + norm * p.getWidth();
    }

    float xToFreq(float x) const
    {
        const auto p = plotRect();
        const float norm = juce::jlimit(0.0f, 1.0f, (x - p.getX()) / std::max(1.0f, p.getWidth()));
        return 20.0f * std::pow(1000.0f, norm);
    }

    float dbToY(float db) const
    {
        const auto p = plotRect();
        const float norm = juce::jlimit(-1.0f, 1.0f, db / maxDbRange);
        return p.getCentreY() - norm * (p.getHeight() * 0.46f);
    }

    float yToDb(float y) const
    {
        const auto p = plotRect();
        const float norm = (p.getCentreY() - y) / std::max(1.0f, p.getHeight() * 0.46f);
        return juce::jlimit(-30.0f, 30.0f, norm * maxDbRange);
    }

    static juce::Colour bandColour(int b)
    {
        static const uint32_t cols[NumBands] = {
            0xfffacc15, 0xff38bdf8, 0xff4ade80, 0xffc084fc,
            0xfffb7185, 0xfff97316, 0xff22d3ee, 0xffa3e635
        };
        return juce::Colour(cols[b % NumBands]);
    }

    static juce::String freqToNote(float hz)
    {
        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int midi = static_cast<int>(std::round(69.0 + 12.0 * std::log2(std::max(16.0f, hz) / 440.0f)));
        return juce::String(names[((midi % 12) + 12) % 12]) + juce::String(midi / 12 - 1);
    }

    bool  getBandEnabled(int b) const { return apvts.getRawParameterValue("eq_en" + juce::String(b))->load() > 0.5f; }
    float getBandFreq(int b)    const { return apvts.getRawParameterValue("eq_f"  + juce::String(b))->load(); }
    float getBandGain(int b)    const { return apvts.getRawParameterValue("eq_g"  + juce::String(b))->load(); }
    float getBandQ(int b)       const { return apvts.getRawParameterValue("eq_q"  + juce::String(b))->load(); }
    int   getBandShape(int b)   const { return static_cast<int>(apvts.getRawParameterValue("eq_t"  + juce::String(b))->load()); }
    int   getBandSlope(int b)   const { return static_cast<int>(apvts.getRawParameterValue("eq_sl" + juce::String(b))->load()); }
    int   getBandPlace(int b)   const { return static_cast<int>(apvts.getRawParameterValue("eq_pl" + juce::String(b))->load()); }

    void setParamFloat(const juce::String& id, float val)
    {
        if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(val));
    }

    void setParamChoice(const juce::String& id, int idx)
    {
        if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(idx)));
    }

    // Exact Audio EQ Cookbook analytical transfer magnitude |H(e^jw)| in dB
    float evalBandDb(int b, float freq, double sr) const
    {
        if (!getBandEnabled(b)) return 0.0f;
        const double f0 = juce::jlimit(20.0, sr * 0.48, static_cast<double>(getBandFreq(b)));
        const double q  = std::max(0.1, static_cast<double>(getBandQ(b)));
        const double gDb = static_cast<double>(getBandGain(b));
        const int shape = getBandShape(b);
        const int slope = getBandSlope(b); // 0=12dB, 1=24dB

        const double w0 = 2.0 * juce::MathConstants<double>::pi * f0 / sr;
        const double cw0 = std::cos(w0), sw0 = std::sin(w0);
        const double A = std::pow(10.0, gDb / 40.0);
        const double alpha = sw0 / (2.0 * q);
        const double sqA2 = 2.0 * std::sqrt(A) * alpha;

        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0;
        switch (shape)
        {
            case 0: // Bell
                b0 = 1.0 + alpha * A; b1 = -2.0 * cw0; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cw0; a2 = 1.0 - alpha / A;
                break;
            case 1: // Low Shelf
                b0 = A * ((A + 1.0) - (A - 1.0) * cw0 + sqA2);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw0);
                b2 = A * ((A + 1.0) - (A - 1.0) * cw0 - sqA2);
                a0 = (A + 1.0) + (A - 1.0) * cw0 + sqA2;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw0);
                a2 = (A + 1.0) + (A - 1.0) * cw0 - sqA2;
                break;
            case 2: // Low Cut (HPF)
                b0 = (1.0 + cw0) * 0.5; b1 = -(1.0 + cw0); b2 = (1.0 + cw0) * 0.5;
                a0 = 1.0 + alpha;       a1 = -2.0 * cw0;   a2 = 1.0 - alpha;
                break;
            case 3: // High Shelf
                b0 = A * ((A + 1.0) + (A - 1.0) * cw0 + sqA2);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw0);
                b2 = A * ((A + 1.0) + (A - 1.0) * cw0 - sqA2);
                a0 = (A + 1.0) - (A - 1.0) * cw0 + sqA2;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw0);
                a2 = (A + 1.0) - (A - 1.0) * cw0 - sqA2;
                break;
            case 4: // High Cut (LPF)
                b0 = (1.0 - cw0) * 0.5; b1 = 1.0 - cw0;  b2 = (1.0 - cw0) * 0.5;
                a0 = 1.0 + alpha;       a1 = -2.0 * cw0; a2 = 1.0 - alpha;
                break;
            case 5: // Notch
                b0 = 1.0; b1 = -2.0 * cw0; b2 = 1.0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw0; a2 = 1.0 - alpha;
                break;
            case 6: // Band Pass
                b0 = alpha; b1 = 0.0; b2 = -alpha;
                a0 = 1.0 + alpha; a1 = -2.0 * cw0; a2 = 1.0 - alpha;
                break;
            default: break;
        }

        const double w = 2.0 * juce::MathConstants<double>::pi * static_cast<double>(freq) / sr;
        const double cw = std::cos(w), c2w = std::cos(2.0 * w);
        const double sw = std::sin(w), s2w = std::sin(2.0 * w);

        const double numR = b0 + b1 * cw + b2 * c2w;
        const double numI = -(b1 * sw + b2 * s2w);
        const double denR = a0 + a1 * cw + a2 * c2w;
        const double denI = -(a1 * sw + a2 * s2w);

        const double mag2 = (numR * numR + numI * numI) / std::max(1e-18, denR * denR + denI * denI);
        double db = 10.0 * std::log10(std::max(1e-12, mag2));
        if (slope == 1 && (shape == 2 || shape == 4)) db *= 2.0; // 24 dB/oct cascade
        return static_cast<float>(juce::jlimit(-48.0, 36.0, db));
    }

    float evalTotalDbAt(float freq, double sr) const
    {
        float s = 0.0f;
        for (int b = 0; b < NumBands; ++b) s += evalBandDb(b, freq, sr);
        return s;
    }

    int findNodeNear(juce::Point<float> pt, float maxDist) const
    {
        int best = -1;
        float bestD = maxDist;
        for (int b = 0; b < NumBands; ++b)
        {
            if (!getBandEnabled(b)) continue;
            const float d = pt.getDistanceFrom({ freqToX(getBandFreq(b)), dbToY(getBandGain(b)) });
            if (d < bestD) { bestD = d; best = b; }
        }
        return best;
    }

    void spawnOrMoveBandAt(juce::Point<float> pos)
    {
        int slot = -1;
        for (int b = 0; b < NumBands; ++b)
            if (!getBandEnabled(b)) { slot = b; break; }
        if (slot < 0) slot = (selectedBand >= 0) ? selectedBand : 0;

        const float freq = xToFreq(pos.x);
        const float gain = yToDb(pos.y);
        const juce::String idx(slot);
        setParamFloat("eq_en" + idx, 1.0f);
        setParamFloat("eq_f"  + idx, freq);
        setParamFloat("eq_g"  + idx, gain);
        setParamFloat("eq_q"  + idx, 1.1f);
        // Auto-select Low Cut / High Cut on extreme edges just like Pro-Q 4!
        if (freq < 45.0f && std::abs(gain) < 3.0f) setParamChoice("eq_t" + idx, 2);
        else if (freq > 15000.0f && std::abs(gain) < 3.0f) setParamChoice("eq_t" + idx, 4);
        else setParamChoice("eq_t" + idx, 0);

        selectedBand = slot;
        dragMode = DragNode;
        repaint();
    }

    // Fast In-Place Iterative Radix-2 Cooley-Tukey FFT (Zero Heap Allocations!)
    void computeSpectrum(const std::array<float, FftN>& input, std::array<float, HalfN>& smoothDb, bool updatePeak)
    {
        for (int i = 0; i < FftN; ++i)
            fftBuf[static_cast<size_t>(i)] = { input[static_cast<size_t>(i)] * hannWin[static_cast<size_t>(i)], 0.0f };

        // Bit-reversal permutation
        for (int i = 1, j = 0; i < FftN; ++i)
        {
            int bit = FftN >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(fftBuf[static_cast<size_t>(i)], fftBuf[static_cast<size_t>(j)]);
        }

        for (int len = 2; len <= FftN; len <<= 1)
        {
            const float ang = -2.0f * juce::MathConstants<float>::pi / static_cast<float>(len);
            const std::complex<float> wlen(std::cos(ang), std::sin(ang));
            for (int i = 0; i < FftN; i += len)
            {
                std::complex<float> w(1.0f, 0.0f);
                const int half = len >> 1;
                for (int j = 0; j < half; ++j)
                {
                    const auto u = fftBuf[static_cast<size_t>(i + j)];
                    const auto v = fftBuf[static_cast<size_t>(i + j + half)] * w;
                    fftBuf[static_cast<size_t>(i + j)]        = u + v;
                    fftBuf[static_cast<size_t>(i + j + half)] = u - v;
                    w *= wlen;
                }
            }
        }

        const double sr = getSafeSr();
        const float binHz = static_cast<float>(sr / static_cast<double>(FftN));

        for (int k = 1; k < HalfN; ++k)
        {
            const float mag = std::abs(fftBuf[static_cast<size_t>(k)]) / (static_cast<float>(FftN) * 0.25f);
            // Pro-Q 4 +4.5 dB/oct pink tilt anchored at 1 kHz
            const float freq = std::max(20.0f, static_cast<float>(k) * binHz);
            const float tiltDb = 4.5f * std::log2(freq / 1000.0f);
            const float db = juce::jlimit(-96.0f, 6.0f, 20.0f * std::log10(std::max(1e-5f, mag)) + tiltDb + 16.0f);

            const float prev = smoothDb[static_cast<size_t>(k)];
            smoothDb[static_cast<size_t>(k)] = (db > prev) ? (prev * 0.35f + db * 0.65f) : (prev * 0.86f + db * 0.14f);

            if (updatePeak)
            {
                const float ph = peakHoldDb[static_cast<size_t>(k)];
                peakHoldDb[static_cast<size_t>(k)] = (db > ph) ? db : std::max(-96.0f, ph - 0.35f);
            }
        }
    }

    void drawSpectrumPath(juce::Graphics& g, juce::Rectangle<float> plot,
                          const std::array<float, HalfN>& specDb,
                          juce::Colour fillCol, juce::Colour strokeCol, bool gradientFill) const
    {
        const double sr = getSafeSr();
        const float binHz = static_cast<float>(sr / static_cast<double>(FftN));
        juce::Path fill, line;
        fill.startNewSubPath(plot.getX(), plot.getBottom());

        const int pts = 160;
        for (int i = 0; i <= pts; ++i)
        {
            const float frac = static_cast<float>(i) / static_cast<float>(pts);
            const float x = plot.getX() + frac * plot.getWidth();
            const float freq = 20.0f * std::pow(1000.0f, frac);
            const float kf = juce::jlimit(1.0f, static_cast<float>(HalfN - 2), freq / std::max(1.0f, binHz));
            const int k0 = static_cast<int>(kf);
            const float f = kf - static_cast<float>(k0);
            const float db = specDb[static_cast<size_t>(k0)] * (1.0f - f) + specDb[static_cast<size_t>(k0 + 1)] * f;

            const float norm = juce::jlimit(0.0f, 1.0f, (db + 90.0f) / 96.0f);
            const float y = plot.getBottom() - norm * (plot.getHeight() * 0.94f);
            fill.lineTo(x, y);
            if (i == 0) line.startNewSubPath(x, y); else line.lineTo(x, y);
        }
        fill.lineTo(plot.getRight(), plot.getBottom());
        fill.closeSubPath();

        if (gradientFill)
            g.setGradientFill(juce::ColourGradient(fillCol.brighter(0.25f), plot.getX(), plot.getY() + 40.0f,
                                                   fillCol.withAlpha(0.04f), plot.getX(), plot.getBottom(), false));
        else
            g.setColour(fillCol);
        g.fillPath(fill);

        g.setColour(strokeCol);
        g.strokePath(line, juce::PathStrokeType(1.15f));
    }

    void drawPeakHoldTrace(juce::Graphics& g, juce::Rectangle<float> plot,
                           const std::array<float, HalfN>& peakDb, juce::Colour col) const
    {
        const double sr = getSafeSr();
        const float binHz = static_cast<float>(sr / static_cast<double>(FftN));
        juce::Path line;
        const int pts = 120;
        for (int i = 0; i <= pts; ++i)
        {
            const float frac = static_cast<float>(i) / static_cast<float>(pts);
            const float x = plot.getX() + frac * plot.getWidth();
            const float freq = 20.0f * std::pow(1000.0f, frac);
            const int k = juce::jlimit(1, HalfN - 1, static_cast<int>(freq / std::max(1.0f, binHz)));
            const float norm = juce::jlimit(0.0f, 1.0f, (peakDb[static_cast<size_t>(k)] + 90.0f) / 96.0f);
            const float y = plot.getBottom() - norm * (plot.getHeight() * 0.94f);
            if (i == 0) line.startNewSubPath(x, y); else line.lineTo(x, y);
        }
        g.setColour(col);
        g.strokePath(line, juce::PathStrokeType(0.95f));
    }

    // Pre-render all static Pro-Q 4 background layers (charcoal canvas, log grid, labels, piano ruler)
    void rebuildBgCache()
    {
        const int W = std::max(1, getWidth()), H = std::max(1, getHeight());
        bgCache = juce::Image(juce::Image::ARGB, W, H, true);
        juce::Graphics g(bgCache);

        // Authentic FabFilter Pro-Q 4 dark charcoal-slate backdrop with subtle center spotlight
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff20232c), W * 0.5f, H * 0.35f,
                                               juce::Colour(0xff101217), W * 0.5f, static_cast<float>(H), true));
        g.fillAll();

        // Top subtle Pro-Q 4 header bar
        g.setColour(juce::Colour(0xff14161c));
        g.fillRect(0, 0, W, 24);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(24, 0.0f, static_cast<float>(W));

        g.setColour(juce::Colours::white.withAlpha(0.88f));
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText("PORQ-Q 4  PRO", 12, 3, 180, 18, juce::Justification::left);
        g.setColour(juce::Colour(0xff94a3b8));
        g.setFont(juce::FontOptions(10.0f));
        g.drawText("Double-click curve to add band  |  Scroll wheel = Q  |  Right-click node = Shape",
                   190, 4, W - 210, 16, juce::Justification::centredRight);

        const auto plot = plotRect();
        g.setColour(juce::Colour(0x44000000));
        g.fillRect(plot);

        // Logarithmic Frequency Grid
        static constexpr float majorFreqs[10] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* freqLbls[10] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };

        g.setFont(juce::FontOptions(9.5f));
        for (int i = 0; i < 10; ++i)
        {
            const float x = freqToX(majorFreqs[i]);
            g.setColour(juce::Colours::white.withAlpha(i == 5 ? 0.14f : 0.07f));
            g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.drawText(freqLbls[i], static_cast<int>(x - 16), static_cast<int>(plot.getY() + 3), 32, 12, juce::Justification::centred);
        }

        // Horizontal dB Grid
        const float stepDb = (maxDbRange >= 24.0f) ? 6.0f : (maxDbRange >= 12.0f ? 3.0f : 1.5f);
        for (float d = -maxDbRange; d <= maxDbRange + 0.01f; d += stepDb)
        {
            const float y = dbToY(d);
            const bool isZero = std::abs(d) < 0.01f;
            g.setColour(juce::Colours::white.withAlpha(isZero ? 0.22f : 0.06f));
            g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());
            if (!isZero && std::abs(d) < maxDbRange - 0.1f)
            {
                g.setColour(juce::Colours::white.withAlpha(0.38f));
                g.drawText(juce::String(d > 0.0f ? "+" : "") + juce::String(d, stepDb < 2.0f ? 1 : 0),
                           static_cast<int>(plot.getRight() - 32), static_cast<int>(y - 6), 28, 12, juce::Justification::right);
            }
        }

        // Authentic Pro-Q 4 Bottom Piano Keyboard Frequency Strip!
        if (showPiano)
        {
            const auto pr = pianoRect();
            g.setColour(juce::Colour(0xff111319));
            g.fillRect(pr);
            for (int midi = 16; midi <= 120; ++midi)
            {
                const float hz = 440.0f * std::pow(2.0f, (static_cast<float>(midi) - 69.0f) / 12.0f);
                const float x0 = freqToX(hz * 0.9715f);
                const float x1 = freqToX(hz * 1.0293f);
                const int pc = midi % 12;
                const bool isBlack = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);
                if (!isBlack)
                {
                    g.setColour(juce::Colour(0xff252933));
                    g.fillRect(x0, pr.getY() + 1.0f, std::max(1.5f, x1 - x0 - 0.6f), pr.getHeight() - 2.0f);
                    if (pc == 0)
                    {
                        g.setColour(juce::Colours::white.withAlpha(0.45f));
                        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
                        g.drawText("C" + juce::String(midi / 12 - 1), static_cast<int>(x0), static_cast<int>(pr.getBottom() - 10), 18, 9, juce::Justification::left);
                    }
                }
            }
            for (int midi = 16; midi <= 120; ++midi)
            {
                const int pc = midi % 12;
                const bool isBlack = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);
                if (!isBlack) continue;
                const float hz = 440.0f * std::pow(2.0f, (static_cast<float>(midi) - 69.0f) / 12.0f);
                const float x0 = freqToX(hz * 0.975f);
                const float x1 = freqToX(hz * 1.025f);
                g.setColour(juce::Colour(0xff090b10));
                g.fillRect(x0, pr.getY() + 1.0f, std::max(1.5f, x1 - x0), pr.getHeight() * 0.56f);
            }
        }

        bgCacheValid = true;
    }

    // Authentic Pro-Q 4 Floating Translucent Band Parameter Pill
    void drawFloatingBandHud(juce::Graphics& g, int b) const
    {
        const auto r = hudRect();
        const auto col = bandColour(b);

        // Dark frosted Pro-Q 4 floating capsule
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(r.translated(0.0f, 3.0f), 16.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xec232732), r.getTopLeft(),
                                               juce::Colour(0xf214171f), r.getBottomLeft(), false));
        g.fillRoundedRectangle(r, 16.0f);
        g.setColour(col.withAlpha(0.65f));
        g.drawRoundedRectangle(r, 16.0f, 1.3f);

        // Helper for Pro-Q 4 Circular Ring Dials
        auto drawRingDial = [&](float cx, float cy, float normVal, bool bipolar, const juce::String& label, const juce::String& valStr)
        {
            const float rad = 20.0f;
            const float a0 = -2.35f, a1 = 2.35f;
            juce::Path bg; bg.addCentredArc(cx, cy, rad, rad, 0.0f, a0, a1, true);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.strokePath(bg, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float curA = a0 + juce::jlimit(0.0f, 1.0f, normVal) * (a1 - a0);
            juce::Path arc;
            if (bipolar) arc.addCentredArc(cx, cy, rad, rad, 0.0f, std::min(0.0f, curA), std::max(0.0f, curA), true);
            else         arc.addCentredArc(cx, cy, rad, rad, 0.0f, a0, curA, true);
            g.setColour(col);
            g.strokePath(arc, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText(valStr, static_cast<int>(cx - 26), static_cast<int>(cy - 7), 52, 14, juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.55f));
            g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
            g.drawText(label, static_cast<int>(cx - 24), static_cast<int>(cy + 16), 48, 12, juce::Justification::centred);
        };

        const float gain = getBandGain(b), freq = getBandFreq(b), qv = getBandQ(b);
        const auto fStr = (freq >= 1000.0f) ? (juce::String(freq * 0.001f, 2) + "k") : (juce::String(static_cast<int>(freq)) + "Hz");

        drawRingDial(r.getX() + 44.0f,  r.getCentreY() - 3.0f, (gain + 30.0f) / 60.0f, true,  "GAIN", juce::String(gain >= 0.0f ? "+" : "") + juce::String(gain, 1));
        drawRingDial(r.getX() + 106.0f, r.getCentreY() - 3.0f, std::log10(freq / 20.0f) / 3.0f, false, "FREQ", fStr);
        drawRingDial(r.getX() + 168.0f, r.getCentreY() - 3.0f, std::log10(qv / 0.1f) / std::log10(180.0f), false, "Q", juce::String(qv, 2));

        // Right half: Shape, Slope, Stereo Placement, Delete buttons
        static const char* shapeNames[7] = { "Bell", "LoShelf", "LoCut", "HiShelf", "HiCut", "Notch", "BandP" };
        static const char* slopeNames[2] = { "12 dB/oct", "24 dB/oct" };
        static const char* placeNames[5] = { "Stereo", "Left", "Right", "Mid", "Side" };

        auto pillBtn = [&](juce::Rectangle<float> br, const juce::String& txt, juce::Colour bg)
        {
            g.setColour(bg); g.fillRoundedRectangle(br, 7.0f);
            g.setColour(juce::Colours::white.withAlpha(0.22f)); g.drawRoundedRectangle(br, 7.0f, 0.9f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(txt, br.toNearestInt(), juce::Justification::centred);
        };

        const float rx = r.getX() + 206.0f;
        pillBtn({ rx, r.getY() + 12.0f, 92.0f, 24.0f }, shapeNames[juce::jlimit(0, 6, getBandShape(b))], juce::Colour(0xff293040));
        pillBtn({ rx + 98.0f, r.getY() + 12.0f, 82.0f, 24.0f }, slopeNames[juce::jlimit(0, 1, getBandSlope(b))], juce::Colour(0xff293040));
        pillBtn({ rx, r.getY() + 42.0f, 92.0f, 24.0f }, placeNames[juce::jlimit(0, 4, getBandPlace(b))], juce::Colour(0xff1e293b));
        pillBtn({ rx + 98.0f, r.getY() + 42.0f, 82.0f, 24.0f }, "Delete Band", juce::Colour(0xff991b1b));
    }

    bool handleHudMouseDown(juce::Point<float> pos)
    {
        const auto r = hudRect();
        const int b = selectedBand;
        const juce::String idx(b);

        if (pos.getDistanceFrom({ r.getX() + 44.0f, r.getCentreY() - 3.0f }) < 26.0f)
        { dragMode = DragHudGain; dragStartPos = pos; dragStartVal = getBandGain(b); return true; }
        if (pos.getDistanceFrom({ r.getX() + 106.0f, r.getCentreY() - 3.0f }) < 26.0f)
        { dragMode = DragHudFreq; dragStartPos = pos; dragStartVal = getBandFreq(b); return true; }
        if (pos.getDistanceFrom({ r.getX() + 168.0f, r.getCentreY() - 3.0f }) < 26.0f)
        { dragMode = DragHudQ; dragStartPos = pos; dragStartVal = getBandQ(b); return true; }

        const float rx = r.getX() + 206.0f;
        if (juce::Rectangle<float>(rx, r.getY() + 12.0f, 92.0f, 24.0f).contains(pos))
        { setParamChoice("eq_t" + idx, (getBandShape(b) + 1) % 7); repaint(); return true; }
        if (juce::Rectangle<float>(rx + 98.0f, r.getY() + 12.0f, 82.0f, 24.0f).contains(pos))
        { setParamChoice("eq_sl" + idx, 1 - getBandSlope(b)); repaint(); return true; }
        if (juce::Rectangle<float>(rx, r.getY() + 42.0f, 92.0f, 24.0f).contains(pos))
        { setParamChoice("eq_pl" + idx, (getBandPlace(b) + 1) % 5); repaint(); return true; }
        if (juce::Rectangle<float>(rx + 98.0f, r.getY() + 42.0f, 82.0f, 24.0f).contains(pos))
        { setParamFloat("eq_en" + idx, 0.0f); selectedBand = -1; repaint(); return true; }
        return true;
    }

    void drawStereoMeter(juce::Graphics& g) const
    {
        const auto p = plotRect();
        auto mr = juce::Rectangle<float>(p.getRight() + 5.0f, p.getY(), 16.0f, p.getHeight());
        g.setColour(juce::Colour(0xff0b0d12));
        g.fillRoundedRectangle(mr, 4.0f);

        auto drawBar = [&](float bx, float peak)
        {
            const float db = juce::Decibels::gainToDecibels(std::max(0.0001f, peak));
            const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
            const float h = norm * (mr.getHeight() - 4.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff22c55e), bx, mr.getBottom(),
                                                   peak > 0.98f ? juce::Colour(0xffef4444) : juce::Colour(0xfffacc15), bx, mr.getY(), false));
            g.fillRoundedRectangle(bx, mr.getBottom() - 2.0f - h, 5.0f, h, 2.0f);
        };
        drawBar(mr.getX() + 2.5f, meterL);
        drawBar(mr.getX() + 8.5f, meterR);
    }

    void drawBottomBar(juce::Graphics& g) const
    {
        const float y = static_cast<float>(getHeight()) - 30.0f;
        const float W = static_cast<float>(getWidth());
        g.setColour(juce::Colour(0xff12151c));
        g.fillRect(0.0f, y, W, 30.0f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawHorizontalLine(static_cast<int>(y), 0.0f, W);

        const bool eqOn = apvts.getRawParameterValue("eq_on")->load() > 0.5f;
        const float outDb = apvts.getRawParameterValue("eq_out")->load();

        auto chip = [&](float x, float w, const juce::String& txt, bool lit, juce::Colour litCol = juce::Colour(0xff2563eb))
        {
            auto r = juce::Rectangle<float>(x, y + 4.0f, w, 22.0f);
            g.setColour(lit ? litCol : juce::Colour(0xff1e2430));
            g.fillRoundedRectangle(r, 6.0f);
            g.setColour(juce::Colours::white.withAlpha(0.20f));
            g.drawRoundedRectangle(r, 6.0f, 0.8f);
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(txt, r.toNearestInt(), juce::Justification::centred);
        };

        chip(10.0f,  66.0f, "< Home", true, juce::Colour(0xff334155));
        chip(82.0f,  66.0f, eqOn ? "EQ: ON" : "BYPASS", eqOn, juce::Colour(0xff16a34a));
        chip(154.0f, 68.0f, "Pre FFT", showPreSpec, juce::Colour(0xff0284c7));
        chip(228.0f, 72.0f, "Post FFT", showPostSpec, juce::Colour(0xffd97706));
        chip(306.0f, 64.0f, "Freeze", analyzerFrozen, juce::Colour(0xff0891b2));
        chip(376.0f, 72.0f, "+/-" + juce::String(static_cast<int>(maxDbRange)) + " dB", false);
        chip(454.0f, 62.0f, "Piano", showPiano, juce::Colour(0xff7c3aed));
        chip(W - 118.0f, 108.0f, juce::String(outDb >= 0.0f ? "OUT: +" : "OUT: ") + juce::String(outDb, 1) + " dB", std::abs(outDb) > 0.1f, juce::Colour(0xff0f766e));
    }

    bool handleBottomBarClick(juce::Point<float> pos)
    {
        const float y = static_cast<float>(getHeight()) - 30.0f;
        const float W = static_cast<float>(getWidth());
        if (pos.y < y) return false;

        if (pos.x >= 10.0f  && pos.x <= 76.0f)  { if (onBack) onBack(); return true; }
        if (pos.x >= 82.0f  && pos.x <= 148.0f) { setParamFloat("eq_on", apvts.getRawParameterValue("eq_on")->load() > 0.5f ? 0.0f : 1.0f); repaint(); return true; }
        if (pos.x >= 154.0f && pos.x <= 222.0f) { showPreSpec = !showPreSpec; repaint(); return true; }
        if (pos.x >= 228.0f && pos.x <= 300.0f) { showPostSpec = !showPostSpec; repaint(); return true; }
        if (pos.x >= 306.0f && pos.x <= 370.0f) { analyzerFrozen = !analyzerFrozen; repaint(); return true; }
        if (pos.x >= 376.0f && pos.x <= 448.0f)
        {
            maxDbRange = (maxDbRange >= 29.0f) ? 12.0f : (maxDbRange >= 11.0f ? 6.0f : 30.0f);
            bgCacheValid = false; repaint(); return true;
        }
        if (pos.x >= 454.0f && pos.x <= 516.0f) { showPiano = !showPiano; bgCacheValid = false; repaint(); return true; }
        if (pos.x >= W - 118.0f)
        {
            dragMode = DragOutputGain; dragStartPos = pos;
            dragStartVal = apvts.getRawParameterValue("eq_out")->load();
            return true;
        }
        return true;
    }

    juce::AudioProcessorValueTreeState& apvts;
    std::function<void(float*, float*)> copyPrePostFft;
    std::function<std::pair<float, float>()> getPeaks;
    std::function<double()> getSampleRate;
    std::function<void()> onBack;

    std::array<float, FftN> hannWin {}, rawPre {}, rawPost {};
    std::array<std::complex<float>, FftN> fftBuf {};
    std::array<float, HalfN> smoothPreDb {}, smoothPostDb {}, peakHoldDb {};

    juce::Image bgCache;
    bool bgCacheValid = false;
    bool showPreSpec = true, showPostSpec = true, analyzerFrozen = false, showPiano = true;
    float maxDbRange = 12.0f;
    float meterL = 0.0f, meterR = 0.0f;

    int selectedBand = 0, hoverBand = -1;
    DragMode dragMode = DragNone;
    juce::Point<float> hoverPos { -100.0f, -100.0f }, dragStartPos {};
    float dragStartVal = 0.0f;
};
