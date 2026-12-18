#define DR_WAV_IMPLEMENTATION
#include "WavFile.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long ReadLittleEndian16(const unsigned char* bytes)
{
    return (unsigned long long)bytes[0] | ((unsigned long long)bytes[1] << 8);
}

static unsigned long long ReadLittleEndian32(const unsigned char* bytes)
{
    return (unsigned long long)bytes[0]
         | ((unsigned long long)bytes[1] << 8)
         | ((unsigned long long)bytes[2] << 16)
         | ((unsigned long long)bytes[3] << 24);
}

static unsigned long long ReadLittleEndian64(const unsigned char* bytes)
{
    return ReadLittleEndian32(bytes) | (ReadLittleEndian32(bytes + 4) << 32);
}

static std::string TrimSpaces(const std::string& text)
{
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return "";
    }
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

// Reads a fixed-size text field, stopping at the first zero byte.
static std::string ReadFixedText(const unsigned char* data, unsigned long long dataSize,
                                 unsigned long long offset, unsigned long long length)
{
    if (offset >= dataSize)
    {
        return "";
    }
    if (offset + length > dataSize)
    {
        length = dataSize - offset;
    }
    std::string text;
    for (unsigned long long index = 0; index < length; index++)
    {
        char character = (char)data[offset + index];
        if (character == '\0')
        {
            break;
        }
        text.push_back(character);
    }
    return TrimSpaces(text);
}

// Returns the text between <tagName> and </tagName>, or an empty string.
static std::string GetTagValue(const std::string& text, const std::string& tagName)
{
    std::string openTag = "<" + tagName + ">";
    std::string closeTag = "</" + tagName + ">";

    size_t valueStart = text.find(openTag);
    if (valueStart == std::string::npos)
    {
        return "";
    }
    valueStart = valueStart + openTag.size();

    size_t valueEnd = text.find(closeTag, valueStart);
    if (valueEnd == std::string::npos)
    {
        return "";
    }
    return text.substr(valueStart, valueEnd - valueStart);
}

static void ReplaceAll(std::string& text, const std::string& searched, const std::string& replacement)
{
    size_t position = text.find(searched);
    while (position != std::string::npos)
    {
        text.replace(position, searched.size(), replacement);
        position = text.find(searched, position + replacement.size());
    }
}

static std::string UnescapeXml(const std::string& text)
{
    std::string result = text;
    ReplaceAll(result, "&lt;", "<");
    ReplaceAll(result, "&gt;", ">");
    ReplaceAll(result, "&quot;", "\"");
    ReplaceAll(result, "&apos;", "'");
    ReplaceAll(result, "&amp;", "&");
    return result;
}

static void AddField(std::vector<MetadataField>& fields, const std::string& name, const std::string& value)
{
    MetadataField field;
    field.name = name;
    field.value = value;
    fields.push_back(field);
}

