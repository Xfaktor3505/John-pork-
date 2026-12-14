#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// ==============================================================================
// Persistent InstaMix Clout & One-Shot State (Saved Inside FL Studio Projects)
// ==============================================================================
struct InstaMixProfileState
{
    struct PostComment
    {
        juce::String user;
        juce::String text;
        bool verified = false;
    };

    struct UserPost
    {
        juce::String title;
        juce::String filePath;
        int views = 0;
        int likes = 0;
        juce::Colour accent { 0xff38bdf8 };
        std::array<float, 32> wavePreview {};
        std::vector<PostComment> comments;
    };

    juce::String handle = "@trapphone_prod";
    int followers = 12;
    int following = 14;
    std::array<bool, 25> likedCards {};
    std::array<bool, 25> followedCards {};
    std::vector<UserPost> posts;

    juce::String getFameTierName() const
    {
        if (followers >= 1000000) return "INDUSTRY GOAT";
        if (followers >= 100000)  return "VERIFIED HITMAKER";
        if (followers >= 15000)   return "RISING STAR";
        if (followers >= 1000)    return "UNDERGROUND";
        return "BEDROOM ROOKIE";
    }

    void gainFollowers(int amount)
    {
        followers = std::min(99999999, followers + std::max(1, amount));
    }

    void writeToXml(juce::XmlElement& parent) const
    {
        auto* root = parent.createNewChildElement("INSTAMIX_PROFILE");
        root->setAttribute("handle", handle);
        root->setAttribute("followers", followers);
        root->setAttribute("following", following);

        juce::String likedStr, followedStr;
        for (int i = 0; i < 25; ++i)
        {
            likedStr    += likedCards[static_cast<size_t>(i)]    ? "1" : "0";
            followedStr += followedCards[static_cast<size_t>(i)] ? "1" : "0";
        }
        root->setAttribute("liked", likedStr);
        root->setAttribute("followed", followedStr);

        for (const auto& p : posts)
        {
            auto* pe = root->createNewChildElement("POST");
            pe->setAttribute("title", p.title);
            pe->setAttribute("path", p.filePath);
            pe->setAttribute("views", p.views);
            pe->setAttribute("likes", p.likes);
            pe->setAttribute("accent", static_cast<int>(p.accent.getARGB()));

            juce::StringArray waveParts;
            for (float v : p.wavePreview) waveParts.add(juce::String(v, 3));
            pe->setAttribute("wave", waveParts.joinIntoString(","));

            for (const auto& c : p.comments)
            {
                auto* ce = pe->createNewChildElement("COMMENT");
                ce->setAttribute("user", c.user);
                ce->setAttribute("text", c.text);
                ce->setAttribute("verified", c.verified ? 1 : 0);
            }
        }
    }

    void readFromXml(const juce::XmlElement& parent)
    {
        auto* root = parent.getChildByName("INSTAMIX_PROFILE");
        if (root == nullptr) return;

        handle    = root->getStringAttribute("handle", "@trapphone_prod");
        followers = std::max(0, root->getIntAttribute("followers", 12));
        following = std::max(0, root->getIntAttribute("following", 14));

        const auto likedStr    = root->getStringAttribute("liked");
        const auto followedStr = root->getStringAttribute("followed");
        for (int i = 0; i < 25; ++i)
        {
            likedCards[static_cast<size_t>(i)]    = (i < likedStr.length()    && likedStr[i]    == '1');
            followedCards[static_cast<size_t>(i)] = (i < followedStr.length() && followedStr[i] == '1');
        }

        posts.clear();
        for (auto* pe : root->getChildWithTagNameIterator("POST"))
        {
            UserPost p;
            p.title    = pe->getStringAttribute("title", "OneShot");
            p.filePath = pe->getStringAttribute("path");
            p.views    = std::max(0, pe->getIntAttribute("views", 100));
            p.likes    = std::max(0, pe->getIntAttribute("likes", 10));
            p.accent   = juce::Colour(static_cast<juce::uint32>(pe->getIntAttribute("accent", static_cast<int>(0xff38bdf8))));

            juce::StringArray waveParts;
            waveParts.addTokens(pe->getStringAttribute("wave"), ",", "");
            for (int k = 0; k < 32; ++k)
                p.wavePreview[static_cast<size_t>(k)] = (k < waveParts.size())
                    ? juce::jlimit(0.05f, 1.0f, waveParts[k].getFloatValue())
                    : 0.35f;

            for (auto* ce : pe->getChildWithTagNameIterator("COMMENT"))
            {
                PostComment c;
                c.user     = ce->getStringAttribute("user", "producer");
                c.text     = ce->getStringAttribute("text", "Fire sound!");
                c.verified = ce->getIntAttribute("verified", 0) != 0;
                p.comments.push_back(std::move(c));
            }
            posts.push_back(std::move(p));
        }
    }
};

