export module Engine.Render.DrawCapture.System:GhostLooks;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // AN.1, the looks with a name: their file, their names and the datum an object is built from. Everything here is pure.

    // return: The name without control characters nor spaces around it, at most k_MaxLookNameBytes and never cut inside a UTF-8 character. Empty when nothing is left.
    auto CleanLookName(std::string_view name) -> std::string;

    // return: The name of the file of a look: the letters, digits, '-' and '_' of its name, any other byte as '_', then a hash of the whole name, so two names never
    // share a file and none is a reserved name of Windows.
    auto LookFileName(std::string_view name) -> std::string;

    // return: The path in UTF-8, for the log.
    // note: path::string() throws for a name the code page of the system does not have, and the looks are read inside a hook of the engine.
    auto PathText(const std::filesystem::path& path) -> std::string;

    auto EncodeLook(const Engine::Render::DrawCapture::Type::GhostLook& look) -> std::vector<std::uint8_t>;

    // return: The look of the bytes of a file, or none when the magic or the version is another, it is cut, a byte of it changed
    // or its datum is not usable.
    auto DecodeLook(std::span<const std::uint8_t> bytes) -> std::optional<Engine::Render::DrawCapture::Type::GhostLook>;

    // return: Whether a datum can be the one of a look: of a biped, with every field that is written in it, its blocks of nodes, regions and change colors
    // inside, and a count of regions the engine can take (it copies them without a check).
    auto IsLookDatum(const Engine::Render::DrawCapture::Type::SavedDatum& datum) -> bool;

    // Writes -1 over the references of a biped that belong to its match and ClearObjectHandles does not know, for they are not of live objects: its Havok component,
    // its players, its actor, the objects of its damage, control, aim and ground (they can be dead by then), and the tag at +0x990.
    // note: A field past the end of the datum is left out.
    auto ClearLookOwners(std::span<std::uint8_t> datum) -> void;

    // return: Whether two copies of a datum have the same regions and change colors. The game moves and writes the datums while they are copied, so a look is copied twice.
    auto IsSameLook(std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) -> bool;

    // return: The datum an object of the model is built from: its look when it asks for one of that model, else the template of the model, else the saved datum when
    // its counts match.
    // param hasLook: Whether the object asks for a look.
    // param look: The look it asks for, null when it is gone.
    // param saved: The saved datum of the mode of the model, null without one.
    auto ChooseDatum(const Engine::Render::DrawCapture::Type::TheaterModel& model, bool hasLook, const Engine::Render::DrawCapture::Type::GhostLook* look,
        const Engine::Render::DrawCapture::Type::SavedDatum* saved) -> Engine::Render::DrawCapture::Type::DatumSource;
}