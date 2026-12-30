#include "pch.h"
#include "LibretroCore.h"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <fstream>

#include "AudioOutput.h"
#include "InputManager.h"
#include "UiStrings.h"
#include "VideoRenderer.h"

LibretroCore* LibretroCore::s_activeInstance = nullptr;

namespace
{
    template <typename FuncType>
    bool LoadSymbol(HMODULE module, const char* symbolName, FuncType& target)
    {
        FARPROC address = GetProcAddress(module, symbolName);
        if (address == nullptr) return false;
        target = reinterpret_cast<FuncType>(address);
        return true;
    }

    const WCHAR* GetDefaultButtonName(libretro::JoypadButton button)
    {
        switch (button)
        {
        case libretro::JoypadButton::Up: return L"Up";
        case libretro::JoypadButton::Down: return L"Down";
        case libretro::JoypadButton::Left: return L"Left";
        case libretro::JoypadButton::Right: return L"Right";
        case libretro::JoypadButton::A: return L"A";
        case libretro::JoypadButton::B: return L"B";
        case libretro::JoypadButton::X: return L"X";
        case libretro::JoypadButton::Y: return L"Y";
        case libretro::JoypadButton::L: return L"L";
        case libretro::JoypadButton::R: return L"R";
        case libretro::JoypadButton::L2: return L"L2";
        case libretro::JoypadButton::R2: return L"R2";
        case libretro::JoypadButton::L3: return L"L3";
        case libretro::JoypadButton::R3: return L"R3";
        case libretro::JoypadButton::Start: return L"Start";
        case libretro::JoypadButton::Select: return L"Select";
        default: return L"Unknown";
        }
    }

    const std::array<libretro::JoypadButton, InputManager::kButtonCount> kOrderedButtons = {
        libretro::JoypadButton::Up,
        libretro::JoypadButton::Down,
        libretro::JoypadButton::Left,
        libretro::JoypadButton::Right,
        libretro::JoypadButton::A,
        libretro::JoypadButton::B,
        libretro::JoypadButton::X,
        libretro::JoypadButton::Y,
        libretro::JoypadButton::L,
        libretro::JoypadButton::R,
        libretro::JoypadButton::L2,
        libretro::JoypadButton::R2,
        libretro::JoypadButton::L3,
        libretro::JoypadButton::R3,
        libretro::JoypadButton::Start,
        libretro::JoypadButton::Select,
    };

    std::wstring ExtractDirectoryPath(const std::wstring& filePath)
    {
        size_t pos = filePath.find_last_of(L"\\/");
        if (pos == std::wstring::npos) return L".";
        return filePath.substr(0, pos);
    }

    std::wstring ExtractFileStem(const std::wstring& filePath)
    {
        size_t slashPos = filePath.find_last_of(L"\\/");
        size_t start = 0;
        if (slashPos != std::wstring::npos)
        {
            start = slashPos + 1;
        }
        size_t dotPos = filePath.find_last_of(L'.');
        if (dotPos == std::wstring::npos || dotPos <= start)
        {
            return filePath.substr(start);
        }
        return filePath.substr(start, dotPos - start);
    }
}

LibretroCore::LibretroCore() = default;

LibretroCore::~LibretroCore()
{
    UnloadCore();
}

void LibretroCore::AttachSubsystems(VideoRenderer* videoRenderer, AudioOutput* audioOutput, InputManager* inputManager)
{
    m_videoRenderer = videoRenderer;
    m_audioOutput = audioOutput;
    m_inputManager = inputManager;
}

