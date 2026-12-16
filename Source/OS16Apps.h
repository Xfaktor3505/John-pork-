#pragma once
#include "OS14Core.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

// ==============================================================================
// 1. Apple Wallet (Tap-To-Pay Master-Bus Color Cards)
// ==============================================================================
class WalletApp : public juce::Component
{
public:
    explicit WalletApp(OS14State& s) : st(s)
    {
        clearBtn.setButtonText("Bypass Wallet (No Card)");
        clearBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        clearBtn.onClick = [this] { st.walletCard.store(0); tapAnim = 0.0f; repaint(); };
        addAndMakeVisible(clearBtn);
    }

    void tick()
    {
        if (tapAnim > 0.01f)
        {
            tapAnim *= 0.88f;
            if (tapAnim < 0.02f) tapAnim = 0.0f;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 5; ++i)
        {
            auto r = cardRect(i);
            if (r.contains(e.position))
            {
                const int target = i + 1;
                st.walletCard.store(st.walletCard.load() == target ? 0 : target);
                tapAnim = 1.0f;
                const char* names[5] = { "Black Amex", "Apple Card", "Declined Debit", "EBT Card", "Vintage Gift Card" };
                const char* descs[5] = { "Clean Mastering Limiter", "Titanium High-Air Sheen", "Gritty Crushed Lo-Fi", "Clip-To-Zero Loudness", "Warm Analog Tape Glue" };
                if (st.walletCard.load() > 0)
                    st.pushBanner("APPLE PAY", juce::String(names[i]) + " Active", descs[i]);
                repaint();
                return;
            }
        }
    }

    void resized() override
    {
        clearBtn.setBounds(18, getHeight() - 46, getWidth() - 36, 34);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff05060a));
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        g.drawText("WALLET — MASTER BUS CARDS", 14, 10, getWidth() - 28, 22, juce::Justification::centred);
        g.setColour(juce::Colours::white.withAlpha(0.60f));
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("Tap any card to pay with its master color", 14, 32, getWidth() - 28, 16, juce::Justification::centred);

        const int active = st.walletCard.load();
        const juce::Colour c1[5] = { juce::Colour(0xff18181b), juce::Colour(0xffe2e8f0), juce::Colour(0xff7f1d1d), juce::Colour(0xff1d4ed8), juce::Colour(0xffb45309) };
        const juce::Colour c2[5] = { juce::Colour(0xff09090b), juce::Colour(0xff94a3b8), juce::Colour(0xff450a0a), juce::Colour(0xff065f46), juce::Colour(0xff78350f) };
        const char* titles[5] = { "BLACK AMEX", "APPLE CARD", "DECLINED DEBIT", "EBT CARD", "STUDIO GIFT CARD" };
        const char* subs[5]   = { "Clean Mastering Limiter", "Crisp Titanium Air Sheen", "Gritty Crushed Lo-Fi (NSF)", "Aggressive Clip-To-Zero", "Warm Analog Tape Glue" };
        const char* nums[5]   = { "•••• 8080", "•••• 2026", "DECLINED", "BAL: $0.00", "•••• 1994" };

        for (int i = 0; i < 5; ++i)
        {
            auto r = cardRect(i);
            const bool isSel = (active == i + 1);
            if (isSel) r = r.translated(0.0f, -4.0f);

            g.setGradientFill(juce::ColourGradient(c1[i], r.getTopLeft(), c2[i], r.getBottomRight(), false));
            g.fillRoundedRectangle(r, 14.0f);

            g.setColour(isSel ? juce::Colour(0xff22c55e) : juce::Colours::white.withAlpha(0.18f));
            g.drawRoundedRectangle(r, 14.0f, isSel ? 2.4f : 1.0f);

            const auto txtCol = (i == 1) ? juce::Colour(0xff0f172a) : juce::Colours::white;
            g.setColour(txtCol);
            g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
            g.drawText(titles[i], static_cast<int>(r.getX() + 14), static_cast<int>(r.getY() + 10), 190, 18, juce::Justification::left);

            g.setColour(txtCol.withAlpha(0.78f));
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(subs[i], static_cast<int>(r.getX() + 14), static_cast<int>(r.getY() + 30), 210, 16, juce::Justification::left);

            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText(isSel ? "ACTIVE" : nums[i], static_cast<int>(r.getRight() - 94), static_cast<int>(r.getY() + 12), 80, 18, juce::Justification::right);

            // Gold EMV chip
            g.setColour(juce::Colour(0xfffacc15).withAlpha(0.85f));
            g.fillRoundedRectangle(r.getX() + 14.0f, r.getBottom() - 22.0f, 22.0f, 14.0f, 3.0f);
        }

        if (tapAnim > 0.02f && active > 0)
        {
            const float cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
            const float rad = 30.0f + (1.0f - tapAnim) * 90.0f;
            g.setColour(juce::Colour(0xff22c55e).withAlpha(tapAnim * 0.8f));
            g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 3.5f);
        }
    }

