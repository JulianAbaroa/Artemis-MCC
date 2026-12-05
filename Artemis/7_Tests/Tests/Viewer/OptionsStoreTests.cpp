#include <gtest/gtest.h>

import DevTools.Viewer.Options.State;
import DevTools.Viewer.Options.Type;
import std;

// The options store of the Viewer, built from its own sources (they import nothing but std), so the preferences file can be checked without
// the game. A preferences file written by an older build can hold the keys of options that were removed.

namespace
{
    using DevTools::Viewer::Options::State::OptionsStore;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::FlagInfo;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Options::Type::FlagOfViewFocus;
    using DevTools::Viewer::Options::Type::IsFlagOn;
    using DevTools::Viewer::Options::Type::Section;
    using DevTools::Viewer::Options::Type::ViewBlockFactorOf;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_LayerCount;
    using DevTools::Viewer::Options::Type::k_Layers;
    using DevTools::Viewer::Options::Type::k_ScalarCount;
    using DevTools::Viewer::Options::Type::k_Scalars;

    // Keys of options removed by VW.P: a file saved before still has them.
    constexpr std::array<std::string_view, 10> k_RemovedKeys{ "FirstPersonOverOverlay", "FirstPersonMaskShown", "SceneColorByGameHdr",
        "WaitFrameScene", "RecordFrameClock", "Overlay", "OverlayInScene", "DriveGameCamera", "MapCollision", "GameFov" };

    // return: How many flags belong to a layer, each one with a saved Custom value (Custom_<Key>).
    auto CountLayeredFlags() -> std::size_t
    {
        return k_Flags.size() - static_cast<std::size_t>(std::ranges::count_if(k_Flags, [](const FlagInfo& info) { return info.Owner == Layer::Count; }));
    }

    // return: How many flags are saved by their own key, the ones that belong to no layer.
    auto CountLooseFlags() -> std::size_t
    {
        return static_cast<std::size_t>(std::ranges::count_if(k_Flags, [](const FlagInfo& info) { return info.Owner == Layer::Count; }));
    }

    // Sets the level of every layer.
    auto SetAllLevels(OptionsStore& store, Level level) -> void
    {
        for (const auto& info : k_Layers) store.SetLevel(info.Id, level);
    }

    auto Snapshot(const OptionsStore& store) -> std::string
    {
        std::ostringstream stream{};
        store.Save(stream);
        return stream.str();
    }
}

TEST(OptionsStoreTests, LoadIgnoresTheKeysOfRemovedOptionsAndKeepsTheOthers)
{
    OptionsStore store{};
    store.SetEnabled(Flag::HideGameHud, true);
    store.SetScalar(Scalar::SceneColorScale, 0.5f);
    const std::string before{ Snapshot(store) };

    for (const std::string_view key : k_RemovedKeys)
    {
        store.Load(key, "1");
        store.Load(key, "0");
        store.Load(key, "not a value");
    }

    store.Load("NotAnOption", "1");
    store.Load("", "");

    EXPECT_EQ(Snapshot(store), before);
    EXPECT_TRUE(store.IsEnabled(Flag::HideGameHud));
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::SceneColorScale), 0.5f);
}

TEST(OptionsStoreTests, AnOldPreferencesFileLoadsLineByLineWithoutTheRemovedKeys)
{
    // The lines of a file from before: the removed keys between options that stay.
    const std::array<std::pair<std::string_view, std::string_view>, 12> lines{ {
        { "HideGameHud", "1" },
        { "FirstPersonOverOverlay", "1" },
        { "SceneColorByGameHdr", "1" },
        { "SceneColorScale", "0.0625" },
        { "RecordFrameClock", "1" },
        { "WaitFrameScene", "0" },
        { "FirstPersonMaskShown", "1" },
        { "Overlay", "1" },
        { "OverlayInScene", "1" },
        { "DriveGameCamera", "1" },
        { "MapCollision", "1" },
        { "GameFov", "90" }
    } };

    OptionsStore store{};

    for (const auto& [key, value] : lines) store.Load(key, value);

    EXPECT_TRUE(store.IsEnabled(Flag::HideGameHud));
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::SceneColorScale), 0.0625f);

    // What is saved now has none of the removed keys.
    const std::string saved{ Snapshot(store) };

    for (const std::string_view key : k_RemovedKeys)
    {
        EXPECT_EQ(saved.find(std::string{ "Viewer_" } + std::string{ key } + "="), std::string::npos) << key;
    }
}

