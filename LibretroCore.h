#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <windows.h>

#include "LibretroApi.h"

class VideoRenderer;
class AudioOutput;
class InputManager;

struct CoreMetadata
{
    std::wstring libraryName;
    std::wstring libraryVersion;
    std::wstring validExtensions;
    bool needFullpath = false;
};

struct CoreButtonInfo
{
    libretro::JoypadButton button = libretro::JoypadButton::B;
    std::wstring description;
};

class LibretroCore
{
public:
    LibretroCore();
    ~LibretroCore();

    LibretroCore(const LibretroCore&) = delete;
    LibretroCore& operator=(const LibretroCore&) = delete;

    void AttachSubsystems(VideoRenderer* videoRenderer, AudioOutput* audioOutput, InputManager* inputManager);

    bool LoadCore(const std::wstring& dllPath, std::wstring& errorMessage);
    void UnloadCore();

    bool LoadGame(const std::wstring& romPath, std::wstring& errorMessage);
    void UnloadGame();

    void RunFrame();
    void Reset();
    bool SaveState();
    bool LoadState();

    bool IsCoreLoaded() const;
    bool IsGameLoaded() const;
    const CoreMetadata& GetMetadata() const;
    const libretro::SystemAvInfo& GetAvInfo() const;
    const std::wstring& GetLoadedCorePath() const;
    const std::wstring& GetLoadedRomPath() const;
    std::vector<CoreButtonInfo> GetAvailableButtons() const;
    double GetTargetFps() const;

private:
    static bool EnvironmentCallback(unsigned int cmd, void* data);
    static void VideoRefreshCallback(const void* data, unsigned int width, unsigned int height, size_t pitch);
    static void AudioSampleCallback(int16_t left, int16_t right);
    static size_t AudioSampleBatchCallback(const int16_t* data, size_t frames);
    static void InputPollCallback();
    static int16_t InputStateCallback(unsigned int port, unsigned int device, unsigned int index, unsigned int id);
    static void LogCallback(libretro::LogLevel level, const char* fmt, ...);

    bool HandleEnvironment(unsigned int cmd, void* data);
    bool ResolveFunctions(std::wstring& errorMessage);
    void PrepareDirectories(const std::wstring& dllPath);
    void LoadSaveRam();
    void SaveSaveRam();
    std::wstring BuildSaveRamPath() const;
    std::wstring BuildAutoStatePath() const;

    static std::string WideToUtf8(const std::wstring& wide);
    static std::wstring Utf8ToWide(const char* utf8);

    static LibretroCore* s_activeInstance;

    HMODULE m_module = nullptr;
    libretro::CoreFunctions m_functions;
    CoreMetadata m_metadata;
    libretro::SystemAvInfo m_avInfo{};
    libretro::PixelFormat m_pixelFormat = libretro::PixelFormat::RGB01555;

    bool m_isCoreInitialized = false;
    bool m_isGameLoaded = false;

    std::wstring m_dllPath;
    std::wstring m_romPath;
    std::string m_dllPathUtf8;
    std::string m_systemDirUtf8;
    std::string m_saveDirUtf8;

    std::unordered_map<std::string, std::string> m_variables;
    std::vector<CoreButtonInfo> m_inputButtons;
    std::vector<uint8_t> m_romBuffer;

    VideoRenderer* m_videoRenderer = nullptr;
    AudioOutput* m_audioOutput = nullptr;
    InputManager* m_inputManager = nullptr;
};
