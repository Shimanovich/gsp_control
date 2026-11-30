#pragma once

// H.264 over RTP/UDP — тот же путь, что
//   udpsrc ! application/x-rtp,payload=96 ! rtph264depay ! avdec_h264
// Без avformat/SDP: свой сокет + depay + libavcodec.

#include <QObject>
#include <QDebug>

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <queue>
#include <thread>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include <chrono>
#include <map>
#include <queue>
#include <condition_variable>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using UdpSocket = SOCKET;
#else
using UdpSocket = int;
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

class VideoRecorder;

class udpDec : public QObject
{
    Q_OBJECT

public:
    struct PlayerInitStructure {
        int  udpport      = 5000;
        int  udptimeout   = 50;
        int  socketTimeoutMs = 5;
        int  jitterMs = 120;
        char adapterName[64] = {0};
        char bindAddress[64] = {0};     // как udpsrc address=, пусто = 0.0.0.0
        int  imageWidth   = 0;
        int  imageHeight  = 0;
        std::queue<AVFrame>* pFrameOutQueue = nullptr;
        std::mutex *phframeMutex = nullptr;
    };

    explicit udpDec(PlayerInitStructure* param, QObject* parent = nullptr);
    ~udpDec() override;

    void stopThread();
    bool on();
    void off();
    bool state() const { return m_enable.load(); }

    bool startListening();
    void setRecorder(VideoRecorder* recorder) { m_recorder = recorder; }

    int incomingWidth()  const { return m_winWidth; }
    int incomingHeight() const { return m_winHeight; }
    uint64_t bytesReceived() const { return m_bytesReceived.load(); }
    bool captureTimeMs(uint64_t& out) const;

signals:
    void incomingResolutionChanged(int width, int height);

private:
    uint16_t             m_recudpport = 0;
    char                 m_adapterName[64] = {0};
    char                 m_bindAddress[64] = {0};
    int                  m_winWidth  = 0;
    int                  m_winHeight = 0;
    std::queue<AVFrame>* m_frameQueue = nullptr;
    std::mutex*          m_phframeMutex = nullptr;
    VideoRecorder*       m_recorder = nullptr;

    uint16_t m_seiCapX = 0;
    uint16_t m_seiCapY = 0;
    uint16_t m_seiCapW = 0;
    uint16_t m_seiCapH = 0;
    bool     m_seiCapValid = false;
    std::atomic<uint64_t> m_captureTimeMs{0};
    std::atomic<bool>     m_hasCaptureTime{false};

    std::atomic<bool> m_active{true};
    std::atomic<bool> m_enable{false};
    std::atomic<bool> m_opened{false};

    std::thread m_decodeThread;
    std::thread m_recvThread;
    std::mutex  m_pktMutex;
    std::condition_variable m_pktCv;
    std::queue<std::vector<uint8_t>> m_pktQueue;
    std::mutex  m_openMutex;

    AVCodecContext*     codec_ctx   = nullptr;
    const AVCodec*      codec       = nullptr;
    AVFrame*            frame_yuv   = nullptr;
    AVPacket*           packet      = nullptr;
    SwsContext*         convert_ctx = nullptr;
    AVFrame             dst{};
    AVPixelFormat       src_pixfmt  = AV_PIX_FMT_NONE;
    AVPixelFormat       dst_pixfmt  = AV_PIX_FMT_BGR24;

    UdpSocket           m_sock = static_cast<UdpSocket>(-1);
    std::atomic<uint64_t> m_bytesReceived{0};
    std::vector<uint8_t> m_au;
    std::vector<uint8_t> m_pendingAu;
    bool                m_havePendingAu = false;
    uint32_t            m_rtpTs = 0;
    bool                m_haveTs = false;
    bool                m_fuActive = false;
    uint16_t            m_lastSeq = 0;
    bool                m_haveSeq = false;
    bool                m_waitIdr = false;
    bool                m_haveParams = false;
    std::vector<uint8_t> m_sps;
    std::vector<uint8_t> m_pps;
    int                 m_frameTimeoutMs = 40;
    int                 m_socketTimeoutMs = 5;
    int                 m_jitterMs = 120;
    std::map<uint16_t, std::vector<uint8_t>> m_reorder;
    std::map<uint16_t, std::chrono::steady_clock::time_point> m_reorderAt;
    bool                m_auTiming = false;
    std::chrono::steady_clock::time_point m_auStart{};

    void decodeLoop();
    void recvLoop();
    bool openInput();
    void closeInput();
    void closeInputUnlocked();
    int  drainSocket();
    void enqueueRtp(const uint8_t* data, int size);
    void flushReorder();
    bool handleRtpPacket(const uint8_t* data, int size);
    bool appendNal(const uint8_t* nal, int size);
    void finishAccessUnit();
    bool decodeAccessUnit(const uint8_t* data, int size);
    bool emitDecodedFrames();
    void resetRtpState();
    void dropCurrentAu();
    bool auTimedOut() const;
    void noteAuPacket();
    void tryParseSeiTime(const uint8_t* data, int size);
    static int decodeInterruptCb(void* opaque);

    static AVFrame deepCopyFrame(const AVFrame& src);
    static void    freeFrameData(AVFrame& f);
    static bool    isUsableCaptureXY(uint16_t x, uint16_t y);
    static bool    isUsableCaptureWH(uint16_t w, uint16_t h);
};
