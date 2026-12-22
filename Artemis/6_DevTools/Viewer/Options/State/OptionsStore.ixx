export module DevTools.Viewer.Options.State;

import Views.View.Type;
import DevTools.Viewer.Options.Type;
import std;

namespace
{
    using DevTools::Viewer::Options::Type::k_FlagCount;
    using DevTools::Viewer::Options::Type::k_LayerCount;
    using DevTools::Viewer::Options::Type::k_ScalarCount;
}

export namespace DevTools::Viewer::Options::State
{
    // Holds the value of every viewer option: the level of each layer, the flags that belong to no layer and the scalars.
    // The flags of a layer are not stored by their own key: IsEnabled derives them from the level of the layer (IsFlagOn) and from their value at the
    // level Custom, which is stored apart for each one (IsCustom, SetCustom) and saved as Custom_<Key>.
    // The values are atomic so they can be read and written from different threads without locks.
    class OptionsStore
    {
    private:
        using Flag = DevTools::Viewer::Options::Type::Flag;
        using Layer = DevTools::Viewer::Options::Type::Layer;
        using Level = DevTools::Viewer::Options::Type::Level;
        using Scalar = DevTools::Viewer::Options::Type::Scalar;
        using ObsArrowStyle = Views::View::Type::ObsArrowStyle;
        using ObjectiveArrows = DevTools::Viewer::Options::Type::ObjectiveArrows;
        using ViewFocus = DevTools::Viewer::Options::Type::ViewFocus;

    public:
        // Prefix of the keys of this store in the preferences file.
        static constexpr std::string_view k_PreferencePrefix{ "Viewer_" };

        // Starts with the default values.
        OptionsStore();
        ~OptionsStore() = default;

        OptionsStore(const OptionsStore&) = delete;
        auto operator=(const OptionsStore&) -> OptionsStore& = delete;

        // return: Whether the flag is on: derived from the level of its layer (and its Custom value), or its own value when it has no layer.
        auto IsEnabled(Flag flag) const -> bool;

        // note: Only for the flags that belong to no layer. On a flag of a layer it does nothing, the level of the layer decides (SetLevel).
        auto SetEnabled(Flag flag, bool value) -> void;

        // note: Same restriction as SetEnabled.
        auto ToggleEnabled(Flag flag) -> void;

        // return: The value the flag of a layer has at the level Custom, whatever the level of its layer is now. False for a flag without a layer.
        auto IsCustom(Flag flag) const -> bool;

        // Writes the Custom value of a flag of a layer and, when its layer is not at Custom, puts the layer at Custom so the change shows.
        // note: A flag without a layer is ignored (SetEnabled).
        auto SetCustom(Flag flag, bool value) -> void;

        auto GetLevel(Layer layer) const -> Level;
        auto SetLevel(Layer layer, Level level) -> void;

        // The block of the Perception layer shown at full strength while the others are dimmed (None dims nothing). Saved as Viewer_ViewFocus.
        auto GetViewFocus() const -> ViewFocus;
        auto SetViewFocus(ViewFocus focus) -> void;

        // How the arrows of the Objectives block are as long (Normalized or Policy). Saved as Viewer_ObjectiveArrows.
        auto GetObjectiveArrows() const -> ObjectiveArrows;
        auto SetObjectiveArrows(ObjectiveArrows mode) -> void;

        // return: The length style of the Objectives arrows from the mode and the scalars ObsArrowLength (flags) and PolicyArrowLength. ObsPass and ObsLabels
        // take it, so they draw and label the same tip.
        auto GetObsArrowStyle() const -> ObsArrowStyle;

        auto GetScalar(Scalar scalar) const -> float;

        // note: The value is clamped to the range of the scalar.
        auto SetScalar(Scalar scalar, float value) -> void;

        auto ResetToDefaults() -> void;

        // Writes every option as a "<prefix><key>=<value>" line: the level of each layer (0 Off, 1 Custom or 2 Full), the Custom value of each flag of a
        // layer (Custom_<key>, 0 or 1), the focus of the Perception layer (ViewFocus, 0 to 10), the length mode of the objective arrows (ObjectiveArrows, 0 or 1), the flags without a layer and the scalars.
        auto Save(std::ostream& stream) const -> void;

        // Applies one saved option. Ignores unknown keys, which include the keys the flags of a layer were saved with before the layers (not Custom_<key>).
        // note: The key LayerObs of the layer that Perception absorbed (DA0410) sets the Custom value of Objectives (on unless it was Off), when Custom_ViewObjectives
        // is not saved. It is never written again.
        // note: A scalar that cannot be parsed falls back to its default, and so does a level that is not 0, 1 or 2 (a focus out of range is None).
        auto Load(std::string_view key, std::string_view value) -> void;

    private:
        std::array<std::atomic<Level>, k_LayerCount> m_Levels{};
        std::array<std::atomic<bool>, k_FlagCount> m_Flags{};
        std::array<std::atomic<bool>, k_FlagCount> m_Customs{};   // the value of each flag of a layer at the level Custom (unused for the others)
        std::array<std::atomic<float>, k_ScalarCount> m_Scalars{};
        std::atomic<ViewFocus> m_ViewFocus{ ViewFocus::None };
        std::atomic<ObjectiveArrows> m_ObjectiveArrows{ ObjectiveArrows::Normalized };
        bool m_IsObjectivesCustomLoaded{ false };   // Load saw Custom_ViewObjectives, so the saved level of the old Obs layer no longer decides it
    };
}