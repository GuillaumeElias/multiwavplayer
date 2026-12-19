#pragma once

#include "AudioPlayer.h"
#include "WavFile.h"
#include "WaveformOverview.h"
#include <string>

// The whole user interface: a top bar with Open / Play-Stop, then one row per track
// (gain fader, level meter, name, Mute, Solo, waveform).
class PlayerWindow
{
public:
    PlayerWindow();
    ~PlayerWindow();

    void SetOwnerWindow(void* windowHandle);
    void SetUiScale(float scale);
    void OpenFile(const std::wstring& filePath);
    void Draw();

private:
    void CloseFile();
    void ShowOpenFileDialog();
    void TogglePlayStop();
    void DrawTopBar();
    void DrawTracks();
    void DrawTrackStrip(int trackIndex, float rowHeight);
    void DrawLevelMeter(int trackIndex, float width, float height);
    void DrawLevelScale(int trackIndex, float rowHeight);
    void DrawWaveform(int trackIndex, float rowHeight);
    float AmplitudeToDisplayHeight(float amplitude) const;
    bool DrawInfoButton(float diameter);
    void DrawInfoWindow();

    // Declared in this order so that the player and the overview are destroyed before the file is unmapped.
    WavFile wavFile;
    WaveformOverview waveformOverview;
    AudioPlayer audioPlayer;

    void* ownerWindow;
    float uiScale;
    std::string fileNameForDisplay;
    std::string errorMessage;
    float displayedMeterLevels[MaximumTrackCount];   // 0 = silence (-60 dB), 1 = full scale
    int infoTrackIndex;                              // Track shown in the info window, -1 when closed
    bool waveformInDecibels;                         // Waveform vertical scale: dB (true) or linear (false)
};