// Turns every non-empty leaf element of an XML text into a field named after its path,
// e.g. <SPEED><TIMECODE_RATE>25/1</TIMECODE_RATE></SPEED> gives "SPEED / TIMECODE_RATE = 25/1".
// The root element is left out of the names, and the subtree named skippedTag (if any) is ignored.
static void FlattenXml(const std::string& xmlText, const std::string& skippedTag, std::vector<MetadataField>& fields)
{
    std::vector<std::string> openTags;
    bool lastTagWasOpening = false;
    size_t position = 0;

    while (position < xmlText.size())
    {
        size_t tagStart = xmlText.find('<', position);
        if (tagStart == std::string::npos)
        {
            break;
        }
        size_t tagEnd = xmlText.find('>', tagStart);
        if (tagEnd == std::string::npos)
        {
            break;
        }
        std::string textBeforeTag = xmlText.substr(position, tagStart - position);
        std::string tag = xmlText.substr(tagStart + 1, tagEnd - tagStart - 1);
        position = tagEnd + 1;

        if (tag.empty() || tag[0] == '?' || tag[0] == '!')
        {
            continue;   // <?xml ...?> declaration or <!-- comment -->
        }

        if (tag[0] == '/')
        {
            if (openTags.empty() == false)
            {
                bool isInsideSkippedTag = false;
                for (size_t tagIndex = 0; tagIndex < openTags.size(); tagIndex++)
                {
                    if (skippedTag.empty() == false && openTags[tagIndex] == skippedTag)
                    {
                        isInsideSkippedTag = true;
                    }
                }

                std::string value = TrimSpaces(UnescapeXml(textBeforeTag));
                if (lastTagWasOpening && value.empty() == false && isInsideSkippedTag == false && openTags.size() > 1)
                {
                    std::string path;
                    for (size_t tagIndex = 1; tagIndex < openTags.size(); tagIndex++)
                    {
                        if (path.empty() == false)
                        {
                            path += " / ";
                        }
                        path += openTags[tagIndex];
                    }
                    AddField(fields, path, value);
                }
                openTags.pop_back();
            }
            lastTagWasOpening = false;
        }
        else if (tag[tag.size() - 1] == '/')
        {
            lastTagWasOpening = false;   // Empty element like <NOTE/>
        }
        else
        {
            size_t nameEnd = tag.find_first_of(" \t\r\n");
            openTags.push_back(tag.substr(0, nameEnd));
            lastTagWasOpening = true;
        }
    }
}

// Converts the BEXT time reference (samples since midnight) to a timecode like 12:01:27;14
static std::string FormatTimecode(unsigned long long samplesSinceMidnight, unsigned int sampleRate,
                                  const std::string& rateText, bool isDropFrame)
{
    if (sampleRate == 0)
    {
        return "";
    }

    unsigned long long rateNumerator = 0;
    unsigned long long rateDenominator = 1;
    size_t slashPosition = rateText.find('/');
    if (slashPosition == std::string::npos)
    {
        rateNumerator = (unsigned long long)atoi(rateText.c_str());
    }
    else
    {
        rateNumerator = (unsigned long long)atoi(rateText.substr(0, slashPosition).c_str());
        rateDenominator = (unsigned long long)atoi(rateText.substr(slashPosition + 1).c_str());
    }

    char text[64];
    if (rateNumerator == 0 || rateDenominator == 0)
    {
        // Frame rate unknown: show hours, minutes, seconds and milliseconds.
        unsigned long long milliseconds = samplesSinceMidnight * 1000 / sampleRate;
        sprintf_s(text, sizeof(text), "%02llu:%02llu:%02llu.%03llu", (milliseconds / 3600000) % 24,
                  (milliseconds / 60000) % 60, (milliseconds / 1000) % 60, milliseconds % 1000);
        return text;
    }

    unsigned long long framesPerSecond = (rateNumerator + rateDenominator / 2) / rateDenominator;
    unsigned long long frameNumber = samplesSinceMidnight * rateNumerator / (rateDenominator * sampleRate);

    // Drop-frame timecode skips frame numbers 0 and 1 (0-3 at 59.94) every minute except every tenth minute.
    bool useDropFrame = isDropFrame && (framesPerSecond == 30 || framesPerSecond == 60);
    if (useDropFrame)
    {
        unsigned long long droppedPerMinute = framesPerSecond / 15;
        unsigned long long framesPerTenMinutes = framesPerSecond * 600 - droppedPerMinute * 9;
        unsigned long long framesPerMinute = framesPerSecond * 60 - droppedPerMinute;
        unsigned long long tenMinuteBlocks = frameNumber / framesPerTenMinutes;
        unsigned long long remainingFrames = frameNumber % framesPerTenMinutes;
        frameNumber += droppedPerMinute * 9 * tenMinuteBlocks;
        if (remainingFrames > droppedPerMinute)
        {
            frameNumber += droppedPerMinute * ((remainingFrames - droppedPerMinute) / framesPerMinute);
        }
    }

    unsigned long long frames = frameNumber % framesPerSecond;
    unsigned long long totalSeconds = frameNumber / framesPerSecond;
    sprintf_s(text, sizeof(text), "%02llu:%02llu:%02llu%c%02llu", (totalSeconds / 3600) % 24, (totalSeconds / 60) % 60,
              totalSeconds % 60, useDropFrame ? ';' : ':', frames);
    return text;
}

