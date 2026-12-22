export module DevTools.Viewer.Format.System:Interaction;

import Blam.Runtime.Interaction.Type;
import DevTools.Viewer.Geometry.Type;
import std;

export namespace DevTools::Viewer::Format::System
{
    // Converts the interaction enums to display text. Unlisted values give "Unknown".
    class InteractionFormater
    {
    private:
        using InteractionKind = Blam::Runtime::Interaction::Type::Alive::InteractionKind;
        using InteractionDetail = Blam::Runtime::Interaction::Type::Alive::InteractionDetail;
        using IconId = DevTools::Viewer::Geometry::Type::IconId;

    public:
        InteractionFormater() = default;
        ~InteractionFormater() = default;

        static auto InteractionKindToString(InteractionKind kind) -> const char*;

        // The kind as a short phrase for a label ("Grab objective", "Enter vehicle"). Unlisted values give "Unknown".
        static auto InteractionKindLabel(InteractionKind kind) -> const char*;

        // The icon of the kind (ICN.1, DA0412), the one table of kind to icon. Nothing for None and for a value that is not a kind.
        static auto InteractionKindIcon(InteractionKind kind) -> std::optional<IconId>;

        // The detail depends on the kind: a weapon action for GrabWeapon and a seat for vehicles.
        static auto InteractionDetailToString(InteractionKind kind,
            InteractionDetail detail) -> const char*;
    };
}