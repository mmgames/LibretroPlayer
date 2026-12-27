#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

#include "LibretroApi.h"

struct GamepadMappingRow
{
    std::wstring buttonLabel;
    std::wstring assignedLabel;
    bool isCurrent = false;
    bool isAssigned = false;
};

class VideoRenderer
{
public:
    VideoRenderer();
    ~VideoRenderer();

    VideoRenderer(const VideoRenderer&) = delete;
    VideoRenderer& operator=(const VideoRenderer&) = delete;

    void SetGeometry(const libretro::GameGeometry& geometry);
    void SetKeepAspectRatio(bool keepAspectRatio);
    bool GetKeepAspectRatio() const;
    void SetIntegerScale(bool integerScale);
    bool GetIntegerScale() const;

    void UpdateFrame(const void* data, unsigned int width, unsigned int height, size_t pitch, libretro::PixelFormat format);
    void ClearFrame();
    bool HasFrame() const;

    void Render(HDC hdc, const RECT& clientRect, const std::wstring& statusText) const;
    void RenderGamepadMappingScreen(
        HDC hdc,
        const RECT& clientRect,
        const std::wstring& titleText,
        const std::wstring& hintText,
        const std::vector<GamepadMappingRow>& rows) const;

private:
    RECT CalculateDestinationRect(const RECT& clientRect) const;
    void FillLetterbox(HDC hdc, const RECT& clientRect, const RECT& destRect) const;
    void RenderIdleScreen(HDC hdc, const RECT& clientRect, const std::wstring& statusText) const;

    std::vector<uint32_t> m_pixels;
    unsigned int m_width = 0;
    unsigned int m_height = 0;
    float m_aspectRatio = 0.0f;
    bool m_keepAspectRatio = true;
    bool m_integerScale = false;

    HBRUSH m_idleBackgroundBrush = nullptr;
    HBRUSH m_gameBackgroundBrush = nullptr;
};
