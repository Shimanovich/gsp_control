#include "jetsoncontroller.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonParseError>
#include <QNetworkInterface>
#include <QSettings>
#include <QDebug>

namespace {

// CAPT parser treats PID fields as floats; compact JSON must keep a decimal
// point so 0 is sent as 0.0 rather than integer 0.
QByteArray jsonPidNumber(float v)
{
    if (v == 0.f)
        return QByteArrayLiteral("0.0");
    QByteArray s = QByteArray::number(static_cast<double>(v), 'g', 8);
    if (!s.contains('.') && !s.contains('e') && !s.contains('E'))
        s += ".0";
    return s;
}

} // namespace

JetsonController::JetsonController(QObject *parent)
    : QObject(parent)
{
    m_socket = new QUdpSocket(this);
    connect(m_socket, &QUdpSocket::readyRead, this, &JetsonController::onReadyRead);

    m_pollTimer = new QTimer(this);
    connect(m_pollTimer, &QTimer::timeout, this, &JetsonController::onPollGetSet);
    m_statusTimer = new QTimer(this);
    connect(m_statusTimer, &QTimer::timeout, this, &JetsonController::onPollHwStatus);
}

JetsonController::~JetsonController()
{
    stop();
}

bool JetsonController::loadSettings(const QString& iniPath)
{
    m_iniPath = iniPath;
    QSettings s(iniPath, QSettings::IniFormat);

    const QString ip = s.value("Jetson/ip", "192.168.137.2").toString();
    m_remoteAddress = QHostAddress(ip);
    m_sendPort   = static_cast<quint16>(s.value("Jetson/send_port", 5700).toUInt());
    m_listenPort = static_cast<quint16>(s.value("Jetson/listen_port", 5704).toUInt());

    m_playPort = static_cast<quint16>(s.value("Jetson/play_port",
                                     s.value("Video/port", 5400)).toUInt());
    m_playIp = s.value("Jetson/play_ip").toString();
    if (m_playIp.isEmpty())
        m_playIp = detectLocalIp();

    m_defaultResolut = s.value("Jetson/resolut", "HD").toString();
    m_defaultBitrate = s.value("Jetson/bitrate", 2500000).toInt();
    m_tvResolut = s.value("Jetson/tv_resolut", m_defaultResolut).toString();
    m_tvBitrate = s.value("Jetson/tv_bitrate", m_defaultBitrate).toInt();
    m_tpvResolut = s.value("Jetson/tpv_resolut", "SD1").toString();
    m_tpvBitrate = s.value("Jetson/tpv_bitrate", 1000000).toInt();
    m_tvRateControl = s.value("Jetson/tv_rate_control", 1).toInt() != 0;
    m_tvErrorCorrection = s.value("Jetson/tv_error_correction", 1).toInt() != 0;
    m_tpvRateControl = s.value("Jetson/tpv_rate_control", 1).toInt() != 0;
    m_tpvErrorCorrection = s.value("Jetson/tpv_error_correction", 1).toInt() != 0;
    // play_port в команде play: каждому каналу свой порт из [Video]
    // TV  <- Video/tv_port (fallback: Video/port, Jetson/play_port)
    // TPV <- Video/tpv_port
    m_tvPlayPort = s.value("Video/tv_port",
                           s.value("Video/port",
                                   s.value("Jetson/play_port", 5400))).toInt();
    m_tpvPlayPort = s.value("Video/tpv_port", 5402).toInt();
    m_displayChannel = s.value("Jetson/display_channel", "TV").toString().toUpper();
    if (m_displayChannel != "TPV")
        m_displayChannel = "TV";

    m_defaultStrobeW = s.value("Tracking/strobe_x_sz", 64).toInt();
    m_defaultStrobeH = s.value("Tracking/strobe_y_sz", 64).toInt();
    m_defaultTrackCmd = s.value("Tracking/track_cmd", 1).toInt();
    m_defaultVideoChannel = s.value("Tracking/video_channel", 1).toInt();
    m_trackButton = s.value("Joystick/button_track", 4).toInt();
    m_pollIntervalMs = s.value("Tracking/poll_interval_ms", 200).toInt();
    m_statusPollIntervalMs = s.value("Jetson/status_poll_interval_ms", 5000).toInt();
    if (m_statusPollIntervalMs < 0)
        m_statusPollIntervalMs = 0;

    m_pid.pidXp = s.value("Tracking/pid_x_p", 0.04).toFloat();
    m_pid.pidXi = s.value("Tracking/pid_x_i", 0.04).toFloat();
    m_pid.pidXd = s.value("Tracking/pid_x_d", 0.0).toFloat();
    m_pid.pidYp = s.value("Tracking/pid_y_p", 0.04).toFloat();
    m_pid.pidYi = s.value("Tracking/pid_y_i", 0.04).toFloat();
    m_pid.pidYd = s.value("Tracking/pid_y_d", 0.0).toFloat();
    // ini хранит 1.0 / -1.0; QVariant::toInt("1.0") даёт 0
    auto loadInv = [](const QVariant& v, int def) {
        bool ok = false;
        const double d = v.toDouble(&ok);
        if (!ok)
            return def;
        if (d < 0.0)
            return -1;
        if (d > 0.0)
            return 1;
        return 0;
    };
    m_pid.invAz = loadInv(s.value("Tracking/inv_az", 1.0), 1);
    m_pid.invEl = loadInv(s.value("Tracking/inv_el", 1.0), 1);

    if (m_remoteAddress.isNull()) {
        emit errorOccurred(QStringLiteral("Jetson: invalid IP address"));
        return false;
    }
    return true;
}

