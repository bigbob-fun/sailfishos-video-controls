// bigbob.fun.mediastreams: system volume and screen brightness for the gestures of the video player
// SPDX-License-Identifier: BSD-3-Clause
#include "screencontrols.h"
#include "brightnessmapping.h"

#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QDebug>

// ---------------------------------------------------------------- SystemVolume

static const char *MV_PATH = "/com/meego/mainvolume2";
static const char *MV_IFACE = "com.Meego.MainVolume2";

SystemVolume::SystemVolume(QObject *parent)
    : QObject(parent)
    , m_name(QStringLiteral("bigbobfun-pulse-%1").arg(quintptr(this), 0, 16))
{
    if (connectBus())
        refresh();
}

SystemVolume::~SystemVolume()
{
    QDBusConnection::disconnectFromPeer(m_name);
}

bool SystemVolume::connectBus()
{
    QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
    if (runtime.isEmpty())
        runtime = "/run/user/100000";
    const QString address = QStringLiteral("unix:path=%1/pulse/dbus-socket").arg(QString::fromLocal8Bit(runtime));
    QDBusConnection bus = QDBusConnection::connectToPeer(address, m_name);
    if (!bus.isConnected()) {
        qWarning() << "bigbob.fun SystemVolume: cannot reach PulseAudio over D-Bus" << address << bus.lastError().message();
        return false;
    }
    // PulseAudio only sends a signal to the clients that asked for it
    QDBusMessage listen = QDBusMessage::createMethodCall(QString(), QStringLiteral("/org/pulseaudio/core1"),
                                                         QStringLiteral("org.PulseAudio.Core1"),
                                                         QStringLiteral("ListenForSignal"));
    listen << QStringLiteral("com.Meego.MainVolume2.StepsUpdated") << QVariant::fromValue(QList<QDBusObjectPath>());
    bus.call(listen, QDBus::NoBlock);
    bus.connect(QString(), QString::fromLatin1(MV_PATH), QString::fromLatin1(MV_IFACE),
                QStringLiteral("StepsUpdated"), this, SLOT(onStepsUpdated(uint,uint)));

    // outputs that appear / disappear (Bluetooth headset lost, then back)
    for (const char *sig : { "org.PulseAudio.Core1.NewSink", "org.PulseAudio.Core1.SinkRemoved" }) {
        QDBusMessage l = QDBusMessage::createMethodCall(QString(), QStringLiteral("/org/pulseaudio/core1"),
                                                        QStringLiteral("org.PulseAudio.Core1"), QStringLiteral("ListenForSignal"));
        l << QString::fromLatin1(sig) << QVariant::fromValue(QList<QDBusObjectPath>());
        bus.call(l, QDBus::NoBlock);
    }
    bus.connect(QString(), QStringLiteral("/org/pulseaudio/core1"), QStringLiteral("org.PulseAudio.Core1"),
                QStringLiteral("NewSink"), this, SLOT(onNewSink(QDBusObjectPath)));
    bus.connect(QString(), QStringLiteral("/org/pulseaudio/core1"), QStringLiteral("org.PulseAudio.Core1"),
                QStringLiteral("SinkRemoved"), this, SLOT(onSinkRemoved(QDBusObjectPath)));
    // outputs already there (to know the name of an output when it disappears)
    QDBusMessage m = QDBusMessage::createMethodCall(QString(), QStringLiteral("/org/pulseaudio/core1"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.PulseAudio.Core1") << QStringLiteral("Sinks");
    QDBusMessage r = bus.call(m, QDBus::Block, 1000);
    if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
        const QDBusArgument arg = r.arguments().first().value<QDBusVariant>().variant().value<QDBusArgument>();
        QList<QDBusObjectPath> sinks;
        arg >> sinks;
        for (const QDBusObjectPath &p : sinks)
        { m_sinks.insert(p.path(), sinkName(p.path())); m_ff.insert(p.path(), formFactor(p.path())); }
    }
    return true;
}

bool SystemVolume::bluetoothOutput() const
{
    for (const QString &n : m_sinks)
        if (n.startsWith(QLatin1String("bluez_sink")))
            return true;
    return false;
}

bool SystemVolume::carOutput() const
{
    for (auto it = m_sinks.constBegin(); it != m_sinks.constEnd(); ++it) {
        if (!it.value().startsWith(QLatin1String("bluez_sink")))
            continue;
        const QString ff = m_ff.value(it.key());
        if (ff != QLatin1String("headset") && ff != QLatin1String("headphone"))
            return true;
    }
    return false;
}

QString SystemVolume::formFactor(const QString &path) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString(), path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
    m << QStringLiteral("org.PulseAudio.Core1.Device") << QStringLiteral("PropertyList");
    QDBusMessage r = QDBusConnection(m_name).call(m, QDBus::Block, 1000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
        return QString();
    const QDBusArgument arg = r.arguments().first().value<QDBusVariant>().variant().value<QDBusArgument>();
    QString ff;
    arg.beginMap();
    while (!arg.atEnd()) {
        QString k; QByteArray v;
        arg.beginMapEntry(); arg >> k >> v; arg.endMapEntry();
        if (k == QLatin1String("device.form_factor"))
            ff = QString::fromUtf8(v).remove(QChar(0));
    }
    arg.endMap();
    return ff;
}

QString SystemVolume::sinkName(const QString &path) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString(), path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
    m << QStringLiteral("org.PulseAudio.Core1.Device") << QStringLiteral("Name");
    QDBusReply<QDBusVariant> r = QDBusConnection(m_name).call(m, QDBus::Block, 1000);
    return r.isValid() ? r.value().variant().toString() : QString();
}

