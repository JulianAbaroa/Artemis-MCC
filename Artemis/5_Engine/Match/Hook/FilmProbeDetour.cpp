module;

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

module Engine.Match.Hook;
import :FilmProbe;

import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import Engine.Base.Hook.System;
import std;

namespace
{
    using Engine::Base::Memory::Type::Signature::Signature;
    using Engine::Match::Type::FilmProbe::FilmId;
    using Engine::Match::Type::FilmProbe::FilmProgress;
    using Engine::Match::Type::LobbyProbe::ProbeScreen;

    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Host::Type::k_HostModuleName;

    using Engine::Base::Hook::System::k_DrainTimeout;
    using Engine::Match::Type::FilmProbe::k_EngineEndPrologue;
    using Engine::Match::Type::FilmProbe::k_EngineEndRva;
    using Engine::Match::Type::FilmProbe::k_EngineEventPrologue;
    using Engine::Match::Type::FilmProbe::k_EngineEventRva;
    using Engine::Match::Type::FilmProbe::k_FilmGameMode;
    using Engine::Match::Type::FilmProbe::k_FilmProbeWindow;
    using Engine::Match::Type::FilmProbe::k_LeaveGamePrologue;
    using Engine::Match::Type::FilmProbe::k_LeaveGameRva;
    using Engine::Match::Type::FilmProbe::k_MoveFilmsPrologue;
    using Engine::Match::Type::FilmProbe::k_MoveFilmsRva;
    using Engine::Match::Type::FilmProbe::k_OpenTheatrePrologue;
    using Engine::Match::Type::FilmProbe::k_OpenTheatreRva;
    using Engine::Match::Type::FilmProbe::k_StartFilmPrologue;
    using Engine::Match::Type::FilmProbe::k_StartFilmRva;
    using Engine::Match::Type::FilmProbe::k_TheatreReadyStep;

    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    // Lines the probe writes at most for what changes, and for the leaves and events, so nothing that repeats can fill the log.
    constexpr std::uint32_t k_MaxFilmChanges{ 4000 };
    constexpr std::uint32_t k_MaxFilmEvents{ 500 };

    // Time between two lines of where the film is.
    constexpr milliseconds k_ProgressInterval{ 2000 };

    // Function of MCC the probe hooks, its replacement and where the pointer to the original goes.
    struct HookEntry
    {
        const Signature* Prologue{ nullptr };
        std::uint32_t Rva{ 0 };
        void* Replacement{ nullptr };
        void** Original{ nullptr };
    };
}

namespace Engine::Match::Hook
{
    template<typename Action>
    auto FilmProbeDetour::Report(Action action) -> void
    {
        FilmProbeDetour* self{ s_Instance.load() };
        if (self == nullptr) return;

        try
        {
            action(*self);
        }
        catch (const std::exception&)
        {
        }
    }

    auto __fastcall FilmProbeDetour::HookedOpenTheatre(void* controller) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([](FilmProbeDetour& self) { self.WriteLine("theater button"); });

