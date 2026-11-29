#include "Mp4Writer.h"

// windows.h는 JUCE 헤더와 섞지 않는다. 이 파일은 Media Foundation만 쓴다.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>

#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")
#pragma comment (lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace
{

std::string failure (const char* what, HRESULT result)
{
    char text[160];
    std::snprintf (text, sizeof (text), "%s (0x%08lX)", what, static_cast<unsigned long> (result));
    return text;
}

constexpr LONGLONG ticksPerSecond = 10'000'000;    // Media Foundation의 시간 단위는 100ns

} // namespace

struct Mp4Writer::Impl
{
    ComPtr<IMFSinkWriter> writer;
    Settings settings;
    DWORD videoStream = 0, audioStream = 0;
    LONGLONG frameIndex = 0, audioFrames = 0;
    bool comStarted = false, mediaStarted = false, writing = false, hardware = false;

    /** 파일과 두 스트림을 만든다. useHardware이면 그래픽 카드의 인코더도 고를 수 있게 한다. */
    std::string create (const std::wstring& path, bool useHardware)
    {
        writer.Reset();
        frameIndex = 0;
        audioFrames = 0;

        ComPtr<IMFAttributes> attributes;
        auto result = MFCreateAttributes (&attributes, 2);

        if (FAILED (result))
            return failure ("MFCreateAttributes", result);

        attributes->SetUINT32 (MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, useHardware ? TRUE : FALSE);
        attributes->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);

        result = MFCreateSinkWriterFromURL (path.c_str(), nullptr, attributes.Get(), &writer);

        if (FAILED (result))
            return failure ("MFCreateSinkWriterFromURL", result);

        const auto width = static_cast<UINT32> (settings.width);
        const auto height = static_cast<UINT32> (settings.height);
        const auto rate = static_cast<UINT32> (settings.framesPerSecond);

