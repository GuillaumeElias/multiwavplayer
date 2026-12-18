#pragma once

#include "WavFile.h"
#include <atomic>
#include <thread>
#include <vector>

// A small summary of the audio used to draw the waveforms: for each block ("bin") of samples,
// the lowest and highest sample value of every track.
// It is built once in a background thread, so opening a file stays instant and the
// waveforms fill in from left to right while the file is scanned.
class WaveformOverview
{
public:
    WaveformOverview();
    ~WaveformOverview();

    void Start(const WavFile& wavFile);
    void Stop();

    int GetBinCount() const;
    int GetBinsReady() const;
    float GetBinMinimum(int channelIndex, int binIndex) const;
    float GetBinMaximum(int channelIndex, int binIndex) const;

private:
    static void ScanThreadEntry(WaveformOverview* overview);
    void Scan();

    const WavFile* wavFile;
    int channelCount;
    int binCount;
    unsigned long long framesPerBin;

    // Stored as [channelIndex * binCount + binIndex]
    std::vector<float> minimumValues;
    std::vector<float> maximumValues;

    std::atomic<int> binsReady;
    std::atomic<bool> stopRequested;
    std::thread scanThread;
};