QString JetsonController::detectLocalIp() const
{
    const quint32 peer = m_remoteAddress.toIPv4Address();
    QString fallback;

    const auto ifaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : ifaces) {
        if (!(iface.flags() & QNetworkInterface::IsUp))
            continue;
        if (iface.flags() & QNetworkInterface::IsLoopBack)
            continue;

        for (const QNetworkAddressEntry& e : iface.addressEntries()) {
            if (e.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            const QString ip = e.ip().toString();
            if (fallback.isEmpty())
                fallback = ip;

            const quint32 mask = e.netmask().toIPv4Address();
            if (mask != 0 && (e.ip().toIPv4Address() & mask) == (peer & mask))
                return ip;
        }
    }
    return fallback.isEmpty() ? QStringLiteral("192.168.137.100") : fallback;
}

bool JetsonController::start()
{
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->close();

    if (!m_socket->bind(QHostAddress::AnyIPv4, m_listenPort)) {
        emit errorOccurred(QString("Jetson: failed to bind UDP %1: %2")
                               .arg(m_listenPort).arg(m_socket->errorString()));
        return false;
    }

    m_started = true;
    if (m_pollIntervalMs > 0)
        m_pollTimer->start(m_pollIntervalMs);
    if (m_statusPollIntervalMs > 0) {
        m_statusTimer->start(m_statusPollIntervalMs);
        sendHwStatus();
    }

    qDebug() << "Jetson JEP listening on" << m_listenPort
             << "sending to" << m_remoteAddress.toString() << m_sendPort
             << "play target" << m_playIp << m_playPort;

    emit connectionStatusChanged(true);
    sendGetSet();
    return true;
}

void JetsonController::stop()
{
    if (m_pollTimer)
        m_pollTimer->stop();
    if (m_statusTimer)
        m_statusTimer->stop();
    if (m_socket)
        m_socket->close();
    m_started = false;
    m_capt = CaptState{};
    emit captStateUpdated(m_capt);
    emit connectionStatusChanged(false);
}

bool JetsonController::isStarted() const
{
    return m_started;
}

bool JetsonController::sendPacket(const QByteArray& packet)
{
    if (!m_started || !m_socket || packet.isEmpty())
        return false;
    const qint64 n = m_socket->writeDatagram(packet, m_remoteAddress, m_sendPort);
    return n == packet.size();
}

bool JetsonController::sendPlay(const QString& playIp, int playPort, const QString& channel)
{
    QJsonObject o;
    o.insert(QStringLiteral("command"), QStringLiteral("play"));
    o.insert(QStringLiteral("play_ip"), playIp);
    o.insert(QStringLiteral("play_port"), playPort);
    o.insert(QStringLiteral("channel"), channel);
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return sendPacket(JEPProtocol::pack(json, JEP_HD::MDPL));
}

