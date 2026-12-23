export module DevTools.Viewer.Director.System:Heads;

import Common.Math.Type;
import Blam.Map.Reader.State;
import Blam.MapModel.Definitions.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The head of a biped from the index its tag gives and the nodes of its render model, none without a head. It has the node of the heading only when
    // the nodes are the ones of the spartan, parent by parent (k_SpartanParents): with any other skeleton the head is all there is (DA0545).
    auto HeadOf(std::int16_t headNodeIndex, std::span<const Common::Math::Type::Node> nodes) -> std::optional<Director::Type::HeadNode>;

    // return: The heads of the bipeds of the loaded map, by the handle of their tag, which is the definition a recording names. It is another one in each map.
    auto FindHeads(const Blam::Map::Reader::State::TagIndexStore& tagIndex, const Blam::MapModel::Definitions::State::DefinitionsStore& definitions)
        -> Director::Type::MapHeads;

    // Gives the reader of the tracks the heads of the map that is loaded.
    // note: Update runs in the observer of the AI thread, the thread that builds the definitions, so it never reads them half built. It works once per map.
    // Cleanup runs on the lifecycle thread. The heads given are a copy, so a track that is being read with them ends well.
    class HeadNodeService
    {
    private:
        using TagIndexStore = Blam::Map::Reader::State::TagIndexStore;
        using DefinitionsStore = Blam::MapModel::Definitions::State::DefinitionsStore;
        using TrackStore = DevTools::Viewer::Director::State::TrackStore;

    public:
        HeadNodeService(const TagIndexStore& tagIndexStore, const DefinitionsStore& definitionsStore, TrackStore& trackStore) :
            m_TagIndexStore(tagIndexStore), m_DefinitionsStore(definitionsStore), m_TrackStore(trackStore) {}
        ~HeadNodeService() = default;

        HeadNodeService(const HeadNodeService&) = delete;
        auto operator=(const HeadNodeService&) -> HeadNodeService& = delete;

        // Finds the heads of the map if it has not yet.
        // param isFirstAfterLoad: The tick is the first one of a map, whatever was found before.
        auto Update(bool isFirstAfterLoad) -> void;

        // Forgets the heads, which are of the map that goes away. The next Update finds them again.
        auto Cleanup() -> void;

    private:
        const TagIndexStore& m_TagIndexStore;
        const DefinitionsStore& m_DefinitionsStore;
        TrackStore& m_TrackStore;

        std::atomic<bool> m_IsFound{ false };
    };
}