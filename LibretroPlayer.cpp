// LibretroPlayer.cpp : アプリケーションのエントリ ポイントを定義します。
//

#include "pch.h"
#include "framework.h"
#include "LibretroPlayer.h"

#include <commdlg.h>
#include <cwctype>
#include <dwmapi.h>
#include <mmsystem.h>
#include <objbase.h>
#include <shellapi.h>
#include <string>
#include <vector>

#include "AudioOutput.h"
#include "InputManager.h"
#include "LibretroCore.h"
#include "UiStrings.h"
#include "VideoRenderer.h"

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")

namespace
{
    constexpr int kMaxLoadString = 100;
    constexpr int kDefaultClientWidth = 640;
    constexpr int kDefaultClientHeight = 480;
    constexpr const WCHAR* kSettingsSectionRecent = L"Recent";
    constexpr const WCHAR* kSettingsKeyCorePath = L"CorePath";
    constexpr const WCHAR* kSettingsKeyRomPath = L"RomPath";
    constexpr const WCHAR* kSettingsSectionRecentCores = L"RecentCores";
    constexpr const WCHAR* kSettingsSectionRecentRoms = L"RecentRoms";
    constexpr const WCHAR* kSettingsSectionGamepadPrefix = L"GamepadMapping.";
    constexpr const WCHAR* kLibretroDllDownloadUrl = L"https://buildbot.libretro.com/nightly/windows/x86_64/latest/";
    constexpr size_t kMaxRecentItems = 10;
    constexpr double kSleepThresholdMs = 3.0;
    constexpr LONGLONG kMaxCatchUpFrames = 1;

    struct SessionSettings
    {
        std::wstring corePath;
        std::wstring romPath;
    };

    struct RecentRomEntry
    {
        std::wstring romPath;
        std::wstring corePath;
    };

    struct GamepadRemapState
    {
        bool active = false;
        bool wasPausedBeforeRemap = false;
        std::vector<CoreButtonInfo> targetButtons;
        size_t currentIndex = 0;
        InputManager::GamepadMapping pendingMapping{};
        InputManager::RawGamepadState prevRawState{};
    };

    struct AppContext
    {
        HINSTANCE instance = nullptr;
        HWND mainWindow = nullptr;
        WCHAR appTitle[kMaxLoadString]{};
        WCHAR windowClass[kMaxLoadString]{};

        LibretroCore core;
        VideoRenderer video;
        AudioOutput audio;
        InputManager input;

        bool isPaused = false;
        bool inMenuLoop = false;
        bool vsyncEnabled = false;
        GamepadRemapState remap;

        std::vector<std::wstring> recentCores;
        std::vector<RecentRomEntry> recentRoms;
        HMENU recentCoresMenu = nullptr;
        HMENU recentRomsMenu = nullptr;

        LARGE_INTEGER perfFrequency{};
        LARGE_INTEGER nextFrameTick{};
    };

    AppContext g_app;

    std::wstring ExtractFileName(const std::wstring& path)
    {
        size_t pos = path.find_last_of(L"\\/");
        if (pos == std::wstring::npos) return path;
        return path.substr(pos + 1);
    }

    std::wstring ExtractFileStem(const std::wstring& path)
    {
        std::wstring fileName = ExtractFileName(path);
        size_t dotPos = fileName.find_last_of(L'.');
        if (dotPos == std::wstring::npos || dotPos == 0) return fileName;
        return fileName.substr(0, dotPos);
    }

