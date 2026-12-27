export module Engine.Render.DrawCapture.System:GhostLooks;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Pose.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // AN.1, the looks with a name: their file, their names and the datum an object is built from. Everything here is pure.

    // return: The name without control characters nor spaces around it, at most k_MaxLookNameBytes and never cut inside a UTF-8 character. Empty when nothing is left.
    auto CleanLookName(std::string_view name) -> std::string;

    // return: The name of the file of something with a name: its letters, digits, '-' and '_', any other byte as '_', then a hash of the whole name, so two names never
    // share a file and none is a reserved name of Windows, and the extension.
    auto NamedFile(std::string_view name, std::string_view extension) -> std::string;

    // return: The name of the file of a look.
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

    // Copies the change colors and the regions of an appearance over the ones of a datum, each block only when both have the same size: the engine takes the count of
    // regions from the datum and looks each one up in the model without a check (A24), so a block of another size is of another model.
    // return: Whether the change colors were copied.
    auto WriteAppearance(const Blam::Layout::Pose::Type::PoseAppearance& appearance, std::span<std::uint8_t> datum) -> bool;

    // return: What the definition of an object says of it, without a radius when its sphere is not one. None when it does not read.
    auto ReadObjectShape(const Engine::Render::DrawCapture::Type::TargetSources& sources, std::uint32_t definition) -> std::optional<Engine::Render::DrawCapture::Type::ObjectShape>;

    // return: The datum of an object at rest of a definition no object of the match is of, made as the one of a crate with the nodes and the regions of its model: what the
    // preparation of an entry (0x24A588) reads, and no block it does without. None when the regions of the appearance are not the ones of the model,
    // and none for a unit (the body of a player too): the engine goes by the kind in its definition, and reads fields a crate does not have.
    // param donor, header: The datum of any object that is not a unit and its header, for the fields every object has.
    // param shape: The one of the definition. The first node of the datum is the identity, so MoveWithNode places it.
    // param appearance: The one an object of the definition had in the film. Its blocks are the ones of the datum.
    auto MakePlainDatum(std::span<const std::uint8_t> donor, const Engine::Render::DrawCapture::Type::ObjectHeader& header, std::uint32_t definition,
        const Engine::Render::DrawCapture::Type::ModeLayout& mode, const Engine::Render::DrawCapture::Type::ObjectShape& shape,
        const Blam::Layout::Pose::Type::PoseAppearance& appearance) -> std::optional<Engine::Render::DrawCapture::Type::SavedDatum>;

    // Takes away what hides an object from the copy of its datum and of its header: it may have been copied from one that was hidden.
    auto ShowDatum(std::span<std::uint8_t> datum, std::span<std::uint8_t> header) -> void;

    // return: What tells the look of an object from the ones of the other objects of its definition and team: its look, or the key of its appearance in a film.
    auto LookKeyOf(const Engine::Render::DrawCapture::Type::GhostObject& object) -> std::uint32_t;

    // return: Whose ghosts are drawn: the ones of the theater while it is on (nobody's when their drawing is off), also while it has none to show, else the actors.
    // param isTheaterOn: The theater has runs loaded, or ghosts still in its last frame.
    // note: The only rule between the two. TEMPORARY (AN.1): for both at once, the engine path draws the union of the two frames instead.
    auto ChooseGhostSource(bool isTheaterOn, bool isDrawingTheater, std::size_t actors) -> Engine::Render::DrawCapture::Type::GhostSource;

    // return: Whether a saved datum is of the model: its mode tag and the counts of its layout (a datum of another map can have the same tag).
    auto IsDatumOfModel(const Engine::Render::DrawCapture::Type::SavedDatum& datum, const Engine::Render::DrawCapture::Type::TheaterModel& model) -> bool;

    // return: Whether an actor can be drawn with a render model: it read, and it is the one of a Spartan.
    auto IsActorModel(const Engine::Render::DrawCapture::Type::ModeLayout& mode) -> bool;

    // AN.3e, return: Why a prop cannot be drawn with a render model, empty when it can.
    auto WhyNoProp(const Engine::Render::DrawCapture::Type::ModeLayout& mode) -> std::string;

    // return: Where the node matrices of a datum start, nothing when it has another count of them or they are not all inside.
    auto NodeOffsetOf(std::span<const std::uint8_t> datum, std::size_t nodes) -> std::optional<std::size_t>;

    // return: The definition an actor without a look of its own is drawn with: the first one of a Spartan, 0 without one.
    // param definitions: The ones the local player had in this match, the last one first.
    // param modeOf: Gives the layout of the render model of a definition.
    auto ChooseActorDefinition(std::span<const std::uint32_t> definitions,
        const std::function<const Engine::Render::DrawCapture::Type::ModeLayout&(std::uint32_t)>& modeOf) -> std::uint32_t;

    // return: The tag of the object definition a datum was copied from, 0 when it is too short.
    auto DefinitionOfDatum(std::span<const std::uint8_t> datum) -> std::uint32_t;

    // return: The datum an object of the model is built from: its look when it asks for one of that model, else the template of the model, else the saved datum when
    // its counts match.
    // param hasLook: Whether the object asks for a look.
    // param look: The look it asks for, null when it is gone.
    // param saved: The saved datum of the mode of the model, null without one.
    auto ChooseDatum(const Engine::Render::DrawCapture::Type::TheaterModel& model, bool hasLook, const Engine::Render::DrawCapture::Type::GhostLook* look,
        const Engine::Render::DrawCapture::Type::SavedDatum* saved) -> Engine::Render::DrawCapture::Type::DatumSource;
}