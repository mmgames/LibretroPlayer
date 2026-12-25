#include "pch.h"
#include "AudioOutput.h"

#include <audioclient.h>
#include <mmdeviceapi.h>

#pragma comment(lib, "ole32.lib")

namespace
{
    constexpr size_t kRingCapacityFrames = 16384;
    constexpr REFERENCE_TIME kBufferDuration100Ns = 800000; // 80ms
    constexpr float kInt16ToFloatScale = 1.0f / 32768.0f;

    constexpr GUID kSubFormatPcm = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
    constexpr GUID kSubFormatIeeeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

    AudioSampleFormat DetectSampleFormat(const WAVEFORMATEX* format)
    {
        if (format == nullptr) return AudioSampleFormat::Unknown;

        if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && format->wBitsPerSample == 32)
        {
            return AudioSampleFormat::Float32;
        }
        if (format->wFormatTag == WAVE_FORMAT_PCM && format->wBitsPerSample == 16)
        {
            return AudioSampleFormat::Int16;
        }
        if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22)
        {
            const WAVEFORMATEXTENSIBLE* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
            if (IsEqualGUID(ext->SubFormat, kSubFormatIeeeFloat) && format->wBitsPerSample == 32)
            {
                return AudioSampleFormat::Float32;
            }
            if (IsEqualGUID(ext->SubFormat, kSubFormatPcm) && format->wBitsPerSample == 16)
            {
                return AudioSampleFormat::Int16;
            }
        }
        return AudioSampleFormat::Unknown;
    }

    int16_t InterpolateSample(int16_t a, int16_t b, double t)
    {
        double value = static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t;
        if (value > 32767.0) return 32767;
        if (value < -32768.0) return -32768;
        return static_cast<int16_t>(value);
    }
}

AudioOutput::AudioOutput()
{
    m_ringBuffer.resize(kRingCapacityFrames);
}

AudioOutput::~AudioOutput()
{
    Stop();
}

bool AudioOutput::Start(double inputSampleRate)
{
    Stop();

    if (inputSampleRate <= 0.0)
    {
        m_inputSampleRate = 44100.0;
    }
    else
    {
        m_inputSampleRate = inputSampleRate;
    }

    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator),
        reinterpret_cast<void**>(&m_enumerator));
    if (FAILED(hr) || m_enumerator == nullptr)
    {
        ReleaseWasapi();
        return false;
    }

    hr = m_enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_device);
    if (FAILED(hr) || m_device == nullptr)
    {
        ReleaseWasapi();
        return false;
    }

    hr = m_device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&m_audioClient));
    if (FAILED(hr) || m_audioClient == nullptr)
    {
        ReleaseWasapi();
        return false;
    }

    WAVEFORMATEX* mixFormat = nullptr;
    hr = m_audioClient->GetMixFormat(&mixFormat);
    if (FAILED(hr) || mixFormat == nullptr)
    {
        ReleaseWasapi();
        return false;
    }

    m_outputFormat = DetectSampleFormat(mixFormat);
    m_outputSampleRate = mixFormat->nSamplesPerSec;
    m_outputChannels = mixFormat->nChannels;

    if (m_outputFormat == AudioSampleFormat::Unknown || m_outputSampleRate == 0 || m_outputChannels == 0)
    {
        CoTaskMemFree(mixFormat);
        ReleaseWasapi();
        return false;
    }

    hr = m_audioClient->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        0,
        kBufferDuration100Ns,
        0,
        mixFormat,
        nullptr);
    CoTaskMemFree(mixFormat);

    if (FAILED(hr))
    {
        ReleaseWasapi();
        return false;
    }

    hr = m_audioClient->GetBufferSize(&m_bufferFrameCount);
    if (FAILED(hr) || m_bufferFrameCount == 0)
    {
        ReleaseWasapi();
        return false;
    }

    hr = m_audioClient->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&m_renderClient));
    if (FAILED(hr) || m_renderClient == nullptr)
    {
        ReleaseWasapi();
        return false;
    }

    m_ringReadPos = 0;
    m_ringWritePos = 0;
    m_ringCount = 0;
    m_resamplePhase = 0.0;
    m_prevInputFrame = StereoFrame{};
    m_hasPrevInputFrame = false;

    hr = m_audioClient->Start();
    if (FAILED(hr))
    {
        ReleaseWasapi();
        return false;
    }

    m_isStarted = true;
    m_isPaused = false;
    return true;
}

void AudioOutput::Stop()
{
    if (m_audioClient != nullptr && m_isStarted)
    {
        m_audioClient->Stop();
    }
    ReleaseWasapi();
    m_ringReadPos = 0;
    m_ringWritePos = 0;
    m_ringCount = 0;
    m_resamplePhase = 0.0;
    m_hasPrevInputFrame = false;
    m_isStarted = false;
    m_isPaused = false;
}

void AudioOutput::Pause()
{
    if (!m_isStarted || m_isPaused || m_audioClient == nullptr) return;
    m_audioClient->Stop();
    m_isPaused = true;
}

void AudioOutput::Resume()
{
    if (!m_isStarted || !m_isPaused || m_audioClient == nullptr) return;
    m_audioClient->Start();
    m_isPaused = false;
}

