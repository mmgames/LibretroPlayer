#include "pch.h"
#include "VideoRenderer.h"

#include <cstring>

namespace
{
    constexpr COLORREF kIdleBackgroundColor = RGB(245, 245, 245);
    constexpr COLORREF kIdleTextColor = RGB(45, 45, 45);
    constexpr COLORREF kMutedTextColor = RGB(115, 115, 115);
    constexpr COLORREF kHighlightRowColor = RGB(220, 235, 252);
    constexpr COLORREF kHighlightTextColor = RGB(20, 20, 20);
    constexpr COLORREF kDividerColor = RGB(210, 210, 210);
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

void VideoRenderer::SetIntegerScale(bool integerScale)
{
    m_integerScale = integerScale;
}

bool VideoRenderer::GetIntegerScale() const
{
    return m_integerScale;
}

void VideoRenderer::SetRotation(VideoRotation rotation)
{
    m_rotation = rotation;
}

VideoRotation VideoRenderer::GetRotation() const
{
    return m_rotation;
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

    unsigned int displayWidth = 0;
    unsigned int displayHeight = 0;
    const uint32_t* displayPixels = BuildDisplayPixels(displayWidth, displayHeight);

    RECT destRect = CalculateDestinationRect(clientRect, displayWidth, displayHeight);
    FillLetterbox(hdc, clientRect, destRect);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(displayWidth);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(displayHeight);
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
        static_cast<int>(displayWidth),
        static_cast<int>(displayHeight),
        displayPixels,
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY);
}

const uint32_t* VideoRenderer::BuildDisplayPixels(unsigned int& outWidth, unsigned int& outHeight) const
{
    if (m_rotation == VideoRotation::Deg0)
    {
        outWidth = m_width;
        outHeight = m_height;
        return m_pixels.data();
    }

    size_t requiredPixels = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
    if (m_rotatedPixels.size() != requiredPixels)
    {
        m_rotatedPixels.resize(requiredPixels);
    }

    if (m_rotation == VideoRotation::Deg90)
    {
        outWidth = m_height;
        outHeight = m_width;
        for (unsigned int y = 0; y < m_height; ++y)
        {
            const uint32_t* srcRow = m_pixels.data() + (static_cast<size_t>(y) * m_width);
            unsigned int dstX = m_height - 1 - y;
            for (unsigned int x = 0; x < m_width; ++x)
            {
                m_rotatedPixels[static_cast<size_t>(x) * outWidth + dstX] = srcRow[x];
            }
        }
        return m_rotatedPixels.data();
    }

    if (m_rotation == VideoRotation::Deg180)
    {
        outWidth = m_width;
        outHeight = m_height;
        for (unsigned int y = 0; y < m_height; ++y)
        {
            const uint32_t* srcRow = m_pixels.data() + (static_cast<size_t>(y) * m_width);
            uint32_t* dstRow = m_rotatedPixels.data() + (static_cast<size_t>(m_height - 1 - y) * outWidth);
            for (unsigned int x = 0; x < m_width; ++x)
            {
                dstRow[m_width - 1 - x] = srcRow[x];
            }
        }
        return m_rotatedPixels.data();
    }

    outWidth = m_height;
    outHeight = m_width;
    for (unsigned int y = 0; y < m_height; ++y)
    {
        const uint32_t* srcRow = m_pixels.data() + (static_cast<size_t>(y) * m_width);
        for (unsigned int x = 0; x < m_width; ++x)
        {
            unsigned int dstY = m_width - 1 - x;
            m_rotatedPixels[static_cast<size_t>(dstY) * outWidth + y] = srcRow[x];
        }
    }
    return m_rotatedPixels.data();
}

