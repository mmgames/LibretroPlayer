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

    inline void SetRawInput(InputManager::RawGamepadState& raw, GamepadInput input, bool pressed)
    {
        raw[static_cast<size_t>(input)] = pressed;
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
    m_gamepadMapping = GetDefaultGamepadMapping();
    ClearAll();
}

InputManager::GamepadMapping InputManager::GetDefaultGamepadMapping()
{
    GamepadMapping mapping{};
    mapping.fill(GamepadInput::None);

    mapping[static_cast<size_t>(libretro::JoypadButton::Up)] = GamepadInput::DpadUp;
    mapping[static_cast<size_t>(libretro::JoypadButton::Down)] = GamepadInput::DpadDown;
    mapping[static_cast<size_t>(libretro::JoypadButton::Left)] = GamepadInput::DpadLeft;
    mapping[static_cast<size_t>(libretro::JoypadButton::Right)] = GamepadInput::DpadRight;

    mapping[static_cast<size_t>(libretro::JoypadButton::A)] = GamepadInput::ButtonB;
    mapping[static_cast<size_t>(libretro::JoypadButton::B)] = GamepadInput::ButtonA;
    mapping[static_cast<size_t>(libretro::JoypadButton::X)] = GamepadInput::ButtonY;
    mapping[static_cast<size_t>(libretro::JoypadButton::Y)] = GamepadInput::ButtonX;
    mapping[static_cast<size_t>(libretro::JoypadButton::L)] = GamepadInput::LeftShoulder;
    mapping[static_cast<size_t>(libretro::JoypadButton::R)] = GamepadInput::RightShoulder;
    mapping[static_cast<size_t>(libretro::JoypadButton::L2)] = GamepadInput::LeftTrigger;
    mapping[static_cast<size_t>(libretro::JoypadButton::R2)] = GamepadInput::RightTrigger;
    mapping[static_cast<size_t>(libretro::JoypadButton::L3)] = GamepadInput::LeftThumb;
    mapping[static_cast<size_t>(libretro::JoypadButton::R3)] = GamepadInput::RightThumb;
    mapping[static_cast<size_t>(libretro::JoypadButton::Start)] = GamepadInput::Start;
    mapping[static_cast<size_t>(libretro::JoypadButton::Select)] = GamepadInput::Back;

    return mapping;
}

void InputManager::SetGamepadMapping(const GamepadMapping& mapping)
{
    m_gamepadMapping = mapping;
}

const InputManager::GamepadMapping& InputManager::GetGamepadMapping() const
{
    return m_gamepadMapping;
}

void InputManager::PollRawGamepadState(RawGamepadState& outState) const
{
    outState.fill(false);

    XINPUT_STATE state{};
    if (XInputGetState(0, &state) == ERROR_SUCCESS)
    {
        ReadXInputRawState(state.Gamepad, outState);
        return;
    }

    JOYINFOEX joyInfo{};
    joyInfo.dwSize = sizeof(JOYINFOEX);
    joyInfo.dwFlags = JOY_RETURNBUTTONS | JOY_RETURNX | JOY_RETURNY | JOY_RETURNPOV;
    if (joyGetPosEx(JOYSTICKID1, &joyInfo) == JOYERR_NOERROR)
    {
        ReadWinMmRawState(joyInfo, outState);
    }
}

const WCHAR* InputManager::GetGamepadInputName(GamepadInput input)
{
    switch (input)
    {
    case GamepadInput::DpadUp: return L"DpadUp";
    case GamepadInput::DpadDown: return L"DpadDown";
    case GamepadInput::DpadLeft: return L"DpadLeft";
    case GamepadInput::DpadRight: return L"DpadRight";
    case GamepadInput::ButtonA: return L"ButtonA";
    case GamepadInput::ButtonB: return L"ButtonB";
    case GamepadInput::ButtonX: return L"ButtonX";
    case GamepadInput::ButtonY: return L"ButtonY";
    case GamepadInput::LeftShoulder: return L"LeftShoulder";
    case GamepadInput::RightShoulder: return L"RightShoulder";
    case GamepadInput::LeftTrigger: return L"LeftTrigger";
    case GamepadInput::RightTrigger: return L"RightTrigger";
    case GamepadInput::LeftThumb: return L"LeftThumb";
    case GamepadInput::RightThumb: return L"RightThumb";
    case GamepadInput::Start: return L"Start";
    case GamepadInput::Back: return L"Back";
    default: return L"None";
    }
}

bool InputManager::ParseGamepadInputName(const std::wstring& name, GamepadInput& outInput)
{
    for (unsigned int i = 0; i < static_cast<unsigned int>(GamepadInput::Count); ++i)
    {
        GamepadInput candidate = static_cast<GamepadInput>(i);
        if (name == GetGamepadInputName(candidate))
        {
            outInput = candidate;
            return true;
        }
    }
    return false;
}

