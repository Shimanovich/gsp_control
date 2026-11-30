#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "gsp_control_global.h"

#include <QMainWindow>
#include <QTimer>
#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QEvent>
class QLabel;
class QDialog;
#include <queue>
#include <mutex>

#include "udpcommunicator.h"
#include "joystickmanager.h"
#include "cameracontroller.h"
#include "thermalcontroller.h"
#include "gyrocontroller.h"
#include "rangefindercontroller.h"
#include "udpReceiveAndDecode.h"
#include "videorecorder.h"
#include "keyboardmanager.h"
#include "jetsoncontroller.h"
#include "mocstatusdialog.h"


class QSettings;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class GSP_CONTROL_EXPORT MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onConnectClicked();
    void onGoToZeroClicked();
    void onShootClicked();
    void updateGyroAngles(float roll, float pitch);
    void updateGyroTemperatures(int imuTempC, int frameImuTempC);
    void updateJoystickStatus(bool connected);
    void updateConnectionStatus(bool connected);

    void onJoystickButtonPressed(int button);
    void onJoystickButtonReleased(int button);

    void onKeyBoardButtonPressed(int button);
    void onKeyBoardButtonReleased(int button);

    void on_radioZeroMode_clicked(bool checked);
    void on_radioSpeedMode_clicked(bool checked);
    void on_radioHeadingMode_clicked(bool checked);
    void on_radioStabNull_clicked(bool checked);
    void on_radioAngleMode_clicked(bool checked);
    void on_radioMotorsOff_clicked(bool checked);
    void on_btnGyroReset_clicked();
    void on_btnGyroTempCalib_clicked();
    void onGyroCalibResult(bool ok, const QString& message);
    void onAngleTargetChanged();
    void onDisconnectClicked();
    void onHelpClicked();
    void onCalibrateJoyClicked();

    void onTpvPaletteChanged(int index);
    void onTpvToneChanged(int index);
    void onTpvModeChanged(int index);
    void onTpvDenoiseChanged(int value);
    void onTpvDetailChanged(int value);
    void onTpvBrightChanged(int value);
    void onTpvContrastChanged(int value);
    void onTpvShutterClicked();
    void onFocalTempUpdated(double celsius);
    void on_btnAutofocus_clicked();
    void on_btnFocusInf_clicked();
    void onZoomPositionUpdated(float magnification);
    void onZoomSliderReleased();
    void on_zoom_prev_clicked();
    void on_zoom_next_clicked();
    void on_BrIghtUP_clicked();
    void on_BrightDW_clicked();
    void on_BrightReset_clicked();
    void onMeasurementReceived(float distanceMeters, uint8_t status);

    // Video
    void onVideoStartClicked();
    void onVideoStopClicked();
    void onRecordToggled(bool checked);
    void saveSnapshot();
    void onVideoTimer();
    void onIncomingResolutionChanged(int width, int height);

    // Jetson / JEP
    void onChannelTvToggled(bool checked);
    void onChannelTpvToggled(bool checked);
    void onJetsonSetClicked();
    void onDisplayChannelClicked();
    void switchDisplayChannel(bool force);
    void bindDisplayQueues();
    udpDec* displayedDecoder() const;
    void onSecondChannelToggled(bool checked);
    void updateSecondChannelOption();
    void onCtrlChannelChanged(int index);
    void onMdplOptionChanged();
    void applyMdplOptionsToUi(const QString& channel);
    void startStopChannel(const QString& channel, bool start);
    void updateChannelStatsLabels();
    void onTrackStartClicked();
    void onTrackStopClicked();
    void onConvergePressed();
    void onConvergeReleased();
    void onPidSettingsClicked();
    void onMdplStatus(const QString& stat);
    void onJetsonHwStatus(const JetsonHwStatus& st);
    void onCaptAck(const QString& stat);
    void onCaptStateUpdated(CaptState state);

    void onMocStatusClicked();
    void onMocPoll();
    void onMocPacket(uint8_t sourceId, const QByteArray& payload);

    void on_spinSpeedMultiplier_valueChanged(int value);
    void on_checkInvertPitch_toggled(bool checked);