TEST(OptionsStoreTests, SaveWritesEveryOptionAndLoadRestoresIt)
{
    OptionsStore store{};
    store.SetEnabled(Flag::HideGameHud, true);
    store.SetEnabled(Flag::HideFirstPerson, true);
    store.SetLevel(Layer::Players, Level::Full);
    store.SetLevel(Layer::Health, Level::Off);
    store.SetScalar(Scalar::SceneColorScale, 0.000244140625f);

    const std::string saved{ Snapshot(store) };
    EXPECT_EQ(static_cast<std::size_t>(std::ranges::count(saved, '\n')), k_LayerCount + CountLayeredFlags() + 1 + CountLooseFlags() + k_ScalarCount);

    OptionsStore restored{};
    std::istringstream stream{ saved };
    std::string line{};

    while (std::getline(stream, line))
    {
        const std::size_t separator{ line.find('=') };
        ASSERT_NE(separator, std::string::npos);
        ASSERT_EQ(line.rfind(OptionsStore::k_PreferencePrefix, 0), 0u);

        restored.Load(std::string_view{ line }.substr(OptionsStore::k_PreferencePrefix.size(), separator - OptionsStore::k_PreferencePrefix.size()),
            std::string_view{ line }.substr(separator + 1));
    }

    EXPECT_EQ(Snapshot(restored), saved);
    EXPECT_TRUE(restored.IsEnabled(Flag::HideGameHud));
    EXPECT_EQ(restored.GetLevel(Layer::Players), Level::Full);
    EXPECT_EQ(restored.GetLevel(Layer::Health), Level::Off);
    EXPECT_EQ(restored.GetLevel(Layer::View), Level::Custom);
    // Saved with 6 significant digits, so the value is the same only up to them.
    EXPECT_NEAR(restored.GetScalar(Scalar::SceneColorScale), 0.000244140625f, 1e-8f);
}

TEST(OptionsStoreTests, EveryLayerAtCustomGivesTheDefaultsOfBeforeTheLayers)
{
    OptionsStore store{};

    // The flags of the layers start in Custom (Obs aside) and the Custom value of each one is what Minimal showed before Custom.
    for (const FlagInfo& info : k_Flags)
    {
        EXPECT_EQ(store.IsEnabled(info.Id), info.Default) << info.Key;
        if (info.Owner != Layer::Count) EXPECT_EQ(store.IsCustom(info.Id), info.Default) << info.Key;
    }

    // The same with every layer put at Custom, Obs included.
    SetAllLevels(store, Level::Custom);

    for (const FlagInfo& info : k_Flags)
    {
        EXPECT_EQ(store.IsEnabled(info.Id), info.Default) << info.Key;
    }
}

TEST(OptionsStoreTests, IsFlagOnFollowsTheLevelAndTheCustomValue)
{
    const FlagInfo& normal{ k_Flags[static_cast<std::size_t>(Flag::PlayerGamertag)] };
    const FlagInfo& inverted{ k_Flags[static_cast<std::size_t>(Flag::ObjectSelectedOnly)] };
    ASSERT_FALSE(normal.IsInverted);
    ASSERT_TRUE(inverted.IsInverted);

    for (const bool custom : { false, true })
    {
        EXPECT_FALSE(IsFlagOn(normal, Level::Off, custom));
        EXPECT_FALSE(IsFlagOn(inverted, Level::Off, custom));
        EXPECT_EQ(IsFlagOn(normal, Level::Custom, custom), custom);
        EXPECT_EQ(IsFlagOn(inverted, Level::Custom, custom), custom);
        EXPECT_TRUE(IsFlagOn(normal, Level::Full, custom));
        EXPECT_FALSE(IsFlagOn(inverted, Level::Full, custom));
    }

    // A flag without a layer is never derived from a level.
    const FlagInfo& loose{ k_Flags[static_cast<std::size_t>(Flag::Labels)] };
    EXPECT_FALSE(IsFlagOn(loose, Level::Full, true));
}

