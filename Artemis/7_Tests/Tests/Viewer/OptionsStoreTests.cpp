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
    using DevTools::Viewer::Options::Type::Group;
    using DevTools::Viewer::Options::Type::ScalarInfo;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Options::Type::FlagOfViewFocus;
    using DevTools::Viewer::Options::Type::IsFlagOn;
    using DevTools::Viewer::Options::Type::IsViewBlockInObs;
    using DevTools::Viewer::Options::Type::ViewBlock;
    using DevTools::Viewer::Options::Type::ViewBlockIndexOf;
    using DevTools::Viewer::Options::Type::ViewBlockOfFlag;
    using DevTools::Viewer::Options::Type::ViewBlockFactorOf;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_LayerCount;
    using DevTools::Viewer::Options::Type::k_Layers;
    using DevTools::Viewer::Options::Type::k_ScalarCount;
    using DevTools::Viewer::Options::Type::k_Scalars;
    using DevTools::Viewer::Options::Type::k_ViewBlockCount;
    using DevTools::Viewer::Options::Type::k_ViewBlocks;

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
    EXPECT_EQ(static_cast<std::size_t>(std::ranges::count(saved, '\n')), k_LayerCount + CountLayeredFlags() + 2 + CountLooseFlags() + k_ScalarCount);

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
    EXPECT_EQ(restored.GetLevel(Layer::Perception), Level::Custom);
    // Saved with 6 significant digits, so the value is the same only up to them.
    EXPECT_NEAR(restored.GetScalar(Scalar::SceneColorScale), 0.000244140625f, 1e-8f);
}

TEST(OptionsStoreTests, EveryLayerAtCustomGivesTheDefaultsOfBeforeTheLayers)
{
    OptionsStore store{};

    // The flags of the layers start in Custom (the engine interaction aside, which starts Off) and the Custom value of each one is what Minimal showed before Custom.
    for (const FlagInfo& info : k_Flags)
    {
        EXPECT_EQ(store.IsEnabled(info.Id), info.Default && info.Owner != Layer::EngineInteraction) << info.Key;
        if (info.Owner != Layer::Count) EXPECT_EQ(store.IsCustom(info.Id), info.Default) << info.Key;
    }

    // The same with every layer put at Custom, the engine interaction included.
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
    // The eleven blocks of the Perception layer, in the order of the checkboxes (the two last are after ObsOnly in the focus).
    constexpr std::array<Flag, 11> k_ViewBlockFlags{ Flag::ViewNavigation, Flag::ViewProbes, Flag::ViewSight, Flag::ViewAimHit, Flag::ViewSeen,
        Flag::ViewUnknown, Flag::ViewObjectives, Flag::ViewSounds, Flag::ViewInteraction, Flag::ViewVitality, Flag::ViewVelocity };
}

TEST(OptionsStoreTests, TheViewBlocksAreOnAtCustomByDefaultOffAtOffAndOnAtFull)
{
    OptionsStore store{};

    for (const Flag flag : k_ViewBlockFlags)
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };
        EXPECT_EQ(info.Owner, Layer::Perception) << info.Key;
        EXPECT_TRUE(info.Default) << info.Key;
        EXPECT_TRUE(store.IsCustom(flag)) << info.Key;
        EXPECT_TRUE(store.IsEnabled(flag)) << info.Key;
    }

    store.SetLevel(Layer::Perception, Level::Off);
    for (const Flag flag : k_ViewBlockFlags) EXPECT_FALSE(store.IsEnabled(flag));

    store.SetLevel(Layer::Perception, Level::Full);
    for (const Flag flag : k_ViewBlockFlags) EXPECT_TRUE(store.IsEnabled(flag));

    // One block off in Custom leaves the others on and is saved by its own key.
    store.SetCustom(Flag::ViewSounds, false);
    EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Custom);
    EXPECT_FALSE(store.IsEnabled(Flag::ViewSounds));
    EXPECT_TRUE(store.IsEnabled(Flag::ViewSight));
    EXPECT_NE(Snapshot(store).find("Viewer_Custom_ViewSounds=0\n"), std::string::npos);
}