const WCHAR* InputManager::GetJoypadButtonKeyName(libretro::JoypadButton button)
{
    switch (button)
    {
    case libretro::JoypadButton::B: return L"B";
    case libretro::JoypadButton::Y: return L"Y";
    case libretro::JoypadButton::Select: return L"Select";
    case libretro::JoypadButton::Start: return L"Start";
    case libretro::JoypadButton::Up: return L"Up";
    case libretro::JoypadButton::Down: return L"Down";
    case libretro::JoypadButton::Left: return L"Left";
    case libretro::JoypadButton::Right: return L"Right";
    case libretro::JoypadButton::A: return L"A";
    case libretro::JoypadButton::X: return L"X";
    case libretro::JoypadButton::L: return L"L";
    case libretro::JoypadButton::R: return L"R";
    case libretro::JoypadButton::L2: return L"L2";
    case libretro::JoypadButton::R2: return L"R2";
    case libretro::JoypadButton::L3: return L"L3";
    case libretro::JoypadButton::R3: return L"R3";
    default: return L"Unknown";
    }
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

void InputManager::ReadXInputRawState(const XINPUT_GAMEPAD& pad, RawGamepadState& outState)
{
    outState.fill(false);
    WORD w = pad.wButtons;

    bool up = HasFlag(w, XINPUT_GAMEPAD_DPAD_UP) || (pad.sThumbLY > kStickThreshold);
    bool down = HasFlag(w, XINPUT_GAMEPAD_DPAD_DOWN) || (pad.sThumbLY < -kStickThreshold);
    bool left = HasFlag(w, XINPUT_GAMEPAD_DPAD_LEFT) || (pad.sThumbLX < -kStickThreshold);
    bool right = HasFlag(w, XINPUT_GAMEPAD_DPAD_RIGHT) || (pad.sThumbLX > kStickThreshold);

    SetRawInput(outState, GamepadInput::DpadUp, up);
    SetRawInput(outState, GamepadInput::DpadDown, down);
    SetRawInput(outState, GamepadInput::DpadLeft, left);
    SetRawInput(outState, GamepadInput::DpadRight, right);

    SetRawInput(outState, GamepadInput::ButtonA, HasFlag(w, XINPUT_GAMEPAD_A));
    SetRawInput(outState, GamepadInput::ButtonB, HasFlag(w, XINPUT_GAMEPAD_B));
    SetRawInput(outState, GamepadInput::ButtonX, HasFlag(w, XINPUT_GAMEPAD_X));
    SetRawInput(outState, GamepadInput::ButtonY, HasFlag(w, XINPUT_GAMEPAD_Y));
    SetRawInput(outState, GamepadInput::LeftShoulder, HasFlag(w, XINPUT_GAMEPAD_LEFT_SHOULDER));
    SetRawInput(outState, GamepadInput::RightShoulder, HasFlag(w, XINPUT_GAMEPAD_RIGHT_SHOULDER));
    SetRawInput(outState, GamepadInput::LeftTrigger, pad.bLeftTrigger >= kTriggerThreshold);
    SetRawInput(outState, GamepadInput::RightTrigger, pad.bRightTrigger >= kTriggerThreshold);
    SetRawInput(outState, GamepadInput::LeftThumb, HasFlag(w, XINPUT_GAMEPAD_LEFT_THUMB));
    SetRawInput(outState, GamepadInput::RightThumb, HasFlag(w, XINPUT_GAMEPAD_RIGHT_THUMB));
    SetRawInput(outState, GamepadInput::Start, HasFlag(w, XINPUT_GAMEPAD_START));
    SetRawInput(outState, GamepadInput::Back, HasFlag(w, XINPUT_GAMEPAD_BACK));
}

void InputManager::ReadWinMmRawState(const JOYINFOEX& joyInfo, RawGamepadState& outState)
{
    outState.fill(false);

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
    SetRawInput(outState, GamepadInput::DpadUp, up);
    SetRawInput(outState, GamepadInput::DpadDown, down);
    SetRawInput(outState, GamepadInput::DpadLeft, left);
    SetRawInput(outState, GamepadInput::DpadRight, right);

    SetRawInput(outState, GamepadInput::ButtonA, HasDwordFlag(b, JOY_BUTTON1));
    SetRawInput(outState, GamepadInput::ButtonB, HasDwordFlag(b, JOY_BUTTON2));
    SetRawInput(outState, GamepadInput::ButtonX, HasDwordFlag(b, JOY_BUTTON3));
    SetRawInput(outState, GamepadInput::ButtonY, HasDwordFlag(b, JOY_BUTTON4));
    SetRawInput(outState, GamepadInput::LeftShoulder, HasDwordFlag(b, JOY_BUTTON5));
    SetRawInput(outState, GamepadInput::RightShoulder, HasDwordFlag(b, JOY_BUTTON6));
    SetRawInput(outState, GamepadInput::Back, HasDwordFlag(b, JOY_BUTTON7));
    SetRawInput(outState, GamepadInput::Start, HasDwordFlag(b, JOY_BUTTON8));
    SetRawInput(outState, GamepadInput::LeftTrigger, HasDwordFlag(b, JOY_BUTTON9));
    SetRawInput(outState, GamepadInput::RightTrigger, HasDwordFlag(b, JOY_BUTTON10));
    SetRawInput(outState, GamepadInput::LeftThumb, HasDwordFlag(b, JOY_BUTTON11));
    SetRawInput(outState, GamepadInput::RightThumb, HasDwordFlag(b, JOY_BUTTON12));
}

void InputManager::ApplyMapping(const RawGamepadState& rawState, ButtonStateArray& outButtons) const
{
    outButtons.fill(false);
    for (size_t buttonIndex = 0; buttonIndex < kButtonCount; ++buttonIndex)
    {
        GamepadInput mappedInput = m_gamepadMapping[buttonIndex];
        size_t rawIndex = static_cast<size_t>(mappedInput);
        if (mappedInput == GamepadInput::None || rawIndex >= kGamepadInputCount) continue;
        if (rawState[rawIndex])
        {
            outButtons[buttonIndex] = true;
        }
    }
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

    RawGamepadState rawState{};
    ReadXInputRawState(state.Gamepad, rawState);
    ApplyMapping(rawState, status.buttons);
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

    RawGamepadState rawState{};
    ReadWinMmRawState(joyInfo, rawState);
    ApplyMapping(rawState, m_winmmPort.buttons);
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