TEST(OptionsStoreTests, SetCustomPutsALayerOffOrFullAtCustomAndLeavesCustomAlone)
{
    OptionsStore store{};

    store.SetLevel(Layer::Players, Level::Off);
    store.SetCustom(Flag::PlayerDistance, true);
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Custom);
    EXPECT_TRUE(store.IsEnabled(Flag::PlayerDistance));
    EXPECT_TRUE(store.IsCustom(Flag::PlayerDistance));

    store.SetLevel(Layer::Players, Level::Full);
    store.SetCustom(Flag::PlayerGamertag, false);
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Custom);
    EXPECT_FALSE(store.IsEnabled(Flag::PlayerGamertag));

    // In Custom the level does not change, and the other layers are not touched.
    store.SetCustom(Flag::PlayerGamertag, true);
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Custom);
    EXPECT_EQ(store.GetLevel(Layer::Objects), Level::Custom);

    // The Custom value shows in any level: Off and Full ignore it, but it is kept.
    store.SetLevel(Layer::Players, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::PlayerDistance));
    EXPECT_TRUE(store.IsCustom(Flag::PlayerDistance));

    // A flag without a layer has no Custom value.
    store.SetCustom(Flag::Labels, false);
    EXPECT_TRUE(store.IsEnabled(Flag::Labels));
    EXPECT_FALSE(store.IsCustom(Flag::Labels));
}

TEST(OptionsStoreTests, TheCustomValuesAreSavedByTheirKeyAndLoadedBackWithoutMovingTheLevel)
{
    OptionsStore store{};
    store.SetCustom(Flag::PlayerGamertag, false);   // on by default
    store.SetCustom(Flag::PlayerDistance, true);    // off by default
    store.SetLevel(Layer::Players, Level::Full);

    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_Custom_PlayerGamertag=0\n"), std::string::npos);
    EXPECT_NE(saved.find("Viewer_Custom_PlayerDistance=1\n"), std::string::npos);
    EXPECT_NE(saved.find("Viewer_LayerPlayers=2\n"), std::string::npos);

    OptionsStore restored{};
    std::istringstream stream{ saved };
    std::string line{};

    while (std::getline(stream, line))
    {
        const std::size_t separator{ line.find('=') };
        ASSERT_NE(separator, std::string::npos);

        restored.Load(std::string_view{ line }.substr(OptionsStore::k_PreferencePrefix.size(), separator - OptionsStore::k_PreferencePrefix.size()),
            std::string_view{ line }.substr(separator + 1));
    }

    EXPECT_EQ(Snapshot(restored), saved);
    EXPECT_EQ(restored.GetLevel(Layer::Players), Level::Full);
    EXPECT_FALSE(restored.IsCustom(Flag::PlayerGamertag));
    EXPECT_TRUE(restored.IsCustom(Flag::PlayerDistance));

    // "true" is accepted, an unknown Custom_ key is ignored, and ResetToDefaults brings the defaults back.
    restored.Load("Custom_PlayerGamertag", "true");
    restored.Load("Custom_NoSuchFlag", "1");
    restored.Load("Custom_Labels", "1");
    EXPECT_TRUE(restored.IsCustom(Flag::PlayerGamertag));
    EXPECT_FALSE(restored.IsCustom(Flag::Labels));

    restored.ResetToDefaults();
    EXPECT_TRUE(restored.IsCustom(Flag::PlayerGamertag));
    EXPECT_FALSE(restored.IsCustom(Flag::PlayerDistance));
}

