// bigbob.fun.mediastreams: system volume and screen brightness for the gestures of the video player
// SPDX-License-Identifier: BSD-3-Clause
#ifndef BIGBOBFUN_SCREENCONTROLS_H
#define BIGBOBFUN_SCREENCONTROLS_H

#include <QObject>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QHash>

// System volume (the same as the keys): PulseAudio, module-meego-mainvolume,
// interface com.Meego.MainVolume2 on the private D-Bus socket of PulseAudio.
class SystemVolume : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(int stepCount READ stepCount NOTIFY stepsChanged)          // e.g. 20 → steps 0..19
    Q_PROPERTY(int currentStep READ currentStep WRITE setCurrentStep NOTIFY stepsChanged)
    // at least one Bluetooth output (bluez_sink.*) = the sound goes to the car or a headset
    Q_PROPERTY(bool bluetoothOutput READ bluetoothOutput NOTIFY bluetoothOutputChanged)
    // Bluetooth output that is neither a headset nor headphones (device.form_factor) = car
    Q_PROPERTY(bool carOutput READ carOutput NOTIFY bluetoothOutputChanged)

public:
    explicit SystemVolume(QObject *parent = nullptr);
    ~SystemVolume() override;

    bool available() const { return m_available; }
    int stepCount() const { return m_stepCount; }
    int currentStep() const { return m_currentStep; }
    bool bluetoothOutput() const;
    bool carOutput() const;
    void setCurrentStep(int step);

    Q_INVOKABLE void refresh();

signals:
    void availableChanged();
    void stepsChanged();
    // a PulseAudio output appears / disappears (PulseAudio name, e.g. bluez_sink.XX_XX_…a2dp_sink)
    void outputAdded(const QString &name);
    void outputRemoved(const QString &name);
    void bluetoothOutputChanged();

private slots:
    void onStepsUpdated(uint stepCount, uint currentStep);
    void onNewSink(const QDBusObjectPath &sink);
    void onSinkRemoved(const QDBusObjectPath &sink);

private:
    bool connectBus();
    QString sinkName(const QString &path) const;
    QString formFactor(const QString &path) const;
    QHash<QString, QString> m_ff;      // D-Bus path → device.form_factor
    QHash<QString, QString> m_sinks;   // D-Bus path → PulseAudio name
    QString m_name;
    bool m_available = false;
    int m_stepCount = 0;
    int m_currentStep = 0;
};

// Screen brightness (MCE). On the first change the setting (brightness and automatic mode)
// is saved and the automatic mode turned off. restore(), or the destruction of the object,
// puts the original setting back. It is also saved in a file: if the Gallery crashes,
// the next ScreenBrightness puts it back.
class ScreenBrightness : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)   // 1..maximum
    Q_PROPERTY(int maximum READ maximum CONSTANT)
    Q_PROPERTY(bool changed READ changed NOTIFY changedChanged)

public:
    explicit ScreenBrightness(QObject *parent = nullptr);
    ~ScreenBrightness() override;

    int brightness() const { return m_brightness; }
    void setBrightness(int value);
    int maximum() const { return 100; }
    bool changed() const { return m_saved; }

    Q_INVOKABLE void begin();     // reads the real brightness again (where the gesture starts)
    Q_INVOKABLE void restore();   // puts the original setting back

signals:
    void brightnessChanged();
    void changedChanged();

private:
    QVariant getConfig(const QString &key) const;
    void setConfig(const QString &key, const QVariant &value) const;
    int actualPercent() const;
    QString stateFile() const;
    void restoreFromFile();

    bool m_saved = false;
    int m_origBrightness = 0;
    bool m_origAuto = false;
    int m_brightness = 50;
};

#endif
