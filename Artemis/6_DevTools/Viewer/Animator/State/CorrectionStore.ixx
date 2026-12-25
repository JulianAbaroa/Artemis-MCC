export module DevTools.Viewer.Animator.State:Correction;

import Animation.Correction.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The corrections of the clips (AN.5b): the panel edits them, ClipPlayerService draws with them, and ClipReaderService reads and writes their files on its own thread.
    // note: Behind a mutex that is held only to change or copy a few pointers. A library and a list never change once they are here.
    class CorrectionStore
    {
    private:
        using CorrectionList = Animation::Correction::Type::CorrectionList;
        using CorrectionFile = DevTools::Viewer::Animator::Type::CorrectionFile;
        using CorrectionLibrary = DevTools::Viewer::Animator::Type::CorrectionLibrary;

    public:
        CorrectionStore() = default;
        ~CorrectionStore() = default;

        CorrectionStore(const CorrectionStore&) = delete;
        auto operator=(const CorrectionStore&) -> CorrectionStore& = delete;

        // return: The last library, an empty one of version 0 before the first. Never null.
        auto Share() const -> std::shared_ptr<const CorrectionLibrary>;

        // Keeps what was read from the disk, in place of what there was of those clips, also of an edit that is not written yet.
        // Such an edit is lost, and the note of the clip says so.
        auto Publish(std::vector<CorrectionFile> files) -> void;

        // Changes the corrections of a clip, to be written later.
        // param base: The list of the library that was changed, null when there was none.
        // return: Whether it did. Not before they were read, nor while the file of the clip cannot be used, nor when the list is not the base any more, for what
        // was read from the disk would be lost.
        auto Edit(const std::string& clip, const std::shared_ptr<const CorrectionList>& base, CorrectionList list) -> bool;

        // return: The edits to write now, each one given once: the ones that have been quiet for a moment (k_CorrectionQuiet), or all of them.
        auto TakeEdits(bool isAll) -> std::vector<CorrectionFile>;

        // Asks to write the corrections of a clip again, for they could not be written.
        auto Retry(const std::string& clip) -> void;

        // What became of the last edit of a clip, for the panel. Empty when all is well.
        // return: Whether it is another one.
        auto SetNote(const std::string& clip, std::string note) -> bool;
        auto GetNote(const std::string& clip) const -> std::string;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const CorrectionLibrary> m_Library{ std::make_shared<const CorrectionLibrary>() };
        // When each clip with something to write was last edited.
        std::map<std::string, std::chrono::steady_clock::time_point> m_Edits{};
        std::map<std::string, std::string> m_Notes{};

        // Puts a file in its place of a library, by name.
        static auto Put(CorrectionLibrary& library, CorrectionFile file) -> void;
    };
}