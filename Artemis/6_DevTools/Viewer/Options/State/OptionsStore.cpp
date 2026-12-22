module DevTools.Viewer.Options.State;

import std;

namespace
{
    // Start of the key of the Custom value of a flag of a layer (after the preference prefix).
    constexpr std::string_view k_CustomPrefix{ "Custom_" };

    // Key (after the preference prefix) of the layer Obs that the Objectives block of Perception replaced (DA0410). It is only read, never written.
    constexpr std::string_view k_LegacyObsLayerKey{ "LayerObs" };

    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::FlagInfo;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::LayerInfo;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::ObjectiveArrows;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Options::Type::ScalarInfo;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Viewer::Options::Type::DefaultCustomOf;
    using DevTools::Viewer::Options::Type::IsFlagOn;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_Layers;
    using DevTools::Viewer::Options::Type::k_ObjectiveArrowsKey;
    using DevTools::Viewer::Options::Type::k_Scalars;
    using DevTools::Viewer::Options::Type::k_ViewFocusKey;
}

namespace DevTools::Viewer::Options::State
{
    OptionsStore::OptionsStore()
    {
        this->ResetToDefaults();
    }

    auto OptionsStore::IsEnabled(Flag flag) const -> bool
    {
        const FlagInfo& info = k_Flags[static_cast<std::size_t>(flag)];
        if (info.Owner != Layer::Count) return IsFlagOn(info, this->GetLevel(info.Owner), this->IsCustom(flag));

        return m_Flags[static_cast<std::size_t>(flag)].load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetEnabled(Flag flag, bool value) -> void
    {
        if (k_Flags[static_cast<std::size_t>(flag)].Owner != Layer::Count) return;

        m_Flags[static_cast<std::size_t>(flag)].store(value, std::memory_order_relaxed);
    }

    auto OptionsStore::ToggleEnabled(Flag flag) -> void
    {
        this->SetEnabled(flag, !this->IsEnabled(flag));
    }

    auto OptionsStore::IsCustom(Flag flag) const -> bool
    {
        if (k_Flags[static_cast<std::size_t>(flag)].Owner == Layer::Count) return false;

        return m_Customs[static_cast<std::size_t>(flag)].load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetCustom(Flag flag, bool value) -> void
    {
        const FlagInfo& info = k_Flags[static_cast<std::size_t>(flag)];
        if (info.Owner == Layer::Count) return;

        m_Customs[static_cast<std::size_t>(flag)].store(value, std::memory_order_relaxed);
        if (this->GetLevel(info.Owner) != Level::Custom) this->SetLevel(info.Owner, Level::Custom);
    }

    auto OptionsStore::GetLevel(Layer layer) const -> Level
    {
        return m_Levels[static_cast<std::size_t>(layer)].load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetLevel(Layer layer, Level level) -> void
    {
        m_Levels[static_cast<std::size_t>(layer)].store(level, std::memory_order_relaxed);
    }

    auto OptionsStore::GetViewFocus() const -> ViewFocus
    {
        return m_ViewFocus.load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetViewFocus(ViewFocus focus) -> void
    {
        m_ViewFocus.store(focus < ViewFocus::Count ? focus : ViewFocus::None, std::memory_order_relaxed);
    }

    auto OptionsStore::GetObjectiveArrows() const -> ObjectiveArrows
    {
        return m_ObjectiveArrows.load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetObjectiveArrows(ObjectiveArrows mode) -> void
    {
        m_ObjectiveArrows.store(mode < ObjectiveArrows::Count ? mode : ObjectiveArrows::Normalized, std::memory_order_relaxed);
    }

    auto OptionsStore::GetObsArrowStyle() const -> ObsArrowStyle
    {
        return ObsArrowStyle{ .IsPolicy = this->GetObjectiveArrows() == ObjectiveArrows::Policy,
            .FlagLength = this->GetScalar(Scalar::ObsArrowLength), .PolicyLength = this->GetScalar(Scalar::PolicyArrowLength) };
    }

    auto OptionsStore::GetScalar(Scalar scalar) const -> float
    {
        return m_Scalars[static_cast<std::size_t>(scalar)].load(std::memory_order_relaxed);
    }

    auto OptionsStore::SetScalar(Scalar scalar, float value) -> void
    {
        const ScalarInfo& info = k_Scalars[static_cast<std::size_t>(scalar)];

        m_Scalars[static_cast<std::size_t>(scalar)].store(
            std::clamp(value, info.Min, info.Max), std::memory_order_relaxed);
    }

    auto OptionsStore::ResetToDefaults() -> void
    {
        for (const LayerInfo& info : k_Layers) this->SetLevel(info.Id, info.Default);
        for (const FlagInfo& info : k_Flags) this->SetEnabled(info.Id, info.Default);

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner != Layer::Count) m_Customs[static_cast<std::size_t>(info.Id)].store(DefaultCustomOf(info), std::memory_order_relaxed);
        }
        for (const ScalarInfo& info : k_Scalars) this->SetScalar(info.Id, info.Default);
        this->SetViewFocus(ViewFocus::None);
        this->SetObjectiveArrows(ObjectiveArrows::Normalized);
        m_IsObjectivesCustomLoaded = false;
    }

    auto OptionsStore::Save(std::ostream& stream) const -> void
    {
        for (const LayerInfo& info : k_Layers)
        {
            stream << k_PreferencePrefix << info.Key << "=" << static_cast<int>(this->GetLevel(info.Id)) << "\n";
        }

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner != Layer::Count) continue;

            stream << k_PreferencePrefix << info.Key << "="
                << (this->IsEnabled(info.Id) ? "1" : "0") << "\n";
        }

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner == Layer::Count) continue;

            stream << k_PreferencePrefix << k_CustomPrefix << info.Key << "=" << (this->IsCustom(info.Id) ? "1" : "0") << "\n";
        }

