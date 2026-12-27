#pragma once

#include <windows.h>

enum class UiLanguage
{
    Japanese,
    English,
};

struct UiStrings
{
    const WCHAR* idleNoCoreMessage;
    const WCHAR* defaultCoreName;
    const WCHAR* idleCoreLoadedPrefix;
    const WCHAR* idleCoreLoadedSuffix;
    const WCHAR* titlePausedSuffix;

    const WCHAR* filterCoreLabel;
    const WCHAR* filterSupportedRomPrefix;
    const WCHAR* filterAllFilesLabel;

    const WCHAR* dialogSelectCoreTitle;
    const WCHAR* dialogSelectRomTitle;
    const WCHAR* errorCoreLoadTitle;
    const WCHAR* errorRomLoadTitle;

    const WCHAR* controlsDialogTitle;
    const WCHAR* controlsDialogBody;

    const WCHAR* coreErrLoadLibrary;
    const WCHAR* coreErrApiVersion;
    const WCHAR* coreErrMissingSymbols;
    const WCHAR* coreErrNoCoreLoaded;
    const WCHAR* coreErrRomOpenFailed;
    const WCHAR* coreErrRomInvalidSize;
    const WCHAR* coreErrRomReadFailed;
    const WCHAR* coreErrCoreLoadGameFailed;

    const WCHAR* remapTitlePrefix;
    const WCHAR* remapHint;
    const WCHAR* remapWaitingText;

    const WCHAR* menuRecentCores;
    const WCHAR* menuRecentRoms;
    const WCHAR* menuRecentEmpty;
    const WCHAR* errorRecentCoreNotFound;
    const WCHAR* errorRecentRomNotFound;
};

inline UiLanguage DetectOsUiLanguage()
{
    LANGID langId = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(langId) == LANG_JAPANESE) return UiLanguage::Japanese;
    return UiLanguage::English;
}

inline const UiStrings& GetUiStrings()
{
    static const UiStrings kJapanese = {
        L"メニューの［ファイル］→［コアを開く］から Libretro DLL を選択してください",
        L"Libretro コア",
        L"コア読み込み済み: ",
        L"  —  ［ファイル］→［ROMを開く］からゲームを選択してください",
        L" (一時停止)",

        L"Libretro コア (*.dll)",
        L"対応 ROM ファイル (",
        L"すべてのファイル (*.*)",

        L"Libretro コア DLL を選択",
        L"ROM イメージを選択",
        L"コア読み込みエラー",
        L"ROM 読み込みエラー",

        L"操作方法",
        L"キーボード操作 (Port 1 Joypad)\n"
        L"  方向キー : 矢印キー (↑ ↓ ← →)\n"
        L"  A / B   : X / Z\n"
        L"  X / Y   : S / A\n"
        L"  L / R   : Q / W\n"
        L"  START   : Enter\n"
        L"  SELECT  : Shift\n\n"
        L"ゲームパッド操作 (XInput 最大4人 / WinMM フォールバック対応)\n"
        L"  方向キー : 十字キー または 左スティック\n"
        L"  A / B   : Bボタン / Aボタン\n"
        L"  X / Y   : Yボタン / Xボタン\n"
        L"  L / R   : LB / RB (L2/R2: LT/RT)\n"
        L"  START   : START\n"
        L"  SELECT  : BACK",

        L"Libretro DLL の読み込みに失敗しました。アーキテクチャ(x64/Win32)や依存DLLを確認してください。",
        L"対応していない Libretro API バージョンです。",
        L"必要な Libretro エクスポート関数が見つかりませんでした。",
        L"先に Libretro コア DLL を読み込んでください。",
        L"ROM ファイルを開けませんでした。",
        L"ROM ファイルのサイズが無効です。",
        L"ROM ファイルの読み込みに失敗しました。",
        L"コアが ROM の読み込みに失敗しました。対応フォーマットか確認してください。",

        L"ゲームパッド割り当て変更: ",
        L"割り当てるゲームパッドのボタンを押してください (ESC: キャンセル)",
        L"ボタンを押してください...",

        L"最近読み込んだコア",
        L"最近読み込んだROM",
        L"(なし)",
        L"履歴のコア DLL が見つかりませんでした。",
        L"履歴の ROM ファイルが見つかりませんでした。",
    };

    static const UiStrings kEnglish = {
        L"Select a Libretro DLL from [File] -> [Load Core] in the menu.",
        L"Libretro Core",
        L"Core loaded: ",
        L"  -  Select a game from [File] -> [Load ROM].",
        L" (Paused)",

        L"Libretro Cores (*.dll)",
        L"Supported ROM Files (",
        L"All Files (*.*)",

        L"Select Libretro Core DLL",
        L"Select ROM Image",
        L"Core Load Error",
        L"ROM Load Error",

        L"Controls",
        L"Keyboard Controls (Port 1 Joypad)\n"
        L"  D-Pad  : Arrow Keys\n"
        L"  A / B  : X / Z\n"
        L"  X / Y  : S / A\n"
        L"  L / R  : Q / W\n"
        L"  START  : Enter\n"
        L"  SELECT : Shift\n\n"
        L"Gamepad Controls (XInput up to 4 players / WinMM fallback)\n"
        L"  D-Pad  : D-Pad or Left Stick\n"
        L"  A / B  : B / A\n"
        L"  X / Y  : Y / X\n"
        L"  L / R  : LB / RB (L2/R2: LT/RT)\n"
        L"  START  : START\n"
        L"  SELECT : BACK",

        L"Failed to load the Libretro DLL. Check the architecture (x64/Win32) and dependencies.",
        L"Unsupported Libretro API version.",
        L"Required Libretro exported functions were not found.",
        L"Please load a Libretro core DLL first.",
        L"Failed to open the ROM file.",
        L"Invalid ROM file size.",
        L"Failed to read the ROM file.",
        L"The core failed to load the ROM. Check if the format is supported.",

        L"Gamepad Mapping: ",
        L"Press the gamepad button to assign (ESC: Cancel)",
        L"Press a button...",

        L"Recent Cores",
        L"Recent ROMs",
        L"(None)",
        L"The core DLL from history could not be found.",
        L"The ROM file from history could not be found.",
    };

    if (DetectOsUiLanguage() == UiLanguage::Japanese) return kJapanese;
    return kEnglish;
}