TEST(OptionsStoreTests, TheEngineInteractionFlagsAreTheirOwnLayerOffByDefaultAndKeepTheirSavedKeys)
{
    constexpr std::array<Flag, 7> k_Engine{ Flag::InteractionObject, Flag::InteractionMelee, Flag::InteractionAim, Flag::InteractionAimHitPoint,
        Flag::InteractionLink, Flag::InteractionAffordanceDetails, Flag::AffordanceAll };

    const auto& layer{ k_Layers[static_cast<std::size_t>(Layer::EngineInteraction)] };
    EXPECT_STREQ(layer.Key, "LayerEngineInteraction");
    EXPECT_STREQ(layer.Label, "Engine interaction (local player)");
    EXPECT_EQ(layer.Default, Level::Off);

    OptionsStore store{};
    EXPECT_EQ(store.GetLevel(Layer::EngineInteraction), Level::Off);

    for (const Flag flag : k_Engine)
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };
        EXPECT_EQ(info.Owner, Layer::EngineInteraction) << info.Key;
        EXPECT_NE(std::string_view{ info.Label }.find("(local player)"), std::string_view::npos) << info.Key;
        EXPECT_FALSE(store.IsEnabled(flag)) << info.Key;
    }

    // Nothing else belongs to the layer.
    EXPECT_EQ(std::ranges::count_if(k_Flags, [](const FlagInfo& info) { return info.Owner == Layer::EngineInteraction; }), 7);

    // The Custom values saved by the keys they always had load into the new layer, and the layer shows them once it is at Custom.
    OptionsStore restored{};
    restored.Load("Custom_InteractionMelee", "0");
    restored.Load("Custom_InteractionLink", "1");
    restored.Load("LayerEngineInteraction", "1");
    EXPECT_EQ(restored.GetLevel(Layer::EngineInteraction), Level::Custom);
    EXPECT_FALSE(restored.IsEnabled(Flag::InteractionMelee));
    EXPECT_TRUE(restored.IsEnabled(Flag::InteractionLink));
    EXPECT_TRUE(restored.IsEnabled(Flag::InteractionObject));
    EXPECT_NE(Snapshot(restored).find("Viewer_Custom_InteractionMelee=0\n"), std::string::npos);
    EXPECT_NE(Snapshot(restored).find("Viewer_LayerEngineInteraction=1\n"), std::string::npos);
}

TEST(OptionsStoreTests, TheLayerOfTheViewKeepsItsKeyAndIsShownAsPerception)
{
    const auto& info{ k_Layers[static_cast<std::size_t>(Layer::Perception)] };
    EXPECT_STREQ(info.Key, "LayerView");
    EXPECT_STREQ(info.Label, "Perception");

    OptionsStore restored{};
    restored.Load("LayerView", "2");
    EXPECT_EQ(restored.GetLevel(Layer::Perception), Level::Full);
}

TEST(OptionsStoreTests, TheObsLayerIsGoneAndItsSavedLevelBecomesTheObjectivesCheckbox)
{
    // No layer named Obs any more, and it is never written again.
    for (const auto& info : k_Layers) EXPECT_STRNE(info.Key, "LayerObs");
    EXPECT_EQ(Snapshot(OptionsStore{}).find("LayerObs"), std::string::npos);

    // Without anything saved, the block is on.
    OptionsStore none{};
    EXPECT_TRUE(none.IsCustom(Flag::ViewObjectives));

    // The old level decides the checkbox: Off off, Custom and Full on.
    constexpr std::array<std::pair<std::string_view, bool>, 3> k_Levels{ { { "0", false }, { "1", true }, { "2", true } } };

    for (const auto& [value, expected] : k_Levels)
    {
        OptionsStore store{};
        store.Load("LayerObs", value);
        EXPECT_EQ(store.IsCustom(Flag::ViewObjectives), expected) << value;
        EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Custom) << value;
        EXPECT_EQ(Snapshot(store).find("LayerObs"), std::string::npos) << value;
    }

    // A value that is not a level is ignored.
    OptionsStore invalid{};
    invalid.Load("LayerObs", "9");
    invalid.Load("LayerObs", "x");
    EXPECT_TRUE(invalid.IsCustom(Flag::ViewObjectives));

    // The checkbox saved itself wins, whatever the order of the lines of the file.
    OptionsStore before{};
    before.Load("LayerObs", "0");
    before.Load("Custom_ViewObjectives", "1");
    EXPECT_TRUE(before.IsCustom(Flag::ViewObjectives));

    OptionsStore after{};
    after.Load("Custom_ViewObjectives", "1");
    after.Load("LayerObs", "0");
    EXPECT_TRUE(after.IsCustom(Flag::ViewObjectives));

    OptionsStore savedOff{};
    savedOff.Load("Custom_ViewObjectives", "0");
    savedOff.Load("LayerObs", "2");
    EXPECT_FALSE(savedOff.IsCustom(Flag::ViewObjectives));

    // A reset forgets that it was loaded: the old level decides again.
    savedOff.ResetToDefaults();
    savedOff.Load("LayerObs", "0");
    EXPECT_FALSE(savedOff.IsCustom(Flag::ViewObjectives));

    // The scalar of its arrows moved to the layer without changing its key.
    EXPECT_EQ(k_Scalars[static_cast<std::size_t>(Scalar::ObsArrowLength)].Owner, Layer::Perception);
    EXPECT_STREQ(k_Scalars[static_cast<std::size_t>(Scalar::ObsArrowLength)].Key, "ObsArrowLength");
}

