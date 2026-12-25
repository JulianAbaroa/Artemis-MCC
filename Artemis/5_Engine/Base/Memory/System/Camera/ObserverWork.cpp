module;

#include <windows.h>

module Engine.Base.Memory.System;
import :ObserverWork;

import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Memory::Type::ObserverCamera::CameraOverride;
    using Engine::Base::Memory::Type::ObserverCamera::WorkBackup;

    using Engine::Base::Memory::Type::ObserverCamera::k_CommandFixesFov;
    using Engine::Base::Memory::Type::ObserverCamera::k_MaxObserverFov;
    using Engine::Base::Memory::Type::ObserverCamera::k_MinObserverFov;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverAspect;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverCommand;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverParentFlag;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkAxes;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkAxesSize;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkDistance;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkDistanceSize;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkFocus;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkFocusSize;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkFov;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverWorkFovSize;
    using Engine::Base::Memory::Type::ObserverCamera::k_RenderFovScale;

    // return: Whether the command of the director of the observer makes the engine use the field of view of the WORK.
    // note: With its own guard, so a command that cannot be read only loses the field of view and not the pose.
    auto IsFovFixed(const std::uint8_t* observer) -> bool
    {
        __try
        {
            const std::uintptr_t command{ *reinterpret_cast<const std::uintptr_t*>(observer + k_ObserverCommand) };
            if (command == 0 || (command & 7) != 0) return false;

            return (*reinterpret_cast<const std::uint32_t*>(command) & k_CommandFixesFov) != 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }
}

namespace Engine::Base::Memory::System
{
    auto ObserverFovOf(float verticalFov) -> std::optional<float>
    {
        const float observerVertical{ verticalFov / k_RenderFovScale };
        if (!std::isfinite(verticalFov) || observerVertical <= 0.0f || observerVertical >= k_MaxObserverFov) return std::nullopt;

        const float horizontal{ 2.0f * std::atan(std::tan(observerVertical * 0.5f) * k_ObserverAspect) };
        if (!(horizontal >= k_MinObserverFov && horizontal <= k_MaxObserverFov)) return std::nullopt;

        return horizontal;
    }

    auto ApplyPose(std::uint8_t* observer, const CameraOverride& pose, WorkBackup& backup) -> bool
    {
        // note: Out of the guard: it has the only optional of the pose.
        const float fov{ pose.Fov.value_or(0.0f) };

        __try
        {
            std::memcpy(backup.Focus.data(), observer + k_ObserverWorkFocus, k_ObserverWorkFocusSize);
            std::memcpy(backup.Distance.data(), observer + k_ObserverWorkDistance, k_ObserverWorkDistanceSize);
            std::memcpy(backup.Axes.data(), observer + k_ObserverWorkAxes, k_ObserverWorkAxesSize);
            backup.ParentFlag = observer[k_ObserverParentFlag];
            backup.IsSaved = true;

            if (fov >= k_MinObserverFov && fov <= k_MaxObserverFov && IsFovFixed(observer))
            {
                std::memcpy(backup.Fov.data(), observer + k_ObserverWorkFov, k_ObserverWorkFovSize);
                backup.IsFovSaved = true;
                std::memcpy(observer + k_ObserverWorkFov, &fov, sizeof(fov));
            }

            const std::array<float, 6> focus{ pose.Eye.X, pose.Eye.Y, pose.Eye.Z, 0.0f, 0.0f, 0.0f };
            const float distance{ 0.0f };
            const std::array<float, 6> axes{ pose.Forward.X, pose.Forward.Y, pose.Forward.Z, pose.Up.X, pose.Up.Y, pose.Up.Z };

            std::memcpy(observer + k_ObserverWorkFocus, focus.data(), sizeof(focus));
            std::memcpy(observer + k_ObserverWorkDistance, &distance, sizeof(distance));
            std::memcpy(observer + k_ObserverWorkAxes, axes.data(), sizeof(axes));

            observer[k_ObserverParentFlag] = 0;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    auto RestorePose(std::uint8_t* observer, const WorkBackup& backup) -> bool
    {
        __try
        {
            std::memcpy(observer + k_ObserverWorkFocus, backup.Focus.data(), k_ObserverWorkFocusSize);
            std::memcpy(observer + k_ObserverWorkDistance, backup.Distance.data(), k_ObserverWorkDistanceSize);
            std::memcpy(observer + k_ObserverWorkAxes, backup.Axes.data(), k_ObserverWorkAxesSize);
            if (backup.IsFovSaved) std::memcpy(observer + k_ObserverWorkFov, backup.Fov.data(), k_ObserverWorkFovSize);
            observer[k_ObserverParentFlag] = backup.ParentFlag;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }
}