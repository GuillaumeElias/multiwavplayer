#include "WaveformOverview.h"

// Enough detail for any screen width, whatever the length of the recording.
const int TargetBinCount = 16384;

WaveformOverview::WaveformOverview()
    : wavFile(NULL)
    , channelCount(0)
    , binCount(0)
    , framesPerBin(1)
    , binsReady(0)
    , stopRequested(false)
{
}

WaveformOverview::~WaveformOverview()
{
    Stop();
}

void WaveformOverview::Start(const WavFile& wavFileToScan)
{
    Stop();

    wavFile = &wavFileToScan;
    channelCount = wavFileToScan.GetChannelCount();
    unsigned long long frameCount = wavFileToScan.GetFrameCount();

    framesPerBin = (frameCount + TargetBinCount - 1) / TargetBinCount;
    if (framesPerBin < 1)
    {
        framesPerBin = 1;
    }
    binCount = (int)((frameCount + framesPerBin - 1) / framesPerBin);

    minimumValues.assign((size_t)channelCount * binCount, 0.0f);
    maximumValues.assign((size_t)channelCount * binCount, 0.0f);
    binsReady = 0;
    stopRequested = false;

    if (binCount > 0)
    {
        scanThread = std::thread(ScanThreadEntry, this);
    }
}

void WaveformOverview::Stop()
{
    stopRequested = true;
    if (scanThread.joinable())
    {
        scanThread.join();
    }
    binCount = 0;
    binsReady = 0;
    wavFile = NULL;
}

int WaveformOverview::GetBinCount() const
{
    return binCount;
}

int WaveformOverview::GetBinsReady() const
{
    return binsReady;
}

float WaveformOverview::GetBinMinimum(int channelIndex, int binIndex) const
{
    return minimumValues[(size_t)channelIndex * binCount + binIndex];
}

float WaveformOverview::GetBinMaximum(int channelIndex, int binIndex) const
{
    return maximumValues[(size_t)channelIndex * binCount + binIndex];
}

void WaveformOverview::ScanThreadEntry(WaveformOverview* overview)
{
    overview->Scan();
}

void WaveformOverview::Scan()
{
    drwav decoder;
    if (wavFile->CreateDecoder(&decoder) == false)
    {
        return;
    }

    std::vector<float> samples((size_t)framesPerBin * channelCount);

    for (int binIndex = 0; binIndex < binCount; binIndex++)
    {
        if (stopRequested)
        {
            break;
        }

        unsigned long long framesRead = drwav_read_pcm_frames_f32(&decoder, framesPerBin, &samples[0]);
        if (framesRead == 0)
        {
            break;
        }

        for (int channelIndex = 0; channelIndex < channelCount; channelIndex++)
        {
            float lowest = samples[channelIndex];
            float highest = samples[channelIndex];
            for (unsigned long long frameIndex = 1; frameIndex < framesRead; frameIndex++)
            {
                float sample = samples[(size_t)frameIndex * channelCount + channelIndex];
                if (sample < lowest)
                {
                    lowest = sample;
                }
                if (sample > highest)
                {
                    highest = sample;
                }
            }
            minimumValues[(size_t)channelIndex * binCount + binIndex] = lowest;
            maximumValues[(size_t)channelIndex * binCount + binIndex] = highest;
        }

        // Published after the values are written, so the UI never reads an unfinished bin.
        binsReady = binIndex + 1;
    }

    drwav_uninit(&decoder);
}
