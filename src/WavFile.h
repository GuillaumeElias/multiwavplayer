#pragma once

#include "dr_wav.h"
#include <string>
#include <vector>

const int MaximumTrackCount = 64;

struct MetadataField
{
    std::string name;
    std::string value;
};

struct MetadataSection
{
    std::string title;
    std::vector<MetadataField> fields;
};

struct ChunkInfo
{
    std::string id;
    unsigned long long offset;   // Offset of the chunk data in the file
    unsigned long long size;
};

// A WAV file opened strictly read-only and memory-mapped.
// Nothing is loaded or copied when opening: Windows reads pages from disk only when they are accessed.
// Any attempt to write into the mapped memory would crash the program instead of changing the file.
class WavFile
{
public:
    WavFile();
    ~WavFile();

    bool Open(const std::wstring& filePathToOpen, std::string& errorMessage);
    void Close();
    bool IsOpen() const;

    // Every user (playback, waveform scan) needs its own decoder; they all share the same read-only memory.
    // The caller must call drwav_uninit() on the decoder when done.
    bool CreateDecoder(drwav* decoder) const;

    int GetChannelCount() const;
    unsigned int GetSampleRate() const;
    unsigned long long GetFrameCount() const;
    unsigned int GetBitsPerSample() const;
    bool IsFloatFormat() const;
    const std::string& GetTrackName(int channelIndex) const;
    const std::wstring& GetFilePath() const;

    // "2026-11-22 12:01:27", or empty if the recorder did not write it.
    const std::string& GetRecordingDateTime() const;
    // File-wide metadata: file info, BEXT, iXML, LIST-INFO, chunk list.
    const std::vector<MetadataSection>& GetFileMetadata() const;
    // iXML fields of one track (from its <TRACK> entry), may be empty.
    const std::vector<MetadataField>& GetTrackMetadata(int channelIndex) const;

private:
    void ReadChunkList();
    const ChunkInfo* FindChunk(const char* chunkId) const;
    void ReadIxml(MetadataSection& ixmlSection);
    void ReadBext(MetadataSection& bextSection, MetadataSection& descriptionSection);
    void ReadListInfo(MetadataSection& listInfoSection);
    void AddFileSection();
    void AddChunkSection();

    std::wstring filePath;
    void* fileHandle;
    void* mappingHandle;
    const unsigned char* fileData;
    unsigned long long fileSize;

    int channelCount;
    unsigned int sampleRate;
    unsigned long long frameCount;
    unsigned int bitsPerSample;
    bool isFloatFormat;
    std::vector<std::string> trackNames;

    std::vector<ChunkInfo> chunks;
    std::string timecodeRate;   // From iXML, e.g. "30000/1001"
    bool timecodeIsDropFrame;
    std::string recordingDateTime;
    std::vector<MetadataSection> fileMetadata;
    std::vector<std::vector<MetadataField> > trackMetadata;
};