TEST(OptionsStoreTests, TheTableOfObsBlocksHasOneRowPerBlockAndNamesItsFlag)
{
    static_assert(k_ViewBlockCount == k_ViewBlockFlags.size());

    for (std::size_t i{ 0 }; i < k_ViewBlockCount; ++i)
    {
        const ViewFocus block{ k_ViewBlocks[i].Block };
        EXPECT_EQ(ViewBlockIndexOf(block), i) << i;
        EXPECT_EQ(FlagOfViewFocus(block), k_ViewBlockFlags[i]) << i;
        EXPECT_EQ(std::string{ "View" } + k_ViewBlocks[i].Name, k_Flags[static_cast<std::size_t>(FlagOfViewFocus(block))].Key) << i;
        EXPECT_EQ(ViewBlockOfFlag(FlagOfViewFocus(block)), block) << i;
        EXPECT_EQ(IsViewBlockInObs(block), k_ViewBlocks[i].IsObs) << i;
    }

    // v2 carries the rays, the probes, the four arrows, the interaction, the vitality and the velocity. Neither the focus values nor the flags that are not blocks are in it.
    for (const Flag flag : { Flag::ViewNavigation, Flag::ViewProbes, Flag::ViewObjectives, Flag::ViewInteraction, Flag::ViewVitality, Flag::ViewVelocity })
    {
        EXPECT_TRUE(IsViewBlockInObs(ViewBlockOfFlag(flag)));
    }

    for (const Flag flag : { Flag::ViewSight, Flag::ViewAimHit, Flag::ViewSeen, Flag::ViewUnknown, Flag::ViewSounds })
    {
        EXPECT_FALSE(IsViewBlockInObs(ViewBlockOfFlag(flag)));
    }

    EXPECT_FALSE(IsViewBlockInObs(ViewFocus::None));
    EXPECT_FALSE(IsViewBlockInObs(ViewFocus::ObsOnly));
    EXPECT_EQ(ViewBlockOfFlag(Flag::Labels), ViewFocus::None);
    EXPECT_EQ(ViewBlockOfFlag(Flag::InteractionObject), ViewFocus::None);
    EXPECT_EQ(ViewBlockOfFlag(Flag::Count), ViewFocus::None);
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
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Interaction);
    restored.Load("ViewFocus", "10");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::ObsOnly);
    // The blocks that came after ObsOnly are appended: no saved number changes.
    restored.Load("ViewFocus", "11");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Vitality);
    restored.Load("ViewFocus", "12");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Velocity);
    restored.Load("ViewFocus", "13");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);
    EXPECT_EQ(static_cast<int>(ViewFocus::ObsOnly), 10);
    EXPECT_EQ(static_cast<int>(ViewFocus::Vitality), 11);
    EXPECT_EQ(static_cast<int>(ViewFocus::Velocity), 12);
    restored.Load("ViewFocus", "3");
    restored.Load("ViewFocus", "-1");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);
    restored.Load("ViewFocus", "3");
    restored.Load("ViewFocus", "x");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);

    // The number the block of the flags had is the block of the objectives now.
    restored.Load("ViewFocus", "7");
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::Objectives);
    EXPECT_EQ(static_cast<int>(ViewFocus::Objectives), 7);
    EXPECT_EQ(FlagOfViewFocus(ViewFocus::Objectives), Flag::ViewObjectives);

    restored.SetViewFocus(ViewFocus::Objectives);
    restored.ResetToDefaults();
    EXPECT_EQ(restored.GetViewFocus(), ViewFocus::None);

    // Every block names its flag, in the order of the checkboxes. The focus values that are not blocks name none.
    for (std::size_t i{ 0 }; i < k_ViewBlockFlags.size(); ++i)
    {
        EXPECT_EQ(FlagOfViewFocus(k_ViewBlocks[i].Block), k_ViewBlockFlags[i]) << i;
    }

    EXPECT_EQ(FlagOfViewFocus(ViewFocus::None), Flag::Count);
    EXPECT_EQ(FlagOfViewFocus(ViewFocus::ObsOnly), Flag::Count);
}

