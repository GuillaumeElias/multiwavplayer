#include "PlayerWindow.h"

#include "imgui.h"
#include <windows.h>
#include <commdlg.h>
#include <math.h>
#include <stdio.h>

const float FaderWidth = 40.0f;
const float MeterWidth = 8.0f;
const float StripWidth = 150.0f;
const float TrackRowHeight = 110.0f;
const float MeterFallPerSecond = 1.5f;
const float ScaleWidth = 30.0f;
const float WaveformDecibelRange = 60.0f;   // dB view: from 0 dBFS at the edge to -60 dBFS at the center line

static std::string WideToUtf8(const std::wstring& wideText)
{
    if (wideText.empty())
    {
        return "";
    }
    int byteCount = WideCharToMultiByte(CP_UTF8, 0, wideText.c_str(), (int)wideText.size(), NULL, 0, NULL, NULL);
    std::string utf8Text(byteCount, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wideText.c_str(), (int)wideText.size(), &utf8Text[0], byteCount, NULL, NULL);
    return utf8Text;
}

// The fader position goes from 0 (bottom) to 1 (top), with 0 dB exactly in the middle:
// the lower half covers silence..0 dB and the upper half covers 0 dB..MaximumGainDecibels.
static float FaderPositionToDecibels(float faderPosition)
{
    if (faderPosition >= 0.5f)
    {
        return (faderPosition - 0.5f) * 2.0f * MaximumGainDecibels;
    }
    return (0.5f - faderPosition) * 2.0f * MinimumGainDecibels;
}

static float DecibelsToFaderPosition(float gainDecibels)
{
    if (gainDecibels >= 0.0f)
    {
        return 0.5f + gainDecibels / MaximumGainDecibels * 0.5f;
    }
    return 0.5f - gainDecibels / MinimumGainDecibels * 0.5f;
}

static std::string FormatTime(unsigned long long frame, unsigned int sampleRate)
{
    if (sampleRate == 0)
    {
        return "00:00.000";
    }
    unsigned long long totalMilliseconds = frame * 1000 / sampleRate;
    unsigned long long hours = totalMilliseconds / 3600000;
    unsigned long long minutes = (totalMilliseconds / 60000) % 60;
    unsigned long long seconds = (totalMilliseconds / 1000) % 60;
    unsigned long long milliseconds = totalMilliseconds % 1000;

    char text[32];
    if (hours > 0)
    {
        sprintf_s(text, sizeof(text), "%llu:%02llu:%02llu.%03llu", hours, minutes, seconds, milliseconds);
    }
    else
    {
        sprintf_s(text, sizeof(text), "%02llu:%02llu.%03llu", minutes, seconds, milliseconds);
    }
    return text;
}

static void DrawMetadataSection(const std::string& title, const std::vector<MetadataField>& fields, bool openByDefault)
{
    if (fields.empty())
    {
        return;
    }
    ImGuiTreeNodeFlags headerFlags = openByDefault ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
    if (ImGui::CollapsingHeader(title.c_str(), headerFlags) == false)
    {
        return;
    }

    if (ImGui::BeginTable(title.c_str(), 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        for (size_t fieldIndex = 0; fieldIndex < fields.size(); fieldIndex++)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", fields[fieldIndex].name.c_str());
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", fields[fieldIndex].value.c_str());
        }
        ImGui::EndTable();
    }
}

PlayerWindow::PlayerWindow()
    : ownerWindow(NULL)
    , uiScale(1.0f)
    , infoTrackIndex(-1)
    , waveformInDecibels(false)
{
    for (int trackIndex = 0; trackIndex < MaximumTrackCount; trackIndex++)
    {
        displayedMeterLevels[trackIndex] = 0.0f;
    }
}

PlayerWindow::~PlayerWindow()
{
    CloseFile();
}

void PlayerWindow::SetOwnerWindow(void* windowHandle)
{
    ownerWindow = windowHandle;
}

void PlayerWindow::SetUiScale(float scale)
{
    uiScale = scale;
}

void PlayerWindow::CloseFile()
{
    audioPlayer.Close();
    waveformOverview.Stop();
    wavFile.Close();
    fileNameForDisplay.clear();
    infoTrackIndex = -1;
}

