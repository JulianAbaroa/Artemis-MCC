module DevTools.Viewer.Director.State;
import :Paths;

import std;

namespace DevTools::Viewer::Director::State
{
    auto PathStore::Publish(PathLibrary library) -> void
    {
        std::shared_ptr<const PathLibrary> shared{ std::make_shared<const PathLibrary>(std::move(library)) };
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Library = std::move(shared);
    }

    auto PathStore::Share() const -> std::shared_ptr<const PathLibrary>
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Library;
    }

    auto PathStore::Ask() -> std::uint64_t
    {
        std::uint64_t question{ 0 };
        {
            std::lock_guard<std::mutex> lock{ m_Mutex };
            question = ++m_Asked;
        }
        m_Wake.notify_all();
        return question;
    }

    auto PathStore::GetAsked() const -> std::uint64_t
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Asked;
    }

    auto PathStore::Answer(std::uint64_t question) -> void
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Answered = (std::max)(m_Answered, question);
    }

    auto PathStore::GetAnswered() const -> std::uint64_t
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Answered;
    }

    auto PathStore::WaitForQuestion(std::stop_token stop, std::uint64_t question, std::chrono::milliseconds pause) -> void
    {
        std::unique_lock<std::mutex> lock{ m_Mutex };
        m_Wake.wait_for(lock, stop, pause, [this, question]() { return m_Asked > question; });
    }

    auto PathStore::PublishMovers(MoverLibrary library) -> void
    {
        std::shared_ptr<const MoverLibrary> shared{ std::make_shared<const MoverLibrary>(std::move(library)) };
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Movers = std::move(shared);
    }

    auto PathStore::ShareMovers() const -> std::shared_ptr<const MoverLibrary>
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Movers;
    }
}