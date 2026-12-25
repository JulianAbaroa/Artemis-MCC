module DevTools.Viewer.Animator.State;
import :Correction;

import Animation.Correction.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using std::chrono::steady_clock;
    using Animation::Correction::Type::CorrectionList;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionLibrary;

    using DevTools::Viewer::Animator::Type::k_CorrectionQuiet;
}

namespace DevTools::Viewer::Animator::State
{
    auto CorrectionStore::Share() const -> std::shared_ptr<const CorrectionLibrary>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Library;
    }

    auto CorrectionStore::Publish(std::vector<CorrectionFile> files) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        auto library{ std::make_shared<CorrectionLibrary>(*m_Library) };
        ++library->Version;
        for (CorrectionFile& file : files)
        {
            if (m_Edits.erase(file.Clip) > 0) m_Notes.insert_or_assign(file.Clip, "the file changed on the disk, so it was read again and the last edit is lost");
            this->Put(*library, std::move(file));
        }
        m_Library = std::move(library);
    }

    auto CorrectionStore::Edit(const std::string& clip, const std::shared_ptr<const CorrectionList>& base, CorrectionList list) -> bool
    {
        auto shared{ std::make_shared<const CorrectionList>(std::move(list)) };

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto file{ std::ranges::find(m_Library->Files, clip, &CorrectionFile::Clip) };
        if (m_Library->Version == 0 || (file != m_Library->Files.end() && !file->Problem.empty())) return false;
        if ((file != m_Library->Files.end() ? file->List : nullptr) != base) return false;

        auto library{ std::make_shared<CorrectionLibrary>(*m_Library) };
        ++library->Version;
        this->Put(*library, CorrectionFile{ .Clip = clip, .List = std::move(shared) });
        m_Library = std::move(library);
        m_Edits.insert_or_assign(clip, steady_clock::now());
        return true;
    }

    auto CorrectionStore::TakeEdits(bool isAll) -> std::vector<CorrectionFile>
    {
        const steady_clock::time_point now{ steady_clock::now() };
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::vector<CorrectionFile> taken{};
        std::erase_if(m_Edits, [&](const auto& edit) {
            if (!isAll && now - edit.second < k_CorrectionQuiet) return false;

            const auto file{ std::ranges::find(m_Library->Files, edit.first, &CorrectionFile::Clip) };
            if (file != m_Library->Files.end() && file->List) taken.push_back(*file);
            return true;
        });
        return taken;
    }

    auto CorrectionStore::Retry(const std::string& clip) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Edits.try_emplace(clip, steady_clock::now());
    }

    auto CorrectionStore::SetNote(const std::string& clip, std::string note) -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::string& kept{ m_Notes[clip] };
        return std::exchange(kept, std::move(note)) != kept;
    }

    auto CorrectionStore::GetNote(const std::string& clip) const -> std::string
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Notes.find(clip) };
        return found != m_Notes.end() ? found->second : std::string{};
    }

    auto CorrectionStore::Put(CorrectionLibrary& library, CorrectionFile file) -> void
    {
        const auto place{ std::ranges::lower_bound(library.Files, file.Clip, {}, &CorrectionFile::Clip) };
        if (place != library.Files.end() && place->Clip == file.Clip) *place = std::move(file);
        else library.Files.insert(place, std::move(file));
    }
}