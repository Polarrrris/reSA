// Not PC's: see AEAdpcmDecoder.h. A track is chunks of 0x21000 bytes: with four channels first the bass pair (750 Hz, made
// for the console's bass of its own; the main pair has it too, so it isn't read), then 0x10000 bytes of the left channel
// and as many of the right one.
#include "AEAdpcmDecoder.h"

CAEAdpcmDecoder::CAEAdpcmDecoder(CAEDataStream *pStream, const tTrackHeader *pHeader)
    : CAEStreamingDecoder(pStream), m_bInitialised(false), m_Rate(0), m_NumLines(0), m_BlockStart(0), m_NextLine(0),
      m_BufferLines(0), m_Sample(0)
{
    memset(m_History, 0, sizeof(m_History));
    if (pHeader->NumStreams != 2 && pHeader->NumStreams != 4)
        return;
    const tStream *pMain = &pHeader->Streams[pHeader->NumStreams - 2];
    m_Rate = pMain->Frequency;
    m_NumLines = (int)(pMain->NumBytes / LINE_BYTES);
    m_BlockStart = pHeader->NumStreams == 4 ? BASS_BYTES : 0;
}

bool CAEAdpcmDecoder::Initialise()
{
    m_bInitialised = m_pStream && m_Rate > 0 && m_NumLines > 0;
    return m_bInitialised;
}

bool CAEAdpcmDecoder::ReadLines()
{
    const int LinesInBlock = BLOCK_BYTES / LINE_BYTES;
    int Lines = MIN(m_NumLines - m_NextLine, (int)BUFFER_LINES);
    Lines = MIN(Lines, LinesInBlock - m_NextLine % LinesInBlock);
    m_Sample = 0;
    m_BufferLines = 0;
    if (Lines <= 0)
        return false;
    int Pos = m_NextLine / LinesInBlock * CHUNK_BYTES + m_BlockStart + m_NextLine % LinesInBlock * LINE_BYTES;
    for (int Channel = 0; Channel < 2; Channel++)
    {
        m_pStream->Seek(Pos + Channel * BLOCK_BYTES, FILE_BEGIN);
        if (m_pStream->FillBuffer(m_Buffer[Channel], Lines * LINE_BYTES) != (size_t)(Lines * LINE_BYTES))
            return false;
    }
    m_NextLine += Lines;
    m_BufferLines = Lines;
    return true;
}

void CAEAdpcmDecoder::DecodeLine(int Line)
{
    static const int Filters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};

    for (int Channel = 0; Channel < 2; Channel++)
    {
        const UInt8 *pLine = &m_Buffer[Channel][Line * LINE_BYTES];
        const int Shift = pLine[0] & 15;
        const int *pFilter = Filters[MIN(pLine[0] >> 4, 4)];
        int Last = m_History[Channel][0], Before = m_History[Channel][1];
        for (int i = 0; i < LINE_SAMPLES; i++)
        {
            int Value = pLine[2 + i / 2] >> (i & 1) * 4 & 15;
            if (Value > 7)
                Value -= 16;
            Value = (Value * 4096 >> Shift) + ((Last * pFilter[0] + Before * pFilter[1] + 32) >> 6);
            Value = Value < -32768 ? -32768 : Value > 32767 ? 32767 : Value;
            Before = Last;
            Last = Value;
            m_Line[i][Channel] = (Int16)Value;
        }
        m_History[Channel][0] = Last;
        m_History[Channel][1] = Before;
    }
}

long CAEAdpcmDecoder::FillBuffer(void *pBuffer, unsigned long Size)
{
    unsigned long Done = 0;

    if (!m_bInitialised)
        return 0;
    while (Size - Done >= sizeof(m_Line[0]))
    {
        if (m_Sample >= m_BufferLines * LINE_SAMPLES && !ReadLines())
            break;
        const int First = m_Sample % LINE_SAMPLES;
        if (First == 0)
            DecodeLine(m_Sample / LINE_SAMPLES);
        const int Samples = MIN(LINE_SAMPLES - First, (int)((Size - Done) / sizeof(m_Line[0])));
        memcpy((char *)pBuffer + Done, m_Line[First], Samples * sizeof(m_Line[0]));
        Done += Samples * sizeof(m_Line[0]);
        m_Sample += Samples;
    }
    return (long)Done;
}

long CAEAdpcmDecoder::GetStreamLengthMs()
{
    return m_bInitialised ? (long)((double)m_NumLines * LINE_SAMPLES * 1000.0 / m_Rate) : -1;
}

long CAEAdpcmDecoder::GetStreamPlayTimeMs()
{
    if (!m_bInitialised)
        return -1;
    return (long)(((double)(m_NextLine - m_BufferLines) * LINE_SAMPLES + m_Sample) * 1000.0 / m_Rate);
}

void CAEAdpcmDecoder::SetCursor(unsigned long Ms)
{
    if (!m_bInitialised)
        return;
    int Line = (int)((double)Ms * m_Rate / (1000.0 * LINE_SAMPLES));
    Line = MIN(Line, m_NumLines);
    int From = MAX(Line - SETTLE_LINES, 0);
    memset(m_History, 0, sizeof(m_History));
    m_NextLine = From;
    m_BufferLines = m_Sample = 0;
    while (From < Line)
    {
        if (m_Sample >= m_BufferLines * LINE_SAMPLES && !ReadLines())
            break;
        DecodeLine(m_Sample / LINE_SAMPLES);
        m_Sample += LINE_SAMPLES;
        From++;
    }
}

long CAEAdpcmDecoder::GetSampleRate()
{
    return m_bInitialised ? m_Rate : -1;
}
