#include "pch.h"
#include "VideoRenderer.h"

#include <cstring>

namespace
{
    constexpr COLORREF kIdleBackgroundColor = RGB(245, 245, 245);
    constexpr COLORREF kIdleTextColor = RGB(45, 45, 45);
    constexpr COLORREF kGameBackgroundColor = RGB(0, 0, 0);

    inline uint32_t ConvertRgb565ToXrgb8888(uint16_t pixel)
    {
        uint32_t r = (pixel >> 11) & 0x1F;
        uint32_t g = (pixel >> 5) & 0x3F;
        uint32_t b = pixel & 0x1F;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        return (r << 16) | (g << 8) | b;
    }

    inline uint32_t ConvertRgb01555ToXrgb8888(uint16_t pixel)
    {
        uint32_t r = (pixel >> 10) & 0x1F;
        uint32_t g = (pixel >> 5) & 0x1F;
        uint32_t b = pixel & 0x1F;
        r = (r << 3) | (r >> 2);
        g = (g << 3) | (g >> 2);
        b = (b << 3) | (b >> 2);
        return (r << 16) | (g << 8) | b;
    }
}

VideoRenderer::VideoRenderer()
{
    m_idleBackgroundBrush = CreateSolidBrush(kIdleBackgroundColor);
    m_gameBackgroundBrush = CreateSolidBrush(kGameBackgroundColor);
}

VideoRenderer::~VideoRenderer()
{
    if (m_idleBackgroundBrush != nullptr)
    {
        DeleteObject(m_idleBackgroundBrush);
        m_idleBackgroundBrush = nullptr;
    }
    if (m_gameBackgroundBrush != nullptr)
    {
        DeleteObject(m_gameBackgroundBrush);
        m_gameBackgroundBrush = nullptr;
    }
}

void VideoRenderer::SetGeometry(const libretro::GameGeometry& geometry)
{
    if (geometry.aspectRatio > 0.0f)
    {
        m_aspectRatio = geometry.aspectRatio;
    }
    else if (geometry.baseWidth > 0 && geometry.baseHeight > 0)
    {
        m_aspectRatio = static_cast<float>(geometry.baseWidth) / static_cast<float>(geometry.baseHeight);
    }
    else
    {
        m_aspectRatio = 4.0f / 3.0f;
    }
}

void VideoRenderer::SetKeepAspectRatio(bool keepAspectRatio)
{
    m_keepAspectRatio = keepAspectRatio;
}

bool VideoRenderer::GetKeepAspectRatio() const
{
    return m_keepAspectRatio;
}

void VideoRenderer::UpdateFrame(const void* data, unsigned int width, unsigned int height, size_t pitch, libretro::PixelFormat format)
{
    if (data == nullptr || width == 0 || height == 0) return;

    size_t requiredPixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (m_pixels.size() != requiredPixels)
    {
        m_pixels.resize(requiredPixels);
    }

    m_width = width;
    m_height = height;

    const uint8_t* srcBytes = static_cast<const uint8_t*>(data);

    if (format == libretro::PixelFormat::XRGB8888)
    {
        size_t rowBytes = static_cast<size_t>(width) * sizeof(uint32_t);
        if (pitch == rowBytes)
        {
            std::memcpy(m_pixels.data(), srcBytes, rowBytes * static_cast<size_t>(height));
            return;
        }

        for (unsigned int y = 0; y < height; ++y)
        {
            uint32_t* dstRow = m_pixels.data() + (static_cast<size_t>(y) * width);
            const uint8_t* srcRow = srcBytes + (static_cast<size_t>(y) * pitch);
            std::memcpy(dstRow, srcRow, rowBytes);
        }
        return;
    }

    if (format == libretro::PixelFormat::RGB565)
    {
        for (unsigned int y = 0; y < height; ++y)
        {
            uint32_t* dstRow = m_pixels.data() + (static_cast<size_t>(y) * width);
            const uint16_t* srcRow = reinterpret_cast<const uint16_t*>(srcBytes + (static_cast<size_t>(y) * pitch));
            for (unsigned int x = 0; x < width; ++x)
            {
                dstRow[x] = ConvertRgb565ToXrgb8888(srcRow[x]);
            }
        }
        return;
    }

    for (unsigned int y = 0; y < height; ++y)
    {
        uint32_t* dstRow = m_pixels.data() + (static_cast<size_t>(y) * width);
        const uint16_t* srcRow = reinterpret_cast<const uint16_t*>(srcBytes + (static_cast<size_t>(y) * pitch));
        for (unsigned int x = 0; x < width; ++x)
        {
            dstRow[x] = ConvertRgb01555ToXrgb8888(srcRow[x]);
        }
    }
}