namespace
{
    // The eight blocks of the View layer, in the order of the focus.
    constexpr std::array<Flag, 8> k_ViewBlockFlags{ Flag::ViewNavigation, Flag::ViewProbes, Flag::ViewSight, Flag::ViewAimHit, Flag::ViewSeen,
        Flag::ViewUnknown, Flag::ViewFlags, Flag::ViewSounds };
}

TEST(OptionsStoreTests, TheViewBlocksAreOnAtCustomByDefaultOffAtOffAndOnAtFull)
{
    OptionsStore store{};

    for (const Flag flag : k_ViewBlockFlags)
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };
        EXPECT_EQ(info.Owner, Layer::View) << info.Key;
        EXPECT_EQ(info.Section, Section::Main) << info.Key;
        EXPECT_TRUE(info.Default) << info.Key;
        EXPECT_TRUE(store.IsCustom(flag)) << info.Key;
        EXPECT_TRUE(store.IsEnabled(flag)) << info.Key;
    }

    store.SetLevel(Layer::View, Level::Off);
    for (const Flag flag : k_ViewBlockFlags) EXPECT_FALSE(store.IsEnabled(flag));

    store.SetLevel(Layer::View, Level::Full);
    for (const Flag flag : k_ViewBlockFlags) EXPECT_TRUE(store.IsEnabled(flag));

    // One block off in Custom leaves the others on and is saved by its own key.
    store.SetCustom(Flag::ViewSounds, false);
    EXPECT_EQ(store.GetLevel(Layer::View), Level::Custom);
    EXPECT_FALSE(store.IsEnabled(Flag::ViewSounds));
    EXPECT_TRUE(store.IsEnabled(Flag::ViewSight));
    EXPECT_NE(Snapshot(store).find("Viewer_Custom_ViewSounds=0\n"), std::string::npos);
}

TEST(OptionsStoreTests, TheEngineInteractionFlagsStayInTheViewLayerUnderTheirOwnSection)
{
    constexpr std::array<Flag, 7> k_Engine{ Flag::InteractionObject, Flag::InteractionMelee, Flag::InteractionAim, Flag::InteractionAimHitPoint,
        Flag::InteractionLink, Flag::InteractionAffordanceDetails, Flag::AffordanceAll };

    for (const Flag flag : k_Engine)
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };
        EXPECT_EQ(info.Owner, Layer::View) << info.Key;
        EXPECT_EQ(info.Section, Section::Engine) << info.Key;
        EXPECT_NE(std::string_view{ info.Label }.find("(local player)"), std::string_view::npos) << info.Key;
    }

    // Nothing else is in that section.
    EXPECT_EQ(std::ranges::count_if(k_Flags, [](const FlagInfo& info) { return info.Section == Section::Engine; }), 7);
}

TEST(OptionsStoreTests, TheViewFocusIsSavedAsANumberAndAValueOutOfRangeLoadsAsNone)
{
    OptionsStore store{};
    EXPECT_EQ(store.GetViewFocus(), ViewFocus::None);
    EXPECT_NE(Snapshot(store).find("Viewer_ViewFocus=0\n"), std::string::npos);

    store.SetViewFocus(ViewFocus::Probes);
    EXPECT_NE(Snapshot(store).find("Viewer_ViewFocus=2\n"), std::string::npos);

    OptionsStore restored{};
    restored.Load("ViewFocus", "5");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Seen);
    restored.Load("ViewFocus", "8");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Sounds);
    restored.Load("ViewFocus", "9");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);
    restored.Load("ViewFocus", "3");
    restored.Load("ViewFocus", "-1");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);
    restored.Load("ViewFocus", "3");
    restored.Load("ViewFocus", "x");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);

    restored.SetViewFocus(ViewFocus::Flags);
    restored.ResetToDefaults();
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);

    // Every focus but None names its block's flag, in the order of the checkboxes.
    for (std::size_t i{ 0 }; i < k_ViewBlockFlags.size(); ++i)
    {
        EXPECT_EQ(FlagOfViewFocus(static_cast<ViewFocus>(i + 1)), k_ViewBlockFlags[i]) << i;
    }
}