bool JetsonController::sendStop(const QString& channel)
{
    QJsonObject o;
    o.insert(QStringLiteral("command"), QStringLiteral("stop"));
    o.insert(QStringLiteral("channel"), channel);
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return sendPacket(JEPProtocol::pack(json, JEP_HD::MDPL));
}

bool JetsonController::sendSet(int bitrate, const QString& resolut, const QString& channel,
                               int rateControl, int errorCorrection)
{
    QJsonObject o;
    o.insert(QStringLiteral("command"), QStringLiteral("set"));
    o.insert(QStringLiteral("bitrate"), bitrate);
    o.insert(QStringLiteral("resolut"), resolut);
    o.insert(QStringLiteral("channel"), channel);
    o.insert(QStringLiteral("rate_control"), rateControl ? 1 : 0);
    o.insert(QStringLiteral("error_correction"), errorCorrection ? 1 : 0);
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return sendPacket(JEPProtocol::pack(json, JEP_HD::MDPL));
}

void JetsonController::setChannelOptions(const QString& channel, bool rateControl, bool errorCorrection)
{
    const bool tpv = channel.compare(QLatin1String("TPV"), Qt::CaseInsensitive) == 0;
    if (tpv) {
        m_tpvRateControl = rateControl;
        m_tpvErrorCorrection = errorCorrection;
    } else {
        m_tvRateControl = rateControl;
        m_tvErrorCorrection = errorCorrection;
    }
    if (m_iniPath.isEmpty())
        return;
    QSettings s(m_iniPath, QSettings::IniFormat);
    const QString p = tpv ? QStringLiteral("tpv") : QStringLiteral("tv");
    s.setValue(QStringLiteral("Jetson/%1_rate_control").arg(p), rateControl ? 1 : 0);
    s.setValue(QStringLiteral("Jetson/%1_error_correction").arg(p), errorCorrection ? 1 : 0);
    s.sync();
}

QByteArray JetsonController::pidInvJsonFields() const
{
    return QByteArrayLiteral("\"PID_X_P\":") + jsonPidNumber(m_pid.pidXp) +
           QByteArrayLiteral(",\"PID_X_I\":") + jsonPidNumber(m_pid.pidXi) +
           QByteArrayLiteral(",\"PID_X_D\":") + jsonPidNumber(m_pid.pidXd) +
           QByteArrayLiteral(",\"PID_Y_P\":") + jsonPidNumber(m_pid.pidYp) +
           QByteArrayLiteral(",\"PID_Y_I\":") + jsonPidNumber(m_pid.pidYi) +
           QByteArrayLiteral(",\"PID_Y_D\":") + jsonPidNumber(m_pid.pidYd) +
           QByteArrayLiteral(",\"INV_AZ\":") + QByteArray::number(m_pid.invAz) +
           QByteArrayLiteral(",\"INV_EL\":") + QByteArray::number(m_pid.invEl);
}

QByteArray JetsonController::pidInvJsonFieldsFor(const QString& channel) const
{
    // Для ТПВ инверсия относительно текущего состояния настроек: знак меняется на противоположный.
    int invAz = m_pid.invAz;
    int invEl = m_pid.invEl;
    if (channel.compare(QLatin1String("TPV"), Qt::CaseInsensitive) == 0) {
        invAz = -invAz;
        invEl = -invEl;
    }
    return QByteArrayLiteral("\"PID_X_P\":") + jsonPidNumber(m_pid.pidXp) +
           QByteArrayLiteral(",\"PID_X_I\":") + jsonPidNumber(m_pid.pidXi) +
           QByteArrayLiteral(",\"PID_X_D\":") + jsonPidNumber(m_pid.pidXd) +
           QByteArrayLiteral(",\"PID_Y_P\":") + jsonPidNumber(m_pid.pidYp) +
           QByteArrayLiteral(",\"PID_Y_I\":") + jsonPidNumber(m_pid.pidYi) +
           QByteArrayLiteral(",\"PID_Y_D\":") + jsonPidNumber(m_pid.pidYd) +
           QByteArrayLiteral(",\"INV_AZ\":") + QByteArray::number(invAz) +
           QByteArrayLiteral(",\"INV_EL\":") + QByteArray::number(invEl);
}