// Recorders write the date as 2026-11-22, 2026:11:22 or 2026/11/22 and the time as 12:01:27 or 12-01-27.
static std::string NormalizeDateTime(const std::string& date, const std::string& time)
{
    std::string normalizedDate = date;
    for (size_t index = 0; index < normalizedDate.size(); index++)
    {
        if (normalizedDate[index] == ':' || normalizedDate[index] == '/' || normalizedDate[index] == '.')
        {
            normalizedDate[index] = '-';
        }
    }
    std::string normalizedTime = time;
    for (size_t index = 0; index < normalizedTime.size(); index++)
    {
        if (normalizedTime[index] == '-' || normalizedTime[index] == '.')
        {
            normalizedTime[index] = ':';
        }
    }
    return TrimSpaces(normalizedDate + " " + normalizedTime);
}

WavFile::WavFile()
    : fileHandle(NULL)
    , mappingHandle(NULL)
    , fileData(NULL)
    , fileSize(0)
    , channelCount(0)
    , sampleRate(0)
    , frameCount(0)
    , bitsPerSample(0)
    , isFloatFormat(false)
    , timecodeIsDropFrame(false)
{
}

WavFile::~WavFile()
{
    Close();
}

bool WavFile::Open(const std::wstring& filePathToOpen, std::string& errorMessage)
{
    Close();

    // GENERIC_READ only: this handle cannot be used to write to the file.
    HANDLE openedFile = CreateFileW(filePathToOpen.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (openedFile == INVALID_HANDLE_VALUE)
    {
        errorMessage = "Cannot open the file.";
        return false;
    }
    fileHandle = openedFile;

    LARGE_INTEGER sizeOnDisk;
    if (GetFileSizeEx(openedFile, &sizeOnDisk) == FALSE || sizeOnDisk.QuadPart < 12)
    {
        errorMessage = "The file is empty or too small to be a WAV file.";
        Close();
        return false;
    }
    fileSize = (unsigned long long)sizeOnDisk.QuadPart;

    mappingHandle = CreateFileMappingW(openedFile, NULL, PAGE_READONLY, 0, 0, NULL);
    if (mappingHandle == NULL)
    {
        errorMessage = "Cannot map the file into memory.";
        Close();
        return false;
    }

    fileData = (const unsigned char*)MapViewOfFile(mappingHandle, FILE_MAP_READ, 0, 0, 0);
    if (fileData == NULL)
    {
        errorMessage = "Cannot map the file into memory.";
        Close();
        return false;
    }

    // Only the headers are parsed here, the audio data is not touched.
    drwav decoder;
    if (CreateDecoder(&decoder) == false)
    {
        errorMessage = "This is not a supported WAV file.";
        Close();
        return false;
    }
    channelCount = decoder.channels;
    sampleRate = decoder.sampleRate;
    frameCount = decoder.totalPCMFrameCount;
    bitsPerSample = decoder.bitsPerSample;
    isFloatFormat = (decoder.translatedFormatTag == DR_WAVE_FORMAT_IEEE_FLOAT);
    drwav_uninit(&decoder);

    if (channelCount < 1 || channelCount > MaximumTrackCount)
    {
        char message[128];
        sprintf_s(message, sizeof(message), "Unsupported track count: %d (maximum is %d).", channelCount, MaximumTrackCount);
        errorMessage = message;
        Close();
        return false;
    }

    filePath = filePathToOpen;
    trackNames.clear();
    trackMetadata.clear();
    for (int channelIndex = 0; channelIndex < channelCount; channelIndex++)
    {
        char defaultName[32];
        sprintf_s(defaultName, sizeof(defaultName), "Track %d", channelIndex + 1);
        trackNames.push_back(defaultName);
        trackMetadata.push_back(std::vector<MetadataField>());
    }

    // iXML is read first: it gives the track names and the timecode rate used to display the BEXT time reference.
    ReadChunkList();
    MetadataSection ixmlSection;
    ixmlSection.title = "iXML";
    ReadIxml(ixmlSection);
    MetadataSection bextSection;
    bextSection.title = "BEXT (Broadcast Wave)";
    MetadataSection descriptionSection;
    descriptionSection.title = "BEXT description";
    ReadBext(bextSection, descriptionSection);
    MetadataSection listInfoSection;
    listInfoSection.title = "LIST INFO";
    ReadListInfo(listInfoSection);

    fileMetadata.clear();
    AddFileSection();
    if (bextSection.fields.empty() == false)
    {
        fileMetadata.push_back(bextSection);
    }
    if (descriptionSection.fields.empty() == false)
    {
        fileMetadata.push_back(descriptionSection);
    }
    if (ixmlSection.fields.empty() == false)
    {
        fileMetadata.push_back(ixmlSection);
    }
    if (listInfoSection.fields.empty() == false)
    {
        fileMetadata.push_back(listInfoSection);
    }
    AddChunkSection();

    return true;
}

void WavFile::Close()
{
    if (fileData != NULL)
    {
        UnmapViewOfFile(fileData);
        fileData = NULL;
    }
    if (mappingHandle != NULL)
    {
        CloseHandle(mappingHandle);
        mappingHandle = NULL;
    }
    if (fileHandle != NULL)
    {
        CloseHandle(fileHandle);
        fileHandle = NULL;
    }
    fileSize = 0;
    channelCount = 0;
    sampleRate = 0;
    frameCount = 0;
    bitsPerSample = 0;
    isFloatFormat = false;
    trackNames.clear();
    filePath.clear();
    chunks.clear();
    timecodeRate.clear();
    timecodeIsDropFrame = false;
    recordingDateTime.clear();
    fileMetadata.clear();
    trackMetadata.clear();
}

bool WavFile::IsOpen() const
{
    return fileData != NULL;
}

bool WavFile::CreateDecoder(drwav* decoder) const
{
    if (fileData == NULL)
    {
        return false;
    }
    return drwav_init_memory(decoder, fileData, (size_t)fileSize, NULL) == DRWAV_TRUE;
}

int WavFile::GetChannelCount() const
{
    return channelCount;
}

unsigned int WavFile::GetSampleRate() const
{
    return sampleRate;
}

unsigned long long WavFile::GetFrameCount() const
{
    return frameCount;
}

unsigned int WavFile::GetBitsPerSample() const
{
    return bitsPerSample;
}

bool WavFile::IsFloatFormat() const
{
    return isFloatFormat;
}

const std::string& WavFile::GetTrackName(int channelIndex) const
{
    return trackNames[channelIndex];
}

const std::wstring& WavFile::GetFilePath() const
{
    return filePath;
}

const std::string& WavFile::GetRecordingDateTime() const
{
    return recordingDateTime;
}

const std::vector<MetadataSection>& WavFile::GetFileMetadata() const
{
    return fileMetadata;
}

const std::vector<MetadataField>& WavFile::GetTrackMetadata(int channelIndex) const
{
    return trackMetadata[channelIndex];
}

// Walks the RIFF/RF64 chunk list. Only chunk headers are read, so this is fast even for very large files.
void WavFile::ReadChunkList()
{
    chunks.clear();
    bool isRf64 = (memcmp(fileData, "RF64", 4) == 0) || (memcmp(fileData, "BW64", 4) == 0);
    unsigned long long rf64DataSize = 0;

    unsigned long long offset = 12;
    while (offset + 8 <= fileSize)
    {
        const unsigned char* chunkHeader = fileData + offset;
        unsigned long long sizeOfThisChunk = ReadLittleEndian32(chunkHeader + 4);

        // In RF64 files the real size of the data chunk is stored in the ds64 chunk.
        if (isRf64 && memcmp(chunkHeader, "ds64", 4) == 0 && sizeOfThisChunk >= 16)
        {
            rf64DataSize = ReadLittleEndian64(chunkHeader + 16);
        }
        if (isRf64 && memcmp(chunkHeader, "data", 4) == 0 && sizeOfThisChunk == 0xFFFFFFFF)
        {
            sizeOfThisChunk = rf64DataSize;
        }

        unsigned long long bytesLeftInFile = fileSize - offset - 8;
        if (sizeOfThisChunk > bytesLeftInFile)
        {
            sizeOfThisChunk = bytesLeftInFile;
        }

        ChunkInfo chunk;
        chunk.id = std::string((const char*)chunkHeader, 4);
        chunk.offset = offset + 8;
        chunk.size = sizeOfThisChunk;
        chunks.push_back(chunk);

        // Chunks are padded to an even size.
        offset = offset + 8 + sizeOfThisChunk + (sizeOfThisChunk % 2);
    }
}

const ChunkInfo* WavFile::FindChunk(const char* chunkId) const
{
    for (size_t chunkIndex = 0; chunkIndex < chunks.size(); chunkIndex++)
    {
        if (memcmp(chunks[chunkIndex].id.c_str(), chunkId, 4) == 0)
        {
            return &chunks[chunkIndex];
        }
    }
    return NULL;
}

// iXML is written by Zoom, Sound Devices and most field recorders. The track list looks like:
// <TRACK_LIST><TRACK><INTERLEAVE_INDEX>3</INTERLEAVE_INDEX><NAME>Boom</NAME></TRACK>...</TRACK_LIST>
void WavFile::ReadIxml(MetadataSection& ixmlSection)
{
    const ChunkInfo* chunk = FindChunk("iXML");
    if (chunk == NULL)
    {
        return;
    }
    std::string ixmlText((const char*)fileData + chunk->offset, (size_t)chunk->size);

    FlattenXml(ixmlText, "TRACK_LIST", ixmlSection.fields);
    timecodeRate = TrimSpaces(GetTagValue(ixmlText, "TIMECODE_RATE"));
    timecodeIsDropFrame = (TrimSpaces(GetTagValue(ixmlText, "TIMECODE_FLAG")) == "DF");

    size_t trackListStart = ixmlText.find("<TRACK_LIST>");
    if (trackListStart == std::string::npos)
    {
        return;
    }
    size_t trackListEnd = ixmlText.find("</TRACK_LIST>", trackListStart);
    if (trackListEnd == std::string::npos)
    {
        return;
    }

    size_t searchPosition = trackListStart;
    while (true)
    {
        size_t trackStart = ixmlText.find("<TRACK>", searchPosition);
        if (trackStart == std::string::npos || trackStart > trackListEnd)
        {
            break;
        }
        size_t trackEnd = ixmlText.find("</TRACK>", trackStart);
        if (trackEnd == std::string::npos)
        {
            break;
        }
        std::string trackText = ixmlText.substr(trackStart, trackEnd + 8 - trackStart);

        // INTERLEAVE_INDEX is the position in the file. CHANNEL_INDEX is the recorder input,
        // which can have gaps (e.g. 1, 2, 4, 6, 7) when some inputs were not recorded.
        std::string indexText = GetTagValue(trackText, "INTERLEAVE_INDEX");
        if (indexText.empty())
        {
            indexText = GetTagValue(trackText, "CHANNEL_INDEX");
        }
        int channelNumber = atoi(indexText.c_str());
        if (channelNumber >= 1 && channelNumber <= channelCount)
        {
            std::string trackName = TrimSpaces(UnescapeXml(GetTagValue(trackText, "NAME")));
            if (trackName.empty() == false)
            {
                trackNames[channelNumber - 1] = trackName;
            }
            FlattenXml(trackText, "", trackMetadata[channelNumber - 1]);
        }
        searchPosition = trackEnd;
    }
}

// Broadcast Wave "bext" chunk (EBU Tech 3285): fixed-size fields followed by the coding history.
void WavFile::ReadBext(MetadataSection& bextSection, MetadataSection& descriptionSection)
{
    const ChunkInfo* chunk = FindChunk("bext");
    if (chunk == NULL || chunk->size < 346)
    {
        return;
    }
    const unsigned char* data = fileData + chunk->offset;
    unsigned long long size = chunk->size;

    // Zoom and Sound Devices write "key=value" lines in the description (zTAKE=016, sSCENE=12, ...).
    std::string description = ReadFixedText(data, size, 0, 256);
    size_t lineStart = 0;
    while (lineStart < description.size())
    {
        size_t lineEnd = description.find_first_of("\r\n", lineStart);
        if (lineEnd == std::string::npos)
        {
            lineEnd = description.size();
        }
        std::string line = TrimSpaces(description.substr(lineStart, lineEnd - lineStart));
        if (line.empty() == false)
        {
            size_t equalPosition = line.find('=');
            if (equalPosition == std::string::npos)
            {
                AddField(descriptionSection.fields, "Text", line);
            }
            else if (equalPosition + 1 < line.size())
            {
                AddField(descriptionSection.fields, line.substr(0, equalPosition), line.substr(equalPosition + 1));
            }
        }
        lineStart = lineEnd + 1;
    }

    std::string originator = ReadFixedText(data, size, 256, 32);
    std::string originatorReference = ReadFixedText(data, size, 288, 32);
    std::string originationDate = ReadFixedText(data, size, 320, 10);
    std::string originationTime = ReadFixedText(data, size, 330, 8);
    unsigned long long timeReference = ReadLittleEndian64(data + 338);
    unsigned long long version = ReadLittleEndian16(data + 346);

    recordingDateTime = NormalizeDateTime(originationDate, originationTime);

    if (originator.empty() == false)
    {
        AddField(bextSection.fields, "Originator", originator);
    }
    if (originatorReference.empty() == false)
    {
        AddField(bextSection.fields, "Originator reference", originatorReference);
    }
    if (recordingDateTime.empty() == false)
    {
        AddField(bextSection.fields, "Recorded", recordingDateTime);
    }

    char text[128];
    sprintf_s(text, sizeof(text), "%llu samples", timeReference);
    AddField(bextSection.fields, "Time reference", text);
    std::string timecode = FormatTimecode(timeReference, sampleRate, timecodeRate, timecodeIsDropFrame);
    if (timecode.empty() == false)
    {
        if (timecodeRate.empty() == false)
        {
            timecode += "  @ " + timecodeRate + (timecodeIsDropFrame ? " DF" : " NDF");
        }
        AddField(bextSection.fields, "Start timecode", timecode);
    }

    sprintf_s(text, sizeof(text), "%llu", version);
    AddField(bextSection.fields, "BEXT version", text);

    // UMID (64 bytes), shown only when the recorder wrote one.
    if (size >= 412)
    {
        bool umidIsEmpty = true;
        std::string umidText;
        for (int byteIndex = 0; byteIndex < 64; byteIndex++)
        {
            unsigned char umidByte = data[348 + byteIndex];
            if (umidByte != 0)
            {
                umidIsEmpty = false;
            }
            char hexText[4];
            sprintf_s(hexText, sizeof(hexText), "%02X", umidByte);
            umidText += hexText;
        }
        if (umidIsEmpty == false)
        {
            AddField(bextSection.fields, "UMID", umidText);
        }
    }

    // Loudness values exist since BEXT version 2, stored in hundredths.
    if (version >= 2 && size >= 422)
    {
        const char* loudnessNames[5] = { "Loudness value (LUFS)", "Loudness range (LU)", "Max true peak (dBTP)",
                                         "Max momentary loudness (LUFS)", "Max short-term loudness (LUFS)" };
        for (int loudnessIndex = 0; loudnessIndex < 5; loudnessIndex++)
        {
            short storedValue = (short)ReadLittleEndian16(data + 412 + loudnessIndex * 2);
            if (storedValue != 0 && storedValue != 0x7FFF)
            {
                sprintf_s(text, sizeof(text), "%.2f", storedValue / 100.0);
                AddField(bextSection.fields, loudnessNames[loudnessIndex], text);
            }
        }
    }

    // Coding history: free text, one "A=PCM,F=48000,..." line per processing step.
    if (size > 602)
    {
        std::string codingHistory = ReadFixedText(data, size, 602, size - 602);
        if (codingHistory.empty() == false)
        {
            // Zoom writes one long line with ";" between entries.
            if (codingHistory.find('\n') == std::string::npos)
            {
                ReplaceAll(codingHistory, ";", ";\n");
                codingHistory = TrimSpaces(codingHistory);
            }
            AddField(bextSection.fields, "Coding history", codingHistory);
        }
    }
}

// Standard RIFF "LIST" chunk of type "INFO" (INAM = title, ICMT = comment, ICRD = date, ISFT = software...).
void WavFile::ReadListInfo(MetadataSection& listInfoSection)
{
    for (size_t chunkIndex = 0; chunkIndex < chunks.size(); chunkIndex++)
    {
        const ChunkInfo& chunk = chunks[chunkIndex];
        if (chunk.id != "LIST" || chunk.size < 4 || memcmp(fileData + chunk.offset, "INFO", 4) != 0)
        {
            continue;
        }

        unsigned long long offset = 4;
        while (offset + 8 <= chunk.size)
        {
            const unsigned char* subchunkHeader = fileData + chunk.offset + offset;
            std::string subchunkId((const char*)subchunkHeader, 4);
            unsigned long long subchunkSize = ReadLittleEndian32(subchunkHeader + 4);
            if (offset + 8 + subchunkSize > chunk.size)
            {
                break;
            }
            std::string value = ReadFixedText(subchunkHeader + 8, subchunkSize, 0, subchunkSize);
            if (value.empty() == false)
            {
                AddField(listInfoSection.fields, subchunkId, value);
                if (subchunkId == "ICRD" && recordingDateTime.empty())
                {
                    recordingDateTime = value;
                }
            }
            offset = offset + 8 + subchunkSize + (subchunkSize % 2);
        }
    }
}

void WavFile::AddFileSection()
{
    MetadataSection fileSection;
    fileSection.title = "File";

    char text[256];
    int byteCount = WideCharToMultiByte(CP_UTF8, 0, filePath.c_str(), (int)filePath.size(), NULL, 0, NULL, NULL);
    std::string pathText(byteCount, '\0');
    if (byteCount > 0)
    {
        WideCharToMultiByte(CP_UTF8, 0, filePath.c_str(), (int)filePath.size(), &pathText[0], byteCount, NULL, NULL);
    }
    AddField(fileSection.fields, "Path", pathText);

    sprintf_s(text, sizeof(text), "%.1f MB (%llu bytes)", fileSize / (1024.0 * 1024.0), fileSize);
    AddField(fileSection.fields, "Size", text);

    AddField(fileSection.fields, "Container", std::string((const char*)fileData, 4));

    sprintf_s(text, sizeof(text), "%u-bit %s", bitsPerSample, isFloatFormat ? "float" : "integer PCM");
    AddField(fileSection.fields, "Format", text);

    sprintf_s(text, sizeof(text), "%u Hz", sampleRate);
    AddField(fileSection.fields, "Sample rate", text);

    sprintf_s(text, sizeof(text), "%d", channelCount);
    AddField(fileSection.fields, "Tracks", text);

    double durationSeconds = (sampleRate > 0) ? (double)frameCount / sampleRate : 0.0;
    sprintf_s(text, sizeof(text), "%.3f s (%llu samples)", durationSeconds, frameCount);
    AddField(fileSection.fields, "Duration", text);

    fileMetadata.push_back(fileSection);
}

void WavFile::AddChunkSection()
{
    MetadataSection chunkSection;
    chunkSection.title = "Chunks";
    for (size_t chunkIndex = 0; chunkIndex < chunks.size(); chunkIndex++)
    {
        char text[64];
        sprintf_s(text, sizeof(text), "%llu bytes at offset %llu", chunks[chunkIndex].size, chunks[chunkIndex].offset);
        AddField(chunkSection.fields, chunks[chunkIndex].id, text);
    }
    fileMetadata.push_back(chunkSection);
}