        s_OriginalOpenTheatre(controller);
    }

    auto __fastcall FilmProbeDetour::HookedStartFilm(void* screen) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([&](FilmProbeDetour& self) {
            const std::uint32_t observeThread{ self.m_ObserveThread.load() };
            const FilmId film{ self.m_FilmProbeService.ReadChosenFilm(reinterpret_cast<std::uintptr_t>(screen)) };
            self.WriteLine(std::format("start of a film: id {}, {} thread as the lifecycle update ({}), path before \"{}\"",
                FilmProbeService::FormatId(film), observeThread == GetCurrentThreadId() ? "same" : "OTHER", observeThread,
                self.m_FilmProbeService.ReadLaunchPath(self.m_ModuleBase)));
        });

        s_OriginalStartFilm(screen);

        FilmProbeDetour::Report([](FilmProbeDetour& self) {
            self.WriteLine(std::format("start of a film done: path to launch \"{}\"", self.m_FilmProbeService.ReadLaunchPath(self.m_ModuleBase)));
        });
    }

    auto __fastcall FilmProbeDetour::HookedLeaveGame() -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([](FilmProbeDetour& self) { self.WriteEvent(self.m_LeaveCount, "leave of the game"); });

        s_OriginalLeaveGame();
    }

    auto __fastcall FilmProbeDetour::HookedMoveFilms() -> bool
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([](FilmProbeDetour& self) { self.WriteLine("move of the new films begins"); });

        const bool result{ s_OriginalMoveFilms() };

        FilmProbeDetour::Report([](FilmProbeDetour& self) { self.WriteLine("move of the new films done"); });

        return result;
    }

    auto __fastcall FilmProbeDetour::HookedEngineEvent(void* systemInterface, std::int32_t event, std::uint64_t third, std::uint64_t fourth)
        -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([&](FilmProbeDetour& self) { self.WriteEvent(self.m_EventCount, std::format("event {} of the game", event)); });

        s_OriginalEngineEvent(systemInterface, event, third, fourth);
    }

    auto __fastcall FilmProbeDetour::HookedEngineEnd(void* systemInterface, std::int32_t code, const char* reason) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        FilmProbeDetour::Report([&](FilmProbeDetour& self) {
            self.WriteLine(std::format("end of the game: code {}, reason \"{}\"", code, self.m_FilmProbeService.ReadEndReason(reason)));
        });

        s_OriginalEngineEnd(systemInterface, code, reason);
    }

    auto FilmProbeDetour::Install() -> bool
    {
        if (m_IsInstalled.load()) return true;
        if (!m_FilmProbeService.IsRequested()) return false;

        const std::array<HookEntry, k_HookCount> hooks{ {
            { &k_OpenTheatrePrologue, k_OpenTheatreRva, reinterpret_cast<void*>(&HookedOpenTheatre),
                reinterpret_cast<void**>(&s_OriginalOpenTheatre) },
            { &k_StartFilmPrologue, k_StartFilmRva, reinterpret_cast<void*>(&HookedStartFilm), reinterpret_cast<void**>(&s_OriginalStartFilm) },
            { &k_LeaveGamePrologue, k_LeaveGameRva, reinterpret_cast<void*>(&HookedLeaveGame), reinterpret_cast<void**>(&s_OriginalLeaveGame) },
            { &k_MoveFilmsPrologue, k_MoveFilmsRva, reinterpret_cast<void*>(&HookedMoveFilms), reinterpret_cast<void**>(&s_OriginalMoveFilms) },
            { &k_EngineEventPrologue, k_EngineEventRva, reinterpret_cast<void*>(&HookedEngineEvent),
                reinterpret_cast<void**>(&s_OriginalEngineEvent) },
            { &k_EngineEndPrologue, k_EngineEndRva, reinterpret_cast<void*>(&HookedEngineEnd), reinterpret_cast<void**>(&s_OriginalEngineEnd) },
        } };

        // Every function is checked before the first hook goes in.
        std::array<std::uintptr_t, k_HookCount> functions{};
        for (std::size_t i = 0; i < hooks.size(); ++i)
        {
            functions[i] = m_AOBService.FindFunctionAtRva(*hooks[i].Prologue, hooks[i].Rva, k_FilmProbeWindow, k_HostModuleName);

            if (functions[i] == 0 || !m_LobbyProbeService.IsExpectedBuild(functions[i] - hooks[i].Rva))
            {
                m_Log.Message("[FilmProbeDetour] ERROR: MCC is not the build the film probe knows, the probe is not installed.");
                return false;
            }
        }

        m_ModuleBase = functions.front() - hooks.front().Rva;
        m_StartTime = steady_clock::now();
        s_Instance.store(this);

        for (std::size_t i = 0; i < hooks.size(); ++i)
        {
            void* function{ reinterpret_cast<void*>(functions[i]) };

            if (!Engine::Base::Hook::System::InstallDetour(function, hooks[i].Replacement, hooks[i].Original, "[FilmProbeDetour]", m_Log))
            {
                this->RemoveHooks();
                s_Instance.store(nullptr);
                return false;
            }

            m_HookAddresses[i] = function;
        }

        m_Log.Message("[FilmProbeDetour] INFO: The film probe is on: it only reads MCC and Reach and logs what changes.");

        // Last: from here LifecycleUpdateDetour calls Observe on the MCC thread.
        m_IsInstalled.store(true);
        return true;
    }

    auto FilmProbeDetour::Uninstall() -> void
    {
        if (!m_IsInstalled.exchange(false)) return;

        this->RemoveHooks();
        s_Instance.store(nullptr);
    }

    auto FilmProbeDetour::IsInstalled() const -> bool
    {
        return m_IsInstalled.load();
    }

    auto FilmProbeDetour::Observe() -> void
    {
        m_ObserveThread.store(GetCurrentThreadId());

        try
        {
            this->LogChanges();
        }
        catch (const std::exception&)
        {
        }
    }

    auto FilmProbeDetour::LogChanges() -> void
    {
        const milliseconds now{ this->Elapsed() };
        const std::vector<ProbeScreen> open{ m_LobbyProbeService.ListScreens(m_ModuleBase) };
        const std::uintptr_t reachBase{ this->FindReach() };
        const FilmProbeSnapshot snapshot{ m_FilmProbeService.ReadSnapshot(m_ModuleBase, reachBase, FilmProbeService::FindTheatre(open)) };
        const std::int32_t lastStep{ m_Snapshot ? m_Snapshot->TheatreStep : 0 };

        if (snapshot != m_Snapshot)
        {
            const auto fields{ FilmProbeService::ListFields(snapshot) };
            this->WriteChange(m_Snapshot ? LobbyProbeService::JoinChanges(FilmProbeService::ListFields(*m_Snapshot), fields)
                : LobbyProbeService::JoinFields(fields));
            m_Snapshot = snapshot;
        }

        std::vector<std::string> screens{ LobbyProbeService::NameScreens(open) };
        if (screens != m_Screens)
        {
            this->WriteChange("open:" + LobbyProbeService::JoinScreens(screens));
            m_Screens = std::move(screens);
        }

        if (snapshot.TheatreStep == k_TheatreReadyStep && lastStep != k_TheatreReadyStep)
        {
            const auto films{ m_FilmProbeService.ReadFilms(m_ModuleBase) };
            this->WriteChange(std::format("the theater lists {} films", films.size()));
            for (const auto& film : films) this->WriteChange(FilmProbeService::DescribeFilm(film));
        }

        if (reachBase != 0 && snapshot.GameMode == k_FilmGameMode && now - m_ProgressTime >= k_ProgressInterval)
        {
            const FilmProgress progress{ m_FilmProbeService.ReadProgress(reachBase) };
            this->WriteChange(std::format("film at frame {}, read {} of {}, scale {:.2f}", progress.Frame, progress.Read, progress.Required,
                progress.Scale));
            m_ProgressTime = now;
        }

        if (FilmProbeService::FollowReturn(m_Return, snapshot, now))
        {
            // Once per film, and the reason of the probe: it has no limit.
            this->WriteLine(std::format("RETURN from the film: ui {}, {} ms after the game closed, open:{}",
                LobbyProbeService::FormatState(snapshot.Current), (m_Return.UiTime - m_Return.EndTime).count(),
                LobbyProbeService::JoinScreens(*m_Screens)));
        }
    }

    auto FilmProbeDetour::FindReach() -> std::uintptr_t
    {
        // Between games the module may be unloaded, so it is only looked for while MCC has one.
        if (m_FilmProbeService.ReadLoaderPhase(m_ModuleBase) == 0) return 0;

        const auto reachBase{ reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName)) };
        if (reachBase == 0)
        {
            m_ReachBase = 0;
            return 0;
        }

        if (reachBase != m_ReachBase)
        {
            m_ReachBase = reachBase;
            m_IsReachKnown = m_FilmProbeService.IsExpectedReach(reachBase);
            if (!m_IsReachKnown) this->WriteChange("haloreach.dll is not the build the film probe knows, the film is not read");
        }

        return m_IsReachKnown ? reachBase : 0;
    }

    auto FilmProbeDetour::WriteChange(std::string_view text) -> void
    {
        if (m_ChangeCount < k_MaxFilmChanges)
        {
            this->WriteLine(text);
        }
        else if (m_ChangeCount == k_MaxFilmChanges)
        {
            m_Log.Message("[FilmProbeDetour] WARNING: The probe wrote {} changes and only logs the hooks and the RETURN from now on.", k_MaxFilmChanges);
        }

        if (m_ChangeCount <= k_MaxFilmChanges) ++m_ChangeCount;
    }

    auto FilmProbeDetour::WriteEvent(std::atomic<std::uint32_t>& count, std::string_view text) -> void
    {
        const std::uint32_t written{ count.fetch_add(1) };
        if (written < k_MaxFilmEvents) this->WriteLine(text);
        if (written == k_MaxFilmEvents) this->WriteLine(std::format("no more lines of this kind, the last one is \"{}\"", text));
    }

    auto FilmProbeDetour::WriteLine(std::string_view text) -> void
    {
        m_Log.Message("[FilmProbeDetour] INFO: +{} ms, thread {}, {}.", this->Elapsed().count(), GetCurrentThreadId(), text);
    }

    auto FilmProbeDetour::Elapsed() const -> milliseconds
    {
        return std::chrono::duration_cast<milliseconds>(steady_clock::now() - m_StartTime);
    }

    auto FilmProbeDetour::RemoveHooks() -> void
    {
        // DisableDetour takes a null address as nothing to do.
        for (void* address : m_HookAddresses) Engine::Base::Hook::System::DisableDetour(address);

        if (!Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout))
        {
            m_Log.Message("[FilmProbeDetour] WARNING: A call was still inside the hooks when they were removed.");
        }

        for (void*& address : m_HookAddresses)
        {
            if (address != nullptr) Engine::Base::Hook::System::RemoveDetour(address, "[FilmProbeDetour]", m_Log);
            address = nullptr;
        }
    }
}