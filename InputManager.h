#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <windows.h>

#include "LibretroApi.h"

enum class GamepadInput : unsigned int
{
    None = 0,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    ButtonA,
    ButtonB,
    ButtonX,
    ButtonY,
    LeftShoulder,
    RightShoulder,
    LeftTrigger,
    RightTrigger,
    LeftThumb,
    RightThumb,
    Start,
    Back,
    Count,
};

class InputManager
{
public:
    static constexpr size_t kMaxPorts = 4;
    static constexpr size_t kButtonCount = static_cast<size_t>(libretro::JoypadButton::Count);
    static constexpr size_t kGamepadInputCount = static_cast<size_t>(GamepadInput::Count);

    using ButtonStateArray = std::array<bool, kButtonCount>;
    using GamepadMapping = std::array<GamepadInput, kButtonCount>;
    using RawGamepadState = std::array<bool, kGamepadInputCount>;

    struct PortGamepadStatus
    {
        bool connected = false;
        unsigned int retryCounter = 0;
        ButtonStateArray buttons{};
    };

    InputManager();

    void OnKeyDown(WPARAM virtualKey);
    void OnKeyUp(WPARAM virtualKey);
    void ClearAll();

    void Poll();
    int16_t GetInputState(unsigned int port, unsigned int device, unsigned int index, unsigned int id) const;

    static GamepadMapping GetDefaultGamepadMapping();
    void SetGamepadMapping(const GamepadMapping& mapping);
    const GamepadMapping& GetGamepadMapping() const;

    void PollRawGamepadState(RawGamepadState& outState) const;

    static const WCHAR* GetGamepadInputName(GamepadInput input);
    static bool ParseGamepadInputName(const std::wstring& name, GamepadInput& outInput);
    static const WCHAR* GetJoypadButtonKeyName(libretro::JoypadButton button);

private:
    static bool MapVirtualKeyToButton(WPARAM virtualKey, libretro::JoypadButton& outButton);
    static void ReadXInputRawState(const struct _XINPUT_GAMEPAD& pad, RawGamepadState& outState);
    static void ReadWinMmRawState(const struct joyinfoex_tag& joyInfo, RawGamepadState& outState);
    void ApplyMapping(const RawGamepadState& rawState, ButtonStateArray& outButtons) const;

    void PollXInputPort(size_t portIndex);
    void PollWinMmFallback();

    ButtonStateArray m_keyboardStates{};
    std::array<PortGamepadStatus, kMaxPorts> m_xinputPorts{};
    PortGamepadStatus m_winmmPort{};
    GamepadMapping m_gamepadMapping{};
};
