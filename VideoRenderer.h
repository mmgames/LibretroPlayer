#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

#include "LibretroApi.h"

enum class VideoRotation
{
    Deg0,
    Deg90,
    Deg180,
    Deg270,
};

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
    void SetRotation(VideoRotation rotation);
    VideoRotation GetRotation() const;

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
    RECT CalculateDestinationRect(const RECT& clientRect, unsigned int frameWidth, unsigned int frameHeight) const;
    const uint32_t* BuildDisplayPixels(unsigned int& outWidth, unsigned int& outHeight) const;
    void FillLetterbox(HDC hdc, const RECT& clientRect, const RECT& destRect) const;
    void RenderIdleScreen(HDC hdc, const RECT& clientRect, const std::wstring& statusText) const;

    std::vector<uint32_t> m_pixels;
    mutable std::vector<uint32_t> m_rotatedPixels;
    unsigned int m_width = 0;
    unsigned int m_height = 0;
    float m_aspectRatio = 0.0f;
    bool m_keepAspectRatio = true;
    bool m_integerScale = false;
    VideoRotation m_rotation = VideoRotation::Deg0;

    HBRUSH m_idleBackgroundBrush = nullptr;
    HBRUSH m_gameBackgroundBrush = nullptr;
};