private:
    juce::Rectangle<float> cardRect(int idx) const
    {
        return juce::Rectangle<float>(16.0f, 58.0f + idx * 82.0f, static_cast<float>(getWidth()) - 32.0f, 74.0f);
    }

    OS14State& st;
    juce::TextButton clearBtn;
    float tapAnim = 0.0f;
};

// ==============================================================================
// 2. Real Downloadable App Store (GET -> Progress Bar -> OPEN / REMOVE + Presets)
// ==============================================================================
class OS16AppStoreApp : public juce::Component
{
public:
    struct AppListing
    {
        int id = 0;
        juce::String name;
        juce::String desc;
        int category = 0; // 0=Studio FX, 1=Living OS, 2=AI & Pro, 3=Arcade/Utils
        bool stock = false;
    };

    OS16AppStoreApp(std::vector<AppListing> catalog,
                    std::function<bool(int)> isInstalledCb,
                    std::function<void(int, bool)> setInstalledCb,
                    std::function<void(int)> openAppCb,
                    std::function<void(int)> loadPresetCb,
                    std::function<void()> installAllCb,
                    std::function<void()> stockOnlyCb)
        : apps(std::move(catalog)),
          isInstalled(std::move(isInstalledCb)),
          setInstalled(std::move(setInstalledCb)),
          openApp(std::move(openAppCb)),
          loadPreset(std::move(loadPresetCb)),
          installAll(std::move(installAllCb)),
          stockOnly(std::move(stockOnlyCb))
    {
        const char* tabNames[5] = { "FX", "OS", "AI", "Fun", "Chains" };
        for (int i = 0; i < 5; ++i)
        {
            tabBtns[i].setButtonText(tabNames[i]);
            tabBtns[i].onClick = [this, i] { activeTab = i; scrollOffset = 0; syncVisibleRows(); };
            addAndMakeVisible(tabBtns[i]);
        }

        installAllBtn.setButtonText("Install All");
        installAllBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
        installAllBtn.onClick = [this] { if (installAll) installAll(); syncVisibleRows(); };
        addAndMakeVisible(installAllBtn);

        stockOnlyBtn.setButtonText("Stock Only");
        stockOnlyBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        stockOnlyBtn.onClick = [this] { if (stockOnly) stockOnly(); syncVisibleRows(); };
        addAndMakeVisible(stockOnlyBtn);

        prevPageBtn.setButtonText("< Prev");
        prevPageBtn.onClick = [this] { scrollOffset = std::max(0, scrollOffset - RowsPerPage); syncVisibleRows(); };
        nextPageBtn.setButtonText("Next >");
        nextPageBtn.onClick = [this]
        {
            const int maxOff = std::max(0, static_cast<int>(filteredIdx.size()) - RowsPerPage);
            scrollOffset = std::min(maxOff, scrollOffset + RowsPerPage);
            syncVisibleRows();
        };
        addAndMakeVisible(prevPageBtn);
        addAndMakeVisible(nextPageBtn);

        for (int r = 0; r < RowsPerPage; ++r)
        {
            actionBtns[r].onClick = [this, r] { handleRowAction(r); };
            removeBtns[r].setButtonText("X");
            removeBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7f1d1d));
            removeBtns[r].onClick = [this, r] { handleRowRemove(r); };
            addChildComponent(actionBtns[r]);
            addChildComponent(removeBtns[r]);
        }

        syncVisibleRows();
    }

    void tick()
    {
        if (downloadingAppId >= 0)
        {
            downloadProgress += 0.085f;
            if (downloadProgress >= 1.0f)
            {
                const int doneId = downloadingAppId;
                downloadingAppId = -1;
                downloadProgress = 0.0f;
                if (setInstalled) setInstalled(doneId, true);
                syncVisibleRows();
            }
            repaint();
        }
    }

    void syncVisibleRows()
    {
        filteredIdx.clear();
        if (activeTab < 4)
        {
            for (int i = 0; i < static_cast<int>(apps.size()); ++i)
                if (apps[static_cast<size_t>(i)].category == activeTab)
                    filteredIdx.push_back(i);
        }
        else
        {
            for (int i = 0; i < 5; ++i) filteredIdx.push_back(i);
        }

        for (int t = 0; t < 5; ++t)
            tabBtns[t].setColour(juce::TextButton::buttonColourId, t == activeTab ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e293b));

        const int total = static_cast<int>(filteredIdx.size());
        scrollOffset = juce::jlimit(0, std::max(0, total - 1), scrollOffset);
        prevPageBtn.setVisible(scrollOffset > 0);
        nextPageBtn.setVisible(scrollOffset + RowsPerPage < total);

        for (int r = 0; r < RowsPerPage; ++r)
        {
            const int listPos = scrollOffset + r;
            const bool valid = listPos < total;
            actionBtns[r].setVisible(valid);
            removeBtns[r].setVisible(false);

            if (!valid) continue;

            if (activeTab == 4)
            {
                actionBtns[r].setButtonText("LOAD");
                actionBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
            }
            else
            {
                const auto& app = apps[static_cast<size_t>(filteredIdx[static_cast<size_t>(listPos)])];
                const bool inst = isInstalled ? isInstalled(app.id) : true;
                if (downloadingAppId == app.id)
                {
                    actionBtns[r].setButtonText(juce::String(static_cast<int>(downloadProgress * 100.0f)) + "%");
                    actionBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff0284c7));
                }
                else if (inst)
                {
                    actionBtns[r].setButtonText("OPEN");
                    actionBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff16a34a));
                    removeBtns[r].setVisible(!app.stock);
                }
                else
                {
                    actionBtns[r].setButtonText("GET");
                    actionBtns[r].setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
                }
            }
        }
        repaint();
    }

    void resized() override
    {
        const int w = getWidth();
        const int tw = (w - 28 - 16) / 5;
        for (int i = 0; i < 5; ++i)
            tabBtns[i].setBounds(14 + i * (tw + 4), 40, tw, 26);

        installAllBtn.setBounds(14, 72, (w - 34) / 2, 26);
        stockOnlyBtn.setBounds(20 + (w - 34) / 2, 72, (w - 34) / 2, 26);

        for (int r = 0; r < RowsPerPage; ++r)
        {
            const int y = 116 + r * 64;
            actionBtns[r].setBounds(w - 104, y + 12, 58, 28);
            removeBtns[r].setBounds(w - 42,  y + 12, 26, 28);
        }

        prevPageBtn.setBounds(14, getHeight() - 36, 90, 26);
        nextPageBtn.setBounds(w - 104, getHeight() - 36, 90, 26);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff090b11));
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(15.5f, juce::Font::bold));
        g.drawText("TRAPPHONE APP STORE", 14, 10, getWidth() - 28, 22, juce::Justification::centred);

        static const char* chainNames[5] = { "John Pork Vocal Chain", "Max Doomscroll Master", "HalfTime Cloud 9", "R-Pork Studio Lead", "Retro-20 VHS Tape" };
        static const char* chainRevs[5]  = { "5.0* - Landlord raised my rent", "4.9* - Instant Billboard bounce", "5.0* - Pure dark trap sauce", "4.8* - Crisp upfront vocals", "5.0* - Dusty 1994 cassette" };

        for (int r = 0; r < RowsPerPage; ++r)
        {
            const int listPos = scrollOffset + r;
            if (listPos >= static_cast<int>(filteredIdx.size())) break;

            auto card = juce::Rectangle<float>(12.0f, 108.0f + r * 64.0f, static_cast<float>(getWidth()) - 24.0f, 56.0f);
            g.setColour(juce::Colour(0xff141824));
            g.fillRoundedRectangle(card, 12.0f);

            if (activeTab == 4)
            {
                const int ci = filteredIdx[static_cast<size_t>(listPos)];
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText(chainNames[ci], 22, static_cast<int>(card.getY() + 9), getWidth() - 132, 18, juce::Justification::left);
                g.setColour(juce::Colour(0xff38bdf8)); g.setFont(juce::FontOptions(10.5f));
                g.drawText(chainRevs[ci], 22, static_cast<int>(card.getY() + 30), getWidth() - 132, 16, juce::Justification::left);
            }
            else
            {
                const auto& app = apps[static_cast<size_t>(filteredIdx[static_cast<size_t>(listPos)])];
                g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
                g.drawText(app.name, 22, static_cast<int>(card.getY() + 9), getWidth() - 132, 18, juce::Justification::left);
                g.setColour(juce::Colour(0xff94a3b8)); g.setFont(juce::FontOptions(10.5f));
                g.drawText(app.desc, 22, static_cast<int>(card.getY() + 30), getWidth() - 132, 16, juce::Justification::left);

                if (downloadingAppId == app.id)
                {
                    auto pb = juce::Rectangle<float>(22.0f, card.getBottom() - 6.0f, card.getWidth() - 130.0f, 3.5f);
                    g.setColour(juce::Colours::white.withAlpha(0.15f)); g.fillRoundedRectangle(pb, 2.0f);
                    g.setColour(juce::Colour(0xff38bdf8)); g.fillRoundedRectangle(pb.withWidth(pb.getWidth() * downloadProgress), 2.0f);
                }
            }
        }
    }