        // 영상: 나가는 것(H.264)
        ComPtr<IMFMediaType> videoOut;
        MFCreateMediaType (&videoOut);
        videoOut->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        videoOut->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_H264);
        videoOut->SetUINT32 (MF_MT_AVG_BITRATE, static_cast<UINT32> (settings.videoBitsPerSecond));
        videoOut->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        videoOut->SetUINT32 (MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
        videoOut->SetUINT32 (MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        videoOut->SetUINT32 (MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
        videoOut->SetUINT32 (MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
        videoOut->SetUINT32 (MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        MFSetAttributeSize (videoOut.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio (videoOut.Get(), MF_MT_FRAME_RATE, rate, 1);
        MFSetAttributeRatio (videoOut.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        result = writer->AddStream (videoOut.Get(), &videoStream);

        if (FAILED (result))
            return failure ("AddStream video", result);

        // 영상: 넣는 것(32비트 RGB, 위에서 아래로)
        ComPtr<IMFMediaType> videoIn;
        MFCreateMediaType (&videoIn);
        videoIn->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        videoIn->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        videoIn->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        videoIn->SetUINT32 (MF_MT_DEFAULT_STRIDE, width * 4);
        videoIn->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        MFSetAttributeSize (videoIn.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio (videoIn.Get(), MF_MT_FRAME_RATE, rate, 1);
        MFSetAttributeRatio (videoIn.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        result = writer->SetInputMediaType (videoStream, videoIn.Get(), nullptr);

        if (FAILED (result))
            return failure ("SetInputMediaType video", result);

        const auto sampleRate = static_cast<UINT32> (settings.audioSampleRate);

        // 소리: 나가는 것(AAC)
        ComPtr<IMFMediaType> audioOut;
        MFCreateMediaType (&audioOut);
        audioOut->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        audioOut->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
        audioOut->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        audioOut->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
        audioOut->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        audioOut->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32> (settings.audioBitsPerSecond / 8));
        audioOut->SetUINT32 (MF_MT_AAC_PAYLOAD_TYPE, 0);

        result = writer->AddStream (audioOut.Get(), &audioStream);

        if (FAILED (result))
            return failure ("AddStream audio", result);

        // 소리: 넣는 것(16비트 PCM)
        ComPtr<IMFMediaType> audioIn;
        MFCreateMediaType (&audioIn);
        audioIn->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        audioIn->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
        audioIn->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        audioIn->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
        audioIn->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        audioIn->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        audioIn->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sampleRate * 4);
        audioIn->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);

        result = writer->SetInputMediaType (audioStream, audioIn.Get(), nullptr);

        if (FAILED (result))
            return failure ("SetInputMediaType audio", result);

        result = writer->BeginWriting();

        if (FAILED (result))
            return failure ("BeginWriting", result);

        writing = true;
        hardware = useHardware;
        return {};
    }

    std::string write (DWORD stream, const void* data, DWORD bytes, LONGLONG time, LONGLONG duration, int rows, int stride)
    {
        ComPtr<IMFMediaBuffer> buffer;
        auto result = MFCreateMemoryBuffer (bytes, &buffer);

        if (FAILED (result))
            return failure ("MFCreateMemoryBuffer", result);

        BYTE* target = nullptr;
        result = buffer->Lock (&target, nullptr, nullptr);

        if (FAILED (result))
            return failure ("Lock", result);

        if (rows > 0)
        {
            const auto rowBytes = static_cast<DWORD> (settings.width * 4);
            MFCopyImage (target, static_cast<LONG> (rowBytes), static_cast<const BYTE*> (data), stride, rowBytes, static_cast<DWORD> (rows));
        }
        else
        {
            std::memcpy (target, data, bytes);
        }

        buffer->Unlock();
        buffer->SetCurrentLength (bytes);

        ComPtr<IMFSample> sample;
        result = MFCreateSample (&sample);

        if (FAILED (result))
            return failure ("MFCreateSample", result);

        sample->AddBuffer (buffer.Get());
        sample->SetSampleTime (time);
        sample->SetSampleDuration (duration);

        result = writer->WriteSample (stream, sample.Get());
        return FAILED (result) ? failure ("WriteSample", result) : std::string();
    }
};

Mp4Writer::Mp4Writer() : impl (std::make_unique<Impl>())
{
}

Mp4Writer::~Mp4Writer()
{
    close();
}

bool Mp4Writer::isUsingHardware() const noexcept
{
    return impl->hardware;
}

std::string Mp4Writer::open (const std::wstring& path, const Settings& settings)
{
    close();
    impl->settings = settings;

    if (settings.width <= 0 || settings.height <= 0 || (settings.width & 1) != 0 || (settings.height & 1) != 0)
        return "frame size must be even";

    // 이미 다른 방식으로 초기화된 스레드면(RPC_E_CHANGED_MODE) 그대로 쓴다.
    impl->comStarted = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));

    if (const auto result = MFStartup (MF_VERSION, MFSTARTUP_NOSOCKET); FAILED (result))
        return failure ("MFStartup", result);

    impl->mediaStarted = true;

    // 그래픽 카드의 인코더를 먼저 써 보고, 안 열리면 소프트웨어 인코더로 연다.
    auto error = impl->create (path, true);

    if (! error.empty())
    {
        impl->writer.Reset();
        DeleteFileW (path.c_str());
        error = impl->create (path, false);
    }

    if (! error.empty())
        close();

    return error;
}

std::string Mp4Writer::writeFrame (const std::uint8_t* pixels, int stride)
{
    if (! impl->writing)
        return "not open";

    const auto rate = static_cast<LONGLONG> (impl->settings.framesPerSecond);
    const auto time = impl->frameIndex * ticksPerSecond / rate;
    const auto next = (impl->frameIndex + 1) * ticksPerSecond / rate;
    ++impl->frameIndex;

    return impl->write (impl->videoStream, pixels, static_cast<DWORD> (impl->settings.width * 4 * impl->settings.height),
                        time, next - time, impl->settings.height, stride);
}

std::string Mp4Writer::writeAudio (const std::int16_t* interleaved, int numFrames)
{
    if (! impl->writing)
        return "not open";

    if (numFrames <= 0)
        return {};

    const auto rate = static_cast<LONGLONG> (impl->settings.audioSampleRate);
    const auto time = impl->audioFrames * ticksPerSecond / rate;
    const auto next = (impl->audioFrames + numFrames) * ticksPerSecond / rate;
    impl->audioFrames += numFrames;

    return impl->write (impl->audioStream, interleaved, static_cast<DWORD> (numFrames) * 4, time, next - time, 0, 0);
}

std::string Mp4Writer::close()
{
    std::string error;

    if (impl->writing)
    {
        if (const auto result = impl->writer->Finalize(); FAILED (result))
            error = failure ("Finalize", result);

        impl->writing = false;
    }

    impl->writer.Reset();

    if (impl->mediaStarted)
    {
        MFShutdown();
        impl->mediaStarted = false;
    }

    if (impl->comStarted)
    {
        CoUninitialize();
        impl->comStarted = false;
    }

    return error;
}
