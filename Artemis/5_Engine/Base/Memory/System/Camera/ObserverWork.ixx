export module Engine.Base.Memory.System:ObserverWork;

import Engine.Base.Memory.Type;
import std;

export namespace Engine::Base::Memory::System
{
    // return: The horizontal field of view the WORK needs for a picture with this vertical one, both in radians, or nothing when the engine cannot show it.
    auto ObserverFovOf(float verticalFov) -> std::optional<float>;

    // Saves what is going to be written, then writes the pose: focus = eye, offset 0, distance 0, forward, up, the parent flag off and, when the pose has one and
    // the command of the director fixes it, the field of view.
    // param observer: The block of a user (k_ObserverUserStride bytes).
    // param backup: Says what was saved, also when it returns false.
    // return: False when the memory could not be written.
    // note: Guarded: memory of the engine that is gone gives false and never a crash. It allocates nothing.
    auto ApplyPose(std::uint8_t* observer, const Engine::Base::Memory::Type::ObserverCamera::CameraOverride& pose, Engine::Base::Memory::Type::ObserverCamera::WorkBackup& backup) -> bool;

    // Puts back what ApplyPose saved.
    // return: False when the memory could not be written.
    auto RestorePose(std::uint8_t* observer, const Engine::Base::Memory::Type::ObserverCamera::WorkBackup& backup) -> bool;
}