TEST(OptionsStoreTests, TheFocusDimsEveryBlockButTheOneInFocus)
{
    constexpr float k_Dimmed{ 0.25f };

    // Nothing in focus: every block as usual.
    for (const ViewBlock& block : k_ViewBlocks)
    {
        EXPECT_EQ(ViewBlockFactorOf(ViewFocus::None, block.Block, k_Dimmed), 1.0f);
    }

    // One in focus: it keeps full strength and the other ten are dimmed.
    for (const ViewBlock& focus : k_ViewBlocks)
    {
        for (const ViewBlock& block : k_ViewBlocks)
        {
            const float factor{ ViewBlockFactorOf(focus.Block, block.Block, k_Dimmed) };
            EXPECT_EQ(factor, focus.Block == block.Block ? 1.0f : k_Dimmed) << focus.Name << " " << block.Name;
        }
    }
}

TEST(OptionsStoreTests, ObsOnlyDimsExactlyTheBlocksThatAreNotInTheObservation)
{
    constexpr float k_Dimmed{ 0.25f };
    std::size_t dimmed{ 0 };

    for (const ViewBlock& block : k_ViewBlocks)
    {
        const float factor{ ViewBlockFactorOf(ViewFocus::ObsOnly, block.Block, k_Dimmed) };
        EXPECT_EQ(factor, block.IsObs ? 1.0f : k_Dimmed) << block.Name;
        if (factor != 1.0f) ++dimmed;
    }

    // The shield and health and the velocity are in the observation (v2 columns 4, 5 and 0 to 2): ObsOnly does not dim them.
    EXPECT_EQ(ViewBlockFactorOf(ViewFocus::ObsOnly, ViewFocus::Vitality, k_Dimmed), 1.0f);
    EXPECT_EQ(ViewBlockFactorOf(ViewFocus::ObsOnly, ViewFocus::Velocity, k_Dimmed), 1.0f);

    // The five blocks that are only for the person watching: sight, aim hit, seen, unknown and sounds.
    EXPECT_EQ(dimmed, 5u);
}

TEST(OptionsStoreTests, TheSavedValueOneOfALayerLoadsAsCustom)
{
    OptionsStore store{};
    store.SetLevel(Layer::Perception, Level::Full);

    store.Load("LayerView", "1");
    EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Custom);
    store.Load("LayerView", "0");
    EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Off);
    store.Load("LayerView", "2");
    EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Full);
    store.Load("LayerView", "3");
    EXPECT_EQ(store.GetLevel(Layer::Perception), Level::Custom);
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

TEST(OptionsStoreTests, TheAgentLayerKeepsItsKeyAndHasTheRingAndTheGrenades)
{
    const auto& info{ k_Layers[static_cast<std::size_t>(Layer::Card)] };
    EXPECT_STREQ(info.Key, "LayerCard");
    EXPECT_STREQ(info.Label, "Agent");
    EXPECT_EQ(info.Default, Level::Custom);

    const FlagInfo& ring{ k_Flags[static_cast<std::size_t>(Flag::AgentRing)] };
    const FlagInfo& grenades{ k_Flags[static_cast<std::size_t>(Flag::AgentGrenades)] };
    EXPECT_STREQ(ring.Key, "AgentRing");
    EXPECT_STREQ(ring.Label, "Selected ring");
    EXPECT_EQ(ring.Owner, Layer::Card);
    EXPECT_STREQ(grenades.Key, "AgentGrenades");
    EXPECT_STREQ(grenades.Label, "Grenades");
    EXPECT_EQ(grenades.Owner, Layer::Card);

    // The ring is on at Custom, the grenades only at Full, and neither at Off.
    OptionsStore store{};
    EXPECT_EQ(store.GetLevel(Layer::Card), Level::Custom);
    EXPECT_TRUE(store.IsEnabled(Flag::AgentRing));
    EXPECT_FALSE(store.IsEnabled(Flag::AgentGrenades));

    store.SetLevel(Layer::Card, Level::Full);
    EXPECT_TRUE(store.IsEnabled(Flag::AgentRing));
    EXPECT_TRUE(store.IsEnabled(Flag::AgentGrenades));
    const std::string saved{ Snapshot(store) };
    EXPECT_NE(saved.find("Viewer_LayerCard=2\n"), std::string::npos);

    store.SetLevel(Layer::Card, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::AgentRing));
    EXPECT_FALSE(store.IsEnabled(Flag::AgentGrenades));

    OptionsStore restored{};
    restored.Load("LayerCard", "0");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Off);
    restored.Load("LayerCard", "2");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Full);
    restored.Load("LayerCard", "7");
    EXPECT_EQ(restored.GetLevel(Layer::Card), Level::Custom);
}