void PlayerWindow::OpenFile(const std::wstring& filePath)
{
    CloseFile();
    errorMessage.clear();

    if (wavFile.Open(filePath, errorMessage) == false)
    {
        return;
    }
    if (audioPlayer.Open(wavFile, errorMessage) == false)
    {
        wavFile.Close();
        return;
    }
    waveformOverview.Start(wavFile);

    size_t lastSlash = filePath.find_last_of(L"\\/");
    if (lastSlash == std::wstring::npos)
    {
        fileNameForDisplay = WideToUtf8(filePath);
    }
    else
    {
        fileNameForDisplay = WideToUtf8(filePath.substr(lastSlash + 1));
    }

    for (int trackIndex = 0; trackIndex < MaximumTrackCount; trackIndex++)
    {
        displayedMeterLevels[trackIndex] = 0.0f;
    }
}

void PlayerWindow::ShowOpenFileDialog()
{
    wchar_t selectedPath[4096] = L"";

    OPENFILENAMEW dialogSettings;
    ZeroMemory(&dialogSettings, sizeof(dialogSettings));
    dialogSettings.lStructSize = sizeof(dialogSettings);
    dialogSettings.hwndOwner = (HWND)ownerWindow;
    dialogSettings.lpstrFilter = L"WAV files (*.wav, *.bwf, *.rf64)\0*.wav;*.bwf;*.rf64\0All files (*.*)\0*.*\0";
    dialogSettings.lpstrFile = selectedPath;
    dialogSettings.nMaxFile = sizeof(selectedPath) / sizeof(selectedPath[0]);
    dialogSettings.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&dialogSettings))
    {
        OpenFile(selectedPath);
    }
}

void PlayerWindow::TogglePlayStop()
{
    if (wavFile.IsOpen() == false)
    {
        return;
    }
    if (audioPlayer.IsPlaying())
    {
        audioPlayer.Stop();
    }
    else
    {
        audioPlayer.Play();
    }
}