bool LibretroCore::LoadCore(const std::wstring& dllPath, std::wstring& errorMessage)
{
    UnloadCore();

    HMODULE module = LoadLibraryW(dllPath.c_str());
    if (module == nullptr)
    {
        errorMessage = GetUiStrings().coreErrLoadLibrary;
        return false;
    }

    m_module = module;
    m_dllPath = dllPath;
    m_dllPathUtf8 = WideToUtf8(dllPath);
    PrepareDirectories(dllPath);

    if (!ResolveFunctions(errorMessage))
    {
        UnloadCore();
        return false;
    }

    unsigned int apiVersion = m_functions.apiVersion();
    if (apiVersion != libretro::kApiVersion)
    {
        errorMessage = GetUiStrings().coreErrApiVersion;
        UnloadCore();
        return false;
    }

    s_activeInstance = this;
    m_pixelFormat = libretro::PixelFormat::RGB01555;
    m_variables.clear();
    m_inputButtons.clear();

    m_functions.setEnvironment(&LibretroCore::EnvironmentCallback);
    m_functions.setVideoRefresh(&LibretroCore::VideoRefreshCallback);
    m_functions.setAudioSample(&LibretroCore::AudioSampleCallback);
    m_functions.setAudioSampleBatch(&LibretroCore::AudioSampleBatchCallback);
    m_functions.setInputPoll(&LibretroCore::InputPollCallback);
    m_functions.setInputState(&LibretroCore::InputStateCallback);

    libretro::SystemInfo sysInfo{};
    m_functions.getSystemInfo(&sysInfo);

    m_metadata.libraryName = Utf8ToWide(sysInfo.libraryName);
    m_metadata.libraryVersion = Utf8ToWide(sysInfo.libraryVersion);
    m_metadata.validExtensions = Utf8ToWide(sysInfo.validExtensions);
    m_metadata.needFullpath = sysInfo.needFullpath;

    m_functions.init();
    m_isCoreInitialized = true;

    return true;
}

void LibretroCore::UnloadCore()
{
    UnloadGame();

    if (m_isCoreInitialized && m_functions.deinit != nullptr)
    {
        m_functions.deinit();
    }
    m_isCoreInitialized = false;

    if (m_module != nullptr)
    {
        FreeLibrary(m_module);
        m_module = nullptr;
    }

    if (s_activeInstance == this)
    {
        s_activeInstance = nullptr;
    }

    m_functions = libretro::CoreFunctions{};
    m_metadata = CoreMetadata{};
    m_avInfo = libretro::SystemAvInfo{};
    m_pixelFormat = libretro::PixelFormat::RGB01555;
    m_variables.clear();
    m_inputButtons.clear();
    m_dllPath.clear();
    m_dllPathUtf8.clear();
}

bool LibretroCore::LoadGame(const std::wstring& romPath, std::wstring& errorMessage)
{
    if (!IsCoreLoaded())
    {
        errorMessage = GetUiStrings().coreErrNoCoreLoaded;
        return false;
    }

    UnloadGame();

    std::string romPathUtf8 = WideToUtf8(romPath);
    libretro::GameInfo gameInfo{};
    gameInfo.path = romPathUtf8.c_str();
    gameInfo.data = nullptr;
    gameInfo.size = 0;
    gameInfo.meta = nullptr;

    m_romBuffer.clear();
    if (!m_metadata.needFullpath)
    {
        std::ifstream file(romPath, std::ios::binary | std::ios::ate);
        if (!file.is_open())
        {
            errorMessage = GetUiStrings().coreErrRomOpenFailed;
            return false;
        }

        std::streamsize fileSize = file.tellg();
        if (fileSize <= 0)
        {
            errorMessage = GetUiStrings().coreErrRomInvalidSize;
            return false;
        }

        m_romBuffer.resize(static_cast<size_t>(fileSize));
        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(m_romBuffer.data()), fileSize))
        {
            m_romBuffer.clear();
            errorMessage = GetUiStrings().coreErrRomReadFailed;
            return false;
        }

        gameInfo.data = m_romBuffer.data();
        gameInfo.size = m_romBuffer.size();
    }

    bool loaded = m_functions.loadGame(&gameInfo);
    m_romBuffer.clear();
    m_romBuffer.shrink_to_fit();

    if (!loaded)
    {
        errorMessage = GetUiStrings().coreErrCoreLoadGameFailed;
        return false;
    }

    m_isGameLoaded = true;
    m_romPath = romPath;

    m_avInfo = libretro::SystemAvInfo{};
    m_functions.getSystemAvInfo(&m_avInfo);

    if (m_functions.setControllerPortDevice != nullptr)
    {
        for (unsigned int port = 0; port < InputManager::kMaxPorts; ++port)
        {
            m_functions.setControllerPortDevice(port, static_cast<unsigned int>(libretro::DeviceType::Joypad));
        }
    }

    if (m_videoRenderer != nullptr)
    {
        m_videoRenderer->SetGeometry(m_avInfo.geometry);
    }

    if (m_audioOutput != nullptr)
    {
        double sampleRate = m_avInfo.timing.sampleRate;
        if (sampleRate <= 0.0)
        {
            sampleRate = 44100.0;
        }
        m_audioOutput->Start(sampleRate);
    }

    LoadSaveRam();
    return true;
}