void SystemVolume::onNewSink(const QDBusObjectPath &sink)
{
    const QString name = sinkName(sink.path());
    m_sinks.insert(sink.path(), name);
    m_ff.insert(sink.path(), formFactor(sink.path()));
    qInfo().noquote() << "bigbob.fun mediastreams: audio output added" << name << "type" << m_ff.value(sink.path());
    emit outputAdded(name);
    emit bluetoothOutputChanged();
}

void SystemVolume::onSinkRemoved(const QDBusObjectPath &sink)
{
    const QString name = m_sinks.take(sink.path());
    m_ff.remove(sink.path());
    qInfo().noquote() << "bigbob.fun mediastreams: audio output removed" << name;
    emit outputRemoved(name);
    emit bluetoothOutputChanged();
}

void SystemVolume::refresh()
{
    QDBusConnection bus(m_name);
    if (!bus.isConnected())
        return;
    auto get = [&](const char *prop) -> QVariant {
        QDBusMessage m = QDBusMessage::createMethodCall(QString(), QString::fromLatin1(MV_PATH),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"),
                                                        QStringLiteral("Get"));
        m << QString::fromLatin1(MV_IFACE) << QString::fromLatin1(prop);
        QDBusReply<QDBusVariant> r = bus.call(m, QDBus::Block, 1000);
        return r.isValid() ? r.value().variant() : QVariant();
    };
    const QVariant count = get("StepCount");
    const QVariant current = get("CurrentStep");
    if (!count.isValid() || !current.isValid())
        return;
    if (!m_available) {
        m_available = true;
        emit availableChanged();
    }
    onStepsUpdated(count.toUInt(), current.toUInt());
}

void SystemVolume::onStepsUpdated(uint stepCount, uint currentStep)
{
    if (int(stepCount) == m_stepCount && int(currentStep) == m_currentStep)
        return;
    m_stepCount = int(stepCount);
    m_currentStep = int(currentStep);
    emit stepsChanged();
}

void SystemVolume::setCurrentStep(int step)
{
    if (!m_available || m_stepCount <= 0)
        return;
    step = qBound(0, step, m_stepCount - 1);
    if (step == m_currentStep)
        return;
    QDBusMessage m = QDBusMessage::createMethodCall(QString(), QString::fromLatin1(MV_PATH),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Set"));
    m << QString::fromLatin1(MV_IFACE) << QStringLiteral("CurrentStep")
      << QVariant::fromValue(QDBusVariant(QVariant::fromValue(uint(step))));
    QDBusConnection(m_name).call(m, QDBus::NoBlock);
    m_currentStep = step;   // shown at once; StepsUpdated will confirm
    emit stepsChanged();
}

// ---------------------------------------------------------------- ScreenBrightness

static const char *KEY_BRIGHTNESS = "/system/osso/dsm/display/display_brightness";
static const char *KEY_AUTO = "/system/osso/dsm/display/als_autobrightness";
static int s_changedInstances = 0;     // objects of this process that changed the brightness
static bool s_fileChecked = false;     // file left by a crash already read

ScreenBrightness::ScreenBrightness(QObject *parent)
    : QObject(parent)
{
    if (!s_fileChecked) {
        s_fileChecked = true;
        restoreFromFile();
    }
    m_brightness = actualPercent();
}

ScreenBrightness::~ScreenBrightness()
{
    restore();
}

QVariant ScreenBrightness::getConfig(const QString &key) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("com.nokia.mce"), QStringLiteral("/com/nokia/mce/request"),
                                                    QStringLiteral("com.nokia.mce.request"), QStringLiteral("get_config"));
    m << QVariant::fromValue(QDBusObjectPath(key));
    QDBusReply<QDBusVariant> r = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
    return r.isValid() ? r.value().variant() : QVariant();
}

void ScreenBrightness::setConfig(const QString &key, const QVariant &value) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("com.nokia.mce"), QStringLiteral("/com/nokia/mce/request"),
                                                    QStringLiteral("com.nokia.mce.request"), QStringLiteral("set_config"));
    m << QVariant::fromValue(QDBusObjectPath(key)) << QVariant::fromValue(QDBusVariant(value));
    QDBusConnection::systemBus().call(m, QDBus::NoBlock);
}