private:
    static constexpr int RowsPerPage = 6;

    void handleRowAction(int r)
    {
        const int listPos = scrollOffset + r;
        if (listPos >= static_cast<int>(filteredIdx.size())) return;

        if (activeTab == 4)
        {
            if (loadPreset) loadPreset(filteredIdx[static_cast<size_t>(listPos)] + 1);
            return;
        }

        const auto& app = apps[static_cast<size_t>(filteredIdx[static_cast<size_t>(listPos)])];
        const bool inst = isInstalled ? isInstalled(app.id) : true;
        if (inst)
        {
            if (openApp) openApp(app.id);
        }
        else if (downloadingAppId < 0)
        {
            downloadingAppId = app.id;
            downloadProgress = 0.05f;
            syncVisibleRows();
        }
    }

    void handleRowRemove(int r)
    {
        if (activeTab == 4) return;
        const int listPos = scrollOffset + r;
        if (listPos >= static_cast<int>(filteredIdx.size())) return;
        const auto& app = apps[static_cast<size_t>(filteredIdx[static_cast<size_t>(listPos)])];
        if (!app.stock && setInstalled)
        {
            setInstalled(app.id, false);
            syncVisibleRows();
        }
    }

    std::vector<AppListing> apps;
    std::vector<int> filteredIdx;
    std::function<bool(int)> isInstalled;
    std::function<void(int, bool)> setInstalled;
    std::function<void(int)> openApp, loadPreset;
    std::function<void()> installAll, stockOnly;

    int activeTab = 0, scrollOffset = 0, downloadingAppId = -1;
    float downloadProgress = 0.0f;
    juce::TextButton tabBtns[5], installAllBtn, stockOnlyBtn, prevPageBtn, nextPageBtn;
    juce::TextButton actionBtns[RowsPerPage], removeBtns[RowsPerPage];
};