void LibretroCore::UnloadGame()
{
    if (!m_isGameLoaded) return;

    SaveState();
    SaveSaveRam();

    if (m_audioOutput != nullptr)
    {
        m_audioOutput->Stop();
    }

    if (m_functions.unloadGame != nullptr)
    {
        m_functions.unloadGame();
    }

    if (m_videoRenderer != nullptr)
    {
        m_videoRenderer->ClearFrame();
    }

    m_isGameLoaded = false;
    m_romPath.clear();
}

void LibretroCore::RunFrame()
{
    if (!m_isGameLoaded || m_functions.run == nullptr) return;
    m_functions.run();
    if (m_audioOutput != nullptr)
    {
        m_audioOutput->Flush();
    }
}

void LibretroCore::Reset()
{
    if (!m_isGameLoaded || m_functions.reset == nullptr) return;
    m_functions.reset();
}

bool LibretroCore::SaveState()
{
    if (!m_isGameLoaded) return false;
    if (m_functions.serializeSize == nullptr || m_functions.serialize == nullptr) return false;

    size_t stateSize = m_functions.serializeSize();
    if (stateSize == 0) return false;

    std::vector<uint8_t> buffer(stateSize);
    if (!m_functions.serialize(buffer.data(), buffer.size())) return false;

    std::wstring statePath = BuildAutoStatePath();
    if (statePath.empty()) return false;

    std::ofstream file(statePath, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return false;

    file.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    return file.good();
}

bool LibretroCore::LoadState()
{
    if (!m_isGameLoaded) return false;
    if (m_functions.unserialize == nullptr) return false;

    std::wstring statePath = BuildAutoStatePath();
    if (statePath.empty()) return false;

    std::ifstream file(statePath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return false;

    std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) return false;

    std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) return false;

    return m_functions.unserialize(buffer.data(), buffer.size());
}

bool LibretroCore::IsCoreLoaded() const
{
    return m_module != nullptr && m_isCoreInitialized;
}

bool LibretroCore::IsGameLoaded() const
{
    return m_isGameLoaded;
}

const CoreMetadata& LibretroCore::GetMetadata() const
{
    return m_metadata;
}

const libretro::SystemAvInfo& LibretroCore::GetAvInfo() const
{
    return m_avInfo;
}

const std::wstring& LibretroCore::GetLoadedCorePath() const
{
    return m_dllPath;
}

const std::wstring& LibretroCore::GetLoadedRomPath() const
{
    return m_romPath;
}

std::vector<CoreButtonInfo> LibretroCore::GetAvailableButtons() const
{
    if (!m_inputButtons.empty())
    {
        std::vector<CoreButtonInfo> ordered;
        ordered.reserve(m_inputButtons.size());
        for (libretro::JoypadButton button : kOrderedButtons)
        {
            for (const CoreButtonInfo& info : m_inputButtons)
            {
                if (info.button == button)
                {
                    ordered.push_back(info);
                    break;
                }
            }
        }
        if (!ordered.empty()) return ordered;
    }

    std::vector<CoreButtonInfo> defaults;
    defaults.reserve(kOrderedButtons.size());
    for (libretro::JoypadButton button : kOrderedButtons)
    {
        CoreButtonInfo info;
        info.button = button;
        info.description = GetDefaultButtonName(button);
        defaults.push_back(info);
    }
    return defaults;
}

double LibretroCore::GetTargetFps() const
{
    if (m_avInfo.timing.fps > 1.0 && m_avInfo.timing.fps < 240.0)
    {
        return m_avInfo.timing.fps;
    }
    return 60.0;
}