TEST(OptionsStoreTests, TheFocusDimsEveryBlockButTheOneInFocus)
{
    constexpr float k_Dimmed{ 0.25f };

    // Nothing in focus: every block as usual.
    for (std::size_t block{ 1 }; block < static_cast<std::size_t>(ViewFocus::Count); ++block)
    {
        EXPECT_EQ(ViewBlockFactorOf(ViewFocus::None, static_cast<ViewFocus>(block), k_Dimmed), 1.0f);
    }

    // One in focus: it keeps full strength and the other seven are dimmed.
    for (std::size_t focus{ 1 }; focus < static_cast<std::size_t>(ViewFocus::Count); ++focus)
    {
        for (std::size_t block{ 1 }; block < static_cast<std::size_t>(ViewFocus::Count); ++block)
        {
            const float factor{ ViewBlockFactorOf(static_cast<ViewFocus>(focus), static_cast<ViewFocus>(block), k_Dimmed) };
            EXPECT_EQ(factor, focus == block ? 1.0f : k_Dimmed) << focus << " " << block;
        }
    }
}

TEST(OptionsStoreTests, TheSavedValueOneOfALayerLoadsAsCustom)
{
    OptionsStore store{};
    store.SetLevel(Layer::View, Level::Full);

    store.Load("LayerView", "1");
    EXPECT_EQ(store.GetLevel(Layer::View), Level::Custom);
    store.Load("LayerView", "0");
    EXPECT_EQ(store.GetLevel(Layer::View), Level::Off);
    store.Load("LayerView", "2");
    EXPECT_EQ(store.GetLevel(Layer::View), Level::Full);
    store.Load("LayerView", "3");
    EXPECT_EQ(store.GetLevel(Layer::View), Level::Custom);
}

TEST(OptionsStoreTests, ALayerOffTurnsItsFlagsOffAndFullAddsTheFullOnesAndShowsEveryObject)
{
    OptionsStore store{};

    SetAllLevels(store, Level::Off);

    for (const FlagInfo& info : k_Flags)
    {
        if (info.Owner != Layer::Count) EXPECT_FALSE(store.IsEnabled(info.Id)) << info.Key;
    }

    SetAllLevels(store, Level::Full);

    for (const FlagInfo& info : k_Flags)
    {
        if (info.Owner == Layer::Count) continue;

        // The selection-only flags are the exception: at Full every object is shown, so they are off.
        EXPECT_EQ(store.IsEnabled(info.Id), !info.IsInverted) << info.Key;
    }

    EXPECT_FALSE(store.IsEnabled(Flag::ObjectSelectedOnly));
    EXPECT_FALSE(store.IsEnabled(Flag::HealthSelectedOnly));
    EXPECT_TRUE(store.IsEnabled(Flag::PlayerDistance));

    // One layer changes only its own flags.
    SetAllLevels(store, Level::Custom);
    store.SetLevel(Layer::Objects, Level::Full);

    EXPECT_TRUE(store.IsEnabled(Flag::ObjectHandle));
    EXPECT_FALSE(store.IsEnabled(Flag::PlayerDistance));
    EXPECT_TRUE(store.IsEnabled(Flag::HealthSelectedOnly));
}

TEST(OptionsStoreTests, TheFlagsOfALayerCannotBeSetOneByOneAndTheOthersCan)
{
    OptionsStore store{};

    store.SetEnabled(Flag::PlayerGamertag, false);
    store.ToggleEnabled(Flag::ObjectSelectedOnly);
    EXPECT_TRUE(store.IsEnabled(Flag::PlayerGamertag));
    EXPECT_TRUE(store.IsEnabled(Flag::ObjectSelectedOnly));

    store.ToggleEnabled(Flag::Labels);
    EXPECT_FALSE(store.IsEnabled(Flag::Labels));
}

