export module Engine.Base.Audio.Type;

import std;

export namespace Engine::Base::Audio::Type
{
    // The engine command that sets the gain of a sound class (the sound_class_set_gain of HaloScript, RE.1): void(const char* soundClassName,
    // float amplitude, float fadeSeconds). The name is matched with strstr against the sound classes, the amplitude is linear (the engine turns
    // it into decibels) and the engine applies it later, in its own audio work queue. It is called, not hooked.
    using SetEventAudioVolumeFunction = auto(__fastcall*)(const char* soundClassName, float amplitude, float fadeSeconds) -> void;

    // The sound class of the announcer of the match ("Flag stolen", "Capture the flag", the start of the round).
    // note: The string lives in this DLL. The engine uses it only in strstr at the moment of the call and stores the index of each class that
    // matches, not the pointer, so it needs to stay valid only during the call.
    inline constexpr const char* k_AnnouncerSoundClass{ "multiplayer_dialog" };

    // The gain the game gives the announcer: the value that needs no call.
    inline constexpr float k_AnnouncerDefaultGain{ 1.0f };

    // The announcer changes at once: no fade.
    inline constexpr float k_AnnouncerFadeSeconds{ 0.0f };

    // How often the gain is asked again while it is not the default. The engine puts its own gain back at the reset of the audio of the match
    // (a function with no direct caller), so a request made once is lost.
    inline constexpr std::chrono::milliseconds k_AnnouncerRefreshPeriod{ 1000 };

    // The table of the names of the sound classes of the engine: k_SoundClassCount pointers to C strings at this rva of the game module.
    inline constexpr std::uint32_t k_SoundClassNamesRva{ 0x9D7B20 };
    inline constexpr std::uint32_t k_SoundClassCount{ 0x47 };

    // The state of the sound classes of the thread: k_ThreadContextSoundClassStatesOffset of the thread context holds a pointer to an array with
    // one k_SoundClassStateStride entry per class, in the order of the names table. The first float of an entry is the gain in decibels.
    inline constexpr std::uint32_t k_ThreadContextSoundClassStatesOffset{ 0x528 };
    inline constexpr std::uint32_t k_SoundClassStateStride{ 0x38 };
}