void PlayerWindow::Draw()
{
    if (audioPlayer.IsPlaying() && audioPlayer.HasReachedEnd())
    {
        audioPlayer.Stop();
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
    {
        TogglePlayStop();
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
                                 | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("MultiWavPlayer", NULL, windowFlags);

    DrawTopBar();
    ImGui::Separator();

    if (wavFile.IsOpen())
    {
        DrawTracks();
    }
    else
    {
        ImGui::TextDisabled("Click Open... or drop a WAV file on this window.");
    }

    ImGui::End();

    DrawInfoWindow();
}

void PlayerWindow::DrawTopBar()
{
    if (ImGui::Button("Open..."))
    {
        ShowOpenFileDialog();
    }

    ImGui::SameLine();
    bool fileIsOpen = wavFile.IsOpen();
    if (fileIsOpen == false)
    {
        ImGui::BeginDisabled();
    }
    // "###PlayStop" keeps the same button identity while its label changes.
    const char* playStopLabel = audioPlayer.IsPlaying() ? "Stop###PlayStop" : "Play###PlayStop";
    if (ImGui::Button(playStopLabel, ImVec2(80.0f * uiScale, 0.0f)))
    {
        TogglePlayStop();
    }
    if (fileIsOpen == false)
    {
        ImGui::EndDisabled();
    }

    if (fileIsOpen)
    {
        unsigned int sampleRate = wavFile.GetSampleRate();
        std::string positionText = FormatTime(audioPlayer.GetPosition(), sampleRate);
        std::string durationText = FormatTime(wavFile.GetFrameCount(), sampleRate);

        ImGui::SameLine();
        ImGui::Text("%s / %s", positionText.c_str(), durationText.c_str());

        // Waveform scale: Linear / dB
        ImGui::SameLine(0.0f, 20.0f * uiScale);
        for (int optionIndex = 0; optionIndex < 2; optionIndex++)
        {
            bool optionIsDecibels = (optionIndex == 1);
            bool isSelected = (optionIsDecibels == waveformInDecibels);
            if (isSelected)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            else
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
            }
            if (optionIndex == 1)
            {
                ImGui::SameLine(0.0f, 1.0f);
            }
            if (ImGui::SmallButton(optionIsDecibels ? "dB" : "Linear"))
            {
                waveformInDecibels = optionIsDecibels;
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip(optionIsDecibels ? "Waveform in dB: quiet sounds are clearly visible"
                                                   : "Linear waveform: the height is proportional to the amplitude");
            }
        }

        ImGui::SameLine(0.0f, 30.0f * uiScale);
        ImGui::TextDisabled("%s   %d tracks   %u Hz   %u-bit%s", fileNameForDisplay.c_str(),
                            wavFile.GetChannelCount(), sampleRate, wavFile.GetBitsPerSample(),
                            wavFile.IsFloatFormat() ? " float" : "");

        // Recording date and time, aligned to the right edge of the window.
        const std::string& recordingDateTime = wavFile.GetRecordingDateTime();
        if (recordingDateTime.empty() == false)
        {
            float textWidth = ImGui::CalcTextSize(recordingDateTime.c_str()).x;
            float textStartX = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - textWidth;
            float previousItemEndX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
            if (textStartX > previousItemEndX + 20.0f * uiScale)
            {
                ImGui::SameLine(textStartX);
                ImGui::TextDisabled("%s", recordingDateTime.c_str());
            }
        }
    }

    if (errorMessage.empty() == false)
    {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", errorMessage.c_str());
    }
}

void PlayerWindow::DrawTracks()
{
    ImGui::BeginChild("Tracks", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_None);

    float rowHeight = TrackRowHeight * uiScale;
    for (int trackIndex = 0; trackIndex < wavFile.GetChannelCount(); trackIndex++)
    {
        ImGui::PushID(trackIndex);
        DrawTrackStrip(trackIndex, rowHeight);
        ImGui::SameLine(StripWidth * uiScale);
        DrawLevelScale(trackIndex, rowHeight);
        ImGui::SameLine(0.0f, 2.0f * uiScale);
        DrawWaveform(trackIndex, rowHeight);
        ImGui::PopID();
    }

    ImGui::EndChild();
}

// Left part of a track row: [fader][meter] name / M S / info
void PlayerWindow::DrawTrackStrip(int trackIndex, float rowHeight)
{
    TrackControl& trackControl = audioPlayer.GetTrackControl(trackIndex);

    // Gain fader
    // The slider works on the fader position (0..1); the text shows the gain in dB.
    float gainDecibels = trackControl.gainDecibels;
    char faderText[32];
    if (gainDecibels <= MinimumGainDecibels)
    {
        sprintf_s(faderText, sizeof(faderText), "-inf");
    }
    else
    {
        sprintf_s(faderText, sizeof(faderText), "%+.1f", gainDecibels);
    }
    float faderPosition = DecibelsToFaderPosition(gainDecibels);
    if (ImGui::VSliderFloat("##Gain", ImVec2(FaderWidth * uiScale, rowHeight), &faderPosition, 0.0f, 1.0f, faderText))
    {
        trackControl.gainDecibels = FaderPositionToDecibels(faderPosition);
    }
    if (ImGui::IsItemHovered())
    {
        // Double-click resets to 0 dB. Mouse wheel: 1 dB steps, or 0.1 dB with Shift held.
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            trackControl.gainDecibels = 0.0f;
        }
        float wheelSteps = ImGui::GetIO().MouseWheel;
        if (wheelSteps != 0.0f)
        {
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            float stepDecibels = ImGui::GetIO().KeyShift ? 0.1f : 1.0f;
            float newGain = trackControl.gainDecibels + wheelSteps * stepDecibels;
            if (newGain < MinimumGainDecibels)
            {
                newGain = MinimumGainDecibels;
            }
            if (newGain > MaximumGainDecibels)
            {
                newGain = MaximumGainDecibels;
            }
            trackControl.gainDecibels = newGain;
        }
        ImGui::SetTooltip("Double-click: 0 dB\nMouse wheel: 1 dB (Shift: 0.1 dB)");
    }

    ImGui::SameLine(0.0f, 3.0f * uiScale);
    DrawLevelMeter(trackIndex, MeterWidth * uiScale, rowHeight);

    // Name, Mute, Solo
    ImGui::SameLine();
    ImGui::BeginGroup();

    float labelWidth = StripWidth * uiScale - (FaderWidth + MeterWidth + 16.0f) * uiScale;
    ImVec2 namePosition = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(namePosition, ImVec2(namePosition.x + labelWidth, namePosition.y + ImGui::GetTextLineHeight()), true);
    ImGui::TextUnformatted(wavFile.GetTrackName(trackIndex).c_str());
    ImGui::PopClipRect();

    float buttonWidth = 30.0f * uiScale;
    bool isMuted = trackControl.isMuted;
    if (isMuted)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.45f, 0.10f, 1.0f));
    }
    if (ImGui::Button("M", ImVec2(buttonWidth, 0.0f)))
    {
        trackControl.isMuted = (isMuted == false);
    }
    if (isMuted)
    {
        ImGui::PopStyleColor();
    }

    ImGui::SameLine();
    bool isSoloed = trackControl.isSoloed;
    if (isSoloed)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.75f, 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
    }
    if (ImGui::Button("S", ImVec2(buttonWidth, 0.0f)))
    {
        trackControl.isSoloed = (isSoloed == false);
    }
    if (isSoloed)
    {
        ImGui::PopStyleColor(2);
    }

    // Info: opens the metadata window for this track (click again to close it).
    if (DrawInfoButton(16.0f * uiScale))
    {
        if (infoTrackIndex == trackIndex)
        {
            infoTrackIndex = -1;
        }
        else
        {
            infoTrackIndex = trackIndex;
        }
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Track and file information");
    }

    ImGui::EndGroup();
}