TEST(OptionsStoreTests, TheKeysOfTheFlagsOfALayerAreIgnoredOnLoadAndALevelOutOfRangeFallsBackToItsDefault)
{
    OptionsStore store{};
    store.SetLevel(Layer::Players, Level::Full);
    const std::string before{ Snapshot(store) };

    // Saved by a build from before the layers.
    for (const FlagInfo& info : k_Flags)
    {
        if (info.Owner == Layer::Count) continue;

        store.Load(info.Key, "0");
        store.Load(info.Key, "1");
    }

    EXPECT_EQ(Snapshot(store), before);

    store.Load("LayerPlayers", "7");
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Custom);

    store.Load("LayerPlayers", "2");
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Full);

    store.Load("LayerPlayers", "-1");
    EXPECT_EQ(store.GetLevel(Layer::Players), Level::Custom);

    store.Load("LayerObjects", "0");
    EXPECT_EQ(store.GetLevel(Layer::Objects), Level::Off);

    store.Load("LayerObjects", "not a level");
    EXPECT_EQ(store.GetLevel(Layer::Objects), Level::Custom);

    // The flags without a layer keep their old keys.
    store.Load("HideGameHud", "1");
    store.Load("HideFirstPerson", "1");
    EXPECT_TRUE(store.IsEnabled(Flag::HideGameHud));
    EXPECT_TRUE(store.IsEnabled(Flag::HideFirstPerson));

    // Watch POV (VW.9a) is off by default and has its own key.
    EXPECT_FALSE(OptionsStore{}.IsEnabled(Flag::WatchPov));
    store.Load("WatchPov", "1");
    EXPECT_TRUE(store.IsEnabled(Flag::WatchPov));
    EXPECT_NE(Snapshot(store).find("Viewer_WatchPov=1"), std::string::npos);
}

TEST(OptionsStoreTests, TheFreeCameraStaticOptionIsSavedAndTheKeysOfTheOldFlightAreIgnored)
{
    OptionsStore store{};

    // The own camera flies unless asked to stay still (D399).
    EXPECT_FALSE(store.IsEnabled(Flag::FreeCameraStatic));
    store.Load("FreeCameraStatic", "1");
    EXPECT_TRUE(store.IsEnabled(Flag::FreeCameraStatic));

    // The keys of the flight of the Viewer (speed, field of view, zoom field of view) are gone: an old preferences file loads and drops them.
    store.Load("SpeedCustom", "12");
    store.Load("FovNormal", "90");
    store.Load("FovZoom", "10");

    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_FreeCameraStatic=1\n"), std::string::npos);
    EXPECT_EQ(saved.find("SpeedCustom"), std::string::npos);
    EXPECT_EQ(saved.find("FovNormal"), std::string::npos);
    EXPECT_EQ(saved.find("FovZoom"), std::string::npos);
}

TEST(OptionsStoreTests, TheAgentCardLayerHasNoFlagsAndIsSavedByItsKey)
{
    const auto& info{ k_Layers[static_cast<std::size_t>(Layer::Card)] };
    EXPECT_STREQ(info.Key, "LayerCard");
    EXPECT_EQ(info.Default, Level::Custom);
    EXPECT_FALSE(std::ranges::any_of(k_Flags, [](const FlagInfo& flag) { return flag.Owner == Layer::Card; }));

    OptionsStore store{};
    EXPECT_EQ(store.GetLevel(Layer::Card), Level::Custom);

    store.SetLevel(Layer::Card, Level::Full);
    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_LayerCard=2\n"), std::string::npos);

    OptionsStore restored{};
    restored.Load("LayerCard", "0");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Off);
    restored.Load("LayerCard", "2");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Full);
    restored.Load("LayerCard", "7");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Custom);
}

TEST(OptionsStoreTests, ResetToDefaultsPutsTheLevelsBack)
{
    OptionsStore store{};
    SetAllLevels(store, Level::Full);
    store.SetEnabled(Flag::HideGameHud, true);

    store.ResetToDefaults();

    for (const auto& info : k_Layers) EXPECT_EQ(store.GetLevel(info.Id), info.Id == Layer::Obs ? Level::Off : Level::Custom);
    EXPECT_FALSE(store.IsEnabled(Flag::HideGameHud));
}

