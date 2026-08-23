// Decode an audio file through the Windows Media Foundation codecs.
// Usage: mf_decode_pcm.exe input.mp3 output.pcm
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <stdio.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

static int fail(const wchar_t *step, HRESULT result)
{
    fwprintf(stderr, L"%ls failed: 0x%08lX\n", step,
             static_cast<unsigned long>(result));
    return 1;
}

int wmain(int argc, wchar_t **argv)
{
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> pcm_type;
    FILE *output = nullptr;
    HRESULT result;
    int exit_code = 1;

    if (argc != 3) {
        fwprintf(stderr, L"usage: mf_decode_pcm.exe input output.pcm\n");
        return 2;
    }
    result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(result)) return fail(L"CoInitializeEx", result);
    result = MFStartup(MF_VERSION);
    if (FAILED(result)) {
        CoUninitialize();
        return fail(L"MFStartup", result);
    }

    result = MFCreateSourceReaderFromURL(argv[1], nullptr, &reader);
    if (FAILED(result)) goto cleanup;
    result = reader->SetStreamSelection(
        static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(result)) goto cleanup;
    result = reader->SetStreamSelection(
        static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
    if (FAILED(result)) goto cleanup;

    result = MFCreateMediaType(&pcm_type);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 16000);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 32000);
    if (FAILED(result)) goto cleanup;
    result = pcm_type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (FAILED(result)) goto cleanup;
    result = reader->SetCurrentMediaType(
                                         static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                         nullptr, pcm_type.Get());
    if (FAILED(result)) goto cleanup;

    if (_wfopen_s(&output, argv[2], L"wb") != 0 || output == nullptr) {
        result = HRESULT_FROM_WIN32(GetLastError());
        goto cleanup;
    }

    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        result = reader->ReadSample(
                                    static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0,
                                    nullptr, &flags, nullptr, &sample);
        if (FAILED(result)) goto cleanup;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;

        ComPtr<IMFMediaBuffer> buffer;
        BYTE *data = nullptr;
        DWORD length = 0;
        result = sample->ConvertToContiguousBuffer(&buffer);
        if (FAILED(result)) goto cleanup;
        result = buffer->Lock(&data, nullptr, &length);
        if (FAILED(result)) goto cleanup;
        if (length && fwrite(data, 1, length, output) != length) {
            buffer->Unlock();
            result = E_FAIL;
            goto cleanup;
        }
        buffer->Unlock();
    }
    exit_code = 0;

cleanup:
    if (output) fclose(output);
    if (FAILED(result)) fail(L"Media Foundation decode", result);
    reader.Reset();
    pcm_type.Reset();
    MFShutdown();
    CoUninitialize();
    return exit_code;
}