// A small "i" in a circle, drawn with lines so it stays discreet and sharp at any size.
bool PlayerWindow::DrawInfoButton(float diameter)
{
    ImVec2 topLeft = ImGui::GetCursorScreenPos();
    bool wasClicked = ImGui::InvisibleButton("##Info", ImVec2(diameter, diameter));

    ImU32 color = IM_COL32(120, 125, 135, 255);
    if (ImGui::IsItemHovered())
    {
        color = IM_COL32(220, 225, 235, 255);
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float radius = diameter * 0.5f - 1.0f;
    ImVec2 center(topLeft.x + diameter * 0.5f, topLeft.y + diameter * 0.5f);
    float strokeWidth = 1.0f * uiScale;
    drawList->AddCircle(center, radius, color, 0, strokeWidth);
    drawList->AddCircleFilled(ImVec2(center.x, center.y - radius * 0.45f), radius * 0.13f + 0.4f, color);
    // AddLine adds half a pixel; compensate so the stem lines up with the dot and the circle.
    drawList->AddLine(ImVec2(center.x - 0.5f, center.y - radius * 0.12f), ImVec2(center.x - 0.5f, center.y + radius * 0.55f),
                      color, strokeWidth * 1.4f);

    return wasClicked;
}

void PlayerWindow::DrawInfoWindow()
{
    if (infoTrackIndex < 0 || infoTrackIndex >= wavFile.GetChannelCount())
    {
        return;
    }

    // "###TrackInfo" keeps the same window (position, size) when switching to another track.
    char windowTitle[200];
    sprintf_s(windowTitle, sizeof(windowTitle), "Track %d - %s###TrackInfo", infoTrackIndex + 1,
              wavFile.GetTrackName(infoTrackIndex).c_str());

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f * uiScale, 520.0f * uiScale), ImGuiCond_Appearing);

    bool windowIsOpen = true;
    ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin(windowTitle, &windowIsOpen, windowFlags))
    {
        std::vector<MetadataField> trackFields;
        MetadataField field;
        field.name = "Name";
        field.value = wavFile.GetTrackName(infoTrackIndex);
        trackFields.push_back(field);
        char positionText[32];
        sprintf_s(positionText, sizeof(positionText), "%d of %d", infoTrackIndex + 1, wavFile.GetChannelCount());
        field.name = "Position in file";
        field.value = positionText;
        trackFields.push_back(field);

        const std::vector<MetadataField>& ixmlTrackFields = wavFile.GetTrackMetadata(infoTrackIndex);
        for (size_t fieldIndex = 0; fieldIndex < ixmlTrackFields.size(); fieldIndex++)
        {
            field.name = "iXML " + ixmlTrackFields[fieldIndex].name;
            field.value = ixmlTrackFields[fieldIndex].value;
            trackFields.push_back(field);
        }
        DrawMetadataSection("Track", trackFields, true);

        const std::vector<MetadataSection>& fileSections = wavFile.GetFileMetadata();
        for (size_t sectionIndex = 0; sectionIndex < fileSections.size(); sectionIndex++)
        {
            bool openByDefault = (fileSections[sectionIndex].title != "Chunks");
            DrawMetadataSection(fileSections[sectionIndex].title, fileSections[sectionIndex].fields, openByDefault);
        }

        if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            windowIsOpen = false;
        }
    }
    ImGui::End();

    if (windowIsOpen == false)
    {
        infoTrackIndex = -1;
    }
}

