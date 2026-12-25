#pragma once

#include <array>
#include <cstdint>
#include <windows.h>

#include "LibretroApi.h"

class InputManager
{
public:
    static constexpr size_t kMaxPorts = 4;
    static constexpr size_t kButtonCount = static_cast<size_t>(libretro::JoypadButton::Count);

    using ButtonStateArray = std::array<bool, kButtonCount>;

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

private:
    static bool MapVirtualKeyToButton(WPARAM virtualKey, libretro::JoypadButton& outButton);
    void PollXInputPort(size_t portIndex);
    void PollWinMmFallback();

    ButtonStateArray m_keyboardStates{};
    std::array<PortGamepadStatus, kMaxPorts> m_xinputPorts{};
    PortGamepadStatus m_winmmPort{};
};
