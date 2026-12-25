#include "pch.h"
#include "InputManager.h"

InputManager::InputManager()
{
    ClearAll();
}

void InputManager::OnKeyDown(WPARAM virtualKey)
{
    libretro::JoypadButton button = libretro::JoypadButton::B;
    if (!MapVirtualKeyToButton(virtualKey, button)) return;
    m_buttonStates[static_cast<size_t>(button)] = true;
}

void InputManager::OnKeyUp(WPARAM virtualKey)
{
    libretro::JoypadButton button = libretro::JoypadButton::B;
    if (!MapVirtualKeyToButton(virtualKey, button)) return;
    m_buttonStates[static_cast<size_t>(button)] = false;
}

void InputManager::ClearAll()
{
    m_buttonStates.fill(false);
}

void InputManager::Poll()
{
    // キー状態はウィンドウメッセージで更新済みのため追加ポーリング不要
}

int16_t InputManager::GetInputState(unsigned int port, unsigned int device, unsigned int index, unsigned int id) const
{
    if (port != 0) return 0;
    if (device != static_cast<unsigned int>(libretro::DeviceType::Joypad)) return 0;
    if (index != 0) return 0;
    if (id >= kButtonCount) return 0;

    if (m_buttonStates[id]) return 1;
    return 0;
}

bool InputManager::MapVirtualKeyToButton(WPARAM virtualKey, libretro::JoypadButton& outButton)
{
    switch (virtualKey)
    {
    case VK_UP:
        outButton = libretro::JoypadButton::Up;
        return true;
    case VK_DOWN:
        outButton = libretro::JoypadButton::Down;
        return true;
    case VK_LEFT:
        outButton = libretro::JoypadButton::Left;
        return true;
    case VK_RIGHT:
        outButton = libretro::JoypadButton::Right;
        return true;
    case 'X':
        outButton = libretro::JoypadButton::A;
        return true;
    case 'Z':
        outButton = libretro::JoypadButton::B;
        return true;
    case 'S':
        outButton = libretro::JoypadButton::X;
        return true;
    case 'A':
        outButton = libretro::JoypadButton::Y;
        return true;
    case 'Q':
        outButton = libretro::JoypadButton::L;
        return true;
    case 'W':
        outButton = libretro::JoypadButton::R;
        return true;
    case VK_RETURN:
        outButton = libretro::JoypadButton::Start;
        return true;
    case VK_SHIFT:
        outButton = libretro::JoypadButton::Select;
        return true;
    default:
        return false;
    }
}