bool LibretroCore::ResolveFunctions(std::wstring& errorMessage)
{
    bool ok = true;
    ok = ok && LoadSymbol(m_module, "retro_set_environment", m_functions.setEnvironment);
    ok = ok && LoadSymbol(m_module, "retro_set_video_refresh", m_functions.setVideoRefresh);
    ok = ok && LoadSymbol(m_module, "retro_set_audio_sample", m_functions.setAudioSample);
    ok = ok && LoadSymbol(m_module, "retro_set_audio_sample_batch", m_functions.setAudioSampleBatch);
    ok = ok && LoadSymbol(m_module, "retro_set_input_poll", m_functions.setInputPoll);
    ok = ok && LoadSymbol(m_module, "retro_set_input_state", m_functions.setInputState);
    ok = ok && LoadSymbol(m_module, "retro_init", m_functions.init);
    ok = ok && LoadSymbol(m_module, "retro_deinit", m_functions.deinit);
    ok = ok && LoadSymbol(m_module, "retro_api_version", m_functions.apiVersion);
    ok = ok && LoadSymbol(m_module, "retro_get_system_info", m_functions.getSystemInfo);
    ok = ok && LoadSymbol(m_module, "retro_get_system_av_info", m_functions.getSystemAvInfo);
    ok = ok && LoadSymbol(m_module, "retro_set_controller_port_device", m_functions.setControllerPortDevice);
    ok = ok && LoadSymbol(m_module, "retro_reset", m_functions.reset);
    ok = ok && LoadSymbol(m_module, "retro_run", m_functions.run);
    ok = ok && LoadSymbol(m_module, "retro_load_game", m_functions.loadGame);
    ok = ok && LoadSymbol(m_module, "retro_unload_game", m_functions.unloadGame);

    LoadSymbol(m_module, "retro_get_memory_data", m_functions.getMemoryData);
    LoadSymbol(m_module, "retro_get_memory_size", m_functions.getMemorySize);
    LoadSymbol(m_module, "retro_serialize_size", m_functions.serializeSize);
    LoadSymbol(m_module, "retro_serialize", m_functions.serialize);
    LoadSymbol(m_module, "retro_unserialize", m_functions.unserialize);

    if (!ok)
    {
        errorMessage = GetUiStrings().coreErrMissingSymbols;
        return false;
    }
    return true;
}

void LibretroCore::PrepareDirectories(const std::wstring& dllPath)
{
    std::wstring baseDir = ExtractDirectoryPath(dllPath);
    std::wstring systemDir = baseDir + L"\\system";
    std::wstring saveDir = baseDir + L"\\saves";

    CreateDirectoryW(systemDir.c_str(), nullptr);
    CreateDirectoryW(saveDir.c_str(), nullptr);

    m_systemDirUtf8 = WideToUtf8(systemDir);
    m_saveDirUtf8 = WideToUtf8(saveDir);
}

std::wstring LibretroCore::BuildSaveRamPath() const
{
    if (m_romPath.empty()) return L"";
    std::wstring saveDir = Utf8ToWide(m_saveDirUtf8.c_str());
    std::wstring stem = ExtractFileStem(m_romPath);
    return saveDir + L"\\" + stem + L".srm";
}

std::wstring LibretroCore::BuildAutoStatePath() const
{
    if (m_romPath.empty()) return L"";
    std::wstring saveDir = Utf8ToWide(m_saveDirUtf8.c_str());
    std::wstring stem = ExtractFileStem(m_romPath);
    return saveDir + L"\\" + stem + L".auto.state";
}

void LibretroCore::LoadSaveRam()
{
    if (m_functions.getMemoryData == nullptr || m_functions.getMemorySize == nullptr) return;

    size_t size = m_functions.getMemorySize(libretro::kMemorySaveRam);
    void* data = m_functions.getMemoryData(libretro::kMemorySaveRam);
    if (data == nullptr || size == 0) return;

    std::wstring savePath = BuildSaveRamPath();
    if (savePath.empty()) return;

    std::ifstream file(savePath, std::ios::binary);
    if (!file.is_open()) return;

    file.read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(size));
}

