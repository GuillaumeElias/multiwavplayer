#pragma once

#include "WavFile.h"
#include "miniaudio.h"
#include <atomic>
#include <math.h>
#include <string>
#include <thread>

const float MinimumGainDecibels = -60.0f;   // Fader at the bottom means silence
const float MaximumGainDecibels = 24.0f;

inline float DecibelsToLinear(float gainDecibels)
{
    if (gainDecibels <= MinimumGainDecibels)
    {
        return 0.0f;
    }
    return powf(10.0f, gainDecibels / 20.0f);
}

// Settings shared between the UI thread (which changes them) and the audio thread (which uses them).
// They only exist in memory: nothing is ever written to the WAV file or anywhere else.
struct TrackControl
{
    std::atomic<float> gainDecibels;
    std::atomic<bool> isMuted;
    std::atomic<bool> isSoloed;
    std::atomic<float> meterPeak;   // Written by the audio thread, read and cleared by the UI
};

// Plays a multi-track WAV file mixed down to stereo.
//
//   reader thread:  decodes the file a little ahead of time into a ring buffer (about half a second)
//   audio thread:   takes samples from the ring buffer, applies gain/mute/solo, mixes to stereo
//
// The audio thread never touches the disk, so a slow drive cannot cause clicks or dropouts.
class AudioPlayer
{
public:
    AudioPlayer();
    ~AudioPlayer();

    bool Open(const WavFile& wavFile, std::string& errorMessage);
    void Close();

    void Play();
    void Stop();
    bool IsPlaying() const;
    bool HasReachedEnd() const;

    unsigned long long GetPosition() const;
    void SetPosition(unsigned long long frame);

    TrackControl& GetTrackControl(int trackIndex);
    bool IsTrackAudible(int trackIndex) const;

private:
    static void DataCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount);
    static void ReaderThreadEntry(AudioPlayer* player);
    void ReaderLoop();
    bool FillRingBuffer();
    void MixToStereo(float* output, ma_uint32 frameCount);
    bool IsAnyTrackSoloed() const;

    bool decoderIsReady;
    bool ringBufferIsReady;
    bool deviceIsReady;
    drwav decoder;
    ma_pcm_rb ringBuffer;
    ma_device device;

    int channelCount;
    unsigned long long totalFrameCount;
    unsigned long long startFrame;   // Where playback started, only used by the UI thread

    std::thread readerThread;
    std::atomic<bool> readerShouldRun;
    std::atomic<bool> decoderFinished;
    std::atomic<bool> isPlaying;
    std::atomic<bool> reachedEnd;
    std::atomic<unsigned long long> framesPlayed;

    TrackControl trackControls[MaximumTrackCount];
    float smoothedGains[MaximumTrackCount];   // Only used by the audio thread
};