        stream << k_PreferencePrefix << k_ViewFocusKey << "=" << static_cast<int>(this->GetViewFocus()) << "\n";
        stream << k_PreferencePrefix << k_ObjectiveArrowsKey << "=" << static_cast<int>(this->GetObjectiveArrows()) << "\n";

        for (const ScalarInfo& info : k_Scalars)
        {
            stream << k_PreferencePrefix << info.Key << "="
                << (info.IsLogarithmic ? std::format("{:.6g}", this->GetScalar(info.Id)) : std::format("{:.3f}", this->GetScalar(info.Id))) << "\n";
        }
    }

    auto OptionsStore::Load(std::string_view key, std::string_view value) -> void
    {
        for (const LayerInfo& info : k_Layers)
        {
            if (key != info.Key) continue;

            int parsed{ static_cast<int>(info.Default) };
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (result.ec != std::errc{} || parsed < static_cast<int>(Level::Off) || parsed > static_cast<int>(Level::Full)) parsed = static_cast<int>(info.Default);

            this->SetLevel(info.Id, static_cast<Level>(parsed));
            return;
        }

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner != Layer::Count || key != info.Key) continue;

            this->SetEnabled(info.Id, value == "1" || value == "true");
            return;
        }

        if (key == k_ViewFocusKey)
        {
            int parsed{ 0 };
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            const bool isValid{ result.ec == std::errc{} && parsed >= 0 && parsed < static_cast<int>(ViewFocus::Count) };

            this->SetViewFocus(isValid ? static_cast<ViewFocus>(parsed) : ViewFocus::None);
            return;
        }

        if (key == k_ObjectiveArrowsKey)
        {
            int parsed{ 0 };
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            const bool isValid{ result.ec == std::errc{} && parsed >= 0 && parsed < static_cast<int>(ObjectiveArrows::Count) };

            this->SetObjectiveArrows(isValid ? static_cast<ObjectiveArrows>(parsed) : ObjectiveArrows::Normalized);
            return;
        }

        if (key == k_LegacyObsLayerKey)
        {
            int parsed{ -1 };
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            const bool isValid{ result.ec == std::errc{} && parsed >= static_cast<int>(Level::Off) && parsed <= static_cast<int>(Level::Full) };

            // note: The saved level of the old layer becomes the checkbox of the Objectives block, unless the checkbox itself was saved (in any order of the file).
            if (isValid && !m_IsObjectivesCustomLoaded)
            {
                m_Customs[static_cast<std::size_t>(Flag::ViewObjectives)].store(parsed != static_cast<int>(Level::Off), std::memory_order_relaxed);
            }

            return;
        }

        if (key.starts_with(k_CustomPrefix))
        {
            const std::string_view flagKey{ key.substr(k_CustomPrefix.size()) };

            for (const FlagInfo& info : k_Flags)
            {
                if (info.Owner == Layer::Count || flagKey != info.Key) continue;

                // note: Written directly, not by SetCustom: loading must not move the level of the layer.
                m_Customs[static_cast<std::size_t>(info.Id)].store(value == "1" || value == "true", std::memory_order_relaxed);
                if (info.Id == Flag::ViewObjectives) m_IsObjectivesCustomLoaded = true;
                return;
            }

            return;
        }

        for (const ScalarInfo& info : k_Scalars)
        {
            if (key != info.Key) continue;

            float parsed{ info.Default };
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (result.ec != std::errc{}) parsed = info.Default;

            this->SetScalar(info.Id, parsed);
            return;
        }
    }
}