    std::wstring GetSettingsFilePath()
    {
        WCHAR modulePath[MAX_PATH * 4]{};
        DWORD length = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0])));
        if (length == 0) return L"LibretroPlayer.ini";

        std::wstring fullPath(modulePath, length);
        size_t pos = fullPath.find_last_of(L"\\/");
        if (pos == std::wstring::npos) return L"LibretroPlayer.ini";
        return fullPath.substr(0, pos + 1) + L"LibretroPlayer.ini";
    }

    bool FileExists(const std::wstring& path)
    {
        if (path.empty()) return false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) return false;
        if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
        return true;
    }

    SessionSettings LoadSessionSettings()
    {
        SessionSettings settings;
        std::wstring iniPath = GetSettingsFilePath();
        WCHAR buffer[MAX_PATH * 4]{};
        constexpr DWORD bufferChars = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));

        DWORD coreLen = GetPrivateProfileStringW(kSettingsSectionRecent, kSettingsKeyCorePath, L"", buffer, bufferChars, iniPath.c_str());
        if (coreLen > 0)
        {
            settings.corePath.assign(buffer, coreLen);
        }

        DWORD romLen = GetPrivateProfileStringW(kSettingsSectionRecent, kSettingsKeyRomPath, L"", buffer, bufferChars, iniPath.c_str());
        if (romLen > 0)
        {
            settings.romPath.assign(buffer, romLen);
        }

        return settings;
    }

    void SaveSessionSettings(const SessionSettings& settings)
    {
        std::wstring iniPath = GetSettingsFilePath();
        WritePrivateProfileStringW(kSettingsSectionRecent, kSettingsKeyCorePath, settings.corePath.c_str(), iniPath.c_str());
        WritePrivateProfileStringW(kSettingsSectionRecent, kSettingsKeyRomPath, settings.romPath.c_str(), iniPath.c_str());
    }

    bool PathsEqual(const std::wstring& lhs, const std::wstring& rhs)
    {
        return _wcsicmp(lhs.c_str(), rhs.c_str()) == 0;
    }

    std::vector<std::wstring> LoadRecentCores()
    {
        std::vector<std::wstring> items;
        std::wstring iniPath = GetSettingsFilePath();
        WCHAR buffer[MAX_PATH * 4]{};
        constexpr DWORD bufferChars = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));

        for (size_t i = 0; i < kMaxRecentItems; ++i)
        {
            std::wstring key = L"Core" + std::to_wstring(i);
            DWORD len = GetPrivateProfileStringW(kSettingsSectionRecentCores, key.c_str(), L"", buffer, bufferChars, iniPath.c_str());
            if (len == 0) continue;
            items.emplace_back(buffer, len);
        }

        return items;
    }

    void SaveRecentCores(const std::vector<std::wstring>& items)
    {
        std::wstring iniPath = GetSettingsFilePath();
        WritePrivateProfileStringW(kSettingsSectionRecentCores, nullptr, nullptr, iniPath.c_str());

        size_t count = items.size();
        if (count > kMaxRecentItems)
        {
            count = kMaxRecentItems;
        }
        for (size_t i = 0; i < count; ++i)
        {
            std::wstring key = L"Core" + std::to_wstring(i);
            WritePrivateProfileStringW(kSettingsSectionRecentCores, key.c_str(), items[i].c_str(), iniPath.c_str());
        }
    }

    std::vector<RecentRomEntry> LoadRecentRoms()
    {
        std::vector<RecentRomEntry> items;
        std::wstring iniPath = GetSettingsFilePath();
        WCHAR buffer[MAX_PATH * 4]{};
        constexpr DWORD bufferChars = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));

        for (size_t i = 0; i < kMaxRecentItems; ++i)
        {
            std::wstring romKey = L"Rom" + std::to_wstring(i);
            DWORD romLen = GetPrivateProfileStringW(kSettingsSectionRecentRoms, romKey.c_str(), L"", buffer, bufferChars, iniPath.c_str());
            if (romLen == 0) continue;

            std::wstring romPath(buffer, romLen);
            std::wstring coreKey = L"Core" + std::to_wstring(i);
            DWORD coreLen = GetPrivateProfileStringW(kSettingsSectionRecentRoms, coreKey.c_str(), L"", buffer, bufferChars, iniPath.c_str());
            std::wstring corePath;
            if (coreLen > 0)
            {
                corePath.assign(buffer, coreLen);
            }

            RecentRomEntry entry;
            entry.romPath = romPath;
            entry.corePath = corePath;
            items.push_back(entry);
        }

        return items;
    }

    void SaveRecentRoms(const std::vector<RecentRomEntry>& items)
    {
        std::wstring iniPath = GetSettingsFilePath();
        WritePrivateProfileStringW(kSettingsSectionRecentRoms, nullptr, nullptr, iniPath.c_str());

        size_t count = items.size();
        if (count > kMaxRecentItems)
        {
            count = kMaxRecentItems;
        }
        for (size_t i = 0; i < count; ++i)
        {
            std::wstring romKey = L"Rom" + std::to_wstring(i);
            std::wstring coreKey = L"Core" + std::to_wstring(i);
            WritePrivateProfileStringW(kSettingsSectionRecentRoms, romKey.c_str(), items[i].romPath.c_str(), iniPath.c_str());
            WritePrivateProfileStringW(kSettingsSectionRecentRoms, coreKey.c_str(), items[i].corePath.c_str(), iniPath.c_str());
        }
    }

    void AddRecentCore(const std::wstring& corePath)
    {
        if (corePath.empty()) return;

        for (auto it = g_app.recentCores.begin(); it != g_app.recentCores.end(); )
        {
            if (PathsEqual(*it, corePath))
            {
                it = g_app.recentCores.erase(it);
            }
            else
            {
                ++it;
            }
        }

        g_app.recentCores.insert(g_app.recentCores.begin(), corePath);
        if (g_app.recentCores.size() > kMaxRecentItems)
        {
            g_app.recentCores.resize(kMaxRecentItems);
        }
        SaveRecentCores(g_app.recentCores);
    }

    void AddRecentRom(const std::wstring& romPath, const std::wstring& corePath)
    {
        if (romPath.empty()) return;

        for (auto it = g_app.recentRoms.begin(); it != g_app.recentRoms.end(); )
        {
            if (PathsEqual(it->romPath, romPath))
            {
                it = g_app.recentRoms.erase(it);
            }
            else
            {
                ++it;
            }
        }

        RecentRomEntry entry;
        entry.romPath = romPath;
        entry.corePath = corePath;
        g_app.recentRoms.insert(g_app.recentRoms.begin(), entry);
        if (g_app.recentRoms.size() > kMaxRecentItems)
        {
            g_app.recentRoms.resize(kMaxRecentItems);
        }
        SaveRecentRoms(g_app.recentRoms);
    }

    std::wstring BuildGamepadSectionName(const std::wstring& corePath)
    {
        std::wstring stem = ExtractFileStem(corePath);
        if (stem.empty()) return std::wstring(kSettingsSectionGamepadPrefix) + L"default";
        return std::wstring(kSettingsSectionGamepadPrefix) + stem;
    }

    InputManager::GamepadMapping LoadCoreGamepadMapping(const std::wstring& corePath)
    {
        InputManager::GamepadMapping mapping = InputManager::GetDefaultGamepadMapping();
        if (corePath.empty()) return mapping;

        std::wstring iniPath = GetSettingsFilePath();
        std::wstring section = BuildGamepadSectionName(corePath);
        WCHAR buffer[64]{};
        constexpr DWORD bufferChars = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));

        for (size_t i = 0; i < InputManager::kButtonCount; ++i)
        {
            libretro::JoypadButton button = static_cast<libretro::JoypadButton>(i);
            const WCHAR* keyName = InputManager::GetJoypadButtonKeyName(button);
            DWORD len = GetPrivateProfileStringW(section.c_str(), keyName, L"", buffer, bufferChars, iniPath.c_str());
            if (len == 0) continue;

            std::wstring value(buffer, len);
            GamepadInput parsed = GamepadInput::None;
            if (InputManager::ParseGamepadInputName(value, parsed))
            {
                mapping[i] = parsed;
            }
        }

        return mapping;
    }

    void SaveCoreGamepadMapping(const std::wstring& corePath, const InputManager::GamepadMapping& mapping)
    {
        if (corePath.empty()) return;

        std::wstring iniPath = GetSettingsFilePath();
        std::wstring section = BuildGamepadSectionName(corePath);

        for (size_t i = 0; i < InputManager::kButtonCount; ++i)
        {
            libretro::JoypadButton button = static_cast<libretro::JoypadButton>(i);
            const WCHAR* keyName = InputManager::GetJoypadButtonKeyName(button);
            const WCHAR* valueName = InputManager::GetGamepadInputName(mapping[i]);
            WritePrivateProfileStringW(section.c_str(), keyName, valueName, iniPath.c_str());
        }
    }

    std::wstring BuildIdleStatusText()
    {
        const UiStrings& ui = GetUiStrings();
        if (!g_app.core.IsCoreLoaded())
        {
            return ui.idleNoCoreMessage;
        }

        const CoreMetadata& meta = g_app.core.GetMetadata();
        std::wstring coreName = meta.libraryName;
        if (coreName.empty())
        {
            coreName = ui.defaultCoreName;
        }
        return std::wstring(ui.idleCoreLoadedPrefix) + coreName + ui.idleCoreLoadedSuffix;
    }

    void UpdateWindowTitle()
    {
        if (g_app.mainWindow == nullptr) return;

        std::wstring title = g_app.appTitle;
        if (g_app.core.IsCoreLoaded())
        {
            const CoreMetadata& meta = g_app.core.GetMetadata();
            if (!meta.libraryName.empty())
            {
                title += L" - " + meta.libraryName;
            }
        }
        if (g_app.core.IsGameLoaded())
        {
            title += L" [" + ExtractFileName(g_app.core.GetLoadedRomPath()) + L"]";
            if (g_app.isPaused)
            {
                title += GetUiStrings().titlePausedSuffix;
            }
        }

        SetWindowTextW(g_app.mainWindow, title.c_str());
    }

    void ClearMenuItems(HMENU menu)
    {
        if (menu == nullptr) return;
        int count = GetMenuItemCount(menu);
        for (int i = count - 1; i >= 0; --i)
        {
            RemoveMenu(menu, static_cast<UINT>(i), MF_BYPOSITION);
        }
    }

    void InitializeRecentMenus()
    {
        if (g_app.mainWindow == nullptr) return;
        HMENU menuBar = GetMenu(g_app.mainWindow);
        if (menuBar == nullptr) return;
        HMENU fileMenu = GetSubMenu(menuBar, 0);
        if (fileMenu == nullptr) return;

        g_app.recentCoresMenu = CreatePopupMenu();
        g_app.recentRomsMenu = CreatePopupMenu();
        if (g_app.recentCoresMenu == nullptr || g_app.recentRomsMenu == nullptr) return;

        const UiStrings& ui = GetUiStrings();
        InsertMenuW(fileMenu, IDM_EXIT, MF_BYCOMMAND | MF_POPUP, reinterpret_cast<UINT_PTR>(g_app.recentCoresMenu), ui.menuRecentCores);
        InsertMenuW(fileMenu, IDM_EXIT, MF_BYCOMMAND | MF_POPUP, reinterpret_cast<UINT_PTR>(g_app.recentRomsMenu), ui.menuRecentRoms);
        InsertMenuW(fileMenu, IDM_EXIT, MF_BYCOMMAND | MF_SEPARATOR, 0, nullptr);
    }

    void UpdateRecentMenus()
    {
        if (g_app.recentCoresMenu == nullptr || g_app.recentRomsMenu == nullptr) return;

        const UiStrings& ui = GetUiStrings();
        UINT itemFlags = MF_STRING | MF_ENABLED;
        if (g_app.remap.active)
        {
            itemFlags = MF_STRING | MF_GRAYED;
        }

        ClearMenuItems(g_app.recentCoresMenu);
        if (g_app.recentCores.empty())
        {
            AppendMenuW(g_app.recentCoresMenu, MF_STRING | MF_GRAYED, IDM_RECENT_NONE, ui.menuRecentEmpty);
        }
        else
        {
            for (size_t i = 0; i < g_app.recentCores.size(); ++i)
            {
                std::wstring label = std::to_wstring(i + 1) + L". " + ExtractFileName(g_app.recentCores[i]);
                AppendMenuW(g_app.recentCoresMenu, itemFlags, static_cast<UINT_PTR>(IDM_RECENT_CORE_BASE + i), label.c_str());
            }
        }

        ClearMenuItems(g_app.recentRomsMenu);
        if (g_app.recentRoms.empty())
        {
            AppendMenuW(g_app.recentRomsMenu, MF_STRING | MF_GRAYED, IDM_RECENT_NONE, ui.menuRecentEmpty);
        }
        else
        {
            for (size_t i = 0; i < g_app.recentRoms.size(); ++i)
            {
                const RecentRomEntry& entry = g_app.recentRoms[i];
                std::wstring label = std::to_wstring(i + 1) + L". " + ExtractFileName(entry.romPath);
                if (!entry.corePath.empty())
                {
                    label += L" (" + ExtractFileName(entry.corePath) + L")";
                }
                AppendMenuW(g_app.recentRomsMenu, itemFlags, static_cast<UINT_PTR>(IDM_RECENT_ROM_BASE + i), label.c_str());
            }
        }
    }

    void UpdateMenuState()
    {
        if (g_app.mainWindow == nullptr) return;
        HMENU menu = GetMenu(g_app.mainWindow);
        if (menu == nullptr) return;

        bool coreLoaded = g_app.core.IsCoreLoaded();
        bool gameLoaded = g_app.core.IsGameLoaded();

        UINT loadRomFlag = MF_BYCOMMAND | MF_GRAYED;
        if (coreLoaded && !g_app.remap.active)
        {
            loadRomFlag = MF_BYCOMMAND | MF_ENABLED;
        }
        EnableMenuItem(menu, IDM_LOAD_ROM, loadRomFlag);

        UINT configureGamepadFlag = MF_BYCOMMAND | MF_GRAYED;
        if (coreLoaded && !g_app.remap.active)
        {
            configureGamepadFlag = MF_BYCOMMAND | MF_ENABLED;
        }
        EnableMenuItem(menu, IDM_CONFIGURE_GAMEPAD, configureGamepadFlag);

        UINT gameActiveFlag = MF_BYCOMMAND | MF_GRAYED;
        if (gameLoaded && !g_app.remap.active)
        {
            gameActiveFlag = MF_BYCOMMAND | MF_ENABLED;
        }
        EnableMenuItem(menu, IDM_UNLOAD_ROM, gameActiveFlag);
        EnableMenuItem(menu, IDM_PAUSE, gameActiveFlag);
        EnableMenuItem(menu, IDM_RESET, gameActiveFlag);

        UINT pauseCheck = MF_BYCOMMAND | MF_UNCHECKED;
        if (g_app.isPaused)
        {
            pauseCheck = MF_BYCOMMAND | MF_CHECKED;
        }
        CheckMenuItem(menu, IDM_PAUSE, pauseCheck);

        UINT aspectCheck = MF_BYCOMMAND | MF_UNCHECKED;
        if (g_app.video.GetKeepAspectRatio())
        {
            aspectCheck = MF_BYCOMMAND | MF_CHECKED;
        }
        CheckMenuItem(menu, IDM_KEEP_ASPECT, aspectCheck);

        UINT integerScaleCheck = MF_BYCOMMAND | MF_UNCHECKED;
        if (g_app.video.GetIntegerScale())
        {
            integerScaleCheck = MF_BYCOMMAND | MF_CHECKED;
        }
        CheckMenuItem(menu, IDM_INTEGER_SCALE, integerScaleCheck);

        UINT vsyncCheck = MF_BYCOMMAND | MF_UNCHECKED;
        if (g_app.vsyncEnabled)
        {
            vsyncCheck = MF_BYCOMMAND | MF_CHECKED;
        }
        CheckMenuItem(menu, IDM_VSYNC, vsyncCheck);

        UINT rotateCheckedId = IDM_ROTATE_0;
        VideoRotation rotation = g_app.video.GetRotation();
        if (rotation == VideoRotation::Deg90)
        {
            rotateCheckedId = IDM_ROTATE_90;
        }
        else if (rotation == VideoRotation::Deg180)
        {
            rotateCheckedId = IDM_ROTATE_180;
        }
        else if (rotation == VideoRotation::Deg270)
        {
            rotateCheckedId = IDM_ROTATE_270;
        }
        CheckMenuRadioItem(menu, IDM_ROTATE_0, IDM_ROTATE_270, rotateCheckedId, MF_BYCOMMAND);

        UpdateRecentMenus();
        DrawMenuBar(g_app.mainWindow);
    }

    void ResetFrameTimer()
    {
        QueryPerformanceCounter(&g_app.nextFrameTick);
    }

    void RenderCurrentScreen(HDC hdc, const RECT& clientRect)
    {
        if (g_app.remap.active)
        {
            const UiStrings& ui = GetUiStrings();
            std::wstring coreName = g_app.core.GetMetadata().libraryName;
            if (coreName.empty())
            {
                coreName = ExtractFileStem(g_app.core.GetLoadedCorePath());
            }
            if (coreName.empty())
            {
                coreName = ui.defaultCoreName;
            }

            std::wstring titleText = std::wstring(ui.remapTitlePrefix) + coreName;
            std::vector<GamepadMappingRow> rows;
            rows.reserve(g_app.remap.targetButtons.size());

            for (size_t i = 0; i < g_app.remap.targetButtons.size(); ++i)
            {
                const CoreButtonInfo& info = g_app.remap.targetButtons[i];
                size_t buttonIndex = static_cast<size_t>(info.button);

                GamepadMappingRow row;
                row.buttonLabel = info.description;
                if (i < g_app.remap.currentIndex)
                {
                    row.isAssigned = true;
                    row.assignedLabel = InputManager::GetGamepadInputName(g_app.remap.pendingMapping[buttonIndex]);
                }
                else if (i == g_app.remap.currentIndex)
                {
                    row.isCurrent = true;
                    row.assignedLabel = ui.remapWaitingText;
                }
                else
                {
                    row.assignedLabel = InputManager::GetGamepadInputName(g_app.remap.pendingMapping[buttonIndex]);
                }
                rows.push_back(row);
            }

            g_app.video.RenderGamepadMappingScreen(hdc, clientRect, titleText, ui.remapHint, rows);
            return;
        }

        g_app.video.Render(hdc, clientRect, BuildIdleStatusText());
    }

    void RenderNow()
    {
        if (g_app.mainWindow == nullptr) return;
        HDC hdc = GetDC(g_app.mainWindow);
        if (hdc == nullptr) return;

        RECT clientRect{};
        GetClientRect(g_app.mainWindow, &clientRect);
        RenderCurrentScreen(hdc, clientRect);

        ReleaseDC(g_app.mainWindow, hdc);
    }

    std::vector<WCHAR> BuildRomFilter(const std::wstring& validExtensions)
    {
        std::vector<WCHAR> filter;
        auto appendString = [&filter](const std::wstring& text)
        {
            filter.insert(filter.end(), text.begin(), text.end());
            filter.push_back(L'\0');
        };

        if (!validExtensions.empty())
        {
            std::wstring patterns;
            size_t start = 0;
            while (start < validExtensions.size())
            {
                size_t pos = validExtensions.find(L'|', start);
                std::wstring ext;
                if (pos == std::wstring::npos)
                {
                    ext = validExtensions.substr(start);
                    start = validExtensions.size();
                }
                else
                {
                    ext = validExtensions.substr(start, pos - start);
                    start = pos + 1;
                }

                if (!ext.empty())
                {
                    if (!patterns.empty())
                    {
                        patterns += L";";
                    }
                    patterns += L"*." + ext;
                }
            }

            if (!patterns.empty())
            {
                appendString(std::wstring(GetUiStrings().filterSupportedRomPrefix) + patterns + L")");
                appendString(patterns);
            }
        }

        appendString(GetUiStrings().filterAllFilesLabel);
        appendString(L"*.*");
        filter.push_back(L'\0');
        return filter;
    }

    std::vector<WCHAR> BuildCoreFilter()
    {
        std::vector<WCHAR> filter;
        auto appendString = [&filter](const std::wstring& text)
        {
            filter.insert(filter.end(), text.begin(), text.end());
            filter.push_back(L'\0');
        };

        const UiStrings& ui = GetUiStrings();
        appendString(ui.filterCoreLabel);
        appendString(L"*.dll");
        appendString(ui.filterAllFilesLabel);
        appendString(L"*.*");
        filter.push_back(L'\0');
        return filter;
    }

    bool ShowOpenFileDialog(HWND owner, const WCHAR* title, const WCHAR* filter, std::wstring& outPath)
    {
        WCHAR fileBuffer[MAX_PATH * 4]{};

        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = owner;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = fileBuffer;
        ofn.nMaxFile = static_cast<DWORD>(sizeof(fileBuffer) / sizeof(fileBuffer[0]));
        ofn.lpstrTitle = title;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

        if (!GetOpenFileNameW(&ofn)) return false;

        outPath = fileBuffer;
        return true;
    }

    bool HasDllExtension(const std::wstring& path)
    {
        size_t dotPos = path.find_last_of(L'.');
        if (dotPos == std::wstring::npos) return false;

        std::wstring ext = path.substr(dotPos);
        for (size_t i = 0; i < ext.size(); ++i)
        {
            ext[i] = static_cast<WCHAR>(std::towlower(ext[i]));
        }
        return ext == L".dll";
    }

    bool LoadCoreFromPath(const std::wstring& dllPath, bool showErrorDialog, bool saveSettings)
    {
        g_app.isPaused = false;
        g_app.input.ClearAll();

        std::wstring errorMessage;
        bool loaded = g_app.core.LoadCore(dllPath, errorMessage);
        if (!loaded)
        {
            if (showErrorDialog)
            {
                MessageBoxW(g_app.mainWindow, errorMessage.c_str(), GetUiStrings().errorCoreLoadTitle, MB_OK | MB_ICONERROR);
            }
        }
        else
        {
            g_app.input.SetGamepadMapping(LoadCoreGamepadMapping(dllPath));
            if (saveSettings)
            {
                SessionSettings settings;
                settings.corePath = dllPath;
                SaveSessionSettings(settings);
                AddRecentCore(dllPath);
            }
        }

        UpdateWindowTitle();
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
        return loaded;
    }

    bool LoadRomFromPath(const std::wstring& romPath, bool showErrorDialog, bool saveSettings)
    {
        g_app.isPaused = false;
        g_app.input.ClearAll();

        std::wstring errorMessage;
        bool loaded = g_app.core.LoadGame(romPath, errorMessage);
        if (!loaded)
        {
            if (showErrorDialog)
            {
                MessageBoxW(g_app.mainWindow, errorMessage.c_str(), GetUiStrings().errorRomLoadTitle, MB_OK | MB_ICONERROR);
            }
        }
        else
        {
            g_app.core.LoadState();
            ResetFrameTimer();
            if (saveSettings)
            {
                SessionSettings settings;
                settings.corePath = g_app.core.GetLoadedCorePath();
                settings.romPath = romPath;
                SaveSessionSettings(settings);
                AddRecentRom(romPath, settings.corePath);
            }
        }

        UpdateWindowTitle();
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
        return loaded;
    }

    void RestoreLastSession()
    {
        SessionSettings settings = LoadSessionSettings();
        if (!FileExists(settings.corePath)) return;
        if (!LoadCoreFromPath(settings.corePath, false, false)) return;

        if (!FileExists(settings.romPath)) return;
        LoadRomFromPath(settings.romPath, false, false);
    }

    void HandleLoadCore()
    {
        std::vector<WCHAR> coreFilter = BuildCoreFilter();
        std::wstring dllPath;
        if (!ShowOpenFileDialog(g_app.mainWindow, GetUiStrings().dialogSelectCoreTitle, coreFilter.data(), dllPath)) return;

        LoadCoreFromPath(dllPath, true, true);
    }

    void HandleLoadRom()
    {
        if (!g_app.core.IsCoreLoaded()) return;

        std::vector<WCHAR> romFilter = BuildRomFilter(g_app.core.GetMetadata().validExtensions);
        std::wstring romPath;
        if (!ShowOpenFileDialog(g_app.mainWindow, GetUiStrings().dialogSelectRomTitle, romFilter.data(), romPath)) return;

        LoadRomFromPath(romPath, true, true);
    }

    void HandleDropFiles(HDROP hDrop)
    {
        UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
        std::wstring dllPath;
        std::wstring romPath;

        for (UINT i = 0; i < fileCount; ++i)
        {
            UINT requiredChars = DragQueryFileW(hDrop, i, nullptr, 0);
            if (requiredChars == 0) continue;

            std::wstring path(static_cast<size_t>(requiredChars), L'\0');
            UINT copied = DragQueryFileW(hDrop, i, &path[0], requiredChars + 1);
            if (copied == 0) continue;

            DWORD attrs = GetFileAttributesW(path.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) continue;
            if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;

            if (HasDllExtension(path))
            {
                if (dllPath.empty())
                {
                    dllPath = path;
                }
            }
            else
            {
                if (romPath.empty())
                {
                    romPath = path;
                }
            }
        }

        DragFinish(hDrop);

        if (!dllPath.empty())
        {
            if (!LoadCoreFromPath(dllPath, true, true)) return;
        }

        if (!romPath.empty())
        {
            LoadRomFromPath(romPath, true, true);
        }
    }

    void HandleUnloadRom()
    {
        if (!g_app.core.IsGameLoaded()) return;

        g_app.core.UnloadGame();
        g_app.isPaused = false;
        g_app.input.ClearAll();

        UpdateWindowTitle();
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void HandleTogglePause()
    {
        if (!g_app.core.IsGameLoaded()) return;

        g_app.isPaused = !g_app.isPaused;
        if (g_app.isPaused)
        {
            g_app.audio.Pause();
        }
        else
        {
            g_app.audio.Resume();
            ResetFrameTimer();
        }

        UpdateWindowTitle();
        UpdateMenuState();
    }

    void HandleReset()
    {
        if (!g_app.core.IsGameLoaded()) return;
        g_app.core.Reset();
        ResetFrameTimer();
    }

    void FinishGamepadRemap(bool saveAndApply)
    {
        if (!g_app.remap.active) return;

        if (saveAndApply)
        {
            SaveCoreGamepadMapping(g_app.core.GetLoadedCorePath(), g_app.remap.pendingMapping);
            g_app.input.SetGamepadMapping(g_app.remap.pendingMapping);
        }

        bool shouldResume = g_app.core.IsGameLoaded() && !g_app.remap.wasPausedBeforeRemap;
        g_app.remap.active = false;
        g_app.remap.targetButtons.clear();
        g_app.remap.currentIndex = 0;
        g_app.input.ClearAll();

        if (shouldResume)
        {
            g_app.isPaused = false;
            g_app.audio.Resume();
            ResetFrameTimer();
        }

        UpdateWindowTitle();
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void StartGamepadRemap()
    {
        if (!g_app.core.IsCoreLoaded()) return;
        if (g_app.remap.active) return;

        std::vector<CoreButtonInfo> buttons = g_app.core.GetAvailableButtons();
        if (buttons.empty()) return;

        g_app.remap.wasPausedBeforeRemap = g_app.isPaused;
        if (g_app.core.IsGameLoaded() && !g_app.isPaused)
        {
            g_app.isPaused = true;
            g_app.audio.Pause();
        }

        g_app.input.ClearAll();
        g_app.remap.active = true;
        g_app.remap.targetButtons = buttons;
        g_app.remap.currentIndex = 0;
        g_app.remap.pendingMapping = g_app.input.GetGamepadMapping();
        g_app.input.PollRawGamepadState(g_app.remap.prevRawState);

        UpdateWindowTitle();
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void StepGamepadRemap()
    {
        if (!g_app.remap.active) return;

        InputManager::RawGamepadState currentRaw{};
        g_app.input.PollRawGamepadState(currentRaw);

        GamepadInput pressedInput = GamepadInput::None;
        for (size_t i = 1; i < InputManager::kGamepadInputCount; ++i)
        {
            if (currentRaw[i] && !g_app.remap.prevRawState[i])
            {
                pressedInput = static_cast<GamepadInput>(i);
                break;
            }
        }

        g_app.remap.prevRawState = currentRaw;

        if (pressedInput == GamepadInput::None)
        {
            Sleep(16);
            return;
        }

        const CoreButtonInfo& target = g_app.remap.targetButtons[g_app.remap.currentIndex];
        g_app.remap.pendingMapping[static_cast<size_t>(target.button)] = pressedInput;
        ++g_app.remap.currentIndex;

        if (g_app.remap.currentIndex >= g_app.remap.targetButtons.size())
        {
            FinishGamepadRemap(true);
            return;
        }

        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
        Sleep(16);
    }

    void HandleToggleAspectRatio()
    {
        bool nextState = !g_app.video.GetKeepAspectRatio();
        g_app.video.SetKeepAspectRatio(nextState);
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void HandleToggleIntegerScale()
    {
        bool nextState = !g_app.video.GetIntegerScale();
        g_app.video.SetIntegerScale(nextState);
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void HandleToggleVsync()
    {
        g_app.vsyncEnabled = !g_app.vsyncEnabled;
        ResetFrameTimer();
        UpdateMenuState();
    }

    void HandleSetRotation(VideoRotation rotation)
    {
        g_app.video.SetRotation(rotation);
        UpdateMenuState();
        InvalidateRect(g_app.mainWindow, nullptr, FALSE);
    }

    void HandleShowControls()
    {
        const UiStrings& ui = GetUiStrings();
        MessageBoxW(g_app.mainWindow, ui.controlsDialogBody, ui.controlsDialogTitle, MB_OK | MB_ICONINFORMATION);
    }

    void HandleOpenRecentCore(size_t index)
    {
        if (g_app.remap.active) return;
        if (index >= g_app.recentCores.size()) return;

        std::wstring corePath = g_app.recentCores[index];
        if (!FileExists(corePath))
        {
            MessageBoxW(g_app.mainWindow, GetUiStrings().errorRecentCoreNotFound, GetUiStrings().errorCoreLoadTitle, MB_OK | MB_ICONERROR);
            return;
        }

        LoadCoreFromPath(corePath, true, true);
    }

    void HandleOpenRecentRom(size_t index)
    {
        if (g_app.remap.active) return;
        if (index >= g_app.recentRoms.size()) return;

        RecentRomEntry entry = g_app.recentRoms[index];
        if (!FileExists(entry.romPath))
        {
            MessageBoxW(g_app.mainWindow, GetUiStrings().errorRecentRomNotFound, GetUiStrings().errorRomLoadTitle, MB_OK | MB_ICONERROR);
            return;
        }
        if (entry.corePath.empty() || !FileExists(entry.corePath))
        {
            MessageBoxW(g_app.mainWindow, GetUiStrings().errorRecentCoreNotFound, GetUiStrings().errorCoreLoadTitle, MB_OK | MB_ICONERROR);
            return;
        }

        bool needCoreLoad = !g_app.core.IsCoreLoaded() || !PathsEqual(g_app.core.GetLoadedCorePath(), entry.corePath);
        if (needCoreLoad)
        {
            if (!LoadCoreFromPath(entry.corePath, true, true)) return;
        }

        LoadRomFromPath(entry.romPath, true, true);
    }

    void HandleDownloadDll()
    {
        ShellExecuteW(g_app.mainWindow, L"open", kLibretroDllDownloadUrl, nullptr, nullptr, SW_SHOWNORMAL);
    }

    void StepEmulation()
    {
        if (g_app.vsyncEnabled)
        {
            HRESULT flushResult = DwmFlush();
            if (SUCCEEDED(flushResult))
            {
                g_app.core.RunFrame();
                RenderNow();
                ResetFrameTimer();
                return;
            }
        }

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);

        if (now.QuadPart < g_app.nextFrameTick.QuadPart)
        {
            LONGLONG remainingTicks = g_app.nextFrameTick.QuadPart - now.QuadPart;
            double remainingMs = (static_cast<double>(remainingTicks) * 1000.0) / static_cast<double>(g_app.perfFrequency.QuadPart);
            if (remainingMs >= kSleepThresholdMs)
            {
                Sleep(1);
                return;
            }

            while (now.QuadPart < g_app.nextFrameTick.QuadPart)
            {
                YieldProcessor();
                QueryPerformanceCounter(&now);
            }
        }

        double targetFps = g_app.core.GetTargetFps();
        double rawFrameTicks = static_cast<double>(g_app.perfFrequency.QuadPart) / targetFps;
        LONGLONG frameTicks = static_cast<LONGLONG>(rawFrameTicks + 0.5);

        g_app.core.RunFrame();
        RenderNow();

        g_app.nextFrameTick.QuadPart += frameTicks;

        QueryPerformanceCounter(&now);
        if (now.QuadPart - g_app.nextFrameTick.QuadPart > frameTicks * kMaxCatchUpFrames)
        {
            g_app.nextFrameTick.QuadPart = now.QuadPart + frameTicks;
        }
    }
}

ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR lpCmdLine,
                     _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    if (DetectOsUiLanguage() == UiLanguage::Japanese)
    {
        SetThreadUILanguage(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT));
    }
    else
    {
        SetThreadUILanguage(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    }

    HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);
    QueryPerformanceFrequency(&g_app.perfFrequency);

    g_app.core.AttachSubsystems(&g_app.video, &g_app.audio, &g_app.input);

    LoadStringW(hInstance, IDS_APP_TITLE, g_app.appTitle, kMaxLoadString);
    LoadStringW(hInstance, IDC_LIBRETROPLAYER, g_app.windowClass, kMaxLoadString);
    MyRegisterClass(hInstance);

    if (!InitInstance(hInstance, nCmdShow))
    {
        timeEndPeriod(1);
        if (SUCCEEDED(comResult))
        {
            CoUninitialize();
        }
        return FALSE;
    }

    RestoreLastSession();

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_LIBRETROPLAYER));
    MSG msg{};
    bool running = true;

    while (running)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                running = false;
                break;
            }
            if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        if (!running) break;

        if (g_app.remap.active && !g_app.inMenuLoop)
        {
            StepGamepadRemap();
        }
        else if (g_app.core.IsGameLoaded() && !g_app.isPaused && !g_app.inMenuLoop)
        {
            StepEmulation();
        }
        else
        {
            WaitMessage();
        }
    }

    g_app.core.UnloadCore();
    timeEndPeriod(1);
    if (SUCCEEDED(comResult))
    {
        CoUninitialize();
    }

    return static_cast<int>(msg.wParam);
}

ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex{};
    wcex.cbSize = sizeof(WNDCLASSEXW);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.cbClsExtra = 0;
    wcex.cbWndExtra = 0;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_LIBRETROPLAYER));
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = nullptr;
    wcex.lpszMenuName = MAKEINTRESOURCEW(IDC_LIBRETROPLAYER);
    wcex.lpszClassName = g_app.windowClass;
    wcex.hIconSm = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

    return RegisterClassExW(&wcex);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
    g_app.instance = hInstance;

    RECT windowRect = { 0, 0, kDefaultClientWidth, kDefaultClientHeight };
    AdjustWindowRect(&windowRect, WS_OVERLAPPEDWINDOW, TRUE);

    HWND hWnd = CreateWindowW(
        g_app.windowClass,
        g_app.appTitle,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        windowRect.right - windowRect.left,
        windowRect.bottom - windowRect.top,
        nullptr,
        nullptr,
        hInstance,
        nullptr);

    if (hWnd == nullptr) return FALSE;

    g_app.mainWindow = hWnd;
    g_app.recentCores = LoadRecentCores();
    g_app.recentRoms = LoadRecentRoms();
    InitializeRecentMenus();
    DragAcceptFiles(hWnd, TRUE);
    UpdateWindowTitle();
    UpdateMenuState();

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    return TRUE;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_COMMAND:
        {
            int wmId = LOWORD(wParam);
            switch (wmId)
            {
            case IDM_LOAD_CORE:
                HandleLoadCore();
                break;
            case IDM_DOWNLOAD_DLL:
                HandleDownloadDll();
                break;
            case IDM_LOAD_ROM:
                HandleLoadRom();
                break;
            case IDM_UNLOAD_ROM:
                HandleUnloadRom();
                break;
            case IDM_PAUSE:
                HandleTogglePause();
                break;
            case IDM_RESET:
                HandleReset();
                break;
            case IDM_CONFIGURE_GAMEPAD:
                StartGamepadRemap();
                break;
            case IDM_KEEP_ASPECT:
                HandleToggleAspectRatio();
                break;
            case IDM_INTEGER_SCALE:
                HandleToggleIntegerScale();
                break;
            case IDM_VSYNC:
                HandleToggleVsync();
                break;
            case IDM_ROTATE_0:
                HandleSetRotation(VideoRotation::Deg0);
                break;
            case IDM_ROTATE_90:
                HandleSetRotation(VideoRotation::Deg90);
                break;
            case IDM_ROTATE_180:
                HandleSetRotation(VideoRotation::Deg180);
                break;
            case IDM_ROTATE_270:
                HandleSetRotation(VideoRotation::Deg270);
                break;
            case IDM_CONTROLS:
                HandleShowControls();
                break;
            case IDM_ABOUT:
                DialogBox(g_app.instance, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, About);
                break;
            case IDM_EXIT:
                DestroyWindow(hWnd);
                break;
            default:
                if (wmId >= IDM_RECENT_CORE_BASE && wmId < IDM_RECENT_CORE_BASE + static_cast<int>(kMaxRecentItems))
                {
                    HandleOpenRecentCore(static_cast<size_t>(wmId - IDM_RECENT_CORE_BASE));
                    break;
                }
                if (wmId >= IDM_RECENT_ROM_BASE && wmId < IDM_RECENT_ROM_BASE + static_cast<int>(kMaxRecentItems))
                {
                    HandleOpenRecentRom(static_cast<size_t>(wmId - IDM_RECENT_ROM_BASE));
                    break;
                }
                return DefWindowProcW(hWnd, message, wParam, lParam);
            }
        }
        break;

    case WM_DROPFILES:
        HandleDropFiles(reinterpret_cast<HDROP>(wParam));
        break;

    case WM_KEYDOWN:
        if (g_app.remap.active)
        {
            if (wParam == VK_ESCAPE)
            {
                FinishGamepadRemap(false);
            }
            break;
        }
        g_app.input.OnKeyDown(wParam);
        break;

    case WM_KEYUP:
        if (g_app.remap.active) break;
        g_app.input.OnKeyUp(wParam);
        break;

    case WM_KILLFOCUS:
        g_app.input.ClearAll();
        break;

    case WM_ENTERMENULOOP:
        g_app.inMenuLoop = true;
        g_app.input.ClearAll();
        if (g_app.core.IsGameLoaded() && !g_app.isPaused)
        {
            g_app.audio.Pause();
        }
        break;

    case WM_EXITMENULOOP:
        g_app.inMenuLoop = false;
        if (g_app.core.IsGameLoaded() && !g_app.isPaused)
        {
            g_app.audio.Resume();
            ResetFrameTimer();
        }
        break;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT clientRect{};
            GetClientRect(hWnd, &clientRect);
            RenderCurrentScreen(hdc, clientRect);
            EndPaint(hWnd, &ps);
        }
        break;

    case WM_DESTROY:
        if (g_app.core.IsGameLoaded())
        {
            g_app.core.SaveState();
        }
        g_app.core.UnloadCore();
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hWnd, message, wParam, lParam);
    }
    return 0;
}

INT_PTR CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (message)
    {
    case WM_INITDIALOG:
        return static_cast<INT_PTR>(TRUE);

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return static_cast<INT_PTR>(TRUE);
        }
        break;
    }
    return static_cast<INT_PTR>(FALSE);
}
