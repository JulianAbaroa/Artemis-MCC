export module Animation.Clip.System;

import Animation.Clip.Type;
import std;

export namespace Animation::Clip::System
{
    // Reads the text of a .gclip file (JSON, DA0468). The format is in Data/README.md.
    // return: The clip, or only the problem (with the bone and the key) when the text is broken, of another version, or has a field that is not known,
    // so a mistake in a clip written by hand is said and never ignored.
    auto ParseClip(std::string_view text) -> Animation::Clip::Type::ClipReading;

    // return: The text of the file of a clip. ParseClip gives the same clip back, but for the rounding of the sixth decimal.
    auto FormatClip(const Animation::Clip::Type::AnimationClip& clip) -> std::string;

    // return: The quaternion of three angles in degrees about the axes of the model, x first, then y, then z, all of them fixed.
    // note: z turns to the left, y leans forward and x leans to the right.
    auto TurnOfDegrees(double x, double y, double z) -> std::array<double, 4>;
}