// Curve from the MCE setting (1..100 %) to the backlight: MCE takes entry percentage × (N−1) / 100
static QList<int> brightnessMapping()
{
    static QList<int> mapping;
    if (!mapping.isEmpty())
        return mapping;
    QString text;
    QDir dir(QStringLiteral("/etc/mce"));
    const QStringList files = dir.entryList(QStringList() << QStringLiteral("*.ini"), QDir::Files, QDir::Name);
    for (const QString &f : files) {   // the last file that sets it wins, as in MCE
        QSettings s(dir.filePath(f), QSettings::IniFormat);
        const QVariant v = s.value(QStringLiteral("Display/BrightnessMapping"));
        if (v.isValid())
            text = v.type() == QVariant::StringList ? v.toStringList().join(QLatin1Char(';')) : v.toString();
    }
    if (text.isEmpty())
        text = QString::fromLatin1(JP2601_MAPPING);
    for (const QString &n : text.split(QLatin1Char(';'), QString::SkipEmptyParts))
        mapping << n.trimmed().toInt();
    return mapping;
}

int ScreenBrightness::actualPercent() const
{
    QFile cur(QStringLiteral("/sys/class/leds/lcd-backlight/brightness"));
    QFile max(QStringLiteral("/sys/class/leds/lcd-backlight/max_brightness"));
    if (cur.open(QIODevice::ReadOnly) && max.open(QIODevice::ReadOnly)) {
        const int c = cur.readAll().trimmed().toInt();
        const int m = max.readAll().trimmed().toInt();
        const QList<int> map = brightnessMapping();
        if (c > 0 && map.size() > 1) {
            int i = 0;
            while (i < map.size() - 1 && map.at(i) < c)
                ++i;
            return qBound(1, (i * 100 + (map.size() - 1) / 2) / (map.size() - 1), 100);
        }
        if (m > 0 && c > 0)
            return qBound(1, (c * 100 + m / 2) / m, 100);
    }
    const QVariant v = getConfig(QString::fromLatin1(KEY_BRIGHTNESS));
    return v.isValid() ? qBound(1, v.toInt(), 100) : 50;
}

QString ScreenBrightness::stateFile() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (dir.isEmpty())
        return QString();
    QDir().mkpath(dir);
    return dir + QStringLiteral("/bigbob.fun-brightness.ini");
}

void ScreenBrightness::restoreFromFile()
{
    const QString path = stateFile();
    if (path.isEmpty() || !QFile::exists(path))
        return;
    QSettings s(path, QSettings::IniFormat);
    if (s.contains(QStringLiteral("brightness"))) {
        qWarning() << "bigbob.fun ScreenBrightness: original setting restored after an unexpected stop";
        setConfig(QString::fromLatin1(KEY_BRIGHTNESS), s.value(QStringLiteral("brightness")).toInt());
        setConfig(QString::fromLatin1(KEY_AUTO), s.value(QStringLiteral("auto")).toBool());
    }
    QFile::remove(path);
}

void ScreenBrightness::begin()
{
    if (!m_saved) {
        const int now = actualPercent();
        if (now != m_brightness) {
            m_brightness = now;
            emit brightnessChanged();
        }
    }
}

void ScreenBrightness::setBrightness(int value)
{
    value = qBound(1, value, 100);
    if (!m_saved) {
        const QVariant b = getConfig(QString::fromLatin1(KEY_BRIGHTNESS));
        const QVariant a = getConfig(QString::fromLatin1(KEY_AUTO));
        if (!b.isValid() || !a.isValid()) {
            qWarning() << "bigbob.fun ScreenBrightness: cannot reach MCE, brightness not changed";
            return;
        }
        m_origBrightness = b.toInt();
        m_origAuto = a.toBool();
        m_saved = true;
        ++s_changedInstances;
        const QString path = stateFile();
        if (!path.isEmpty()) {
            QSettings s(path, QSettings::IniFormat);
            s.setValue(QStringLiteral("brightness"), m_origBrightness);
            s.setValue(QStringLiteral("auto"), m_origAuto);
            s.sync();
        }
        // the new value first, only then the automatic mode off: otherwise MCE applies
        // the old setting for a moment (often 1 %) and the screen turns black
        m_brightness = value;
        setConfig(QString::fromLatin1(KEY_BRIGHTNESS), value);
        if (m_origAuto)
            setConfig(QString::fromLatin1(KEY_AUTO), false);
        emit changedChanged();
        emit brightnessChanged();
        return;
    }
    if (value == m_brightness)
        return;
    m_brightness = value;
    setConfig(QString::fromLatin1(KEY_BRIGHTNESS), value);
    emit brightnessChanged();
}

void ScreenBrightness::restore()
{
    if (!m_saved)
        return;
    setConfig(QString::fromLatin1(KEY_BRIGHTNESS), m_origBrightness);
    setConfig(QString::fromLatin1(KEY_AUTO), m_origAuto);
    m_saved = false;
    if (--s_changedInstances <= 0) {
        s_changedInstances = 0;
        const QString path = stateFile();
        if (!path.isEmpty())
            QFile::remove(path);
    }
    emit changedChanged();
}