void PlayerWindow::DrawLevelMeter(int trackIndex, float width, float height)
{
    TrackControl& trackControl = audioPlayer.GetTrackControl(trackIndex);

    // Take the loudest sample since the last frame, then let the bar fall slowly.
    // The bar uses the same vertical scale as the waveform (linear or dB), so both always match.
    float peak = trackControl.meterPeak.exchange(0.0f);
    float newLevel = AmplitudeToDisplayHeight(peak);
    float fallenLevel = displayedMeterLevels[trackIndex] - MeterFallPerSecond * ImGui::GetIO().DeltaTime;
    if (newLevel < fallenLevel)
    {
        newLevel = fallenLevel;
    }
    if (newLevel < 0.0f)
    {
        newLevel = 0.0f;
    }
    if (newLevel > 1.0f)
    {
        newLevel = 1.0f;
    }
    displayedMeterLevels[trackIndex] = newLevel;

    ImVec2 topLeft = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 bottomRight(topLeft.x + width, topLeft.y + height);
    drawList->AddRectFilled(topLeft, bottomRight, IM_COL32(20, 20, 20, 255));

    float barTop = bottomRight.y - newLevel * height;
    ImU32 barColor = (newLevel >= 1.0f) ? IM_COL32(230, 50, 50, 255) : IM_COL32(70, 200, 90, 255);
    drawList->AddRectFilled(ImVec2(topLeft.x, barTop), bottomRight, barColor);
}

// Converts a sample value (after gain) to a signed height: 1 is the edge of the row, 0 the center line.
// In dB mode, 0 dBFS is at the edge and -WaveformDecibelRange dBFS (or lower) at the center.
float PlayerWindow::AmplitudeToDisplayHeight(float amplitude) const
{
    if (waveformInDecibels == false)
    {
        return amplitude;
    }
    float magnitude = fabsf(amplitude);
    if (magnitude <= 0.0f)
    {
        return 0.0f;
    }
    float heightFraction = (20.0f * log10f(magnitude) + WaveformDecibelRange) / WaveformDecibelRange;
    if (heightFraction < 0.0f)
    {
        heightFraction = 0.0f;
    }
    if (amplitude < 0.0f)
    {
        return -heightFraction;
    }
    return heightFraction;
}

