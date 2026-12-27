module DevTools.Viewer.Theater.State;

import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
}

namespace DevTools::Viewer::Theater::State
{
    auto TheaterStore::RequestLoad(TheaterLoadRequest request) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_LoadRequest = std::move(request);
        m_IsUnloadPending = false;
    }

    auto TheaterStore::TakeLoadRequest() -> std::optional<TheaterLoadRequest>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::optional<TheaterLoadRequest> request{ std::move(m_LoadRequest) };
        m_LoadRequest.reset();
        return request;
    }

    auto TheaterStore::HasLoadRequest() const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_LoadRequest.has_value();
    }

    auto TheaterStore::RequestUnload() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_IsUnloadPending = true;
        m_LoadRequest.reset();
    }

    auto TheaterStore::TakeUnloadRequest() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_IsUnloadPending, false);
    }

    auto TheaterStore::RequestSeek(double seconds) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SeekRequest = seconds;
    }

    auto TheaterStore::TakeSeekRequest() -> std::optional<double>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_SeekRequest, std::nullopt);
    }

    auto TheaterStore::RequestMeasurement(TheaterMeasurement measurement) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_MeasurementRequest = std::move(measurement);
        m_IsMeasurementStopPending = false;
    }

    auto TheaterStore::TakeMeasurementRequest() -> std::optional<TheaterMeasurement>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_MeasurementRequest, std::nullopt);
    }

    auto TheaterStore::RequestMeasurementStop() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_IsMeasurementStopPending = true;
        m_MeasurementRequest.reset();
    }

    auto TheaterStore::TakeMeasurementStopRequest() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_IsMeasurementStopPending, false);
    }

    auto TheaterStore::ChangeControls(const std::function<void(TheaterControls&)>& change) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        change(m_Controls);
    }

    auto TheaterStore::GetControls() const -> TheaterControls
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Controls;
    }

    auto TheaterStore::SetHold(const std::optional<TheaterHold>& hold) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Hold = hold;
    }

    auto TheaterStore::GetHold() const -> std::optional<TheaterHold>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Hold;
    }

    auto TheaterStore::SetSpeedPlan(std::shared_ptr<const SpeedPlan> plan) -> void
    {
        // The plan of before is freed with the lock let go.
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SpeedPlan.swap(plan);
    }

    auto TheaterStore::GetSpeedPlan() const -> std::shared_ptr<const SpeedPlan>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_SpeedPlan;
    }

    auto TheaterStore::PublishStatus(TheaterStatus status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = std::move(status);
    }

    auto TheaterStore::GetStatus() const -> TheaterStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }

    auto TheaterStore::PublishRuns(LoadedRuns runs) -> void
    {
        // The runs of before are freed with the lock let go.
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::swap(m_Runs, runs);
    }

    auto TheaterStore::GetRuns() const -> LoadedRuns
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Runs;
    }

    auto TheaterStore::PublishPlayback(const TheaterPlayback& playback) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Playback = playback;
    }

    auto TheaterStore::GetPlayback() const -> TheaterPlayback
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Playback;
    }
}