void VideoRenderer::ClearFrame()
{
    m_pixels.clear();
    m_width = 0;
    m_height = 0;
}

bool VideoRenderer::HasFrame() const
{
    return m_width > 0 && m_height > 0 && !m_pixels.empty();
}

void VideoRenderer::Render(HDC hdc, const RECT& clientRect, const std::wstring& statusText) const
{
    if (!HasFrame())
    {
        RenderIdleScreen(hdc, clientRect, statusText);
        return;
    }

    RECT destRect = CalculateDestinationRect(clientRect);
    FillLetterbox(hdc, clientRect, destRect);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(m_width);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(m_height);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(hdc, COLORONCOLOR);
    StretchDIBits(
        hdc,
        destRect.left,
        destRect.top,
        destRect.right - destRect.left,
        destRect.bottom - destRect.top,
        0,
        0,
        static_cast<int>(m_width),
        static_cast<int>(m_height),
        m_pixels.data(),
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY);
}

RECT VideoRenderer::CalculateDestinationRect(const RECT& clientRect) const
{
    int clientWidth = clientRect.right - clientRect.left;
    int clientHeight = clientRect.bottom - clientRect.top;
    if (clientWidth <= 0 || clientHeight <= 0) return clientRect;

    if (!m_keepAspectRatio) return clientRect;

    float targetAspect = m_aspectRatio;
    if (targetAspect <= 0.0f && m_height > 0)
    {
        targetAspect = static_cast<float>(m_width) / static_cast<float>(m_height);
    }
    if (targetAspect <= 0.0f) return clientRect;

    float windowAspect = static_cast<float>(clientWidth) / static_cast<float>(clientHeight);
    int drawWidth = clientWidth;
    int drawHeight = clientHeight;

    if (windowAspect > targetAspect)
    {
        drawWidth = static_cast<int>(static_cast<float>(clientHeight) * targetAspect + 0.5f);
    }
    else
    {
        drawHeight = static_cast<int>(static_cast<float>(clientWidth) / targetAspect + 0.5f);
    }

    if (drawWidth < 1)
    {
        drawWidth = 1;
    }
    if (drawHeight < 1)
    {
        drawHeight = 1;
    }

    int offsetX = clientRect.left + (clientWidth - drawWidth) / 2;
    int offsetY = clientRect.top + (clientHeight - drawHeight) / 2;

    RECT result{};
    result.left = offsetX;
    result.top = offsetY;
    result.right = offsetX + drawWidth;
    result.bottom = offsetY + drawHeight;
    return result;
}

void VideoRenderer::FillLetterbox(HDC hdc, const RECT& clientRect, const RECT& destRect) const
{
    if (destRect.top > clientRect.top)
    {
        RECT topBar = { clientRect.left, clientRect.top, clientRect.right, destRect.top };
        FillRect(hdc, &topBar, m_gameBackgroundBrush);
    }
    if (destRect.bottom < clientRect.bottom)
    {
        RECT bottomBar = { clientRect.left, destRect.bottom, clientRect.right, clientRect.bottom };
        FillRect(hdc, &bottomBar, m_gameBackgroundBrush);
    }
    if (destRect.left > clientRect.left)
    {
        RECT leftBar = { clientRect.left, destRect.top, destRect.left, destRect.bottom };
        FillRect(hdc, &leftBar, m_gameBackgroundBrush);
    }
    if (destRect.right < clientRect.right)
    {
        RECT rightBar = { destRect.right, destRect.top, clientRect.right, destRect.bottom };
        FillRect(hdc, &rightBar, m_gameBackgroundBrush);
    }
}

void VideoRenderer::RenderIdleScreen(HDC hdc, const RECT& clientRect, const std::wstring& statusText) const
{
    FillRect(hdc, &clientRect, m_idleBackgroundBrush);

    if (statusText.empty()) return;

    HGDIOBJ oldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, kIdleTextColor);

    RECT textRect = clientRect;
    DrawTextW(hdc, statusText.c_str(), static_cast<int>(statusText.size()), &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
}
