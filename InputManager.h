#pragma once

#include <array>
#include <cstdint>
#include <windows.h>

#include "LibretroApi.h"

class InputManager
{
public:
    InputManager();

    void OnKeyDown(WPARAM virtualKey);
    void OnKeyUp(WPARAM virtualKey);
    void ClearAll();

    void Poll();
    int16_t GetInputState(unsigned int port, unsigned int device, unsigned int index, unsigned int id) const;

private:
    static bool MapVirtualKeyToButton(WPARAM virtualKey, libretro::JoypadButton& outButton);

    static constexpr size_t kButtonCount = static_cast<size_t>(libretro::JoypadButton::Count);
    std::array<bool, kButtonCount> m_buttonStates{};
};