RECT VideoRenderer::CalculateDestinationRect(const RECT& clientRect, unsigned int frameWidth, unsigned int frameHeight) const
{
    int clientWidth = clientRect.right - clientRect.left;
    int clientHeight = clientRect.bottom - clientRect.top;
    if (clientWidth <= 0 || clientHeight <= 0) return clientRect;

    if (m_integerScale && frameWidth > 0 && frameHeight > 0)
    {
        int scaleX = clientWidth / static_cast<int>(frameWidth);
        int scaleY = clientHeight / static_cast<int>(frameHeight);
        int scale = scaleX;
        if (scaleY < scale)
        {
            scale = scaleY;
        }
        if (scale >= 1)
        {
            int drawWidth = static_cast<int>(frameWidth) * scale;
            int drawHeight = static_cast<int>(frameHeight) * scale;
            int offsetX = clientRect.left + (clientWidth - drawWidth) / 2;
            int offsetY = clientRect.top + (clientHeight - drawHeight) / 2;

            RECT result{};
            result.left = offsetX;
            result.top = offsetY;
            result.right = offsetX + drawWidth;
            result.bottom = offsetY + drawHeight;
            return result;
        }
    }

    if (!m_keepAspectRatio) return clientRect;

    float targetAspect = m_aspectRatio;
    if (targetAspect <= 0.0f && m_height > 0)
    {
        targetAspect = static_cast<float>(m_width) / static_cast<float>(m_height);
    }
    if (targetAspect <= 0.0f) return clientRect;

    if (m_rotation == VideoRotation::Deg90 || m_rotation == VideoRotation::Deg270)
    {
        targetAspect = 1.0f / targetAspect;
    }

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

void VideoRenderer::RenderGamepadMappingScreen(
    HDC hdc,
    const RECT& clientRect,
    const std::wstring& titleText,
    const std::wstring& hintText,
    const std::vector<GamepadMappingRow>& rows) const
{
    FillRect(hdc, &clientRect, m_idleBackgroundBrush);

    int width = clientRect.right - clientRect.left;
    int height = clientRect.bottom - clientRect.top;
    if (width <= 0 || height <= 0) return;

    constexpr int kHorizontalPadding = 28;
    constexpr int kTopPadding = 20;
    constexpr int kBottomPadding = 16;
    constexpr int kHeaderHeight = 46;
    constexpr int kMaxRowHeight = 28;
    constexpr int kMinRowHeight = 16;

    HGDIOBJ oldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(hdc, TRANSPARENT);

    RECT titleRect = {
        clientRect.left + kHorizontalPadding,
        clientRect.top + kTopPadding,
        clientRect.right - kHorizontalPadding,
        clientRect.top + kTopPadding + 22
    };
    SetTextColor(hdc, kHighlightTextColor);
    DrawTextW(hdc, titleText.c_str(), static_cast<int>(titleText.size()), &titleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT hintRect = {
        clientRect.left + kHorizontalPadding,
        titleRect.bottom + 2,
        clientRect.right - kHorizontalPadding,
        titleRect.bottom + 22
    };
    SetTextColor(hdc, kMutedTextColor);
    DrawTextW(hdc, hintText.c_str(), static_cast<int>(hintText.size()), &hintRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    int listTop = clientRect.top + kTopPadding + kHeaderHeight;
    int listBottom = clientRect.bottom - kBottomPadding;

    HPEN dividerPen = CreatePen(PS_SOLID, 1, kDividerColor);
    HGDIOBJ oldPen = SelectObject(hdc, dividerPen);
    MoveToEx(hdc, clientRect.left + kHorizontalPadding, listTop - 4, nullptr);
    LineTo(hdc, clientRect.right - kHorizontalPadding, listTop - 4);
    SelectObject(hdc, oldPen);
    DeleteObject(dividerPen);

    if (rows.empty() || listBottom <= listTop)
    {
        SelectObject(hdc, oldFont);
        return;
    }

    int availableHeight = listBottom - listTop;
    int rowHeight = availableHeight / static_cast<int>(rows.size());
    if (rowHeight > kMaxRowHeight)
    {
        rowHeight = kMaxRowHeight;
    }
    if (rowHeight < kMinRowHeight)
    {
        rowHeight = kMinRowHeight;
    }

    HBRUSH highlightBrush = CreateSolidBrush(kHighlightRowColor);

    int contentLeft = clientRect.left + kHorizontalPadding;
    int contentRight = clientRect.right - kHorizontalPadding;
    int valueColumnLeft = contentLeft + (contentRight - contentLeft) / 2;

    for (size_t i = 0; i < rows.size(); ++i)
    {
        const GamepadMappingRow& row = rows[i];
        int rowTop = listTop + static_cast<int>(i) * rowHeight;
        int rowBottom = rowTop + rowHeight;
        if (rowTop >= listBottom) break;

        RECT rowRect = { contentLeft, rowTop, contentRight, rowBottom };
        if (row.isCurrent)
        {
            FillRect(hdc, &rowRect, highlightBrush);
            SetTextColor(hdc, kHighlightTextColor);
        }
        else if (row.isAssigned)
        {
            SetTextColor(hdc, kIdleTextColor);
        }
        else
        {
            SetTextColor(hdc, kMutedTextColor);
        }

        std::wstring labelText = row.buttonLabel;
        if (row.isCurrent)
        {
            labelText = L"> " + labelText;
        }
        else
        {
            labelText = L"  " + labelText;
        }

        RECT labelRect = { contentLeft + 6, rowTop, valueColumnLeft - 8, rowBottom };
        DrawTextW(hdc, labelText.c_str(), static_cast<int>(labelText.size()), &labelRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        RECT valueRect = { valueColumnLeft, rowTop, contentRight - 6, rowBottom };
        DrawTextW(hdc, row.assignedLabel.c_str(), static_cast<int>(row.assignedLabel.size()), &valueRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    DeleteObject(highlightBrush);
    SelectObject(hdc, oldFont);
}