TEST(OptionsStoreTests, TheVitalityAndVelocityBlocksAreOnByDefaultAndSelectedOnlyIsOff)
{
    OptionsStore store{};
    EXPECT_TRUE(store.IsEnabled(Flag::ViewVitality));
    EXPECT_TRUE(store.IsEnabled(Flag::ViewVelocity));
    EXPECT_FALSE(store.IsEnabled(Flag::VitalitySelectedOnly));

    const FlagInfo& only{ k_Flags[static_cast<std::size_t>(Flag::VitalitySelectedOnly)] };
    EXPECT_STREQ(only.Key, "VitalitySelectedOnly");
    EXPECT_STREQ(only.Label, "Shield and health: selected only");
    EXPECT_EQ(only.Owner, Layer::Perception);
    EXPECT_STREQ(k_Flags[static_cast<std::size_t>(Flag::ViewVitality)].Label, "Shield and health");
    EXPECT_STREQ(k_Flags[static_cast<std::size_t>(Flag::ViewVelocity)].Label, "Velocity");

    store.SetCustom(Flag::VitalitySelectedOnly, true);
    EXPECT_TRUE(store.IsEnabled(Flag::VitalitySelectedOnly));
    EXPECT_NE(Snapshot(store).find("Viewer_Custom_VitalitySelectedOnly=1"), std::string::npos);

    store.SetLevel(Layer::Perception, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::ViewVitality));
    EXPECT_FALSE(store.IsEnabled(Flag::ViewVelocity));
}

TEST(OptionsStoreTests, TheVelocityArrowSecondsHasItsKeyDefaultAndRange)
{
    OptionsStore store{};
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::VelocityArrowSeconds), 0.5f);

    const auto& info{ k_Scalars[static_cast<std::size_t>(Scalar::VelocityArrowSeconds)] };
    EXPECT_STREQ(info.Key, "VelocityArrowSeconds");
    EXPECT_STREQ(info.Label, "Velocity arrow (s)");
    EXPECT_EQ(info.Owner, Layer::Perception);
    EXPECT_FLOAT_EQ(info.Min, 0.1f);
    EXPECT_FLOAT_EQ(info.Max, 2.0f);

    store.Load("VelocityArrowSeconds", "1.5");
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::VelocityArrowSeconds), 1.5f);
    EXPECT_NE(Snapshot(store).find("Viewer_VelocityArrowSeconds=1.5"), std::string::npos);

    store.SetScalar(Scalar::VelocityArrowSeconds, 10.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::VelocityArrowSeconds), 2.0f);
    store.SetScalar(Scalar::VelocityArrowSeconds, 0.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::VelocityArrowSeconds), 0.1f);
}

TEST(OptionsStoreTests, ResetToDefaultsPutsTheLevelsBack)
{
    OptionsStore store{};
    SetAllLevels(store, Level::Full);
    store.SetEnabled(Flag::HideGameHud, true);

    store.ResetToDefaults();

    for (const auto& info : k_Layers) EXPECT_EQ(store.GetLevel(info.Id), info.Id == Layer::EngineInteraction ? Level::Off : Level::Custom);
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

TEST(OptionsStoreTests, TheIconSizeHasItsKeyDefaultAndRange)
{
    OptionsStore store{};

    // 48 pixels at 1080 of height, from 10 to 64, saved as Viewer_IconSize and owned by Perception (ICN.1, D412).
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::IconSize), 48.0f);

    const auto& info{ k_Scalars[static_cast<std::size_t>(Scalar::IconSize)] };
    EXPECT_STREQ(info.Key, "IconSize");
    EXPECT_STREQ(info.Label, "Icon size (px)");
    EXPECT_EQ(info.Owner, Layer::Perception);
    EXPECT_FLOAT_EQ(info.Min, 10.0f);
    EXPECT_FLOAT_EQ(info.Max, 64.0f);

    store.Load("IconSize", "32");
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::IconSize), 32.0f);
    EXPECT_NE(Snapshot(store).find("Viewer_IconSize=32"), std::string::npos);

    store.SetScalar(Scalar::IconSize, 100.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::IconSize), 64.0f);
    store.SetScalar(Scalar::IconSize, 1.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::IconSize), 10.0f);
}