// Small dB ruler on the left of the waveform, like the amplitude ruler in Audacity.
// The labels are levels in the original file (dBFS), so they move when the fader changes the gain:
// with the fader at +20 dB, the top edge of the row reads -20.
void PlayerWindow::DrawLevelScale(int trackIndex, float rowHeight)
{
    float width = ScaleWidth * uiScale;
    ImVec2 topLeft = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, rowHeight));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Level in the original file (dBFS)");
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float centerY = topLeft.y + rowHeight * 0.5f;
    float halfHeight = rowHeight * 0.5f - 1.0f;
    float rightX = topLeft.x + width;
    ImU32 scaleColor = IM_COL32(95, 100, 110, 255);
    drawList->AddLine(ImVec2(rightX - 0.5f, topLeft.y), ImVec2(rightX - 0.5f, topLeft.y + rowHeight), IM_COL32(50, 52, 58, 255));
    drawList->AddLine(ImVec2(rightX - 3.0f * uiScale, centerY), ImVec2(rightX, centerY), scaleColor);

    float gainDecibels = audioPlayer.GetTrackControl(trackIndex).gainDecibels;
    if (gainDecibels <= MinimumGainDecibels)
    {
        return;   // Fader fully down: nothing is heard, the scale has no meaning
    }

    ImFont* font = ImGui::GetFont();
    float labelFontSize = ImGui::GetFontSize() * 0.75f;
    float minimumLabelSpacing = labelFontSize + 1.0f;

    // Candidate labels from the top down. Linear mode needs more values near 0 dB, where the dB steps are far apart.
    // With the fader at +64 dB, the top of the row reads -64 dBFS, so the list goes down to -140.
    float candidateLevels[32];
    int candidateCount = 0;
    if (waveformInDecibels)
    {
        for (int level = 40; level >= -140; level -= 10)
        {
            candidateLevels[candidateCount] = (float)level;
            candidateCount++;
        }
    }
    else
    {
        const float linearLevels[9] = { 30, 20, 10, 6, 3, 0, -3, -6, -10 };
        for (int levelIndex = 0; levelIndex < 9; levelIndex++)
        {
            candidateLevels[candidateCount] = linearLevels[levelIndex];
            candidateCount++;
        }
        for (int level = -20; level >= -140; level -= 10)
        {
            candidateLevels[candidateCount] = (float)level;
            candidateCount++;
        }
    }

    float previousLabelOffset = 1000000.0f;
    for (int candidateIndex = 0; candidateIndex < candidateCount; candidateIndex++)
    {
        float levelInFile = candidateLevels[candidateIndex];
        float outputAmplitude = DecibelsToLinear(levelInFile + gainDecibels);
        float offset = AmplitudeToDisplayHeight(outputAmplitude) * halfHeight;
        if (offset > halfHeight + 0.5f)
        {
            continue;   // Above the top of the row
        }
        if (offset < labelFontSize * 0.5f + 2.0f)
        {
            break;      // Too close to the center line; the next candidates are even closer
        }
        if (previousLabelOffset - offset < minimumLabelSpacing)
        {
            continue;   // Would overlap the previous label
        }
        previousLabelOffset = offset;

        char labelText[16];
        if (levelInFile > 0.0f)
        {
            sprintf_s(labelText, sizeof(labelText), "+%d", (int)levelInFile);
        }
        else
        {
            sprintf_s(labelText, sizeof(labelText), "%d", (int)levelInFile);
        }
        float labelWidth = font->CalcTextSizeA(labelFontSize, 1000.0f, 0.0f, labelText).x;
        float labelX = rightX - 5.0f * uiScale - labelWidth;

        // Same label above and below the center line, kept inside the row.
        float upperTickY = centerY - offset;
        float lowerTickY = centerY + offset;
        float upperLabelY = upperTickY - labelFontSize * 0.5f;
        if (upperLabelY < topLeft.y)
        {
            upperLabelY = topLeft.y;
        }
        float lowerLabelY = lowerTickY - labelFontSize * 0.5f;
        if (lowerLabelY + labelFontSize > topLeft.y + rowHeight)
        {
            lowerLabelY = topLeft.y + rowHeight - labelFontSize;
        }

        drawList->AddLine(ImVec2(rightX - 3.0f * uiScale, upperTickY), ImVec2(rightX, upperTickY), scaleColor);
        drawList->AddLine(ImVec2(rightX - 3.0f * uiScale, lowerTickY), ImVec2(rightX, lowerTickY), scaleColor);
        drawList->AddText(font, labelFontSize, ImVec2(labelX, upperLabelY), scaleColor, labelText);
        drawList->AddText(font, labelFontSize, ImVec2(labelX, lowerLabelY), scaleColor, labelText);
    }
}