TEST(OptionsStoreTests, TheDirectorOptionsHaveTheirOwnKeysAndDefaults)
{
    OptionsStore store{};

    // Auto-play is off by default, an orbit turns once a minute.
    EXPECT_FALSE(store.IsEnabled(Flag::DirectorAutoPlay));
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::DirectorDegreesPerSecond), 6.0f);

    // The saved value of the option that VW.16 removed (cut on new round) is ignored.
    store.Load("DirectorCutOnRound", "0");
    store.Load("DirectorAutoPlay", "1");
    store.Load("DirectorDegreesPerSecond", "-12.5");
    EXPECT_TRUE(store.IsEnabled(Flag::DirectorAutoPlay));
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::DirectorDegreesPerSecond), -12.5f);

    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_DirectorAutoPlay=1\n"), std::string::npos);
    EXPECT_EQ(saved.find("DirectorCutOnRound"), std::string::npos);
    EXPECT_NE(saved.find("Viewer_DirectorDegreesPerSecond=-12.500\n"), std::string::npos);

    store.SetScalar(Scalar::DirectorDegreesPerSecond, 500.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::DirectorDegreesPerSecond), 60.0f);

    store.ResetToDefaults();
    EXPECT_FALSE(store.IsEnabled(Flag::DirectorAutoPlay));
}

TEST(OptionsStoreTests, TheAgentStripAndRosterOptionsHaveTheirOwnKeysAndDefaults)
{
    OptionsStore store{};

    // The strip is on and the roster has everyone, as before.
    EXPECT_TRUE(store.IsEnabled(Flag::AgentStrip));
    EXPECT_FALSE(store.IsEnabled(Flag::RosterAgentsOnly));

    store.Load("AgentStrip", "0");
    store.Load("RosterAgentsOnly", "1");
    EXPECT_FALSE(store.IsEnabled(Flag::AgentStrip));
    EXPECT_TRUE(store.IsEnabled(Flag::RosterAgentsOnly));

    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_AgentStrip=0\n"), std::string::npos);
    EXPECT_NE(saved.find("Viewer_RosterAgentsOnly=1\n"), std::string::npos);

    store.ResetToDefaults();
    EXPECT_TRUE(store.IsEnabled(Flag::AgentStrip));
    EXPECT_FALSE(store.IsEnabled(Flag::RosterAgentsOnly));
}

TEST(OptionsStoreTests, TheOverlayMasterSwitchIsOnByDefaultAndSavedByItsKey)
{
    OptionsStore store{};
    EXPECT_TRUE(store.IsEnabled(Flag::DrawOverlay));

    store.Load("DrawOverlay", "0");
    EXPECT_FALSE(store.IsEnabled(Flag::DrawOverlay));
    EXPECT_NE(Snapshot(store).find("Viewer_DrawOverlay=0\n"), std::string::npos);

    store.ResetToDefaults();
    EXPECT_TRUE(store.IsEnabled(Flag::DrawOverlay));
}

TEST(OptionsStoreTests, TheLineWidthHasItsDefaultKeyAndRange)
{
    OptionsStore store{};

    // 3 pixels at 1080 of height, from 1 to 10, saved as Viewer_LineWidth (VW.18).
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::LineWidth), 3.0f);

    const auto& info{ k_Scalars[static_cast<std::size_t>(Scalar::LineWidth)] };
    EXPECT_STREQ(info.Key, "LineWidth");
    EXPECT_STREQ(info.Label, "Line width");
    EXPECT_FLOAT_EQ(info.Min, 1.0f);
    EXPECT_FLOAT_EQ(info.Max, 10.0f);

    store.Load("LineWidth", "6");
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::LineWidth), 6.0f);
    EXPECT_NE(Snapshot(store).find("Viewer_LineWidth=6"), std::string::npos);

    store.SetScalar(Scalar::LineWidth, 50.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::LineWidth), 10.0f);
    store.SetScalar(Scalar::LineWidth, 0.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::LineWidth), 1.0f);
}