private:
    Ui::MainWindow *ui;

    UdpCommunicator* m_udp = nullptr;
    JoystickManager* m_joystick = nullptr;
    KeyboardManager* m_keyboard = nullptr;

    CameraController* m_camera = nullptr;
    ThermalController* m_thermal = nullptr;
    GyroController* m_gyro = nullptr;
    RangefinderController* m_rangefinder = nullptr;
    JetsonController* m_jetson = nullptr;
    QLabel* m_jetsonHwLabel = nullptr;
    QLabel* m_syncLabel = nullptr;
    void updateCaptureSyncLabel();

    // МОС status (Приложение Л)
    MocStatusDialog* m_mocDialog = nullptr;
    QTimer* m_mocPollTimer = nullptr;
    int m_mocPollIndex = 0;
    static constexpr uint8_t kMocAddress = 33;

    QString m_configPath = "config.ini";

    bool m_isSpeedMode = false;
    bool m_isHeadingMode = false;
    bool m_isStabNullMode = false;
    bool m_isAngleMode = false;
    bool m_isMotorsOffMode = false;
    QTimer* m_speedSendTimer = nullptr;
    double m_speedMultiplier = 1.0;
    float m_zoomMagnification = 1.0f;
    float m_headingYawDeg = 0.0f;
    float m_headingPitchDeg = 0.0f;
    float m_angleAzMin = -180.0f;
    float m_angleAzMax = 180.0f;
    float m_angleElMin = -90.0f;
    float m_angleElMax = 90.0f;

    // SDL-индексы кнопок из [Joystick] config.ini
    int m_btnZoomIn = 9;
    int m_btnZoomOut = 7;
    int m_btnZoomNext = 6;
    int m_btnZoomPrev = 8;
    int m_btnBrightnessUp = 10;
    int m_btnBrightnessDown = 12;
    int m_btnRangefinderShot = 1;
    int m_btnAutofocus = 2;
    int m_btnFocusInfinity = 3;
    int m_btnTrack = 4;
    int m_btnTrackCancel = 5;
    int m_btnConverge = 15;
    int m_btnHeading = 11;
    int m_btnSpeedUp = 13;
    int m_btnSpeedDown = 14;
    int m_btnChannelSwitch = 0;
    int m_btnSnapshot = 0;

    // Video
    udpDec*                 m_videoDec = nullptr;
    udpDec*                 m_videoDec2 = nullptr;
    QDialog*                m_secondWindow = nullptr;
    QLabel*                 m_secondLabel = nullptr;
    std::queue<AVFrame>     m_frameQueue2;
    std::mutex              m_frameMutex2;
    VideoRecorder           m_recorder;      // TV
    VideoRecorder           m_recorderTpv;   // TPV
    std::queue<AVFrame>     m_frameQueue;
    std::mutex              m_frameMutex;
    std::queue<AVFrame>*    m_dispQueue = nullptr;
    std::mutex*             m_dispMutex = nullptr;
    std::queue<AVFrame>*    m_otherQueue = nullptr;
    std::mutex*             m_otherMutex = nullptr;  // Вместо HANDLE m_frameMutex = nullptr;
    QTimer*                 m_videoTimer = nullptr;
    int                     m_videoPort = 5004;
    int                     m_decPort = 5400;
    int                     m_dec2Port = 5402;
    int                     m_tvPort = 5400;
    int                     m_tpvPort = 5402;
    QString                 m_displayChannel = QStringLiteral("TV");
    bool                    m_tvStreamActive = false;
    bool                    m_tpvStreamActive = false;
    int                     m_tvResW = 0, m_tvResH = 0;
    int                     m_tpvResW = 0, m_tpvResH = 0;
    double                  m_tvFps = 0.0, m_tpvFps = 0.0;
    double                  m_tvKbps = 0.0, m_tpvKbps = 0.0;
    uint64_t                m_tvLastBytes = 0, m_tpvLastBytes = 0;
    int                     m_tvFpsCount = 0, m_tpvFpsCount = 0;
    QElapsedTimer           m_tvRateTimer, m_tpvRateTimer;
    QElapsedTimer           m_tvFpsTimer, m_tpvFpsTimer;
    int                     m_videoTimeoutMs = 40;
    int                     m_socketTimeoutMs = 5;
    int                     m_jitterMs = 150;
    QString                 m_videoBindAddress;

    CaptState               m_captState;
    int                     m_lastFrameW = 0;
    int                     m_lastFrameH = 0;
    QImage                  m_lastFrame;
    int                     m_dispPixW = 0;
    int                     m_dispPixH = 0;
    int                     m_dispResW = 0;
    int                     m_dispResH = 0;
    int                     m_drawStrobeW = 64;
    int                     m_drawStrobeH = 64;
    int                     m_seiStrobeX = 0;
    int                     m_seiStrobeY = 0;
    bool                    m_seiStrobeValid = false;
    bool                    m_lockModeWhileTracking = true;
    bool                    m_convergeUi = false;
    bool                    m_convergeJoy = false;
    bool                    m_jetsonZoomActive = false;
    bool                    m_gyroCalibPending = false;

    bool                    m_selActive = false;
    QPoint                  m_selStart;
    QPoint                  m_selCurrent;
    QElapsedTimer           m_fpsTimer;
    int                     m_fpsFrameCount = 0;
    double                  m_currentFps = 0.0;
    bool                    m_fpsValid = false;

    QElapsedTimer           m_rateTimer;
    uint64_t                m_lastBytes = 0;
    double                  m_currentKbps = 0.0;

    void setupControllers();
    void loadAllSettings();
    void updateControlMode();
    void sendJoystickSpeed();
    void sendZeroPos();
    void sendHeadingPos();
    void sendStabNullPos();
    void sendAnglePos();
    bool tryJoystickSpeedOverride();
    void loadHeadingAnglesFromConfig(QSettings& s);
    void activateHeadingMode();
    void toggleHeadingSpeedMode();
    void adjustSpeedMultiplier(int direction);
    bool readValidatedAngles(float& azDeg, float& elDeg, bool showError);

    void setupVideo();
    void setupSecondVideo();
    void attachRecorders();
    void updateChannelRates();
    void stopSecondVideo();
    void updateSecondFrame();
    void stopVideo();
    void resetFpsMeter();
    void noteIncomingFrames(int count);
    void updateVideoStatusLabel();
    void updateVideoRate();

    void drawCaptureStrobe(QPainter& painter, const QSize& pixSize,
                           int frameW, int frameH,
                           int capX, int capY, int strobeW, int strobeH);

    void applyJetsonUiDefaults();
    void fillBitrateCombo(bool isTpv);
    void sendTrackCommand(int trackCmd);
    void sendTrackAt(int trackCmd, int strobX, int strobY, int strobW, int strobH);
    void sendConvergeStep();
    void sendHatNudge();
    bool labelToFrame(const QPoint& labelPos, int& frameX, int& frameY) const;
    void startTrackFromSelection();

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;


};


#endif // MAINWINDOW_H