// The waveform is drawn from the overview (min/max per bin) multiplied by the current fader gain,
// so it follows the fader instantly without reading the file again.
void PlayerWindow::DrawWaveform(int trackIndex, float rowHeight)
{
    float width = ImGui::GetContentRegionAvail().x;
    if (width < 10.0f)
    {
        width = 10.0f;
    }

    ImVec2 topLeft = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##Waveform", ImVec2(width, rowHeight));
    unsigned long long frameCount = wavFile.GetFrameCount();

    // Click to move the play position.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && frameCount > 0)
    {
        float clickFraction = (ImGui::GetIO().MousePos.x - topLeft.x) / width;
        if (clickFraction < 0.0f)
        {
            clickFraction = 0.0f;
        }
        if (clickFraction > 1.0f)
        {
            clickFraction = 1.0f;
        }
        audioPlayer.SetPosition((unsigned long long)(clickFraction * (double)frameCount));
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 bottomRight(topLeft.x + width, topLeft.y + rowHeight);
    float centerY = topLeft.y + rowHeight * 0.5f;
    float halfHeight = rowHeight * 0.5f - 1.0f;

    bool isAudible = audioPlayer.IsTrackAudible(trackIndex);
    drawList->AddRectFilled(topLeft, bottomRight, IM_COL32(28, 30, 34, 255));
    drawList->AddLine(ImVec2(topLeft.x, centerY), ImVec2(bottomRight.x, centerY), IM_COL32(60, 60, 60, 255));

    ImU32 waveformColor = isAudible ? IM_COL32(90, 190, 140, 255) : IM_COL32(90, 90, 90, 255);
    ImU32 clippingColor = IM_COL32(230, 60, 60, 255);
    float gain = DecibelsToLinear(audioPlayer.GetTrackControl(trackIndex).gainDecibels);

    int binCount = waveformOverview.GetBinCount();
    int binsReady = waveformOverview.GetBinsReady();
    int pixelCount = (int)width;

    for (int pixelIndex = 0; pixelIndex < pixelCount; pixelIndex++)
    {
        int firstBin = (int)((long long)pixelIndex * binCount / pixelCount);
        int lastBin = (int)((long long)(pixelIndex + 1) * binCount / pixelCount);
        if (lastBin <= firstBin)
        {
            lastBin = firstBin + 1;
        }
        if (lastBin > binsReady)
        {
            break;   // This part of the file has not been scanned yet
        }

        float lowest = waveformOverview.GetBinMinimum(trackIndex, firstBin);
        float highest = waveformOverview.GetBinMaximum(trackIndex, firstBin);
        for (int binIndex = firstBin + 1; binIndex < lastBin; binIndex++)
        {
            float binMinimum = waveformOverview.GetBinMinimum(trackIndex, binIndex);
            float binMaximum = waveformOverview.GetBinMaximum(trackIndex, binIndex);
            if (binMinimum < lowest)
            {
                lowest = binMinimum;
            }
            if (binMaximum > highest)
            {
                highest = binMaximum;
            }
        }
        lowest = lowest * gain;
        highest = highest * gain;

        // A red dot at the edge where the sample would clip at the current gain.
        bool clipsAtTop = isAudible && highest > 1.0f;
        bool clipsAtBottom = isAudible && lowest < -1.0f;
        highest = AmplitudeToDisplayHeight(highest);
        lowest = AmplitudeToDisplayHeight(lowest);
        if (highest > 1.0f)
        {
            highest = 1.0f;
        }
        if (lowest < -1.0f)
        {
            lowest = -1.0f;
        }

        // AddLine already adds half a pixel, so this lands on the pixel center; circles get no such offset.
        float x = topLeft.x + pixelIndex;
        float dotX = x + 0.5f;
        float lineTop = centerY - highest * halfHeight;
        float lineBottom = centerY - lowest * halfHeight;
        if (lineBottom - lineTop < 1.0f)
        {
            lineBottom = lineTop + 1.0f;
        }
        drawList->AddLine(ImVec2(x, lineTop), ImVec2(x, lineBottom), waveformColor);

        float clipDotRadius = 1.5f * uiScale;
        if (clipsAtTop)
        {
            drawList->AddCircleFilled(ImVec2(dotX, topLeft.y + clipDotRadius + 1.0f), clipDotRadius, clippingColor);
        }
        if (clipsAtBottom)
        {
            drawList->AddCircleFilled(ImVec2(dotX, bottomRight.y - clipDotRadius - 1.0f), clipDotRadius, clippingColor);
        }
    }

    // Play position
    if (frameCount > 0)
    {
        float playheadX = topLeft.x + (float)((double)audioPlayer.GetPosition() / (double)frameCount * width);
        drawList->AddLine(ImVec2(playheadX, topLeft.y), ImVec2(playheadX, bottomRight.y), IM_COL32(255, 255, 255, 220), 1.5f);
    }
}
