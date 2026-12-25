#include "pch.h"
#include "InputManager.h"

#include <mmsystem.h>
#include <xinput.h>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "xinput9_1_0.lib")

namespace
{
    constexpr unsigned int kReconnectIntervalFrames = 60;
    constexpr SHORT kStickThreshold = 12000;
    constexpr BYTE kTriggerThreshold = 64;
    constexpr DWORD kWinMmAxisLowThreshold = 16384;
    constexpr DWORD kWinMmAxisHighThreshold = 49152;

    inline void SetButton(InputManager::ButtonStateArray& buttons, libretro::JoypadButton button, bool pressed)
    {
        buttons[static_cast<size_t>(button)] = pressed;
    }

    inline bool HasFlag(WORD mask, WORD flag)
    {
        return (mask & flag) != 0;
    }

    inline bool HasDwordFlag(DWORD mask, DWORD flag)
    {
        return (mask & flag) != 0;
    }
}

InputManager::InputManager()
{
    ClearAll();
}

void InputManager::OnKeyDown(WPARAM virtualKey)
{
    libretro::JoypadButton button = libretro::JoypadButton::B;
    if (!MapVirtualKeyToButton(virtualKey, button)) return;
    m_keyboardStates[static_cast<size_t>(button)] = true;
}

void InputManager::OnKeyUp(WPARAM virtualKey)
{
    libretro::JoypadButton button = libretro::JoypadButton::B;
    if (!MapVirtualKeyToButton(virtualKey, button)) return;
    m_keyboardStates[static_cast<size_t>(button)] = false;
}

void InputManager::ClearAll()
{
    m_keyboardStates.fill(false);
    for (size_t port = 0; port < kMaxPorts; ++port)
    {
        m_xinputPorts[port].buttons.fill(false);
    }
    m_winmmPort.buttons.fill(false);
}

void InputManager::Poll()
{
    for (size_t port = 0; port < kMaxPorts; ++port)
    {
        PollXInputPort(port);
    }

    if (!m_xinputPorts[0].connected)
    {
        PollWinMmFallback();
    }
    else
    {
        m_winmmPort.buttons.fill(false);
    }
}

int16_t InputManager::GetInputState(unsigned int port, unsigned int device, unsigned int index, unsigned int id) const
{
    if (port >= kMaxPorts) return 0;
    if (device != static_cast<unsigned int>(libretro::DeviceType::Joypad)) return 0;
    if (index != 0) return 0;
    if (id >= kButtonCount) return 0;

    if (m_xinputPorts[port].buttons[id]) return 1;

    if (port == 0)
    {
        if (m_keyboardStates[id]) return 1;
        if (m_winmmPort.buttons[id]) return 1;
    }

    return 0;
}

