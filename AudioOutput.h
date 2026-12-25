#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct IMMDeviceEnumerator;
struct IMMDevice;
struct IAudioClient;
struct IAudioRenderClient;

enum class AudioSampleFormat
{
    Unknown,
    Float32,
    Int16,
};

struct StereoFrame
{
    int16_t left = 0;
    int16_t right = 0;
};

class AudioOutput
{
public:
    AudioOutput();
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool Start(double inputSampleRate);
    void Stop();
    void Pause();
    void Resume();

    void PushSamples(const int16_t* stereoSamples, size_t frameCount);
    void Flush();

private:
    void ReleaseWasapi();
    void WriteRingFrame(int16_t left, int16_t right);
    size_t GetRingCount() const;
    StereoFrame ReadRingFrame();

    IMMDeviceEnumerator* m_enumerator = nullptr;
    IMMDevice* m_device = nullptr;
    IAudioClient* m_audioClient = nullptr;
    IAudioRenderClient* m_renderClient = nullptr;

    AudioSampleFormat m_outputFormat = AudioSampleFormat::Unknown;
    uint32_t m_outputSampleRate = 48000;
    uint16_t m_outputChannels = 2;
    uint32_t m_bufferFrameCount = 0;

    double m_inputSampleRate = 44100.0;
    double m_resamplePhase = 0.0;
    StereoFrame m_prevInputFrame{};
    bool m_hasPrevInputFrame = false;

    std::vector<StereoFrame> m_ringBuffer;
    size_t m_ringReadPos = 0;
    size_t m_ringWritePos = 0;
    size_t m_ringCount = 0;

    bool m_isStarted = false;
    bool m_isPaused = false;
};