void AudioOutput::PushSamples(const int16_t* stereoSamples, size_t frameCount)
{
    if (!m_isStarted || m_isPaused || stereoSamples == nullptr || frameCount == 0) return;

    double step = m_inputSampleRate / static_cast<double>(m_outputSampleRate);
    double diff = m_inputSampleRate - static_cast<double>(m_outputSampleRate);
    if (diff < 0.0)
    {
        diff = -diff;
    }

    if (diff < 1.0)
    {
        for (size_t i = 0; i < frameCount; ++i)
        {
            WriteRingFrame(stereoSamples[i * 2], stereoSamples[i * 2 + 1]);
        }
        return;
    }

    for (size_t i = 0; i < frameCount; ++i)
    {
        StereoFrame currentFrame{};
        currentFrame.left = stereoSamples[i * 2];
        currentFrame.right = stereoSamples[i * 2 + 1];

        if (!m_hasPrevInputFrame)
        {
            m_prevInputFrame = currentFrame;
            m_hasPrevInputFrame = true;
            m_resamplePhase = 0.0;
            continue;
        }

        while (m_resamplePhase < 1.0)
        {
            int16_t left = InterpolateSample(m_prevInputFrame.left, currentFrame.left, m_resamplePhase);
            int16_t right = InterpolateSample(m_prevInputFrame.right, currentFrame.right, m_resamplePhase);
            WriteRingFrame(left, right);
            m_resamplePhase += step;
        }

        m_resamplePhase -= 1.0;
        m_prevInputFrame = currentFrame;
    }
}

void AudioOutput::Flush()
{
    if (!m_isStarted || m_isPaused || m_audioClient == nullptr || m_renderClient == nullptr) return;

    size_t buffered = GetRingCount();
    if (buffered == 0) return;

    UINT32 padding = 0;
    HRESULT hr = m_audioClient->GetCurrentPadding(&padding);
    if (FAILED(hr)) return;

    if (padding >= m_bufferFrameCount) return;
    UINT32 available = m_bufferFrameCount - padding;

    UINT32 framesToWrite = static_cast<UINT32>(buffered);
    if (framesToWrite > available)
    {
        framesToWrite = available;
    }
    if (framesToWrite == 0) return;

    BYTE* destBytes = nullptr;
    hr = m_renderClient->GetBuffer(framesToWrite, &destBytes);
    if (FAILED(hr) || destBytes == nullptr) return;

    if (m_outputFormat == AudioSampleFormat::Float32)
    {
        float* dest = reinterpret_cast<float*>(destBytes);
        for (UINT32 i = 0; i < framesToWrite; ++i)
        {
            StereoFrame frame = ReadRingFrame();
            float left = static_cast<float>(frame.left) * kInt16ToFloatScale;
            float right = static_cast<float>(frame.right) * kInt16ToFloatScale;

            if (m_outputChannels == 1)
            {
                dest[i] = (left + right) * 0.5f;
            }
            else
            {
                size_t base = static_cast<size_t>(i) * m_outputChannels;
                dest[base] = left;
                dest[base + 1] = right;
                for (uint16_t ch = 2; ch < m_outputChannels; ++ch)
                {
                    dest[base + ch] = 0.0f;
                }
            }
        }
    }
    else if (m_outputFormat == AudioSampleFormat::Int16)
    {
        int16_t* dest = reinterpret_cast<int16_t*>(destBytes);
        for (UINT32 i = 0; i < framesToWrite; ++i)
        {
            StereoFrame frame = ReadRingFrame();
            if (m_outputChannels == 1)
            {
                int32_t mixed = (static_cast<int32_t>(frame.left) + static_cast<int32_t>(frame.right)) / 2;
                dest[i] = static_cast<int16_t>(mixed);
            }
            else
            {
                size_t base = static_cast<size_t>(i) * m_outputChannels;
                dest[base] = frame.left;
                dest[base + 1] = frame.right;
                for (uint16_t ch = 2; ch < m_outputChannels; ++ch)
                {
                    dest[base + ch] = 0;
                }
            }
        }
    }

    m_renderClient->ReleaseBuffer(framesToWrite, 0);
}

void AudioOutput::ReleaseWasapi()
{
    if (m_renderClient != nullptr)
    {
        m_renderClient->Release();
        m_renderClient = nullptr;
    }
    if (m_audioClient != nullptr)
    {
        m_audioClient->Release();
        m_audioClient = nullptr;
    }
    if (m_device != nullptr)
    {
        m_device->Release();
        m_device = nullptr;
    }
    if (m_enumerator != nullptr)
    {
        m_enumerator->Release();
        m_enumerator = nullptr;
    }
}

void AudioOutput::WriteRingFrame(int16_t left, int16_t right)
{
    if (m_ringCount >= kRingCapacityFrames) return;

    m_ringBuffer[m_ringWritePos].left = left;
    m_ringBuffer[m_ringWritePos].right = right;
    m_ringWritePos = (m_ringWritePos + 1) % kRingCapacityFrames;
    ++m_ringCount;
}

size_t AudioOutput::GetRingCount() const
{
    return m_ringCount;
}

StereoFrame AudioOutput::ReadRingFrame()
{
    if (m_ringCount == 0) return StereoFrame{};

    StereoFrame frame = m_ringBuffer[m_ringReadPos];
    m_ringReadPos = (m_ringReadPos + 1) % kRingCapacityFrames;
    --m_ringCount;
    return frame;
}