void LibretroCore::SaveSaveRam()
{
    if (m_functions.getMemoryData == nullptr || m_functions.getMemorySize == nullptr) return;

    size_t size = m_functions.getMemorySize(libretro::kMemorySaveRam);
    void* data = m_functions.getMemoryData(libretro::kMemorySaveRam);
    if (data == nullptr || size == 0) return;

    std::wstring savePath = BuildSaveRamPath();
    if (savePath.empty()) return;

    std::ofstream file(savePath, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return;

    file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
}

bool LibretroCore::HandleEnvironment(unsigned int cmd, void* data)
{
    unsigned int baseCmd = cmd & ~(libretro::kEnvironmentExperimental | libretro::kEnvironmentPrivate);
    libretro::EnvironmentCommand envCmd = static_cast<libretro::EnvironmentCommand>(baseCmd);

    switch (envCmd)
    {
    case libretro::EnvironmentCommand::GetCanDupe:
        if (data == nullptr) return false;
        *static_cast<bool*>(data) = true;
        return true;

    case libretro::EnvironmentCommand::SetPixelFormat:
        if (data == nullptr) return false;
        {
            libretro::PixelFormat fmt = *static_cast<const libretro::PixelFormat*>(data);
            if (fmt == libretro::PixelFormat::RGB01555 ||
                fmt == libretro::PixelFormat::XRGB8888 ||
                fmt == libretro::PixelFormat::RGB565)
            {
                m_pixelFormat = fmt;
                return true;
            }
            return false;
        }

    case libretro::EnvironmentCommand::GetSystemDirectory:
    case libretro::EnvironmentCommand::GetCoreAssetsDirectory:
        if (data == nullptr) return false;
        *static_cast<const char**>(data) = m_systemDirUtf8.c_str();
        return true;

    case libretro::EnvironmentCommand::GetSaveDirectory:
        if (data == nullptr) return false;
        *static_cast<const char**>(data) = m_saveDirUtf8.c_str();
        return true;

    case libretro::EnvironmentCommand::GetLibretroPath:
        if (data == nullptr) return false;
        *static_cast<const char**>(data) = m_dllPathUtf8.c_str();
        return true;

    case libretro::EnvironmentCommand::GetLogInterface:
        if (data == nullptr) return false;
        static_cast<libretro::LogCallback*>(data)->log = &LibretroCore::LogCallback;
        return true;

    case libretro::EnvironmentCommand::SetVariables:
        if (data == nullptr) return false;
        {
            const libretro::Variable* vars = static_cast<const libretro::Variable*>(data);
            while (vars->key != nullptr && vars->value != nullptr)
            {
                std::string valueStr(vars->value);
                size_t semiPos = valueStr.find(';');
                if (semiPos != std::string::npos)
                {
                    size_t optStart = semiPos + 1;
                    while (optStart < valueStr.size() && valueStr[optStart] == ' ')
                    {
                        ++optStart;
                    }
                    size_t pipePos = valueStr.find('|', optStart);
                    std::string defaultValue;
                    if (pipePos != std::string::npos)
                    {
                        defaultValue = valueStr.substr(optStart, pipePos - optStart);
                    }
                    else
                    {
                        defaultValue = valueStr.substr(optStart);
                    }
                    m_variables[vars->key] = defaultValue;
                }
                ++vars;
            }
            return true;
        }

    case libretro::EnvironmentCommand::GetVariable:
        if (data == nullptr) return false;
        {
            libretro::Variable* var = static_cast<libretro::Variable*>(data);
            if (var->key == nullptr) return false;
            auto it = m_variables.find(var->key);
            if (it == m_variables.end())
            {
                var->value = nullptr;
                return false;
            }
            var->value = it->second.c_str();
            return true;
        }

    case libretro::EnvironmentCommand::GetVariableUpdate:
        if (data == nullptr) return false;
        *static_cast<bool*>(data) = false;
        return true;

    case libretro::EnvironmentCommand::SetGeometry:
        if (data == nullptr) return false;
        m_avInfo.geometry = *static_cast<const libretro::GameGeometry*>(data);
        if (m_videoRenderer != nullptr)
        {
            m_videoRenderer->SetGeometry(m_avInfo.geometry);
        }
        return true;

    case libretro::EnvironmentCommand::SetSystemAvInfo:
        if (data == nullptr) return false;
        m_avInfo = *static_cast<const libretro::SystemAvInfo*>(data);
        if (m_videoRenderer != nullptr)
        {
            m_videoRenderer->SetGeometry(m_avInfo.geometry);
        }
        if (m_audioOutput != nullptr && m_avInfo.timing.sampleRate > 0.0)
        {
            m_audioOutput->Start(m_avInfo.timing.sampleRate);
        }
        return true;

    case libretro::EnvironmentCommand::GetInputBitmasks:
        return false;

    case libretro::EnvironmentCommand::GetAudioVideoEnable:
        if (data == nullptr) return false;
        *static_cast<int*>(data) = 1 | 2;
        return true;

    case libretro::EnvironmentCommand::SetInputDescriptors:
        if (data == nullptr) return true;
        {
            m_inputButtons.clear();
            std::array<bool, InputManager::kButtonCount> seen{};
            const libretro::InputDescriptor* desc = static_cast<const libretro::InputDescriptor*>(data);
            while (desc->description != nullptr)
            {
                bool isPort0Joypad = (desc->port == 0) &&
                    (desc->device == static_cast<unsigned int>(libretro::DeviceType::Joypad)) &&
                    (desc->index == 0) &&
                    (desc->id < InputManager::kButtonCount);
                if (isPort0Joypad && !seen[desc->id])
                {
                    seen[desc->id] = true;
                    CoreButtonInfo info;
                    info.button = static_cast<libretro::JoypadButton>(desc->id);
                    info.description = Utf8ToWide(desc->description);
                    if (info.description.empty())
                    {
                        info.description = GetDefaultButtonName(info.button);
                    }
                    m_inputButtons.push_back(info);
                }
                ++desc;
            }
        }
        return true;

    case libretro::EnvironmentCommand::SetPerformanceLevel:
    case libretro::EnvironmentCommand::SetControllerInfo:
    case libretro::EnvironmentCommand::SetSupportNoGame:
    case libretro::EnvironmentCommand::SetSupportAchievements:
    case libretro::EnvironmentCommand::SetSerializationQuirks:
    case libretro::EnvironmentCommand::SetMemoryMaps:
        return true;

    default:
        return false;
    }
}

bool LibretroCore::EnvironmentCallback(unsigned int cmd, void* data)
{
    if (s_activeInstance == nullptr) return false;
    return s_activeInstance->HandleEnvironment(cmd, data);
}

void LibretroCore::VideoRefreshCallback(const void* data, unsigned int width, unsigned int height, size_t pitch)
{
    if (s_activeInstance == nullptr || s_activeInstance->m_videoRenderer == nullptr) return;
    if (data == nullptr) return;
    s_activeInstance->m_videoRenderer->UpdateFrame(data, width, height, pitch, s_activeInstance->m_pixelFormat);
}

void LibretroCore::AudioSampleCallback(int16_t left, int16_t right)
{
    if (s_activeInstance == nullptr || s_activeInstance->m_audioOutput == nullptr) return;
    int16_t stereoFrame[2] = { left, right };
    s_activeInstance->m_audioOutput->PushSamples(stereoFrame, 1);
}

size_t LibretroCore::AudioSampleBatchCallback(const int16_t* data, size_t frames)
{
    if (s_activeInstance == nullptr || s_activeInstance->m_audioOutput == nullptr) return frames;
    if (data == nullptr || frames == 0) return 0;
    s_activeInstance->m_audioOutput->PushSamples(data, frames);
    return frames;
}

void LibretroCore::InputPollCallback()
{
    if (s_activeInstance == nullptr || s_activeInstance->m_inputManager == nullptr) return;
    s_activeInstance->m_inputManager->Poll();
}

int16_t LibretroCore::InputStateCallback(unsigned int port, unsigned int device, unsigned int index, unsigned int id)
{
    if (s_activeInstance == nullptr || s_activeInstance->m_inputManager == nullptr) return 0;
    return s_activeInstance->m_inputManager->GetInputState(port, device, index, id);
}

void LibretroCore::LogCallback(libretro::LogLevel level, const char* fmt, ...)
{
    if (fmt == nullptr) return;

    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    const char* prefix = "[Libretro] ";
    if (level == libretro::LogLevel::Error)
    {
        prefix = "[Libretro ERROR] ";
    }
    else if (level == libretro::LogLevel::Warn)
    {
        prefix = "[Libretro WARN] ";
    }

    OutputDebugStringA(prefix);
    OutputDebugStringA(buffer);
}

std::string LibretroCore::WideToUtf8(const std::wstring& wide)
{
    if (wide.empty()) return std::string();

    int required = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (required <= 0) return std::string();

    std::string result(static_cast<size_t>(required), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), &result[0], required, nullptr, nullptr);
    return result;
}

std::wstring LibretroCore::Utf8ToWide(const char* utf8)
{
    if (utf8 == nullptr || utf8[0] == '\0') return std::wstring();

    int required = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (required <= 1) return std::wstring();

    std::wstring result(static_cast<size_t>(required - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &result[0], required);
    return result;
}