TEST(OptionsStoreTests, TheSceneGameDepthTestIsADevelopmentFlagWithoutLayerOffByDefaultAndRoundTrips)
{
    OptionsStore store{};
    const FlagInfo& info{ k_Flags[static_cast<std::size_t>(Flag::SceneGameDepth)] };

    EXPECT_STREQ(info.Key, "SceneGameDepth");
    EXPECT_EQ(info.Owner, Layer::Count);
    EXPECT_FALSE(store.IsEnabled(Flag::SceneGameDepth));

    store.SetEnabled(Flag::SceneGameDepth, true);
    EXPECT_NE(Snapshot(store).find("Viewer_SceneGameDepth=1"), std::string::npos);

    OptionsStore loaded{};
    loaded.Load("SceneGameDepth", "1");
    EXPECT_TRUE(loaded.IsEnabled(Flag::SceneGameDepth));
}

TEST(OptionsStoreTests, TheIconTestRowIsADevelopmentFlagWithoutLayerAndOffByDefault)
{
    OptionsStore store{};
    const FlagInfo& info{ k_Flags[static_cast<std::size_t>(Flag::IconTestRow)] };

    EXPECT_STREQ(info.Key, "IconTestRow");
    EXPECT_EQ(info.Owner, Layer::Count);
    EXPECT_FALSE(store.IsEnabled(Flag::IconTestRow));

    store.SetEnabled(Flag::IconTestRow, true);
    EXPECT_TRUE(store.IsEnabled(Flag::IconTestRow));
    EXPECT_NE(Snapshot(store).find("Viewer_IconTestRow=1"), std::string::npos);
}

TEST(OptionsStoreTests, TheGameDepthBiasSlidersAreDevelopmentScalarsWithTheirDefaultsAndRoundTrip)
{
    OptionsStore store{};
    const ScalarInfo& bias{ k_Scalars[static_cast<std::size_t>(Scalar::GameDepthBias)] };
    const ScalarInfo& slope{ k_Scalars[static_cast<std::size_t>(Scalar::GameDepthSlopeBias)] };

    EXPECT_STREQ(bias.Key, "GameDepthBias");
    EXPECT_STREQ(slope.Key, "GameDepthSlopeBias");
    EXPECT_EQ(bias.Group, Group::Development);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GameDepthBias), 0.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GameDepthSlopeBias), 0.0f);

    store.SetScalar(Scalar::GameDepthBias, 5000.0f);
    store.SetScalar(Scalar::GameDepthSlopeBias, 99.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GameDepthBias), 5000.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GameDepthSlopeBias), 16.0f);

    const std::string text{ Snapshot(store) };
    EXPECT_NE(text.find("Viewer_GameDepthBias=5000"), std::string::npos);

    OptionsStore loaded{};
    loaded.Load("GameDepthBias", "777");
    EXPECT_FLOAT_EQ(loaded.GetScalar(Scalar::GameDepthBias), 777.0f);
}


TEST(OptionsStoreTests, TheGamePullSlidersAreDevelopmentScalarsWithTheirDefaultsAndRanges)
{
    OptionsStore store{};
    const ScalarInfo& objects{ k_Scalars[static_cast<std::size_t>(Scalar::GamePullObjects)] };
    const ScalarInfo& lines{ k_Scalars[static_cast<std::size_t>(Scalar::GamePullLines)] };

    EXPECT_STREQ(objects.Key, "GamePullObjects");
    EXPECT_STREQ(lines.Key, "GamePullLines");
    EXPECT_EQ(objects.Group, Group::Development);
    EXPECT_EQ(lines.Group, Group::Development);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GamePullObjects), 0.15f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GamePullLines), 0.02f);

    store.SetScalar(Scalar::GamePullObjects, 9.0f);
    store.SetScalar(Scalar::GamePullLines, 9.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GamePullObjects), 2.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::GamePullLines), 1.0f);

    EXPECT_NE(Snapshot(store).find("Viewer_GamePullObjects=2"), std::string::npos);
}