// ==============================================================================
// 3. Spotlight Search Overlay (Instant Jump or Install Any App)
// ==============================================================================
class OS16SpotlightSearch : public juce::Component
{
public:
    struct Entry { int id; juce::String name; juce::String keywords; };

    OS16SpotlightSearch(std::vector<Entry> allApps,
                        std::function<bool(int)> isInstalledCb,
                        std::function<void(int)> launchOrInstallCb,
                        std::function<void()> onCloseCb)
        : entries(std::move(allApps)),
          isInstalled(std::move(isInstalledCb)),
          launchOrInstall(std::move(launchOrInstallCb)),
          onClose(std::move(onCloseCb))
    {
        searchBox.setTextToShowWhenEmpty("Search apps (e.g. ott, eq, wallet, car, voice)...", juce::Colours::white.withAlpha(0.45f));
        searchBox.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff141824));
        searchBox.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        searchBox.onTextChange = [this] { updateMatches(); };
        searchBox.onReturnKey  = [this]
        {
            if (!matches.empty() && launchOrInstall) launchOrInstall(entries[static_cast<size_t>(matches[0])].id);
        };
        addAndMakeVisible(searchBox);

        closeBtn.setButtonText("Cancel");
        closeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeBtn);

        for (int i = 0; i < MaxResults; ++i)
        {
            resultBtns[i].onClick = [this, i]
            {
                if (i < static_cast<int>(matches.size()) && launchOrInstall)
                    launchOrInstall(entries[static_cast<size_t>(matches[static_cast<size_t>(i)])].id);
            };
            addChildComponent(resultBtns[i]);
        }
        updateMatches();
    }

    void focusSearch()
    {
        searchBox.clear();
        updateMatches();
        searchBox.grabKeyboardFocus();
    }

    void updateMatches()
    {
        matches.clear();
        const auto q = searchBox.getText().trim().toLowerCase();
        for (int i = 0; i < static_cast<int>(entries.size()); ++i)
        {
            const auto& e = entries[static_cast<size_t>(i)];
            if (q.isEmpty() || e.name.toLowerCase().contains(q) || e.keywords.toLowerCase().contains(q))
            {
                matches.push_back(i);
                if (static_cast<int>(matches.size()) >= MaxResults) break;
            }
        }

        for (int i = 0; i < MaxResults; ++i)
        {
            const bool vis = i < static_cast<int>(matches.size());
            resultBtns[i].setVisible(vis);
            if (vis)
            {
                const auto& e = entries[static_cast<size_t>(matches[static_cast<size_t>(i)])];
                const bool inst = isInstalled ? isInstalled(e.id) : true;
                resultBtns[i].setButtonText(e.name + (inst ? "   [OPEN]" : "   [GET & OPEN]"));
                resultBtns[i].setColour(juce::TextButton::buttonColourId, inst ? juce::Colour(0xff1e293b) : juce::Colour(0xff1d4ed8));
            }
        }
        repaint();
    }

    void resized() override
    {
        searchBox.setBounds(14, 42, getWidth() - 92, 32);
        closeBtn.setBounds(getWidth() - 72, 42, 58, 32);
        for (int i = 0; i < MaxResults; ++i)
            resultBtns[i].setBounds(14, 86 + i * 38, getWidth() - 28, 32);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xf4080b14));
        g.fillRoundedRectangle(b, 20.0f);
        g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.65f));
        g.drawRoundedRectangle(b, 20.0f, 1.5f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawText("SPOTLIGHT SEARCH", 14, 12, getWidth() - 28, 20, juce::Justification::centred);
    }

private:
    static constexpr int MaxResults = 6;
    std::vector<Entry> entries;
    std::vector<int> matches;
    std::function<bool(int)> isInstalled;
    std::function<void(int)> launchOrInstall;
    std::function<void()> onClose;

    juce::TextEditor searchBox;
    juce::TextButton closeBtn;
    juce::TextButton resultBtns[MaxResults];
};