void InputManager::PollXInputPort(size_t portIndex)
{
    PortGamepadStatus& status = m_xinputPorts[portIndex];
    if (!status.connected)
    {
        if (status.retryCounter > 0)
        {
            --status.retryCounter;
            return;
        }
        status.retryCounter = kReconnectIntervalFrames;
    }

    XINPUT_STATE state{};
    DWORD result = XInputGetState(static_cast<DWORD>(portIndex), &state);
    if (result != ERROR_SUCCESS)
    {
        status.connected = false;
        status.buttons.fill(false);
        return;
    }

    status.connected = true;
    status.retryCounter = 0;
    status.buttons.fill(false);

    const XINPUT_GAMEPAD& pad = state.Gamepad;
    WORD w = pad.wButtons;

    bool up = HasFlag(w, XINPUT_GAMEPAD_DPAD_UP) || (pad.sThumbLY > kStickThreshold);
    bool down = HasFlag(w, XINPUT_GAMEPAD_DPAD_DOWN) || (pad.sThumbLY < -kStickThreshold);
    bool left = HasFlag(w, XINPUT_GAMEPAD_DPAD_LEFT) || (pad.sThumbLX < -kStickThreshold);
    bool right = HasFlag(w, XINPUT_GAMEPAD_DPAD_RIGHT) || (pad.sThumbLX > kStickThreshold);

    SetButton(status.buttons, libretro::JoypadButton::Up, up);
    SetButton(status.buttons, libretro::JoypadButton::Down, down);
    SetButton(status.buttons, libretro::JoypadButton::Left, left);
    SetButton(status.buttons, libretro::JoypadButton::Right, right);

    SetButton(status.buttons, libretro::JoypadButton::A, HasFlag(w, XINPUT_GAMEPAD_B));
    SetButton(status.buttons, libretro::JoypadButton::B, HasFlag(w, XINPUT_GAMEPAD_A));
    SetButton(status.buttons, libretro::JoypadButton::X, HasFlag(w, XINPUT_GAMEPAD_Y));
    SetButton(status.buttons, libretro::JoypadButton::Y, HasFlag(w, XINPUT_GAMEPAD_X));
    SetButton(status.buttons, libretro::JoypadButton::L, HasFlag(w, XINPUT_GAMEPAD_LEFT_SHOULDER));
    SetButton(status.buttons, libretro::JoypadButton::R, HasFlag(w, XINPUT_GAMEPAD_RIGHT_SHOULDER));
    SetButton(status.buttons, libretro::JoypadButton::L2, pad.bLeftTrigger >= kTriggerThreshold);
    SetButton(status.buttons, libretro::JoypadButton::R2, pad.bRightTrigger >= kTriggerThreshold);
    SetButton(status.buttons, libretro::JoypadButton::L3, HasFlag(w, XINPUT_GAMEPAD_LEFT_THUMB));
    SetButton(status.buttons, libretro::JoypadButton::R3, HasFlag(w, XINPUT_GAMEPAD_RIGHT_THUMB));
    SetButton(status.buttons, libretro::JoypadButton::Start, HasFlag(w, XINPUT_GAMEPAD_START));
    SetButton(status.buttons, libretro::JoypadButton::Select, HasFlag(w, XINPUT_GAMEPAD_BACK));
}

void InputManager::PollWinMmFallback()
{
    if (!m_winmmPort.connected)
    {
        if (m_winmmPort.retryCounter > 0)
        {
            --m_winmmPort.retryCounter;
            return;
        }
        m_winmmPort.retryCounter = kReconnectIntervalFrames;
    }

    JOYINFOEX joyInfo{};
    joyInfo.dwSize = sizeof(JOYINFOEX);
    joyInfo.dwFlags = JOY_RETURNBUTTONS | JOY_RETURNX | JOY_RETURNY | JOY_RETURNPOV;

    MMRESULT result = joyGetPosEx(JOYSTICKID1, &joyInfo);
    if (result != JOYERR_NOERROR)
    {
        m_winmmPort.connected = false;
        m_winmmPort.buttons.fill(false);
        return;
    }

    m_winmmPort.connected = true;
    m_winmmPort.retryCounter = 0;
    m_winmmPort.buttons.fill(false);

    bool up = joyInfo.dwYpos < kWinMmAxisLowThreshold;
    bool down = joyInfo.dwYpos > kWinMmAxisHighThreshold;
    bool left = joyInfo.dwXpos < kWinMmAxisLowThreshold;
    bool right = joyInfo.dwXpos > kWinMmAxisHighThreshold;

    if (joyInfo.dwPOV != JOY_POVCENTERED && joyInfo.dwPOV <= 36000)
    {
        DWORD pov = joyInfo.dwPOV;
        if (pov >= 31500 || pov <= 4500)
        {
            up = true;
        }
        if (pov >= 4500 && pov <= 13500)
        {
            right = true;
        }
        if (pov >= 13500 && pov <= 22500)
        {
            down = true;
        }
        if (pov >= 22500 && pov <= 31500)
        {
            left = true;
        }
    }

    DWORD b = joyInfo.dwButtons;
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Up, up);
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Down, down);
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Left, left);
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Right, right);

    SetButton(m_winmmPort.buttons, libretro::JoypadButton::B, HasDwordFlag(b, JOY_BUTTON1));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::A, HasDwordFlag(b, JOY_BUTTON2));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Y, HasDwordFlag(b, JOY_BUTTON3));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::X, HasDwordFlag(b, JOY_BUTTON4));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::L, HasDwordFlag(b, JOY_BUTTON5));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::R, HasDwordFlag(b, JOY_BUTTON6));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Select, HasDwordFlag(b, JOY_BUTTON7));
    SetButton(m_winmmPort.buttons, libretro::JoypadButton::Start, HasDwordFlag(b, JOY_BUTTON8));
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
