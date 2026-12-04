#include "AudioMonitor.hpp"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace {
    using namespace std::chrono_literals;

    // Minimal owning COM pointer (releases on scope exit)
    template <typename T>
    struct ComPtr {
        T* ptr = nullptr;
        ComPtr() = default;
        ComPtr(const ComPtr&) = delete;
        ComPtr& operator=(const ComPtr&) = delete;
        ~ComPtr() { if (ptr) ptr->Release(); }
        T* operator->() const { return ptr; }
        void** out() { return reinterpret_cast<void**>(&ptr); }
    };

    std::wstring deviceId(IMMDevice* device) {
        LPWSTR rawId = nullptr;
        if (FAILED(device->GetId(&rawId)) || !rawId) return L"";
        std::wstring id(rawId);
        CoTaskMemFree(rawId);
        return id;
    }

    std::wstring defaultOutputDeviceId(IMMDeviceEnumerator* enumerator) {
        ComPtr<IMMDevice> device;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device.ptr))) return L"";
        return deviceId(device.ptr);
    }
}

SystemAudioMonitor::~SystemAudioMonitor() {
    stop();
}

void SystemAudioMonitor::start() {
    if (m_thread.joinable()) return;
    m_stop = false;
    m_thread = std::thread(&SystemAudioMonitor::run, this);
}

void SystemAudioMonitor::stop() {
    m_stop = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void SystemAudioMonitor::run() {
    const bool comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

    while (!m_stop) {
        // A clean return means the output device changed: reconnect right away.
        // A failure (no device, device unplugged...) waits ~2 s before retrying.
        if (!captureSession()) {
            for (int i = 0; i < 20 && !m_stop; ++i) {
                std::this_thread::sleep_for(100ms);
            }
        }
    }

    if (comReady) CoUninitialize();
}

bool SystemAudioMonitor::captureSession() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), enumerator.out()))) {
        return false;
    }

    ComPtr<IMMDevice> device;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device.ptr))) return false;
    const std::wstring activeDeviceId = deviceId(device.ptr);

    ComPtr<IAudioClient> client;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out()))) return false;

    // Shared-mode mix format: 32-bit float on modern Windows, 16-bit PCM on rare drivers
    WAVEFORMATEX* format = nullptr;
    if (FAILED(client->GetMixFormat(&format))) return false;
    const unsigned int bitsPerSample = format->wBitsPerSample;
    const unsigned int channels      = format->nChannels;

    HRESULT hr = E_FAIL;
    if (bitsPerSample == 32 || bitsPerSample == 16) {
        constexpr REFERENCE_TIME bufferDuration = 10000000; // 1 s, in 100 ns units
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                bufferDuration, 0, format, nullptr);
    }
    CoTaskMemFree(format);
    if (FAILED(hr)) return false;

    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), capture.out()))) return false;
    if (FAILED(client->Start())) return false;

    m_capturing = true;
    bool healthy = true;

    auto lastPacketTime  = std::chrono::steady_clock::now();
    auto lastDeviceCheck = lastPacketTime;

    while (!m_stop && healthy) {
        std::this_thread::sleep_for(15ms);

        double sumSquare = 0.0;
        std::size_t sampleTotal = 0;

        UINT32 packetFrames = 0;
        healthy = SUCCEEDED(capture->GetNextPacketSize(&packetFrames));

        while (healthy && packetFrames > 0) {
            BYTE*  data   = nullptr;
            UINT32 frames = 0;
            DWORD  flags  = 0;
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                healthy = false;
                break;
            }

            const std::size_t samples = static_cast<std::size_t>(frames) * channels;
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                if (bitsPerSample == 32) {
                    const float* pcm = reinterpret_cast<const float*>(data);
                    for (std::size_t i = 0; i < samples; ++i) {
                        sumSquare += static_cast<double>(pcm[i]) * pcm[i];
                    }
                } else {
                    const std::int16_t* pcm = reinterpret_cast<const std::int16_t*>(data);
                    for (std::size_t i = 0; i < samples; ++i) {
                        const double s = pcm[i] / 32768.0;
                        sumSquare += s * s;
                    }
                }
            }
            sampleTotal += samples;

            capture->ReleaseBuffer(frames);
            healthy = SUCCEEDED(capture->GetNextPacketSize(&packetFrames));
        }

        const auto now = std::chrono::steady_clock::now();
        if (sampleTotal > 0) {
            m_rms.store(static_cast<float>(std::sqrt(sumSquare / sampleTotal)), std::memory_order_relaxed);
            lastPacketTime = now;
        } else if (now - lastPacketTime > 100ms) {
            // Loopback delivers no packets at all while nothing is playing
            m_rms.store(0.0f, std::memory_order_relaxed);
        }

        // Follow the user to a new default output device (headphones, HDMI...)
        if (now - lastDeviceCheck > 2s) {
            lastDeviceCheck = now;
            if (defaultOutputDeviceId(enumerator.ptr) != activeDeviceId) break;
        }
    }

    client->Stop();
    m_capturing = false;
    m_rms.store(0.0f, std::memory_order_relaxed);
    return healthy;
}