void JetsonController::effectiveInv(const QString& channel, int& invAz, int& invEl) const
{
    invAz = m_pid.invAz;
    invEl = m_pid.invEl;
    if (channel.compare(QLatin1String("TPV"), Qt::CaseInsensitive) == 0) {
        invAz = -invAz;
        invEl = -invEl;
    }
}

void JetsonController::setTrackingParams(const TrackingParams& params)
{
    m_pid = params;
}

bool JetsonController::saveTrackingParams(const QString& iniPath) const
{
    const QString path = iniPath.isEmpty() ? m_iniPath : iniPath;
    if (path.isEmpty())
        return false;
    QSettings s(path, QSettings::IniFormat);
    s.setValue("Tracking/pid_x_p", m_pid.pidXp);
    s.setValue("Tracking/pid_x_i", m_pid.pidXi);
    s.setValue("Tracking/pid_x_d", m_pid.pidXd);
    s.setValue("Tracking/pid_y_p", m_pid.pidYp);
    s.setValue("Tracking/pid_y_i", m_pid.pidYi);
    s.setValue("Tracking/pid_y_d", m_pid.pidYd);
    s.setValue("Tracking/inv_az", m_pid.invAz);
    s.setValue("Tracking/inv_el", m_pid.invEl);
    s.sync();
    return s.status() == QSettings::NoError;
}

bool JetsonController::sendTrackSet(int trackCmd, const QString& videoChannel,
                                    int strobX, int strobY, int strobW, int strobH)
{
    // QJsonDocument в Qt 5 сортирует ключи по алфавиту.
    // Сервер CAPT ожидает фиксированный порядок полей протокола.
    const QByteArray ch = (videoChannel.compare(QLatin1String("TPV"), Qt::CaseInsensitive) == 0)
                              ? QByteArrayLiteral("TPV") : QByteArrayLiteral("TV");
    const QByteArray json =
            QByteArrayLiteral("{\"command\":\"set\","
                              "\"TRACK_CMD\":") + QByteArray::number(trackCmd) +
            QByteArrayLiteral(",\"VIDEO_CHANEL\":\"") + ch + QByteArrayLiteral("\"") +
            QByteArrayLiteral(",\"STROB_X_POS\":") + QByteArray::number(strobX) +
            QByteArrayLiteral(",\"STROB_Y_POS\":") + QByteArray::number(strobY) +
            QByteArrayLiteral(",\"STROB_X_SZ\":") + QByteArray::number(strobW) +
            QByteArrayLiteral(",\"STROB_Y_SZ\":") + QByteArray::number(strobH) +
            QByteArrayLiteral(",") + pidInvJsonFieldsFor(QString::fromLatin1(ch)) +
            QByteArrayLiteral("}");

    const bool ok = sendPacket(JEPProtocol::pack(json, JEP_HD::CAPT));
    if (ok)
        QTimer::singleShot(80, this, &JetsonController::sendGetSet);
    return ok;
}

bool JetsonController::sendStrobePos(int strobX, int strobY)
{
    // Только позиция строба, без TRACK_CMD и без старта слежения.
    const QByteArray json =
            QByteArrayLiteral("{\"command\":\"set\","
                              "\"STROB_X_POS\":") + QByteArray::number(strobX) +
            QByteArrayLiteral(",\"STROB_Y_POS\":") + QByteArray::number(strobY) +
            QByteArrayLiteral("}");
    return sendPacket(JEPProtocol::pack(json, JEP_HD::CAPT));
}

bool JetsonController::sendPidSet()
{
    // Те же PID_* / INV_*, что и в sendTrackSet. Без TRACK/STROB.
    const QByteArray json =
            QByteArrayLiteral("{\"command\":\"set\",") +
            pidInvJsonFields() +
            QByteArrayLiteral("}");
    return sendPacket(JEPProtocol::pack(json, JEP_HD::CAPT));
}

bool JetsonController::sendGetSet()
{
    const QByteArray json = QByteArrayLiteral("{\"command\":\"get_set\"}");
    return sendPacket(JEPProtocol::pack(json, JEP_HD::CAPT));
}

void JetsonController::onPollGetSet()
{
    if (m_started)
        sendGetSet();
}

