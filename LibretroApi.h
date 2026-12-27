#pragma once

#include <cstddef>
#include <cstdint>

namespace libretro
{
    constexpr unsigned int kApiVersion = 1;

    enum class PixelFormat : unsigned int
    {
        RGB01555 = 0,
        XRGB8888 = 1,
        RGB565 = 2,
    };

    enum class DeviceType : unsigned int
    {
        None = 0,
        Joypad = 1,
        Mouse = 2,
        Keyboard = 3,
        Lightgun = 4,
        Analog = 5,
        Pointer = 6,
    };

    enum class JoypadButton : unsigned int
    {
        B = 0,
        Y = 1,
        Select = 2,
        Start = 3,
        Up = 4,
        Down = 5,
        Left = 6,
        Right = 7,
        A = 8,
        X = 9,
        L = 10,
        R = 11,
        L2 = 12,
        R2 = 13,
        L3 = 14,
        R3 = 15,
        Count = 16,
    };

    enum class LogLevel : unsigned int
    {
        Debug = 0,
        Info = 1,
        Warn = 2,
        Error = 3,
    };

    enum class EnvironmentCommand : unsigned int
    {
        SetRotation = 1,
        GetOverscan = 2,
        GetCanDupe = 3,
        SetMessage = 6,
        Shutdown = 7,
        SetPerformanceLevel = 8,
        GetSystemDirectory = 9,
        SetPixelFormat = 10,
        SetInputDescriptors = 11,
        SetKeyboardCallback = 12,
        SetDiskControlInterface = 13,
        SetHwRender = 14,
        GetVariable = 15,
        SetVariables = 16,
        GetVariableUpdate = 17,
        SetSupportNoGame = 18,
        GetLibretroPath = 19,
        SetFrameTimeCallback = 21,
        SetAudioCallback = 22,
        GetRumbleInterface = 23,
        GetInputDeviceCapabilities = 24,
        GetLogInterface = 27,
        GetPerfInterface = 28,
        GetLocationInterface = 29,
        GetCoreAssetsDirectory = 30,
        GetSaveDirectory = 31,
        SetSystemAvInfo = 32,
        SetProcAddressCallback = 33,
        SetSubsystemInfo = 34,
        SetControllerInfo = 35,
        SetMemoryMaps = 36,
        SetGeometry = 37,
        GetUsername = 38,
        GetLanguage = 39,
        SetSupportAchievements = 42,
        SetSerializationQuirks = 44,
        GetAudioVideoEnable = 47,
        GetInputBitmasks = 51,
        GetCoreOptionsVersion = 52,
    };

    constexpr unsigned int kEnvironmentExperimental = 0x10000;
    constexpr unsigned int kEnvironmentPrivate = 0x20000;
    constexpr unsigned int kMemorySaveRam = 0;

    struct SystemInfo
    {
        const char* libraryName;
        const char* libraryVersion;
        const char* validExtensions;
        bool needFullpath;
        bool blockExtract;
    };

    struct GameGeometry
    {
        unsigned int baseWidth;
        unsigned int baseHeight;
        unsigned int maxWidth;
        unsigned int maxHeight;
        float aspectRatio;
    };

    struct SystemTiming
    {
        double fps;
        double sampleRate;
    };

    struct SystemAvInfo
    {
        GameGeometry geometry;
        SystemTiming timing;
    };

    struct GameInfo
    {
        const char* path;
        const void* data;
        size_t size;
        const char* meta;
    };

    struct InputDescriptor
    {
        unsigned int port;
        unsigned int device;
        unsigned int index;
        unsigned int id;
        const char* description;
    };

    struct Variable
    {
        const char* key;
        const char* value;
    };

    using LogPrintfFn = void (*)(LogLevel level, const char* fmt, ...);

    struct LogCallback
    {
        LogPrintfFn log;
    };

    using EnvironmentFn = bool (*)(unsigned int cmd, void* data);
    using VideoRefreshFn = void (*)(const void* data, unsigned int width, unsigned int height, size_t pitch);
    using AudioSampleFn = void (*)(int16_t left, int16_t right);
    using AudioSampleBatchFn = size_t (*)(const int16_t* data, size_t frames);
    using InputPollFn = void (*)();
    using InputStateFn = int16_t (*)(unsigned int port, unsigned int device, unsigned int index, unsigned int id);

    using RetroSetEnvironmentFn = void (*)(EnvironmentFn);
    using RetroSetVideoRefreshFn = void (*)(VideoRefreshFn);
    using RetroSetAudioSampleFn = void (*)(AudioSampleFn);
    using RetroSetAudioSampleBatchFn = void (*)(AudioSampleBatchFn);
    using RetroSetInputPollFn = void (*)(InputPollFn);
    using RetroSetInputStateFn = void (*)(InputStateFn);
    using RetroInitFn = void (*)();
    using RetroDeinitFn = void (*)();
    using RetroApiVersionFn = unsigned int (*)();
    using RetroGetSystemInfoFn = void (*)(SystemInfo* info);
    using RetroGetSystemAvInfoFn = void (*)(SystemAvInfo* info);
    using RetroSetControllerPortDeviceFn = void (*)(unsigned int port, unsigned int device);
    using RetroResetFn = void (*)();
    using RetroRunFn = void (*)();
    using RetroLoadGameFn = bool (*)(const GameInfo* game);
    using RetroUnloadGameFn = void (*)();
    using RetroGetMemoryDataFn = void* (*)(unsigned int id);
    using RetroGetMemorySizeFn = size_t (*)(unsigned int id);
    using RetroSerializeSizeFn = size_t (*)();
    using RetroSerializeFn = bool (*)(void* data, size_t size);
    using RetroUnserializeFn = bool (*)(const void* data, size_t size);

    struct CoreFunctions
    {
        RetroSetEnvironmentFn setEnvironment = nullptr;
        RetroSetVideoRefreshFn setVideoRefresh = nullptr;
        RetroSetAudioSampleFn setAudioSample = nullptr;
        RetroSetAudioSampleBatchFn setAudioSampleBatch = nullptr;
        RetroSetInputPollFn setInputPoll = nullptr;
        RetroSetInputStateFn setInputState = nullptr;
        RetroInitFn init = nullptr;
        RetroDeinitFn deinit = nullptr;
        RetroApiVersionFn apiVersion = nullptr;
        RetroGetSystemInfoFn getSystemInfo = nullptr;
        RetroGetSystemAvInfoFn getSystemAvInfo = nullptr;
        RetroSetControllerPortDeviceFn setControllerPortDevice = nullptr;
        RetroResetFn reset = nullptr;
        RetroRunFn run = nullptr;
        RetroLoadGameFn loadGame = nullptr;
        RetroUnloadGameFn unloadGame = nullptr;
        RetroGetMemoryDataFn getMemoryData = nullptr;
        RetroGetMemorySizeFn getMemorySize = nullptr;
        RetroSerializeSizeFn serializeSize = nullptr;
        RetroSerializeFn serialize = nullptr;
        RetroUnserializeFn unserialize = nullptr;
    };
}
