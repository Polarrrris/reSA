#pragma once

#include "AEStreamingDecoder.h"
#include "AETrackLoader.h"

// Not PC's (docs/ps2-picture.md): the PlayStation 2 disc's own tracks (AUDIO\STREAMS\*.PAK), as they are: the console's
// ADPCM, each channel in blocks of its own.
class CAEAdpcmDecoder : public CAEStreamingDecoder
{
    enum
    {
        LINE_BYTES = 16,
        LINE_SAMPLES = 28,
        BUFFER_LINES = 512,  // of each channel, read at a time: 0.6 seconds
        CHUNK_BYTES = 0x21000,  // the main pair's blocks, and the bass pair's or as much of nothing
        BLOCK_BYTES = 0x10000,  // the main pair's, a channel
        BASS_BYTES = 0x1000,  // the bass pair's, ahead of them
        SETTLE_LINES = 16  // decoded and dropped after a jump: a line builds on the samples before it
    };

    bool m_bInitialised;
    int m_Rate;
    int m_NumLines;  // of a channel
    int m_BlockStart;  // of the main pair in a chunk
    int m_NextLine;  // the first after the buffer's
    int m_BufferLines;
    int m_Sample;  // the next one to give, in the buffer
    int m_History[2][2];
    UInt8 m_Buffer[2][BUFFER_LINES * LINE_BYTES];
    Int16 m_Line[LINE_SAMPLES][2];

    bool ReadLines();
    void DecodeLine(int Line);

public:
    CAEAdpcmDecoder(CAEDataStream *pStream, const tTrackHeader *pHeader);
    virtual bool Initialise();
    virtual long FillBuffer(void *pBuffer, unsigned long Size);
    virtual long GetStreamLengthMs();
    virtual long GetStreamPlayTimeMs();
    virtual void SetCursor(unsigned long Ms);
    virtual long GetSampleRate();
    virtual int GetStreamID() { return m_pStream->m_ID; }
};
