#define MINIAUDIO_IMPLEMENTATION
#pragma warning(push)
#pragma warning(disable : 4245 4456)   // Harmless warnings inside miniaudio itself
#include "AudioPlayer.h"
#pragma warning(pop)

#include <chrono>

// How fast the gain follows the fader, per sample. Avoids clicks when a fader moves.
const float GainSmoothingFactor = 0.002f;

AudioPlayer::AudioPlayer()
    : decoderIsReady(false)
    , ringBufferIsReady(false)
    , deviceIsReady(false)
    , channelCount(0)
    , totalFrameCount(0)
    , startFrame(0)
    , readerShouldRun(false)
    , decoderFinished(false)
    , isPlaying(false)
    , reachedEnd(false)
    , framesPlayed(0)
{
    for (int trackIndex = 0; trackIndex < MaximumTrackCount; trackIndex++)
    {
        trackControls[trackIndex].gainDecibels = 0.0f;
        trackControls[trackIndex].isMuted = false;
        trackControls[trackIndex].isSoloed = false;
        trackControls[trackIndex].meterPeak = 0.0f;
        smoothedGains[trackIndex] = 1.0f;
    }
}

AudioPlayer::~AudioPlayer()
{
    Close();
}

bool AudioPlayer::Open(const WavFile& wavFile, std::string& errorMessage)
{
    Close();

    channelCount = wavFile.GetChannelCount();
    totalFrameCount = wavFile.GetFrameCount();
    startFrame = 0;

    for (int trackIndex = 0; trackIndex < MaximumTrackCount; trackIndex++)
    {
        trackControls[trackIndex].gainDecibels = 0.0f;
        trackControls[trackIndex].isMuted = false;
        trackControls[trackIndex].isSoloed = false;
        trackControls[trackIndex].meterPeak = 0.0f;
    }

    if (wavFile.CreateDecoder(&decoder) == false)
    {
        errorMessage = "Cannot read the audio data.";
        return false;
    }
    decoderIsReady = true;

    ma_uint32 ringBufferFrames = wavFile.GetSampleRate() / 2;
    if (ma_pcm_rb_init(ma_format_f32, (ma_uint32)channelCount, ringBufferFrames, NULL, NULL, &ringBuffer) != MA_SUCCESS)
    {
        errorMessage = "Cannot allocate the playback buffer.";
        Close();
        return false;
    }
    ringBufferIsReady = true;

    // The device runs at the file's sample rate; miniaudio converts if the sound card uses another rate.
    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format = ma_format_f32;
    deviceConfig.playback.channels = 2;
    deviceConfig.sampleRate = wavFile.GetSampleRate();
    deviceConfig.dataCallback = DataCallback;
    deviceConfig.pUserData = this;
    if (ma_device_init(NULL, &deviceConfig, &device) != MA_SUCCESS)
    {
        errorMessage = "Cannot open the audio output device.";
        Close();
        return false;
    }
    deviceIsReady = true;

    return true;
}

void AudioPlayer::Close()
{
    Stop();
    if (deviceIsReady)
    {
        ma_device_uninit(&device);
        deviceIsReady = false;
    }
    if (ringBufferIsReady)
    {
        ma_pcm_rb_uninit(&ringBuffer);
        ringBufferIsReady = false;
    }
    if (decoderIsReady)
    {
        drwav_uninit(&decoder);
        decoderIsReady = false;
    }
    channelCount = 0;
    totalFrameCount = 0;
    startFrame = 0;
}

void AudioPlayer::Play()
{
    if (isPlaying || deviceIsReady == false)
    {
        return;
    }
    if (startFrame >= totalFrameCount)
    {
        startFrame = 0;
    }

    drwav_seek_to_pcm_frame(&decoder, startFrame);
    ma_pcm_rb_reset(&ringBuffer);
    decoderFinished = false;
    reachedEnd = false;
    framesPlayed = 0;

    // Fill the buffer before starting, so playback begins with real audio and not silence.
    FillRingBuffer();

    for (int trackIndex = 0; trackIndex < channelCount; trackIndex++)
    {
        if (IsTrackAudible(trackIndex))
        {
            smoothedGains[trackIndex] = DecibelsToLinear(trackControls[trackIndex].gainDecibels);
        }
        else
        {
            smoothedGains[trackIndex] = 0.0f;
        }
    }

    readerShouldRun = true;
    readerThread = std::thread(ReaderThreadEntry, this);

    isPlaying = true;
    if (ma_device_start(&device) != MA_SUCCESS)
    {
        Stop();
    }
}

void AudioPlayer::Stop()
{
    if (isPlaying == false)
    {
        return;
    }

    // ma_device_stop waits until the audio callback has finished.
    ma_device_stop(&device);

    readerShouldRun = false;
    if (readerThread.joinable())
    {
        readerThread.join();
    }

    startFrame = startFrame + framesPlayed;
    if (startFrame > totalFrameCount)
    {
        startFrame = totalFrameCount;
    }
    isPlaying = false;
}

bool AudioPlayer::IsPlaying() const
{
    return isPlaying;
}

bool AudioPlayer::HasReachedEnd() const
{
    return reachedEnd;
}

