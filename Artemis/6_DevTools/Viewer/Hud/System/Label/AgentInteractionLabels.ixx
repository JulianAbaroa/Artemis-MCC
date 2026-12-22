export module DevTools.Viewer.Hud.System:AgentInteractionLabels;

import :Canvas;

import DevTools.Viewer.Hud.Type;
import std;

export namespace DevTools::Viewer::Hud::System
{
    // Collects the labels of the Agent interaction block of the Perception layer (DA0410): the kind of what each Artemis agent would use.
    class AgentInteractionLabels
    {
    private:
        using LabelContext = DevTools::Viewer::Hud::Type::LabelContext;

    public:
        AgentInteractionLabels() = default;
        ~AgentInteractionLabels() = default;

        // Adds one label for each agent whose View has an interaction: its kind in text, and its detail (the seat, the weapon action), next to the entity of the
        // target, or over the head of the agent when the target is not in the tick. The color is the one of the block.
        // note: The caller asks for it only at the Full level of Perception. The kind as an icon is the IconPass's (ICN.1).
        // param rows: The rows of Players (and of the ViewTable) drawn, only agents (VW.17a).
        // param dim: The opacity factor of the block (the focus dims it, k_ViewDimFactor).
        // note: The positions are the ones of the tick, with no interpolation offset.
        static auto Collect(LabelCanvas& canvas, const LabelContext& context, const std::vector<std::size_t>& rows, float dim) -> void;
    };
}