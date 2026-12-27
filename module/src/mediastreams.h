// bigbob.fun.mediastreams: choice of the subtitle and audio tracks of a QML MediaPlayer (Qt 5.6 + GStreamer)
// SPDX-License-Identifier: BSD-3-Clause
#ifndef BIGBOBFUN_MEDIASTREAMS_H
#define BIGBOBFUN_MEDIASTREAMS_H

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>
#include <gst/gst.h>
#include <private/qgstreamerbushelper_p.h>

class MediaStreams : public QObject, public QGstreamerBusMessageFilter
{
    Q_OBJECT
    Q_INTERFACES(QGstreamerBusMessageFilter)
    Q_PROPERTY(QObject *player READ player WRITE setPlayer NOTIFY playerChanged)
    // [{ index: n, label: "Français — Full" }, …]
    Q_PROPERTY(QVariantList textTracks READ textTracks NOTIFY tracksChanged)
    // index in textTracks, -1 = no subtitle shown
    Q_PROPERTY(int currentText READ currentText NOTIFY currentTextChanged)
    Q_PROPERTY(QString currentLabel READ currentLabel NOTIFY currentTextChanged)
    // audio tracks
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(int currentAudio READ currentAudio NOTIFY currentAudioChanged)
    Q_PROPERTY(QString currentAudioLabel READ currentAudioLabel NOTIFY currentAudioChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)

public:
    explicit MediaStreams(QObject *parent = nullptr);
    ~MediaStreams() override;

    QObject *player() const { return m_player; }
    void setPlayer(QObject *player);
    QVariantList textTracks() const { return toList(m_labels); }
    QVariantList audioTracks() const { return toList(m_audioLabels); }
    int currentText() const { return m_current; }
    QString currentLabel() const;
    int currentAudio() const { return m_curAudio; }
    QString currentAudioLabel() const;
    bool ready() const { return m_pipeline != nullptr; }

    Q_INVOKABLE void selectText(int index);   // -1 = none
    Q_INVOKABLE void next();                  // next track, then "none", then the first one…
    Q_INVOKABLE void selectAudio(int index);
    Q_INVOKABLE void nextAudio();             // next audio track, wrapping around (never "none")

    bool processBusMessage(const QGstreamerMessage &message) override;

signals:
    void playerChanged();
    void tracksChanged();
    void currentTextChanged();
    void currentAudioChanged();
    void readyChanged();
    // PulseAudio paused the sound (headset lost) / starts it again (headset back)
    void audioPolicyPause();
    void audioPolicyResume();

private slots:
    void attach();
    void refresh();

private:
    void detach();
    void setPipeline(GstElement *pipeline);
    bool isPlaybin3() const;
    static QString labelFromTags(GstTagList *tags, int n);
    static QVariantList toList(const QStringList &labels);
    int applySilent();   // sets m_silent on the text overlays, returns the number of elements

    bool m_silent = false;   // "None": silent overlay, nothing is rebuilt

    QPointer<QObject> m_player;
    QPointer<QObject> m_busHelper;
    GstElement *m_pipeline = nullptr;
    QStringList m_labels;          // subtitles
    QStringList m_audioLabels;     // audio
    int m_current = -1;
    int m_curAudio = -1;
    // playbin3
    QStringList m_textIds;
    QStringList m_audioIds;
    QStringList m_selectedOther;   // selected streams, neither text nor audio (video)
    // one select-streams request at a time (several in a row freeze playbin3)
    int m_selText = -1;            // text track GStreamer really selected
    int m_selAudio = -1;           // audio track really selected
    int m_wantText = -2;           // requests waiting for a selection to end (-2 = none)
    int m_wantAudio = -2;
    bool m_pending = false;
    int m_requestNumber = 0;       // so that a timer only acts on its own request
    int m_sentAudio = -1;          // audio track of the last request sent
    bool m_haveSelection = false;  // at least one STREAMS_SELECTED received
    gulong m_deepAddedId = 0;      // deep-element-added signal (probe on the pool of the video sink)
    void request(int text, int audio);   // -2 = keep the current track
    void sendSelect(int text, int audio);
    void release();
    void updateCurrent();
};

#endif