unsigned long long AudioPlayer::GetPosition() const
{
    unsigned long long position = startFrame;
    if (isPlaying)
    {
        position = position + framesPlayed;
    }
    if (position > totalFrameCount)
    {
        position = totalFrameCount;
    }
    return position;
}

void AudioPlayer::SetPosition(unsigned long long frame)
{
    bool wasPlaying = isPlaying;
    Stop();

    if (frame > totalFrameCount)
    {
        frame = totalFrameCount;
    }
    startFrame = frame;

    if (wasPlaying)
    {
        Play();
    }
}

TrackControl& AudioPlayer::GetTrackControl(int trackIndex)
{
    return trackControls[trackIndex];
}

bool AudioPlayer::IsAnyTrackSoloed() const
{
    for (int trackIndex = 0; trackIndex < channelCount; trackIndex++)
    {
        if (trackControls[trackIndex].isSoloed)
        {
            return true;
        }
    }
    return false;
}

// Mute always wins. When at least one track is soloed, only soloed tracks are heard.
bool AudioPlayer::IsTrackAudible(int trackIndex) const
{
    if (trackControls[trackIndex].isMuted)
    {
        return false;
    }
    if (IsAnyTrackSoloed() && trackControls[trackIndex].isSoloed == false)
    {
        return false;
    }
    return true;
}

void AudioPlayer::ReaderThreadEntry(AudioPlayer* player)
{
    player->ReaderLoop();
}

void AudioPlayer::ReaderLoop()
{
    while (readerShouldRun)
    {
        bool wroteSomething = FillRingBuffer();
        if (wroteSomething == false)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
}

// Decodes as many frames as there is free space in the ring buffer.
// Returns true if at least one frame was written.
bool AudioPlayer::FillRingBuffer()
{
    bool wroteSomething = false;

    while (decoderFinished == false)
    {
        ma_uint32 framesToWrite = ma_pcm_rb_available_write(&ringBuffer);
        if (framesToWrite == 0)
        {
            break;
        }

        void* writeBuffer = NULL;
        ma_pcm_rb_acquire_write(&ringBuffer, &framesToWrite, &writeBuffer);
        if (framesToWrite == 0)
        {
            break;
        }

        unsigned long long framesRead = drwav_read_pcm_frames_f32(&decoder, framesToWrite, (float*)writeBuffer);
        ma_pcm_rb_commit_write(&ringBuffer, (ma_uint32)framesRead);

        if (framesRead > 0)
        {
            wroteSomething = true;
        }
        if (framesRead < framesToWrite)
        {
            decoderFinished = true;
        }
    }
    return wroteSomething;
}

void AudioPlayer::DataCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount)
{
    (void)input;
    AudioPlayer* player = (AudioPlayer*)device->pUserData;
    player->MixToStereo((float*)output, frameCount);
}

// Runs on the audio thread. The output buffer is already filled with silence by miniaudio.
void AudioPlayer::MixToStereo(float* output, ma_uint32 frameCount)
{
    float targetGains[MaximumTrackCount];
    float peaks[MaximumTrackCount];
    for (int trackIndex = 0; trackIndex < channelCount; trackIndex++)
    {
        if (IsTrackAudible(trackIndex))
        {
            targetGains[trackIndex] = DecibelsToLinear(trackControls[trackIndex].gainDecibels);
        }
        else
        {
            targetGains[trackIndex] = 0.0f;
        }
        peaks[trackIndex] = 0.0f;
    }

    ma_uint32 framesDone = 0;
    while (framesDone < frameCount)
    {
        ma_uint32 framesToRead = frameCount - framesDone;
        void* readBuffer = NULL;
        ma_pcm_rb_acquire_read(&ringBuffer, &framesToRead, &readBuffer);
        if (framesToRead == 0)
        {
            break;   // Nothing available: the rest of the output stays silent
        }

        const float* input = (const float*)readBuffer;
        for (ma_uint32 frameIndex = 0; frameIndex < framesToRead; frameIndex++)
        {
            float mixedSample = 0.0f;
            for (int trackIndex = 0; trackIndex < channelCount; trackIndex++)
            {
                smoothedGains[trackIndex] += (targetGains[trackIndex] - smoothedGains[trackIndex]) * GainSmoothingFactor;

                float sample = input[frameIndex * channelCount + trackIndex] * smoothedGains[trackIndex];
                float absoluteSample = fabsf(sample);
                if (absoluteSample > peaks[trackIndex])
                {
                    peaks[trackIndex] = absoluteSample;
                }
                mixedSample += sample;
            }

            // Every track is centered: the same signal goes to the left and right speakers.
            ma_uint32 outputIndex = (framesDone + frameIndex) * 2;
            output[outputIndex] = mixedSample;
            output[outputIndex + 1] = mixedSample;
        }

        ma_pcm_rb_commit_read(&ringBuffer, framesToRead);
        framesDone += framesToRead;
    }

    framesPlayed += framesDone;

    for (int trackIndex = 0; trackIndex < channelCount; trackIndex++)
    {
        if (peaks[trackIndex] > trackControls[trackIndex].meterPeak)
        {
            trackControls[trackIndex].meterPeak = peaks[trackIndex];
        }
    }

    if (framesDone < frameCount && decoderFinished)
    {
        reachedEnd = true;
    }
}
