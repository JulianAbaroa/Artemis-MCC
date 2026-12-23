export module DevTools.Workbench.Options.System;

import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Options.State;

export namespace DevTools::Workbench::Options::System
{
    // Draws the rows of the Viewer options that belong to no layer, for every tab that shows some of them (Viewer and Director).
    // note: Render thread, inside a window.
    class OptionsUIService
    {
    private:
        using Flag = DevTools::Viewer::Options::Type::Flag;
        using Group = DevTools::Viewer::Options::Type::Group;
        using Layer = DevTools::Viewer::Options::Type::Layer;
        using ScalarInfo = DevTools::Viewer::Options::Type::ScalarInfo;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;

    public:
        // Draws the checkbox of a flag that belongs to no layer.
        static auto DrawFlag(OptionsStore& store, Flag flag) -> void;

        // Draws the slider of every scalar of the group that belongs to the layer (Layer::Count for none).
        static auto DrawScalars(OptionsStore& store, Group group, Layer owner) -> void;

    private:
        // Draws the slider of a scalar. A logarithmic one also shows its log2 and goes back to its default with a double click.
        static auto DrawScalar(OptionsStore& store, const ScalarInfo& info) -> void;
    };
}