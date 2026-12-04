#pragma once
#include <atomic>
#include <thread>

// ============================================================================
// System Audio Monitor
// ============================================================================
// Captures whatever the PC is playing (Spotify, YouTube, games...) through
// WASAPI loopback on the default output device and publishes its loudness.
// Runs on its own thread; restarts automatically when the output device
// changes (e.g. headphones plugged in) and retries if none is available.
class SystemAudioMonitor {
public:
    SystemAudioMonitor() = default;
    ~SystemAudioMonitor();

    SystemAudioMonitor(const SystemAudioMonitor&) = delete;
    SystemAudioMonitor& operator=(const SystemAudioMonitor&) = delete;

    void start();
    void stop();

    // Loudness (RMS, 0..1) of the most recent ~15 ms of system output
    float rms() const { return m_rms.load(std::memory_order_relaxed); }

    // True while a loopback capture session is running
    bool isCapturing() const { return m_capturing.load(std::memory_order_relaxed); }

private:
    void run();
    bool captureSession();

    std::thread         m_thread;
    std::atomic<bool>   m_stop{false};
    std::atomic<bool>   m_capturing{false};
    std::atomic<float>  m_rms{0.0f};
};