bool JetsonController::sendHwStatus()
{
    const QByteArray json = QByteArrayLiteral("{\"command\":\"status\"}");
    return sendPacket(JEPProtocol::pack(json, JEP_HD::MDPL));
}

bool JetsonController::sendMdplCommand(const char* command)
{
    const QByteArray json = QByteArray("{\"command\":\"") + command + "\"}";
    return sendPacket(JEPProtocol::pack(json, JEP_HD::MDPL));
}

bool JetsonController::sendZoomIn()     { return sendMdplCommand("zoom_in"); }
bool JetsonController::sendZoomOut()    { return sendMdplCommand("zoom_out"); }
bool JetsonController::sendZoomStop()   { return sendMdplCommand("zoom_stop"); }
bool JetsonController::sendZoomPos()    { return sendMdplCommand("zoom_pos"); }


void JetsonController::onPollHwStatus()
{
    if (m_started)
        sendHwStatus();
}

void JetsonController::onReadyRead()
{
    while (m_socket->hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(int(m_socket->pendingDatagramSize()));
        m_socket->readDatagram(datagram.data(), datagram.size());
        handlePacket(datagram);
    }
}

void JetsonController::handlePacket(const QByteArray& packet)
{
    if (!JEPProtocol::validate(packet)) {
        qWarning() << "Jetson: invalid JEP packet, size" << packet.size();
        return;
    }

    const auto unpacked = JEPProtocol::unpack(packet);
    if (unpacked.second.isEmpty())
        return;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(unpacked.second, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning() << "Jetson: JSON parse error" << err.errorString();
        return;
    }

    const QJsonObject obj = doc.object();
    const QString stat = obj.value(QStringLiteral("stat")).toString();

    if (unpacked.first == JEP_HD::MDPL) {
        if (stat == QLatin1String("zoom_pos")) {
            const double mag = obj.value(QStringLiteral("data")).toDouble();
            if (mag > 0.0)
                emit opticalZoomUpdated(mag);
            emit mdplStatus(stat.isEmpty() ? QStringLiteral("zoom_pos") : stat);
            return;
        }
        if (stat == QLatin1String("status")
                || obj.contains(QStringLiteral("temp_cpu"))
                || obj.contains(QStringLiteral("temp_gpu"))) {
            JetsonHwStatus st;
            st.cpuUse = obj.value(QStringLiteral("cpu_use")).toDouble();
            st.tempCpu = obj.value(QStringLiteral("temp_cpu")).toDouble();
            st.tempGpu = obj.value(QStringLiteral("temp_gpu")).toDouble();
            const QJsonValue ram = obj.value(QStringLiteral("free_ram"));
            QJsonValue flash = obj.value(QStringLiteral("free_frash"));
            if (flash.isUndefined())
                flash = obj.value(QStringLiteral("free_flash"));
            st.freeRam = static_cast<qint64>(ram.toDouble());
            st.freeFlash = static_cast<qint64>(flash.toDouble());
            emit hwStatusUpdated(st);
            return;
        }
        emit mdplStatus(stat);
        return;
    }

    if (unpacked.first != JEP_HD::CAPT)
        return;

    if (stat == QLatin1String("set")) {
        emit captAck(stat);
        return;
    }

    if (stat == QLatin1String("get_set") || obj.contains(QStringLiteral("TRACK_STATUS"))) {
        CaptState st;
        st.trackStatus  = obj.value(QStringLiteral("TRACK_STATUS")).toInt();
        const QJsonValue ch = obj.value(QStringLiteral("VIDEO_CHANEL"));
        if (ch.isString())
            st.videoChannel = ch.toString().toUpper();
        else if (ch.toInt() == 2)
            st.videoChannel = QStringLiteral("TPV");
        else
            st.videoChannel = QStringLiteral("TV");
        st.strobXPos    = obj.value(QStringLiteral("STROB_X_POS")).toInt();
        st.strobYPos    = obj.value(QStringLiteral("STROB_Y_POS")).toInt();
        st.strobXSz     = obj.value(QStringLiteral("STROB_X_SZ")).toInt();
        st.strobYSz     = obj.value(QStringLiteral("STROB_Y_SZ")).toInt();
        m_capt = st;
        emit captStateUpdated(st);
        emit captAck(stat.isEmpty() ? QStringLiteral("get_set") : stat);
    }
}