// ==============================================================================
// InstaMix Reels, Profiles, Live Oscilloscope Stream & Auditionable One-Shots
// ==============================================================================
class InstaMixReelsComponent : public juce::Component,
                               public juce::FileDragAndDropTarget
{
public:
    enum class View { Feed, CreatorProfile, MyProfile, PostDetail, LiveStream };

    struct LiveChatMsg
    {
        juce::String user;
        juce::String text;
        bool verified = false;
        juce::Colour col;
    };

    struct FloatingHeart
    {
        float x = 0.0f, y = 0.0f, vy = 1.8f, alpha = 1.0f, size = 14.0f;
        juce::Colour col;
    };

    InstaMixReelsComponent(juce::AudioProcessorValueTreeState& state,
                           InstaMixProfileState& profileRef,
                           std::function<float()> audioPeakProvider,
                           std::function<void(float*, int)> scopeMonoProvider = nullptr,
                           std::function<bool(const juce::File&)> auditionOneShotProvider = nullptr,
                           std::function<float()> auditionProgressProvider = nullptr)
        : apvts(state),
          profile(profileRef),
          getAudioPeak(std::move(audioPeakProvider)),
          fetchScopeMono(std::move(scopeMonoProvider)),
          auditionOneShot(std::move(auditionOneShotProvider)),
          getAuditionProgress(std::move(auditionProgressProvider))
    {
        liveWave.fill(0.0f);

        // Top Feed Controls
        loadPhotosBtn.setButtonText("+ Photos");
        loadPhotosBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.55f));
        loadPhotosBtn.onClick = [this] { openPhotoPicker(); };
        addAndMakeVisible(loadPhotosBtn);

        modeBtn.setButtonText("A");
        modeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffe1306c));
        modeBtn.onClick = [this]
        {
            if (auto* p = apvts.getParameter("insta_mode"))
            {
                const int next = (static_cast<int>(std::round(apvts.getRawParameterValue("insta_mode")->load())) + 1) % 4;
                p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(next)));
                static const char* lbls[4] = { "A", "B", "C", "D" };
                modeBtn.setButtonText(lbls[next]);
            }
        };
        addAndMakeVisible(modeBtn);

        resetBtn.setButtonText("0");
        resetBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.55f));
        resetBtn.onClick = [this] { setScroll(0); };
        addAndMakeVisible(resetBtn);

        prevBtn.setButtonText("^");
        prevBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.45f));
        prevBtn.onClick = [this] { advanceScroll(-1); };
        addAndMakeVisible(prevBtn);

        nextBtn.setButtonText("v");
        nextBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::black.withAlpha(0.45f));
        nextBtn.onClick = [this] { advanceScroll(1); };
        addAndMakeVisible(nextBtn);

        // Bottom Navigation Tabs
        auto styleNav = [this](juce::TextButton& b, const juce::String& t)
        {
            b.setButtonText(t);
            b.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14161f));
            b.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
            addAndMakeVisible(b);
        };
        styleNav(navFeedBtn, "Reels");
        navFeedBtn.onClick = [this] { switchView(View::Feed, -1.0f); };

        styleNav(navPostBtn, "+ Post");
        navPostBtn.onClick = [this] { openOneShotPicker(); };

        styleNav(navProfileBtn, "Profile");
        navProfileBtn.onClick = [this] { switchView(View::MyProfile, 1.0f); };

        // My Profile Controls
        myHandleEditor.setText(profile.handle, false);
        myHandleEditor.setFont(juce::FontOptions(14.5f, juce::Font::bold));
        myHandleEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        myHandleEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        myHandleEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
        myHandleEditor.onTextChange = [this] { profile.handle = myHandleEditor.getText(); };
        addChildComponent(myHandleEditor);

        goLiveBtn.setButtonText("GO LIVE");
        goLiveBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffef4444));
        goLiveBtn.onClick = [this] { startLiveStream(); };
        addChildComponent(goLiveBtn);

        addOneShotBtn.setButtonText("+ Drag or Pick One-Shot");
        addOneShotBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        addOneShotBtn.onClick = [this] { openOneShotPicker(); };
        addChildComponent(addOneShotBtn);

        // Sub-view Controls (Creator Profile / Post Detail / Live)
        backBtn.setButtonText("< Back");
        backBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        backBtn.onClick = [this]
        {
            if (currentView == View::PostDetail || currentView == View::LiveStream)
                switchView(View::MyProfile, -1.0f);
            else
                switchView(View::Feed, -1.0f);
        };
        addChildComponent(backBtn);

        creatorFollowBtn.setButtonText("Follow");
        creatorFollowBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2563eb));
        creatorFollowBtn.onClick = [this]
        {
            auto& f = profile.followedCards[static_cast<size_t>(viewingCreatorIdx)];
            f = !f;
            profile.following = std::max(0, profile.following + (f ? 1 : -1));
            updateControlVisibility();
            repaint();
        };
        addChildComponent(creatorFollowBtn);

        playPostBtn.setButtonText("Play One-Shot");
        playPostBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff22c55e));
        playPostBtn.onClick = [this] { auditionPostAt(viewingPostIdx); };
        addChildComponent(playPostBtn);

        deletePostBtn.setButtonText("Delete");
        deletePostBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7f1d1d));
        deletePostBtn.onClick = [this]
        {
            if (viewingPostIdx >= 0 && viewingPostIdx < static_cast<int>(profile.posts.size()))
            {
                profile.posts.erase(profile.posts.begin() + viewingPostIdx);
                viewingPostIdx = -1;
                auditioningPostIdx = -1;
                switchView(View::MyProfile, -1.0f);
            }
        };
        addChildComponent(deletePostBtn);

        endLiveBtn.setButtonText("END");
        endLiveBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffdc2626));
        endLiveBtn.onClick = [this] { switchView(View::MyProfile, -1.0f); };
        addChildComponent(endLiveBtn);

        updateControlVisibility();
    }

    // Called passively by Plugin.cpp even when using other apps so TrapPhone grows your clout!
    void registerTrapPhoneUsage(bool audioActive)
    {
        usageTicks++;
        if (audioActive) usageTicks += 2;

        if (usageTicks >= 90)
        {
            usageTicks = 0;
            const int postBoost = static_cast<int>(profile.posts.size()) * 14;
            const int fameBonus = std::max(1, profile.followers / 180);
            profile.gainFollowers(2 + postBoost + fameBonus);

            auto& rng = juce::Random::getSystemRandom();
            for (auto& post : profile.posts)
            {
                const int vGain = 12 + rng.nextInt(35) + (profile.followers / 25);
                post.views += vGain;
                post.likes += std::max(1, vGain / 6);
                if (post.comments.size() < 12 && rng.nextInt(100) < 28)
                    addCelebrityCommentToPost(post);
            }
        }
    }

    int getFollowers() const { return profile.followers; }
    juce::String getFameTierName() const { return profile.getFameTierName(); }

    void syncFromPersistentState()
    {
        if (myHandleEditor.getText() != profile.handle)
            myHandleEditor.setText(profile.handle, false);
        repaint();
    }

    // --- Drag and Drop One-Shots (WAV/MP3/AIF/FLAC/OGG) or Photos (PNG/JPG) ---
    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
        {
            const auto low = f.toLowerCase();
            if (low.endsWith(".wav") || low.endsWith(".mp3") || low.endsWith(".aif") || low.endsWith(".aiff") ||
                low.endsWith(".flac") || low.endsWith(".ogg") || low.endsWith(".png") || low.endsWith(".jpg") || low.endsWith(".jpeg"))
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override { isDragHovering = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { isDragHovering = false; repaint(); }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        isDragHovering = false;
        bool addedAudio = false;
        for (const auto& path : files)
        {
            juce::File f(path);
            const auto low = path.toLowerCase();
            if (low.endsWith(".png") || low.endsWith(".jpg") || low.endsWith(".jpeg"))
            {
                if (auto img = juce::ImageFileFormat::loadFrom(f); img.isValid())
                    userPhotos.push_back(img);
            }
            else if (low.endsWith(".wav") || low.endsWith(".mp3") || low.endsWith(".aif") ||
                     low.endsWith(".aiff") || low.endsWith(".flac") || low.endsWith(".ogg"))
            {
                createOneShotPost(f);
                addedAudio = true;
            }
        }
        if (addedAudio)
        {
            viewingPostIdx = static_cast<int>(profile.posts.size()) - 1;
            auditionPostAt(viewingPostIdx);
            switchView(View::MyProfile, 1.0f);
        }
        repaint();
    }

    void tick()
    {
        animTime += 1.0f / 30.0f;
        const float pk = juce::jlimit(0.0f, 1.0f, getAudioPeak ? getAudioPeak() : 0.0f);
        audioPulse = audioPulse * 0.76f + pk * 0.24f;

        // Smooth spring physics for Reel swiping & View sliding
        slideVel = (slideVel - slideOffset * 0.24f) * 0.62f;
        slideOffset += slideVel;
        if (std::abs(slideOffset) < 0.4f && std::abs(slideVel) < 0.4f) { slideOffset = 0.0f; slideVel = 0.0f; }

        if (std::abs(viewSlideX) > 0.5f) viewSlideX *= 0.70f;
        else viewSlideX = 0.0f;

        if (heartPopAlpha > 0.01f) heartPopAlpha *= 0.88f;
        else heartPopAlpha = 0.0f;

        if (toastTimer > 0.0f) toastTimer = std::max(0.0f, toastTimer - 1.0f / 30.0f);

        // Flashing GO LIVE button on MyProfile
        if (currentView == View::MyProfile)
        {
            const float flash = 0.5f + 0.5f * std::sin(animTime * 8.5f);
            goLiveBtn.setColour(juce::TextButton::buttonColourId,
                                juce::Colour(0xffdc2626).interpolatedWith(juce::Colour(0xfff43f5e), flash));
        }

        // Update Live Stream Oscilloscope, Viewers, Hearts & Producer Chat
        if (currentView == View::LiveStream)
        {
            if (fetchScopeMono) fetchScopeMono(liveWave.data(), static_cast<int>(liveWave.size()));
            liveChatTimer += 1.0f / 30.0f;
            if (liveChatTimer >= 1.35f)
            {
                liveChatTimer = 0.0f;
                pushLiveChatMessage(pk > 0.12f);
                const int targetViewers = std::max(8, profile.followers / 18 + 12);
                const int jitter = juce::Random::getSystemRandom().nextInt(std::max(4, targetViewers / 4)) - (targetViewers / 8);
                liveViewers = std::max(5, targetViewers + jitter);
                profile.gainFollowers(std::max(2, liveViewers / 15));
            }
            if (juce::Random::getSystemRandom().nextInt(100) < (pk > 0.08f ? 42 : 16))
            {
                auto& r = juce::Random::getSystemRandom();
                liveHearts.push_back({ static_cast<float>(getWidth() - 28 - r.nextInt(26)),
                                       static_cast<float>(getHeight() - 56),
                                       1.6f + r.nextFloat() * 1.6f, 1.0f, 11.0f + r.nextFloat() * 6.0f,
                                       juce::Colour::fromHSV(r.nextFloat(), 0.85f, 0.98f, 1.0f) });
            }
            for (auto& h : liveHearts) { h.y -= h.vy; h.x += std::sin(animTime * 5.0f + h.y * 0.05f) * 0.6f; h.alpha *= 0.965f; }
            liveHearts.erase(std::remove_if(liveHearts.begin(), liveHearts.end(),
                                            [](const FloatingHeart& h) { return h.alpha < 0.05f; }), liveHearts.end());
        }

        repaint();
    }

    void resized() override
    {
        const int w = getWidth(), h = getHeight();

        loadPhotosBtn.setBounds(10, 38, 66, 22);
        modeBtn.setBounds(w - 74, 38, 26, 22);
        resetBtn.setBounds(w - 42, 38, 32, 22);
        prevBtn.setBounds(w - 36, 92, 26, 26);
        nextBtn.setBounds(w - 36, 124, 26, 26);

        const int navH = 34, navY = h - navH;
        const int tabW = w / 3;
        navFeedBtn.setBounds(0, navY, tabW, navH);
        navPostBtn.setBounds(tabW, navY, tabW, navH);
        navProfileBtn.setBounds(tabW * 2, navY, w - tabW * 2, navH);

        myHandleEditor.setBounds(82, 50, w - 114, 24);
        goLiveBtn.setBounds(16, 152, (w - 42) / 2, 34);
        addOneShotBtn.setBounds(26 + (w - 42) / 2, 152, (w - 42) / 2, 34);

        backBtn.setBounds(10, 10, 62, 24);
        creatorFollowBtn.setBounds(16, 146, w - 32, 30);
        playPostBtn.setBounds(14, 192, w - 108, 30);
        deletePostBtn.setBounds(w - 86, 192, 72, 30);
        endLiveBtn.setBounds(w - 58, 12, 48, 24);
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (currentView != View::Feed) return;
        if (wheel.deltaY < -0.05f) advanceScroll(1);
        else if (wheel.deltaY > 0.05f) advanceScroll(-1);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStartY = e.position.y;
        const int w = getWidth(), h = getHeight();

        if (currentView == View::Feed)
        {
            const int cardIdx = getCurrentScroll() % 25;
            auto heartBox = juce::Rectangle<float>(w - 52.0f, h - 290.0f, 44.0f, 44.0f);
            if (heartBox.contains(e.position)) { toggleLikeCard(cardIdx, e.position); return; }

            auto followBox = juce::Rectangle<float>(164.0f, h - 122.0f, 62.0f, 22.0f);
            if (followBox.contains(e.position))
            {
                auto& f = profile.followedCards[static_cast<size_t>(cardIdx)];
                f = !f;
                profile.following = std::max(0, profile.following + (f ? 1 : -1));
                repaint();
                return;
            }

            auto creatorHit = juce::Rectangle<float>(10.0f, h - 126.0f, 152.0f, 32.0f);
            if (creatorHit.contains(e.position))
            {
                viewingCreatorIdx = cardIdx;
                switchView(View::CreatorProfile, 1.0f);
                return;
            }
        }
        else if (currentView == View::CreatorProfile)
        {
            const float gridTop = 194.0f, cellW = (w - 36.0f) / 3.0f, cellH = 104.0f;
            for (int i = 0; i < 6; ++i)
            {
                auto r = juce::Rectangle<float>(12.0f + (i % 3) * (cellW + 6.0f), gridTop + (i / 3) * (cellH + 6.0f), cellW, cellH);
                if (r.contains(e.position))
                {
                    setScroll((viewingCreatorIdx + i) % 25);
                    switchView(View::Feed, -1.0f);
                    return;
                }
            }
        }
        else if (currentView == View::MyProfile)
        {
            const float gridTop = 204.0f, cellW = (w - 36.0f) / 3.0f, cellH = 98.0f;
            const int count = std::min(9, static_cast<int>(profile.posts.size()));
            for (int i = 0; i < count; ++i)
            {
                auto r = juce::Rectangle<float>(12.0f + (i % 3) * (cellW + 6.0f), gridTop + (i / 3) * (cellH + 6.0f), cellW, cellH);
                if (r.contains(e.position))
                {
                    viewingPostIdx = static_cast<int>(profile.posts.size()) - 1 - i;
                    auditionPostAt(viewingPostIdx); // Tap to immediately audition through FX chain!
                    switchView(View::PostDetail, 1.0f);
                    return;
                }
            }
        }
        else if (currentView == View::PostDetail)
        {
            // Tap anywhere on the waveform card to replay the one-shot!
            auto card = juce::Rectangle<float>(14.0f, 44.0f, static_cast<float>(w) - 28.0f, 140.0f);
            if (card.contains(e.position))
            {
                auditionPostAt(viewingPostIdx);
                return;
            }
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (currentView != View::Feed) return;
        toggleLikeCard(getCurrentScroll() % 25, e.position, true);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (currentView != View::Feed) return;
        const float dy = e.position.y - dragStartY;
        if (dy < -30.0f) advanceScroll(1);
        else if (dy > 30.0f) advanceScroll(-1);
    }

    void paint(juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        juce::Path clip; clip.addRoundedRectangle(b, 18.0f);
        g.saveState(); g.reduceClipRegion(clip);

        g.fillAll(juce::Colour(0xff090a0f));

        g.saveState();
        g.addTransform(juce::AffineTransform::translation(viewSlideX, 0.0f));

        if      (currentView == View::Feed)           paintFeed(g, b.withTrimmedBottom(34.0f));
        else if (currentView == View::CreatorProfile) paintCreatorProfile(g, b.withTrimmedBottom(34.0f));
        else if (currentView == View::MyProfile)      paintMyProfile(g, b.withTrimmedBottom(34.0f));
        else if (currentView == View::PostDetail)     paintPostDetail(g, b.withTrimmedBottom(34.0f));
        else if (currentView == View::LiveStream)     paintLiveStream(g, b);

        g.restoreState();

        if (isDragHovering)
        {
            g.setColour(juce::Colour(0xcc0f172a)); g.fillRect(b);
            g.setColour(juce::Colour(0xff38bdf8)); g.drawRoundedRectangle(b.reduced(12.0f), 14.0f, 3.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
            g.drawText("DROP ONE-SHOTS OR PHOTOS\nTO POST & AUDITION", b.toNearestInt(), juce::Justification::centred);
        }

        if (toastTimer > 0.0f)
        {
            const float a = juce::jlimit(0.0f, 1.0f, toastTimer * 1.5f);
            auto tb = juce::Rectangle<float>(20.0f, 70.0f, b.getWidth() - 40.0f, 28.0f);
            g.setColour(toastColour.withAlpha(0.92f * a)); g.fillRoundedRectangle(tb, 10.0f);
            g.setColour(juce::Colours::white.withAlpha(a)); g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText(toastMessage, tb.toNearestInt(), juce::Justification::centred);
        }

        g.restoreState();
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawRoundedRectangle(b, 18.0f, 1.0f);
    }

private:
    static juce::String formatCount(int n)
    {
        if (n >= 1000000) return juce::String(n / 1000000.0, 1) + "M";
        if (n >= 1000)    return juce::String(n / 1000.0, 1) + "K";
        return juce::String(n);
    }

    int getCurrentScroll() const { return static_cast<int>(std::round(apvts.getRawParameterValue("insta_scroll")->load())); }

    void advanceScroll(int delta)
    {
        const int cur = getCurrentScroll();
        const int next = juce::jlimit(0, 100, cur + delta);
        if (next != cur)
        {
            slideOffset = (delta > 0) ? 210.0f : -210.0f;
            slideVel = (delta > 0) ? -28.0f : 28.0f;
            setScroll(next);
            profile.gainFollowers(3 + (profile.followers / 250));
        }
    }

    void setScroll(int val)
    {
        if (auto* p = apvts.getParameter("insta_scroll"))
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(val)));
        repaint();
    }

    void switchView(View v, float dir)
    {
        currentView = v;
        viewSlideX = dir * 180.0f;
        updateControlVisibility();
        repaint();
    }

    void updateControlVisibility()
    {
        const bool isFeed = (currentView == View::Feed);
        const bool isMy   = (currentView == View::MyProfile);
        const bool isCre  = (currentView == View::CreatorProfile);
        const bool isDet  = (currentView == View::PostDetail);
        const bool isLive = (currentView == View::LiveStream);

        loadPhotosBtn.setVisible(isFeed); modeBtn.setVisible(isFeed); resetBtn.setVisible(isFeed);
        prevBtn.setVisible(isFeed); nextBtn.setVisible(isFeed);

        navFeedBtn.setVisible(!isLive); navPostBtn.setVisible(!isLive); navProfileBtn.setVisible(!isLive);
        navFeedBtn.setColour(juce::TextButton::buttonColourId, isFeed ? juce::Colour(0xff272936) : juce::Colour(0xff11131a));
        navProfileBtn.setColour(juce::TextButton::buttonColourId, isMy ? juce::Colour(0xff272936) : juce::Colour(0xff11131a));

        myHandleEditor.setVisible(isMy); goLiveBtn.setVisible(isMy); addOneShotBtn.setVisible(isMy);
        backBtn.setVisible(isCre || isDet);
        creatorFollowBtn.setVisible(isCre);
        playPostBtn.setVisible(isDet);
        deletePostBtn.setVisible(isDet);

        if (isCre)
        {
            const bool f = profile.followedCards[static_cast<size_t>(viewingCreatorIdx)];
            creatorFollowBtn.setButtonText(f ? "Following" : "Follow");
            creatorFollowBtn.setColour(juce::TextButton::buttonColourId, f ? juce::Colour(0xff334155) : juce::Colour(0xff2563eb));
        }
        endLiveBtn.setVisible(isLive);
    }

    void toggleLikeCard(int cardIdx, juce::Point<float> pos, bool forceLike = false)
    {
        auto& liked = profile.likedCards[static_cast<size_t>(cardIdx)];
        liked = forceLike ? true : !liked;
        if (liked)
        {
            heartPopPos = pos; heartPopAlpha = 1.0f;
            const int boost = 25 + (profile.followers / 40) + static_cast<int>(profile.posts.size()) * 20;
            profile.gainFollowers(boost);
            showToast("+" + formatCount(boost) + " Followers! (" + profile.getFameTierName() + ")");
        }
        repaint();
    }

    void showToast(const juce::String& msg, juce::Colour col = juce::Colour(0xff22c55e))
    {
        toastMessage = msg;
        toastColour = col;
        toastTimer = 2.4f;
    }

    void auditionPostAt(int idx)
    {
        if (idx < 0 || idx >= static_cast<int>(profile.posts.size())) return;
        auto& post = profile.posts[static_cast<size_t>(idx)];
        post.views += 1;
        if (auditionOneShot)
        {
            if (auditionOneShot(juce::File(post.filePath)))
            {
                auditioningPostIdx = idx;
            }
            else
            {
                showToast("File moved or missing on disk!", juce::Colour(0xffef4444));
            }
        }
        repaint();
    }

    void openPhotoPicker()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Select Photos for InstaMix", juce::File::getSpecialLocation(juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc)
            {
                auto res = fc.getResults();
                if (res.isEmpty()) return;
                userPhotos.clear();
                for (const auto& f : res) if (auto img = juce::ImageFileFormat::loadFrom(f); img.isValid()) userPhotos.push_back(img);
                showToast("Loaded " + juce::String(userPhotos.size()) + " Real Photos!");
                repaint();
            });
    }

    void openOneShotPicker()
    {
        fileChooser = std::make_unique<juce::FileChooser>("Post One-Shot Audio File", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
            [this](const juce::FileChooser& fc)
            {
                auto res = fc.getResults();
                if (res.isEmpty()) return;
                for (const auto& f : res) createOneShotPost(f);
                viewingPostIdx = static_cast<int>(profile.posts.size()) - 1;
                auditionPostAt(viewingPostIdx);
                switchView(View::MyProfile, 1.0f);
            });
    }

    void createOneShotPost(const juce::File& file)
    {
        auto& rng = juce::Random::getSystemRandom();
        InstaMixProfileState::UserPost p;
        p.title = file.getFileNameWithoutExtension();
        p.filePath = file.getFullPathName();
        p.views = 180 + rng.nextInt(400) + profile.followers / 3;
        p.likes = std::max(12, p.views / 5);
        p.accent = juce::Colour::fromHSV(rng.nextFloat(), 0.78f, 0.92f, 1.0f);

        for (int i = 0; i < 32; ++i)
        {
            const float env = std::exp(-static_cast<float>(i) * 0.11f);
            p.wavePreview[static_cast<size_t>(i)] = juce::jlimit(0.08f, 1.0f, env * (0.55f + rng.nextFloat() * 0.45f));
        }
        addCelebrityCommentToPost(p);
        addCelebrityCommentToPost(p);
        profile.posts.push_back(std::move(p));

        const int boost = 140 + (profile.followers / 10);
        profile.gainFollowers(boost);
        showToast("Posted One-Shot! +" + formatCount(boost) + " Followers");
    }

    void addCelebrityCommentToPost(InstaMixProfileState::UserPost& post)
    {
        auto& rng = juce::Random::getSystemRandom();
        static const char* comments[12] = {
            "This one-shot goes crazy!! Send the kit!", "Bro layered this with TrapQ4 for sure",
            "Instant placement material right here", "Need this 808 in my next album",
            "How is the transient this clean??", "Chat clip this one-shot rn",
            "Put some HalfBaked on this and it's over", "Fire sound design fr",
            "Drop the drumkit link immediately", "Mix is hitting stupid hard",
            "W one-shot W producer", "That punch is insane on monitors"
        };
        auto [name, verified] = pickChatterForFame(rng);
        post.comments.push_back({ name, comments[rng.nextInt(12)], verified });
    }

    void startLiveStream()
    {
        liveChat.clear();
        liveHearts.clear();
        liveViewers = std::max(12, profile.followers / 18 + 15);
        liveChatTimer = 0.0f;
        pushLiveChatMessage(true);
        pushLiveChatMessage(false);
        switchView(View::LiveStream, 1.0f);
    }

    std::pair<juce::String, bool> pickChatterForFame(juce::Random& rng) const
    {
        static const char* tier0[6] = { "bedroom_beats99", "fl_rookie24", "lofi_kid", "typebeat_lurker", "dorm_producer", "beat_collector" };
        static const char* tier1[6] = { "nickmira_vibes", "cymatics_lab", "synth_sensei", "808_plug", "mix_intern", "trap_cookup" };
        static const char* tier2[6] = { "kennybeats", "nickmira", "bnyx", "f1lthy", "plaqueboymax", "agent00" };
        static const char* tier3[6] = { "metroboomin", "pierrebourne", "wheezy", "kaicenat", "ishowspeed", "southside" };
        static const char* tier4[6] = { "timbaland", "mikedean", "pharrell", "taykeith", "metroboomin", "kaicenat" };

        if (profile.followers >= 1000000 && rng.nextInt(100) < 75) return { tier4[rng.nextInt(6)], true };
        if (profile.followers >= 100000  && rng.nextInt(100) < 68) return { tier3[rng.nextInt(6)], true };
        if (profile.followers >= 15000   && rng.nextInt(100) < 60) return { tier2[rng.nextInt(6)], true };
        if (profile.followers >= 1000    && rng.nextInt(100) < 55) return { tier1[rng.nextInt(6)], false };
        return { tier0[rng.nextInt(6)], false };
    }

    void pushLiveChatMessage(bool audioLoud)
    {
        auto& rng = juce::Random::getSystemRandom();
        static const char* prodTips[16] = {
            "Tip: High-pass your melodies around 120Hz so the 808 stays clean",
            "Tip: Try soft clipping your drum bus instead of hard limiting",
            "Tip: Cut 250-350Hz slightly if the mix feels boxy or muddy",
            "Tip: Check your low end in mono using TrapQ4 Mid/Side!",
            "Tip: Sidechain your reverb to the vocal so it stays upfront",
            "Tip: Pan your hi-hat rolls slightly L/R for wider bounce",
            "Tip: Throw OverPork OTT at 25% depth on leads for instant shine",
            "Tip: Add Retro-20 Wobble + Noise on piano chords for instant texture",
            "Tip: Use GrossPork 1/2 Speed on the hook switch-up!",
            "Tip: Leave -6dB headroom before hitting iMaster Maximizer",
            "Tip: Automate HalfBaked mix on the intro for tension!",
            "Tip: Roll off super harsh 8kHz sibilance with a narrow Q bell",
            "Tip: Tune your 808 one-shots to C before laying the pattern",
            "Tip: Layer a short click transient on your kick to cut through",
            "Tip: Less is more - mute one sound to make the beat breathe",
            "Tip: R-Pork at -6dB GR locks vocals right into the pocket"
        };
        static const char* hypeMsgs[10] = {
            "YO THAT OSCILLOSCOPE IS GOING CRAZY!!", "WHOA TURN THIS UP RIGHT NOW",
            "Send me this beat asap!!", "W STREAM W MIX!!", "CHAT SPAM W FOR THIS DROP",
            "Hold on that bounce is actually insane", "Need you in the studio next week fr",
            "That mix is sounding expensive", "TrapPhone OS really cooking rn", "INSTANT CLASSIC!!"
        };

        auto [user, verified] = pickChatterForFame(rng);
        const bool sendTip = !audioLoud || rng.nextInt(100) < 62;
        const juce::String text = sendTip ? prodTips[rng.nextInt(16)] : hypeMsgs[rng.nextInt(10)];
        liveChat.push_back({ user, text, verified, verified ? juce::Colour(0xff38bdf8) : juce::Colour::fromHSV(rng.nextFloat(), 0.65f, 0.95f, 1.0f) });
        if (liveChat.size() > 7) liveChat.pop_front();
    }

    static const char* getCreatorHandle(int idx)
    {
        static const char* h[25] = {
            "tony_destructor", "johnpork_beats", "soundgoodizer_daily", "flstudio_gremlin", "808_mafia_intern",
            "mixbus_crimes", "trap_hihats_247", "ott_at_100pct", "bedroom_grammy", "type_beat_ceo",
            "clipping_is_warmth", "no_sleep_producers", "synth_wizard99", "sub_bass_cult", "vocal_chain_god",
            "lofi_potato_fm", "plugin_hoarder", "grossbeat_enjoyer", "mastering_myth", "delay_lama_fan",
            "midnight_bounce", "stem_dealer", "gain_stage_police", "pork_records", "final_final_v9"
        };
        return h[idx % 25];
    }

    static const char* getCreatorBio(int idx)
    {
        static const char* bios[5] = {
            "PS1 grocery store developer & orange enthusiast.",
            "Official producer memes & mixing hot takes daily.",
            "808 sound designer | 4 Soundgoodizers on Master.",
            "3 AM FL Studio sessions | TrapPhone OS ambassador.",
            "Mixing tips, drum kits & unhinged studio reels."
        };
        return bios[idx % 5];
    }

    // ==========================================================================
    // Views
    // ==========================================================================
    void paintFeed(juce::Graphics& g, juce::Rectangle<float> b)
    {
        const int scroll = getCurrentScroll();
        const int cardIdx = scroll % 25;

        auto media = b.translated(0.0f, slideOffset);
        if (!userPhotos.empty())
            drawRealPhotoReel(g, media, scroll % static_cast<int>(userPhotos.size()));
        else
            drawAnimatedReel(g, media, cardIdx);

        g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.72f), 0.0f, b.getY(),
                                               juce::Colours::transparentBlack, 0.0f, b.getY() + 86.0f, false));
        g.fillRect(b.withHeight(86.0f));
        g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, 0.0f, b.getBottom() - 172.0f,
                                               juce::Colours::black.withAlpha(0.88f), 0.0f, b.getBottom(), false));
        g.fillRect(b.withTrimmedTop(b.getHeight() - 172.0f));

        auto bar = juce::Rectangle<float>(10.0f, 10.0f, b.getWidth() - 20.0f, 20.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f)); g.fillRoundedRectangle(bar, 10.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff58529), bar.getTopLeft(), juce::Colour(0xffdd2a7b), bar.getTopRight(), false));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (scroll / 100.0f)), 10.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("INSTAMIX  " + juce::String(scroll) + "/100  |  MIXED: " + juce::String(scroll) + "%",
                   bar.toNearestInt(), juce::Justification::centred);

        drawReelsActionRail(g, b, cardIdx, scroll);
        drawCreatorOverlay(g, b, cardIdx);

        if (heartPopAlpha > 0.01f)
        {
            const float sc = 1.0f + (1.0f - heartPopAlpha) * 0.65f;
            drawHeartIcon(g, heartPopPos.x, heartPopPos.y - (1.0f - heartPopAlpha) * 35.0f,
                          24.0f * sc, juce::Colour(0xfff43f5e).withAlpha(heartPopAlpha), true);
        }
    }

    void paintCreatorProfile(juce::Graphics& g, juce::Rectangle<float> b)
    {
        const int idx = viewingCreatorIdx;
        const auto accent = juce::Colour::fromHSV(idx / 25.0f, 0.8f, 0.92f, 1.0f);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.5f, juce::Font::bold));
        g.drawText(getCreatorHandle(idx), 78, 12, static_cast<int>(b.getWidth() - 96), 22, juce::Justification::left);

        g.setGradientFill(juce::ColourGradient(accent, 18.0f, 48.0f, accent.darker(0.5f), 74.0f, 104.0f, false));
        g.fillEllipse(18.0f, 48.0f, 58.0f, 58.0f);
        g.setColour(juce::Colours::white); g.drawEllipse(18.0f, 48.0f, 58.0f, 58.0f, 1.8f);

        const int cFollowers = 42000 + idx * 19400 + (profile.followedCards[static_cast<size_t>(idx)] ? 1 : 0);
        const int cFollowing = 118 + (idx * 29) % 450;
        auto drawStat = [&](float x, const juce::String& num, const juce::String& lbl)
        {
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
            g.drawText(num, static_cast<int>(x), 56, 76, 18, juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.62f)); g.setFont(juce::FontOptions(10.5f));
            g.drawText(lbl, static_cast<int>(x), 76, 76, 14, juce::Justification::centred);
        };
        drawStat(92.0f, "25", "Reels");
        drawStat(174.0f, formatCount(cFollowers), "Followers");
        drawStat(256.0f, formatCount(cFollowing), "Following");

        g.setColour(juce::Colours::white.withAlpha(0.85f)); g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText(getCreatorBio(idx), 16, 112, static_cast<int>(b.getWidth() - 32), 28, juce::Justification::topLeft, 2);

        const float gridTop = 194.0f, cellW = (b.getWidth() - 36.0f) / 3.0f, cellH = 104.0f;
        for (int i = 0; i < 6; ++i)
        {
            auto r = juce::Rectangle<float>(12.0f + (i % 3) * (cellW + 6.0f), gridTop + (i / 3) * (cellH + 6.0f), cellW, cellH);
            auto col = juce::Colour::fromHSV(std::fmod((idx + i) * 0.13f, 1.0f), 0.72f, 0.35f, 1.0f);
            g.setGradientFill(juce::ColourGradient(col, r.getTopLeft(), col.darker(0.6f), r.getBottomRight(), false));
            g.fillRoundedRectangle(r, 8.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText("REEL #" + juce::String((idx + i) % 25 + 1), r.toNearestInt(), juce::Justification::centred);
            g.setFont(juce::FontOptions(9.5f));
            g.drawText(formatCount(15000 + i * 8400) + " views", r.withTrimmedTop(cellH - 18.0f).toNearestInt(), juce::Justification::centred);
        }
    }

    void paintMyProfile(juce::Graphics& g, juce::Rectangle<float> b)
    {
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText("MY STUDIO PROFILE", 16, 12, 160, 20, juce::Justification::left);

        const auto tierCol = (profile.followers >= 100000) ? juce::Colour(0xfff59e0b) : juce::Colour(0xff38bdf8);
        auto badge = juce::Rectangle<float>(b.getRight() - 134.0f, 10.0f, 122.0f, 22.0f);
        g.setColour(tierCol.withAlpha(0.22f)); g.fillRoundedRectangle(badge, 8.0f);
        g.setColour(tierCol); g.drawRoundedRectangle(badge, 8.0f, 1.0f);
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(profile.getFameTierName(), badge.toNearestInt(), juce::Justification::centred);

        const float ringPulse = 0.5f + 0.5f * std::sin(animTime * 6.0f);
        g.setColour(juce::Colour(0xffe1306c).withAlpha(0.45f + ringPulse * 0.45f));
        g.drawEllipse(14.0f, 44.0f, 62.0f, 62.0f, 2.5f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff58529), 18.0f, 48.0f, juce::Colour(0xffdd2a7b), 72.0f, 102.0f, false));
        g.fillEllipse(18.0f, 48.0f, 54.0f, 54.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText("ME", 18, 48, 54, 54, juce::Justification::centred);

        if (profile.followers >= 15000)
        {
            g.setColour(juce::Colour(0xff38bdf8));
            g.fillEllipse(b.getRight() - 28.0f, 54.0f, 16.0f, 16.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText("V", static_cast<int>(b.getRight() - 28), 54, 16, 16, juce::Justification::centred);
        }

        auto drawStat = [&](float x, const juce::String& num, const juce::String& lbl)
        {
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.5f, juce::Font::bold));
            g.drawText(num, static_cast<int>(x), 80, 74, 18, juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.6f)); g.setFont(juce::FontOptions(10.0f));
            g.drawText(lbl, static_cast<int>(x), 98, 74, 14, juce::Justification::centred);
        };
        drawStat(88.0f, juce::String(profile.posts.size()), "One-Shots");
        drawStat(170.0f, formatCount(profile.followers), "Followers");
        drawStat(252.0f, formatCount(profile.following), "Following");

        g.setColour(juce::Colours::white.withAlpha(0.72f)); g.setFont(juce::FontOptions(10.5f));
        g.drawText("Tap any posted One-Shot to audition through FX!", 16, 124, static_cast<int>(b.getWidth() - 32), 18, juce::Justification::left);

        auto liveRect = goLiveBtn.getBounds().toFloat().expanded(2.5f);
        g.setColour(juce::Colour(0xffef4444).withAlpha(0.25f + ringPulse * 0.55f));
        g.drawRoundedRectangle(liveRect, 11.0f, 2.2f);

        const float gridTop = 204.0f;
        if (profile.posts.empty())
        {
            auto box = juce::Rectangle<float>(16.0f, gridTop, b.getWidth() - 32.0f, 180.0f);
            g.setColour(juce::Colours::white.withAlpha(0.05f)); g.fillRoundedRectangle(box, 14.0f);
            g.setColour(juce::Colours::white.withAlpha(0.16f)); g.drawRoundedRectangle(box, 14.0f, 1.2f);
            g.setColour(juce::Colours::white.withAlpha(0.68f)); g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            g.drawText("DRAG & DROP ONE-SHOTS HERE\n(.wav / .mp3 / .aif)\n\nTap posts to audition & gain famous comments!",
                       box.toNearestInt(), juce::Justification::centred);
            return;
        }

        const float cellW = (b.getWidth() - 36.0f) / 3.0f, cellH = 98.0f;
        const int count = std::min(9, static_cast<int>(profile.posts.size()));
        for (int i = 0; i < count; ++i)
        {
            const int postIndex = static_cast<int>(profile.posts.size()) - 1 - i;
            const auto& post = profile.posts[static_cast<size_t>(postIndex)];
            auto r = juce::Rectangle<float>(12.0f + (i % 3) * (cellW + 6.0f), gridTop + (i / 3) * (cellH + 6.0f), cellW, cellH);
            g.setGradientFill(juce::ColourGradient(post.accent.withMultipliedBrightness(0.35f), r.getTopLeft(),
                                                   juce::Colour(0xff0b0e16), r.getBottomRight(), false));
            g.fillRoundedRectangle(r, 8.0f);
            g.setColour(post.accent.withAlpha(0.55f)); g.drawRoundedRectangle(r, 8.0f, 1.0f);

            g.setColour(post.accent);
            const float bw = (r.getWidth() - 12.0f) / 16.0f;
            for (int k = 0; k < 16; ++k)
            {
                const float bh = post.wavePreview[static_cast<size_t>(k * 2)] * 34.0f;
                g.fillRect(r.getX() + 6.0f + k * bw, r.getCentreY() - bh * 0.5f, bw - 1.5f, bh);
            }

            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.drawText(post.title.substring(0, 12), r.withHeight(18.0f).toNearestInt(), juce::Justification::centred);
            g.setColour(juce::Colours::white.withAlpha(0.75f)); g.setFont(juce::FontOptions(9.0f));
            g.drawText(formatCount(post.views) + " views", r.withTrimmedTop(cellH - 16.0f).toNearestInt(), juce::Justification::centred);
        }
    }

    void paintPostDetail(juce::Graphics& g, juce::Rectangle<float> b)
    {
        if (viewingPostIdx < 0 || viewingPostIdx >= static_cast<int>(profile.posts.size())) return;
        const auto& post = profile.posts[static_cast<size_t>(viewingPostIdx)];
        const float playProg = (auditioningPostIdx == viewingPostIdx && getAuditionProgress) ? getAuditionProgress() : 0.0f;

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("ONE-SHOT POST", 78, 12, static_cast<int>(b.getWidth() - 96), 22, juce::Justification::left);

        // Auditionable Waveform Card with Live Playhead
        auto card = juce::Rectangle<float>(14.0f, 44.0f, b.getWidth() - 28.0f, 140.0f);
        g.setGradientFill(juce::ColourGradient(post.accent.withMultipliedBrightness(0.32f), card.getTopLeft(),
                                               juce::Colour(0xff070a10), card.getBottomRight(), false));
        g.fillRoundedRectangle(card, 14.0f);
        g.setColour(post.accent.withAlpha(playProg > 0.001f ? 0.9f : 0.5f)); g.drawRoundedRectangle(card, 14.0f, 1.4f);

        const float waveX = card.getX() + 12.0f, waveW = card.getWidth() - 24.0f;
        const float bw = waveW / 32.0f;
        for (int k = 0; k < 32; ++k)
        {
            const float normK = static_cast<float>(k) / 31.0f;
            const bool played = (playProg > 0.001f && normK <= playProg);
            g.setColour(played ? juce::Colours::white : post.accent);
            const float bh = post.wavePreview[static_cast<size_t>(k)] * (70.0f + audioPulse * 24.0f);
            g.fillRoundedRectangle(waveX + k * bw, card.getCentreY() - bh * 0.5f, bw - 2.0f, bh, 2.0f);
        }

        if (playProg > 0.001f)
        {
            const float px = waveX + playProg * waveW;
            g.setColour(juce::Colours::white);
            g.drawVerticalLine(static_cast<int>(px), card.getY() + 24.0f, card.getBottom() - 24.0f);
        }

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText(post.title, card.withHeight(28.0f).toNearestInt(), juce::Justification::centred);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(formatCount(post.views) + " Views   |   " + formatCount(post.likes) + " Likes   |   Tap to Play",
                   card.withTrimmedTop(114.0f).toNearestInt(), juce::Justification::centred);

        // Comments Section
        g.setColour(juce::Colours::white.withAlpha(0.65f)); g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText("COMMENTS (" + juce::String(post.comments.size()) + ")", 16, 232, 200, 18, juce::Justification::left);

        float cy = 256.0f;
        const int maxShow = std::min(6, static_cast<int>(post.comments.size()));
        for (int i = 0; i < maxShow; ++i)
        {
            const auto& c = post.comments[post.comments.size() - 1 - static_cast<size_t>(i)];
            g.setColour(c.verified ? juce::Colour(0xff38bdf8) : juce::Colour(0xffcbd5e1));
            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawText("@" + c.user + (c.verified ? " [V]" : ""), 16, static_cast<int>(cy), static_cast<int>(b.getWidth() - 32), 16, juce::Justification::left);
            g.setColour(juce::Colours::white.withAlpha(0.9f));
            g.setFont(juce::FontOptions(11.5f));
            g.drawText(c.text, 16, static_cast<int>(cy + 15), static_cast<int>(b.getWidth() - 32), 18, juce::Justification::left);
            cy += 38.0f;
        }
    }

    void paintLiveStream(juce::Graphics& g, juce::Rectangle<float> b)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff131024).brighter(audioPulse * 0.25f), b.getTopLeft(),
                                               juce::Colour(0xff05070c), b.getBottomRight(), false));
        g.fillRect(b);

        const float scopeMidY = b.getY() + b.getHeight() * 0.36f;
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawHorizontalLine(static_cast<int>(scopeMidY), b.getX(), b.getRight());

        juce::Path wave;
        for (size_t i = 0; i < liveWave.size(); ++i)
        {
            const float x = b.getX() + (static_cast<float>(i) / static_cast<float>(liveWave.size() - 1)) * b.getWidth();
            const float amp = juce::jlimit(-1.0f, 1.0f, liveWave[i]);
            const float idle = std::sin(animTime * 4.0f + static_cast<float>(i) * 0.08f) * 0.03f;
            const float y = scopeMidY - (amp + idle) * 115.0f;
            if (i == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
        }
        g.setColour(juce::Colour(0xffec4899).withAlpha(0.32f)); g.strokePath(wave, juce::PathStrokeType(7.0f));
        g.setColour(juce::Colour(0xff22d3ee)); g.strokePath(wave, juce::PathStrokeType(2.5f));

        const float pulse = 0.5f + 0.5f * std::sin(animTime * 9.0f);
        auto livePill = juce::Rectangle<float>(12.0f, 12.0f, 54.0f, 24.0f);
        g.setColour(juce::Colour(0xffef4444).interpolatedWith(juce::Colour(0xfff43f5e), pulse));
        g.fillRoundedRectangle(livePill, 6.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("LIVE", livePill.toNearestInt(), juce::Justification::centred);

        auto viewPill = juce::Rectangle<float>(72.0f, 12.0f, 92.0f, 24.0f);
        g.setColour(juce::Colours::black.withAlpha(0.55f)); g.fillRoundedRectangle(viewPill, 6.0f);
        g.setColour(juce::Colours::white);
        g.drawText(formatCount(liveViewers) + " watching", viewPill.toNearestInt(), juce::Justification::centred);

        g.setColour(juce::Colours::white.withAlpha(0.65f)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(profile.handle + "  |  " + profile.getFameTierName(), 14, 42, static_cast<int>(b.getWidth() - 28), 16, juce::Justification::left);

        g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, 0.0f, b.getBottom() - 285.0f,
                                               juce::Colours::black.withAlpha(0.88f), 0.0f, b.getBottom(), false));
        g.fillRect(b.withTrimmedTop(b.getHeight() - 285.0f));

        float cy = b.getBottom() - 26.0f;
        for (int i = static_cast<int>(liveChat.size()) - 1; i >= 0; --i)
        {
            const auto& m = liveChat[static_cast<size_t>(i)];
            cy -= 36.0f;
            if (cy < b.getY() + 180.0f) break;
            g.setColour(m.col); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText("@" + m.user + (m.verified ? " [VERIFIED]" : ""), 14, static_cast<int>(cy), static_cast<int>(b.getWidth() - 56), 14, juce::Justification::left);
            g.setColour(juce::Colours::white.withAlpha(0.92f)); g.setFont(juce::FontOptions(11.0f));
            g.drawFittedText(m.text, 14, static_cast<int>(cy + 14), static_cast<int>(b.getWidth() - 56), 22, juce::Justification::topLeft, 2);
        }

        for (const auto& h : liveHearts)
            drawHeartIcon(g, h.x, h.y, h.size, h.col.withAlpha(h.alpha), true);
    }

    // ==========================================================================
    // Portrait Reel Animations & Overlays
    // ==========================================================================
    void drawRealPhotoReel(juce::Graphics& g, juce::Rectangle<float> area, int photoIdx)
    {
        const auto& img = userPhotos[static_cast<size_t>(photoIdx)];
        const float zoom = 1.07f + 0.05f * std::sin(animTime * 0.75f) + audioPulse * 0.06f;
        const float panX = std::sin(animTime * 0.48f) * 12.0f;
        const float panY = std::cos(animTime * 0.36f) * 9.0f;
        auto zoomed = area.withSizeKeepingCentre(area.getWidth() * zoom, area.getHeight() * zoom).translated(panX, panY);
        g.drawImage(img, zoomed, juce::RectanglePlacement::fillDestination);
    }

    void drawAnimatedReel(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx)
    {
        const int scene = (cardIdx == 0) ? 0 : (1 + ((cardIdx - 1) % 6));
        const auto accent = juce::Colour::fromHSV(std::fmod(cardIdx * 0.11f, 1.0f), 0.82f, 0.96f, 1.0f);

        if (scene == 0)
        {
            const float hy = b.getY() + b.getHeight() * 0.47f, cx = b.getCentreX();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a473d), 0.0f, b.getY(), juce::Colour(0xff9a9687), 0.0f, hy, false));
            g.fillRect(b.withBottom(hy));
            g.setColour(juce::Colour(0xffe2e8f0));
            for (int k = 0; k < 2; ++k)
            {
                juce::Path l; const float s = (k == 0) ? -1.0f : 1.0f;
                l.startNewSubPath(cx + s * 26.0f, b.getY() + 18.0f); l.lineTo(cx + s * 40.0f, b.getY() + 18.0f);
                l.lineTo(cx + s * 24.0f, b.getY() + 92.0f); l.lineTo(cx + s * 16.0f, b.getY() + 92.0f); l.closeSubPath();
                g.fillPath(l);
            }
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xffb8b8b2), 0.0f, hy, juce::Colour(0xffe5e5e0), 0.0f, b.getBottom(), false));
            g.fillRect(b.withTop(hy));
            g.setColour(juce::Colours::black.withAlpha(0.22f));
            for (int i = -4; i <= 4; ++i) g.drawLine(cx + i * 24.0f, hy, cx + i * 115.0f, b.getBottom(), 1.2f);
            const float scrollZ = std::fmod(animTime * 1.5f, 1.0f);
            for (int r = 0; r < 9; ++r) { float t = (r + scrollZ) / 9.0f; g.drawHorizontalLine(static_cast<int>(hy + t * t * (b.getBottom() - hy)), b.getX(), b.getRight()); }

            auto dairy = juce::Rectangle<float>(b.getX() + 8.0f, hy - 124.0f, b.getWidth() * 0.44f, 138.0f);
            g.setColour(juce::Colour(0xff2b4c59)); g.fillRect(dairy);
            g.setColour(juce::Colour(0xffcbd5e1)); g.fillRect(dairy.reduced(6.0f, 22.0f).withBottom(dairy.getBottom() - 14.0f));
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText("DAIRY", static_cast<int>(dairy.getX()), static_cast<int>(dairy.getY() + 3), static_cast<int>(dairy.getWidth()), 16, juce::Justification::centred);
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 6; ++col)
                {
                    g.setColour((row == 2 && col > 2) ? juce::Colour(0xfff59e0b) : juce::Colours::white);
                    g.fillRoundedRectangle(dairy.getX() + 12.0f + col * 22.0f, dairy.getY() + 30.0f + row * 31.0f, 14.0f, 16.0f, 2.0f);
                }

            auto shelf = juce::Rectangle<float>(cx + 12.0f, hy - 108.0f, b.getWidth() * 0.44f, 122.0f);
            g.setColour(juce::Colour(0xffd6d3c9)); g.fillRect(shelf);
            const juce::Colour bCols[4] = { juce::Colour(0xffdc2626), juce::Colour(0xfff59e0b), juce::Colour(0xff16a34a), juce::Colour(0xff2563eb) };
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 5; ++col)
                {
                    g.setColour(bCols[(row + col) % 4]);
                    g.fillRect(shelf.getX() + 6.0f + col * 26.0f, shelf.getY() + 8.0f + row * 28.0f, 20.0f, 20.0f);
                }

            const float bounce = std::abs(std::sin(animTime * 4.8f));
            const float bx = cx - 8.0f + std::sin(animTime * 2.1f) * 38.0f;
            const float bGround = hy + 82.0f + std::sin(animTime * 1.4f) * 20.0f;
            const float by = bGround - bounce * (52.0f + audioPulse * 38.0f), br = 16.0f + audioPulse * 4.0f;
            g.setColour(juce::Colours::black.withAlpha(0.28f * (1.0f - bounce * 0.5f)));
            g.fillEllipse(bx - br * 0.9f, bGround + 10.0f, br * 1.8f, 7.0f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffef08a), bx - 5.0f, by - 6.0f, juce::Colour(0xffca8a04), bx + br, by + br, true));
            g.fillEllipse(bx - br, by - br, br * 2.0f, br * 2.0f);
        }
        else if (scene == 1)
        {
            const float hy = b.getY() + b.getHeight() * 0.50f;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0f0524), 0.0f, b.getY(), juce::Colour(0xff581c87), 0.0f, hy, false));
            g.fillRect(b.withBottom(hy));
            g.setColour(juce::Colour(0xff090414)); g.fillRect(b.withTop(hy));
            const float sunR = 70.0f + audioPulse * 20.0f;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfffde047), b.getCentreX(), hy - sunR, juce::Colour(0xffec4899), b.getCentreX(), hy + 10.0f, false));
            g.fillEllipse(b.getCentreX() - sunR, hy - sunR * 0.85f, sunR * 2.0f, sunR * 2.0f);
            g.setColour(juce::Colour(0xff0f0524));
            for (int s = 0; s < 5; ++s) g.fillRect(b.getCentreX() - sunR, hy - 6.0f - s * 11.0f, sunR * 2.0f, 3.0f);
            g.setColour(juce::Colour(0xffec4899).withAlpha(0.75f));
            for (int i = -5; i <= 5; ++i) g.drawLine(b.getCentreX() + i * 18.0f, hy, b.getCentreX() + i * 95.0f, b.getBottom(), 1.4f);
            const float z = std::fmod(animTime * 2.0f, 1.0f);
            for (int r = 0; r < 10; ++r) { float t = (r + z) / 10.0f; g.drawHorizontalLine(static_cast<int>(hy + t * t * (b.getBottom() - hy)), b.getX(), b.getRight()); }
        }
        else if (scene == 2)
        {
            g.fillAll(juce::Colour(0xff070a12));
            const float cx = b.getCentreX(), cy = b.getCentreY() - 20.0f;
            const float kick = std::pow(std::abs(std::sin(animTime * 5.2f)), 4.0f) * 0.45f + audioPulse * 0.9f;
            for (int r = 0; r < 4; ++r)
            {
                float ph = std::fmod(animTime * 1.0f + r * 0.25f, 1.0f), rad = 75.0f + ph * 140.0f;
                g.setColour(accent.withAlpha((1.0f - ph) * 0.5f)); g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 3.0f);
            }
            const float coneR = 96.0f + kick * 18.0f;
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff374151), cx - coneR, cy - coneR, juce::Colour(0xff090b10), cx + coneR, cy + coneR, true));
            g.fillEllipse(cx - coneR, cy - coneR, coneR * 2.0f, coneR * 2.0f);
            g.setColour(accent); g.drawEllipse(cx - coneR, cy - coneR, coneR * 2.0f, coneR * 2.0f, 3.0f);
            const float capR = 38.0f + kick * 10.0f;
            g.setColour(juce::Colour(0xff0f172a)); g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
            g.drawText("808", static_cast<int>(cx - 30), static_cast<int>(cy - 10), 60, 20, juce::Justification::centred);
        }
        else if (scene == 3)
        {
            g.setGradientFill(juce::ColourGradient(accent.withMultipliedBrightness(0.24f), b.getTopLeft(), juce::Colour(0xff05070e), b.getBottomRight(), false));
            g.fillRect(b);
            const float ax = animTime * 1.0f, ay = animTime * 1.35f, cx = b.getCentreX(), cy = b.getCentreY() - 25.0f, sz = 80.0f + audioPulse * 26.0f;
            std::array<juce::Point<float>, 8> pts;
            for (int i = 0; i < 8; ++i)
            {
                float x = (i & 1) ? 1.0f : -1.0f, y = (i & 2) ? 1.0f : -1.0f, z = (i & 4) ? 1.0f : -1.0f;
                float ry = y * std::cos(ax) - z * std::sin(ax), rz = y * std::sin(ax) + z * std::cos(ax);
                float rx = x * std::cos(ay) + rz * std::sin(ay); rz = -x * std::sin(ay) + rz * std::cos(ay);
                float persp = 3.2f / (4.4f - rz); pts[static_cast<size_t>(i)] = { cx + rx * sz * persp, cy + ry * sz * persp };
            }
            const int edges[12][2] = { {0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7} };
            g.setColour(accent); for (auto& e : edges) g.drawLine(pts[e[0]].x, pts[e[0]].y, pts[e[1]].x, pts[e[1]].y, 2.8f);
            g.setColour(juce::Colours::white); for (auto& p : pts) g.fillEllipse(p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f);
        }
        else if (scene == 4)
        {
            g.fillAll(juce::Colour(0xff030612));
            const float cx = b.getCentreX(), cy = b.getCentreY() - 10.0f;
            for (int i = 0; i < 64; ++i)
            {
                const float angle = i * 2.39996f, depth = std::fmod(animTime * (0.75f + audioPulse * 0.7f) + i * 0.016f, 1.0f);
                const float r1 = depth * depth * 260.0f, r0 = std::max(0.0f, (depth - 0.06f) * (depth - 0.06f) * 260.0f);
                g.setColour(accent.interpolatedWith(juce::Colours::white, depth).withAlpha(depth));
                g.drawLine(cx + std::cos(angle) * r0, cy + std::sin(angle) * r0, cx + std::cos(angle) * r1, cy + std::sin(angle) * r1, 1.5f + depth * 2.5f);
            }
        }
        else if (scene == 5)
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1c1917), b.getTopLeft(), juce::Colour(0xff09090b), b.getBottomRight(), false));
            g.fillRect(b);
            const float cx = b.getCentreX(), cy = b.getCentreY() - 24.0f, r = 115.0f;
            g.setColour(juce::Colour(0xff0a0a0c)); g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            for (float gr = 48.0f; gr < r - 4.0f; gr += 9.0f) g.drawEllipse(cx - gr, cy - gr, gr * 2.0f, gr * 2.0f, 1.0f);
            const float a = animTime * 2.8f;
            g.setColour(accent); g.fillEllipse(cx - 38.0f, cy - 38.0f, 76.0f, 76.0f);
            g.setColour(juce::Colours::white); g.drawLine(cx, cy, cx + std::cos(a) * 34.0f, cy + std::sin(a) * 34.0f, 3.0f);
        }
        else
        {
            g.fillAll(juce::Colour(0xff050911));
            const int bars = 14; const float bw = (b.getWidth() - 40.0f) / bars;
            for (int i = 0; i < bars; ++i)
            {
                const float h = (0.25f + 0.45f * std::abs(std::sin(animTime * 4.2f + i * 0.55f)) + audioPulse * 0.45f) * 210.0f;
                auto col = juce::Colour::fromHSV(std::fmod(i / 14.0f + animTime * 0.12f, 1.0f), 0.85f, 0.95f, 0.9f);
                g.setColour(col); g.fillRoundedRectangle(20.0f + i * bw, b.getCentreY() + 60.0f - h, bw - 5.0f, h, 4.0f);
                g.setColour(col.withAlpha(0.25f)); g.fillRoundedRectangle(20.0f + i * bw, b.getCentreY() + 64.0f, bw - 5.0f, h * 0.35f, 4.0f);
            }
        }
    }

    void drawHeartIcon(juce::Graphics& g, float cx, float cy, float sz, juce::Colour col, bool filled)
    {
        juce::Path p;
        p.startNewSubPath(cx, cy + sz * 0.45f);
        p.cubicTo(cx - sz * 0.9f, cy - sz * 0.05f, cx - sz * 0.55f, cy - sz * 0.72f, cx, cy - sz * 0.22f);
        p.cubicTo(cx + sz * 0.55f, cy - sz * 0.72f, cx + sz * 0.9f, cy - sz * 0.05f, cx, cy + sz * 0.45f);
        p.closeSubPath();
        g.setColour(col);
        if (filled) g.fillPath(p); else g.strokePath(p, juce::PathStrokeType(2.2f));
    }

    void drawReelsActionRail(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx, int scroll)
    {
        const float rx = b.getRight() - 28.0f, baseY = b.getBottom() - 235.0f;
        const bool liked = profile.likedCards[static_cast<size_t>(cardIdx)];

        drawHeartIcon(g, rx, baseY, 17.0f, liked ? juce::Colour(0xfff43f5e) : juce::Colours::white, liked);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(juce::String(121 + cardIdx * 7 + (liked ? 1 : 0)) + "K", static_cast<int>(rx - 22), static_cast<int>(baseY + 11), 44, 14, juce::Justification::centred);

        g.drawEllipse(rx - 9.0f, baseY + 40.0f, 18.0f, 16.0f, 2.0f);
        g.drawText(juce::String(135 + scroll * 3), static_cast<int>(rx - 22), static_cast<int>(baseY + 59), 44, 14, juce::Justification::centred);

        g.drawRoundedRectangle(rx - 8.0f, baseY + 88.0f, 16.0f, 12.0f, 3.0f, 1.8f);
        g.drawText("12.5K", static_cast<int>(rx - 22), static_cast<int>(baseY + 104), 44, 14, juce::Justification::centred);

        juce::Path plane; plane.startNewSubPath(rx - 9.0f, baseY + 134.0f); plane.lineTo(rx + 9.0f, baseY + 128.0f); plane.lineTo(rx + 1.0f, baseY + 144.0f); plane.closeSubPath();
        g.strokePath(plane, juce::PathStrokeType(1.9f));
        g.drawText("37.9K", static_cast<int>(rx - 22), static_cast<int>(baseY + 147), 44, 14, juce::Justification::centred);

        auto disc = juce::Rectangle<float>(rx - 14.0f, b.getBottom() - 42.0f, 28.0f, 28.0f);
        g.setColour(juce::Colour::fromHSV(cardIdx / 25.0f, 0.8f, 0.85f, 1.0f)); g.fillRoundedRectangle(disc, 6.0f);
        g.setColour(juce::Colours::white); g.drawRoundedRectangle(disc, 6.0f, 1.6f);
        const float a = animTime * 3.2f;
        g.drawLine(disc.getCentreX(), disc.getCentreY(), disc.getCentreX() + std::cos(a) * 8.0f, disc.getCentreY() + std::sin(a) * 8.0f, 2.0f);
    }

    void drawCreatorOverlay(juce::Graphics& g, juce::Rectangle<float> b, int cardIdx)
    {
        static const char* captions[25] = {
            "nobody said anything about the oranges", "John Pork is calling... do you answer?",
            "POV: 4 Soundgoodizers on the master bus", "Me: one quick EQ tweak (4 hours later)",
            "When the 808 shakes the whole room", "Redlining = Headlining (certified)",
            "That hi-hat roll that saves the whole beat", "Scrolling reels while my loop plays 400x",
            "Is this muddy or just 'vintage warmth'?", "Exporting Final_Mix_v12_REAL.wav",
            "HalfTime turned a trash melody into a hit", "Supermassive at 100% wet = instant movie",
            "Just one more plugin and I'm famous", "My laptop fan sounds like a jet engine",
            "Client asked for 'more vibe'???", "Car test in a 2006 Honda Civic",
            "R-Vox on vocals is basically a cheat code", "Why does my beat slap at 3 AM?",
            "Muted the snare by accident -> fire", "Adding saturation until it screams",
            "Doomscrolling literally mixing my track", "Zero music theory, 100% vibes",
            "When the sidechain pump hits just right", "Who needs sleep at 140 BPM?",
            "100/100 MAX MIXED! Certified Soundgoodized!"
        };

        const float yBase = b.getBottom() - 88.0f;
        const auto accent = juce::Colour::fromHSV(cardIdx / 25.0f, 0.8f, 0.9f, 1.0f);

        g.setColour(accent); g.fillEllipse(14.0f, yBase, 26.0f, 26.0f);
        g.setColour(juce::Colours::white); g.drawEllipse(14.0f, yBase, 26.0f, 26.0f, 1.2f);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(getCreatorHandle(cardIdx), 46, static_cast<int>(yBase + 2), 114, 20, juce::Justification::left);

        const bool isFollowing = profile.followedCards[static_cast<size_t>(cardIdx)];
        auto fBox = juce::Rectangle<float>(164.0f, yBase + 2.0f, 62.0f, 20.0f);
        g.setColour(isFollowing ? juce::Colours::white.withAlpha(0.22f) : juce::Colour(0xff2563eb));
        g.fillRoundedRectangle(fBox, 6.0f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(isFollowing ? "Following" : "Follow", fBox.toNearestInt(), juce::Justification::centred);

        g.setColour(juce::Colours::white.withAlpha(0.65f)); g.setFont(juce::FontOptions(10.0f));
        g.drawText("Tap @handle to view profile  |  Double-tap to like", 14, static_cast<int>(yBase + 28), static_cast<int>(b.getWidth() - 82), 14, juce::Justification::left);

        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(captions[cardIdx], 14, static_cast<int>(yBase + 46), static_cast<int>(b.getWidth() - 82), 34, juce::Justification::topLeft, 2);
    }

    juce::AudioProcessorValueTreeState& apvts;
    InstaMixProfileState& profile;
    std::function<float()> getAudioPeak;
    std::function<void(float*, int)> fetchScopeMono;
    std::function<bool(const juce::File&)> auditionOneShot;
    std::function<float()> getAuditionProgress;

    View currentView = View::Feed;
    int viewingCreatorIdx = 0, viewingPostIdx = -1, auditioningPostIdx = -1;
    int liveViewers = 18, usageTicks = 0;

    juce::TextButton loadPhotosBtn, modeBtn, resetBtn, prevBtn, nextBtn;
    juce::TextButton navFeedBtn, navPostBtn, navProfileBtn;
    juce::TextEditor myHandleEditor;
    juce::TextButton goLiveBtn, addOneShotBtn, backBtn, creatorFollowBtn, playPostBtn, deletePostBtn, endLiveBtn;

    std::vector<juce::Image> userPhotos;
    std::deque<LiveChatMsg> liveChat;
    std::vector<FloatingHeart> liveHearts;
    std::array<float, 256> liveWave;
    std::unique_ptr<juce::FileChooser> fileChooser;

    bool isDragHovering = false;
    float animTime = 0.0f, audioPulse = 0.0f, slideOffset = 0.0f, slideVel = 0.0f, viewSlideX = 0.0f;
    float dragStartY = 0.0f, heartPopAlpha = 0.0f, liveChatTimer = 0.0f, toastTimer = 0.0f;
    juce::String toastMessage;
    juce::Colour toastColour { 0xff22c55e };
    juce::Point<float> heartPopPos;
};
