// bigbob.fun.mediastreams: see mediastreams.h
// SPDX-License-Identifier: BSD-3-Clause
#include "mediastreams.h"

#include <QMediaObject>
#include <QMediaService>
#include <QLocale>
#include <QTimer>
#include <QDebug>
#include <cstring>
#include <private/qgstreamermessage_p.h>

#define LOG qInfo().noquote() << "bigbob.fun mediastreams:"

static bool isFrench() { return QLocale().language() == QLocale::French; }
static QString noneLabel() { return isFrench() ? QStringLiteral("Aucun") : QStringLiteral("None"); }

static const int SELECT_GAP_MS = 700;
static const guint FLAG_TEXT = 0x4;   // GST_PLAY_FLAG_TEXT

// Freeze on seek with subtitles: droideglsink offers a pool of 2 buffers (min 2, max 2).
// With subtitles, the overlay (videoconvert) writes into that pool; on the FLUSH of a seek, the Qt
// display keeps one buffer and the sink the other: videoconvert waits for a buffer, the main thread
// waits for videoconvert, deadlock. The maximum offered in the allocation query is raised.
static const guint SINK_POOL_MAX = 6;

static GstPadProbeReturn sinkAllocationProbe(GstPad *, GstPadProbeInfo *info, gpointer)
{
    if (!(GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_PULL))   // only the answer of the sink
        return GST_PAD_PROBE_OK;
    GstQuery *query = GST_PAD_PROBE_INFO_QUERY(info);
    if (!query || GST_QUERY_TYPE(query) != GST_QUERY_ALLOCATION)
        return GST_PAD_PROBE_OK;
    const guint n = gst_query_get_n_allocation_pools(query);
    for (guint i = 0; i < n; ++i) {
        GstBufferPool *pool = nullptr;
        guint size = 0, min = 0, max = 0;
        gst_query_parse_nth_allocation_pool(query, i, &pool, &size, &min, &max);
        if (max != 0 && max < SINK_POOL_MAX) {
            gst_query_set_nth_allocation_pool(query, i, pool, size, min, SINK_POOL_MAX);
            LOG << "video sink pool" << (pool ? GST_OBJECT_NAME(pool) : "(none)")
                << ": max" << max << "→" << SINK_POOL_MAX << "buffers";
        }
        if (pool)
            gst_object_unref(pool);
    }
    return GST_PAD_PROBE_OK;
}

static void hookVideoSink(GstElement *element)
{
    GstElementFactory *f = gst_element_get_factory(element);
    if (!f || std::strcmp(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(f)), "droideglsink") != 0)
        return;
    if (g_object_get_data(G_OBJECT(element), "bigbobfun-pool-probe"))
        return;
    GstPad *pad = gst_element_get_static_pad(element, "sink");
    if (!pad)
        return;
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_QUERY_DOWNSTREAM, sinkAllocationProbe, nullptr, nullptr);
    g_object_set_data(G_OBJECT(element), "bigbobfun-pool-probe", GINT_TO_POINTER(1));
    LOG << "allocation probe set on" << GST_OBJECT_NAME(element);

    // Software decoders (AV1) may negotiate before the first bus message lets us hook the sink:
    // the 2-buffer pool is then already in use and the first seek deadlocks. Ask upstream to negotiate again.
    // Hardware buffers (droidvdec queue) have their own pool size: leave them alone.
    GstCaps *caps = gst_pad_get_current_caps(pad);
    if (caps) {
        GstCapsFeatures *features = gst_caps_get_size(caps) ? gst_caps_get_features(caps, 0) : nullptr;
        if (!features || gst_caps_features_is_equal(features, GST_CAPS_FEATURES_MEMORY_SYSTEM_MEMORY)) {
            LOG << "sink already negotiated, asking again";
            gst_pad_push_event(pad, gst_event_new_reconfigure());
        }
        gst_caps_unref(caps);
    }
    gst_object_unref(pad);
}

// Does data pushed on this pad still reach an element? Ghost pads are followed.
static bool leadsSomewhere(GstPad *pad)
{
    GstPad *peer = gst_pad_get_peer(pad);
    while (peer && GST_IS_PROXY_PAD(peer)) {
        GstPad *other = GST_PAD(gst_proxy_pad_get_internal(GST_PROXY_PAD(peer)));
        gst_object_unref(peer);
        peer = other ? gst_pad_get_peer(other) : nullptr;
        if (other)
            gst_object_unref(other);
    }
    if (!peer)
        return false;
    gst_object_unref(peer);
    return true;
}

static GstPadProbeReturn dropWhenUnlinked(GstPad *pad, GstPadProbeInfo *, gpointer)
{
    return leadsSomewhere(pad) ? GST_PAD_PROBE_OK : GST_PAD_PROBE_DROP;
}

// droidadec (AAC) still has sound to deliver when another audio track takes its place. Its output is
// no longer linked then, which it reports as "Internal data stream error": playback stops. That sound
// is of no use any more: drop it.
static void hookAudioDecoder(GstElement *element)
{
    GstElementFactory *f = gst_element_get_factory(element);
    if (!f || std::strcmp(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(f)), "droidadec") != 0
            || g_object_get_data(G_OBJECT(element), "bigbobfun-unlinked-probe"))
        return;
    GstPad *pad = gst_element_get_static_pad(element, "src");
    if (!pad)
        return;
    gst_pad_add_probe(pad, GstPadProbeType(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                      dropWhenUnlinked, nullptr, nullptr);
    g_object_set_data(G_OBJECT(element), "bigbobfun-unlinked-probe", GINT_TO_POINTER(1));
    gst_object_unref(pad);
}

static void onDeepElementAdded(GstBin *, GstBin *, GstElement *element, gpointer)
{
    hookVideoSink(element);
    hookAudioDecoder(element);
}

static void hookExistingElements(GstElement *pipeline)
{
    if (!GST_IS_BIN(pipeline))
        return;
    GstIterator *it = gst_bin_iterate_recurse(GST_BIN(pipeline));
    GValue item = G_VALUE_INIT;
    while (gst_iterator_next(it, &item) == GST_ITERATOR_OK) {
        hookVideoSink(GST_ELEMENT(g_value_get_object(&item)));
        hookAudioDecoder(GST_ELEMENT(g_value_get_object(&item)));
        g_value_reset(&item);
    }
    g_value_unset(&item);
    gst_iterator_free(it);
}

MediaStreams::MediaStreams(QObject *parent) : QObject(parent) {}

MediaStreams::~MediaStreams()
{
    detach();
}

void MediaStreams::setPlayer(QObject *player)
{
    if (player == m_player)
        return;
    detach();
    m_player = player;
    emit playerChanged();
    // Qt creates the service lazily: try again a little later if needed
    QTimer::singleShot(0, this, &MediaStreams::attach);
}

void MediaStreams::attach()
{
    if (!m_player || m_busHelper)
        return;
    QMediaObject *mo = qobject_cast<QMediaObject *>(m_player->property("mediaObject").value<QObject *>());
    QMediaService *service = mo ? mo->service() : nullptr;
    if (!service) {
        LOG << "no media service yet, trying again in 500 ms";
        QTimer::singleShot(500, this, &MediaStreams::attach);
        return;
    }
    // QGstreamerPlayerService → QGstreamerPlayerSession → QGstreamerBusHelper (exported by libqgsttools_p)
    const auto helpers = service->findChildren<QGstreamerBusHelper *>();
    if (helpers.isEmpty()) {
        LOG << "no GStreamer bus under" << service->metaObject()->className();
        return;
    }
    m_busHelper = helpers.first();
    static_cast<QGstreamerBusHelper *>(m_busHelper.data())->installMessageFilter(this);
    LOG << "connected to the bus of the player";
}

void MediaStreams::detach()
{
    if (m_busHelper)
        static_cast<QGstreamerBusHelper *>(m_busHelper.data())->removeMessageFilter(this);
    m_busHelper = nullptr;
    setPipeline(nullptr);
}

void MediaStreams::setPipeline(GstElement *pipeline)
{
    if (pipeline == m_pipeline)
        return;
    if (m_pipeline) {
        if (m_deepAddedId)
            g_signal_handler_disconnect(m_pipeline, m_deepAddedId);
        m_deepAddedId = 0;
        gst_object_unref(m_pipeline);
    }
    m_pipeline = pipeline ? GST_ELEMENT(gst_object_ref(pipeline)) : nullptr;
    if (m_pipeline && GST_IS_BIN(m_pipeline)) {
        m_deepAddedId = g_signal_connect(m_pipeline, "deep-element-added", G_CALLBACK(onDeepElementAdded), nullptr);
        hookExistingElements(m_pipeline);
    }
    m_labels.clear();
    m_audioLabels.clear();
    m_textIds.clear();
    m_audioIds.clear();
    m_selectedOther.clear();
    m_selText = -1;
    m_selAudio = -1;
    m_wantText = -2;
    m_wantAudio = -2;
    m_pending = false;
    ++m_requestNumber;
    m_haveSelection = false;
    m_silent = false;
    m_current = -1;
    m_curAudio = -1;
    if (m_pipeline)
        LOG << "pipeline" << G_OBJECT_TYPE_NAME(m_pipeline);
    emit readyChanged();
    emit tracksChanged();
    emit currentTextChanged();
    emit currentAudioChanged();
    if (m_pipeline)
        refresh();
}

bool MediaStreams::isPlaybin3() const
{
    return m_pipeline && !g_object_class_find_property(G_OBJECT_GET_CLASS(m_pipeline), "current-text");
}

// "(stereo)", "(mono)", "(5.1)" from the caps of the audio stream
static QString channelsSuffix(GstCaps *caps)
{
    if (!caps || gst_caps_get_size(caps) == 0)
        return QString();
    gint ch = 0;
    if (!gst_structure_get_int(gst_caps_get_structure(caps, 0), "channels", &ch) || ch <= 0)
        return QString();
    switch (ch) {
    case 1: return QStringLiteral(" (mono)");
    case 2: return isFrench() ? QStringLiteral(" (stéréo)") : QStringLiteral(" (stereo)");
    case 6: return QStringLiteral(" (5.1)");
    case 8: return QStringLiteral(" (7.1)");
    default: return (isFrench() ? QStringLiteral(" (%1 canaux)") : QStringLiteral(" (%1 channels)")).arg(ch);
    }
}

bool MediaStreams::processBusMessage(const QGstreamerMessage &message)
{
    GstMessage *msg = message.rawMessage();
    if (!msg || !GST_MESSAGE_SRC(msg))
        return false;

    if (!m_pipeline) {
        // up to the top: the playbin of the player
        GstObject *top = GST_OBJECT(gst_object_ref(GST_MESSAGE_SRC(msg)));
        while (GstObject *parent = gst_object_get_parent(top)) {
            gst_object_unref(top);
            top = parent;
        }
        if (g_str_has_prefix(G_OBJECT_TYPE_NAME(top), "GstPlayBin"))
            setPipeline(GST_ELEMENT(top));
        gst_object_unref(top);
    }

    // Audio policy: PulseAudio pauses the stream (Bluetooth headset lost…) then starts it again;
    // pulsesink tells it with GST_MESSAGE_REQUEST_STATE. Qt 5.6 ignores it: frozen picture. Passed on to QML.
    if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_REQUEST_STATE) {
        GstState state = GST_STATE_VOID_PENDING;
        gst_message_parse_request_state(msg, &state);
        LOG << "audio policy: state request" << gst_element_state_get_name(state)
            << "from" << GST_OBJECT_NAME(GST_MESSAGE_SRC(msg));
        if (state == GST_STATE_PAUSED)
            emit audioPolicyPause();
        else if (state == GST_STATE_PLAYING)
            emit audioPolicyResume();
    }

    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_STREAM_COLLECTION: {   // playbin3
        GstStreamCollection *col = nullptr;
        gst_message_parse_stream_collection(msg, &col);
        if (col) {
            m_textIds.clear();
            m_labels.clear();
            m_audioIds.clear();
            m_audioLabels.clear();
            for (guint i = 0; i < gst_stream_collection_get_size(col); ++i) {
                GstStream *s = gst_stream_collection_get_stream(col, i);
                const GstStreamType type = gst_stream_get_stream_type(s);
                const bool text = type & GST_STREAM_TYPE_TEXT;
                const bool audio = type & GST_STREAM_TYPE_AUDIO;
                if (!text && !audio)
                    continue;
                GstTagList *tags = gst_stream_get_tags(s);
                if (text) {
                    m_textIds << QString::fromUtf8(gst_stream_get_stream_id(s));
                    m_labels << labelFromTags(tags, m_labels.size() + 1);
                } else {
                    m_audioIds << QString::fromUtf8(gst_stream_get_stream_id(s));
                    GstCaps *caps = gst_stream_get_caps(s);
                    m_audioLabels << labelFromTags(tags, m_audioLabels.size() + 1) + channelsSuffix(caps);
                    if (caps)
                        gst_caps_unref(caps);
                }
                if (tags)
                    gst_tag_list_unref(tags);
            }
            gst_object_unref(col);
            LOG << "collection:" << m_audioLabels.size() << "audio" << m_audioLabels
                << "|" << m_labels.size() << "subtitles";
            emit tracksChanged();
        }
        break;
    }
    case GST_MESSAGE_STREAMS_SELECTED: {   // playbin3
        GstStreamCollection *col = nullptr;
        gst_message_parse_streams_selected(msg, &col);
        m_selectedOther.clear();
        int curText = -1, curAudio = -1;
        for (guint i = 0; i < gst_message_streams_selected_get_size(msg); ++i) {
            GstStream *s = gst_message_streams_selected_get_stream(msg, i);
            const QString id = QString::fromUtf8(gst_stream_get_stream_id(s));
            const GstStreamType type = gst_stream_get_stream_type(s);
            if (type & GST_STREAM_TYPE_TEXT)
                curText = m_textIds.indexOf(id);
            else if (type & GST_STREAM_TYPE_AUDIO)
                curAudio = m_audioIds.indexOf(id);
            else
                m_selectedOther << id;
            gst_object_unref(s);
        }
        if (col)
            gst_object_unref(col);
        m_selText = curText;
        m_selAudio = curAudio;
        m_haveSelection = true;
        LOG << (m_pending ? "selection confirmed" : "GStreamer selection") << ": audio" << curAudio << "| text" << curText;
        if (m_silent)
            applySilent();
        if (m_pending) {
            // Let the new track run for a moment before the next change
            const int number = m_requestNumber;
            QTimer::singleShot(SELECT_GAP_MS, this, [this, number]() { if (number == m_requestNumber) release(); });
        }
        updateCurrent();
        break;
    }
    case GST_MESSAGE_STATE_CHANGED:
    case GST_MESSAGE_ASYNC_DONE:
    case GST_MESSAGE_TAG:
        if (m_pipeline && GST_MESSAGE_SRC(msg) == GST_OBJECT(m_pipeline)) {
            if (!isPlaybin3())
                QTimer::singleShot(0, this, &MediaStreams::refresh);
            else if (m_silent && GST_MESSAGE_TYPE(msg) != GST_MESSAGE_TAG)
                QTimer::singleShot(0, this, [this]() { applySilent(); });
        }
        break;
    default:
        break;
    }
    return false;   // the message is never consumed: Qt handles it as usual
}

QString MediaStreams::labelFromTags(GstTagList *tags, int n)
{
    QString lang, title;
    gchar *s = nullptr;
    if (tags && gst_tag_list_get_string(tags, GST_TAG_LANGUAGE_CODE, &s)) {
        lang = QString::fromUtf8(s);
        g_free(s);
        if (lang == QLatin1String("und") || lang == QLatin1String("zxx") || lang == QLatin1String("mis"))
            lang.clear();   // ISO 639-2 "undetermined": not a language
        const QLocale loc(lang);
        if (!lang.isEmpty() && loc.language() != QLocale::C) {
            QString name = loc.nativeLanguageName();
            if (!name.isEmpty())
                lang = name.left(1).toUpper() + name.mid(1);
        }
    }
    if (tags && gst_tag_list_get_string(tags, GST_TAG_TITLE, &s)) {
        title = QString::fromUtf8(s);
        g_free(s);
    }
    if (!lang.isEmpty() && !title.isEmpty())
        return lang + QStringLiteral(" — ") + title;
    if (!lang.isEmpty() || !title.isEmpty())
        return lang + title;
    return (isFrench() ? QStringLiteral("Piste %1") : QStringLiteral("Track %1")).arg(n);
}

QVariantList MediaStreams::toList(const QStringList &labels)
{
    QVariantList list;
    for (int i = 0; i < labels.size(); ++i)
        list << QVariantMap { { QStringLiteral("index"), i }, { QStringLiteral("label"), labels.at(i) } };
    return list;
}

// playbin (2): n-text / n-audio / get-*-tags / current-* / flags
void MediaStreams::refresh()
{
    if (!m_pipeline || isPlaybin3())
        return;
    gint n = 0, cur = -1, na = 0, cura = -1;
    guint flags = 0;
    g_object_get(m_pipeline, "n-text", &n, "current-text", &cur, "n-audio", &na, "current-audio", &cura,
                 "flags", &flags, NULL);
    QStringList labels, alabels;
    for (int i = 0; i < n; ++i) {
        GstTagList *tags = nullptr;
        g_signal_emit_by_name(m_pipeline, "get-text-tags", i, &tags);
        labels << labelFromTags(tags, i + 1);
        if (tags)
            gst_tag_list_unref(tags);
    }
    for (int i = 0; i < na; ++i) {
        GstTagList *tags = nullptr;
        g_signal_emit_by_name(m_pipeline, "get-audio-tags", i, &tags);
        alabels << labelFromTags(tags, i + 1);
        if (tags)
            gst_tag_list_unref(tags);
    }
    if (labels != m_labels || alabels != m_audioLabels) {
        m_labels = labels;
        m_audioLabels = alabels;
        emit tracksChanged();
    }
    if (m_silent)
        applySilent();   // the text chain may have been created again (another file, etc.)
    const int effective = !m_silent && (flags & FLAG_TEXT) && cur >= 0 && cur < n ? cur : -1;
    if (effective != m_current) {
        m_current = effective;
        emit currentTextChanged();
    }
    const int ea = cura >= 0 && cura < na ? cura : -1;
    if (ea != m_curAudio) {
        m_curAudio = ea;
        emit currentAudioChanged();
    }
}

QString MediaStreams::currentLabel() const
{
    return m_current >= 0 && m_current < m_labels.size() ? m_labels.at(m_current)
                                                          : noneLabel();
}

QString MediaStreams::currentAudioLabel() const
{
    return m_curAudio >= 0 && m_curAudio < m_audioLabels.size() ? m_audioLabels.at(m_curAudio)
                                                                 : QStringLiteral("?");
}

void MediaStreams::selectText(int index)
{
    if (!m_pipeline)
        return;
    if (index >= m_labels.size())
        index = -1;
    LOG << "subtitles →" << (index < 0 ? QStringLiteral("none") : m_labels.at(index));

    if (isPlaybin3()) {
        // "None" ⇄ track = overlay silent or not, the track stays selected
        // (no select-streams: several selections in a row froze the video)
        m_silent = index < 0;
        LOG << (m_silent ? "overlays silenced:" : "overlays shown again:") << applySilent();
        if (index >= 0 && index != m_selText)
            request(index, -2);
        updateCurrent();
        return;
    }

    // NEVER toggle the TEXT flag during playback (playsink rebuilds the video chain:
    // lost pictures, then a frozen video). "None" = silent overlay.
    guint flags = 0;
    gint cur = -1;
    g_object_get(m_pipeline, "flags", &flags, "current-text", &cur, NULL);
    if (index < 0) {
        m_silent = true;
        LOG << "overlays silenced:" << applySilent();
    } else {
        if (cur != index)
            g_object_set(m_pipeline, "current-text", index, NULL);
        if (!(flags & FLAG_TEXT)) {
            LOG << "TEXT flag missing (QT_GSTREAMER_PLAYBIN_FLAGS): setting it";
            g_object_set(m_pipeline, "flags", flags | FLAG_TEXT, NULL);
        }
        m_silent = false;
        LOG << "overlays shown again:" << applySilent();
    }
    refresh();
}

void MediaStreams::selectAudio(int index)
{
    if (!m_pipeline || index < 0 || index >= m_audioLabels.size())
        return;
    LOG << "audio →" << m_audioLabels.at(index);
    if (isPlaybin3()) {
        if (index != m_selAudio || m_pending)
            request(-2, index);
        return;
    }
    g_object_set(m_pipeline, "current-audio", index, NULL);
    refresh();
}

void MediaStreams::request(int text, int audio)
{
    if (m_pending) {
        if (text != -2)
            m_wantText = text;
        if (audio != -2)
            m_wantAudio = audio;
        LOG << "selection in progress, request queued: audio" << m_wantAudio << "| text" << m_wantText;
        return;
    }
    sendSelect(text == -2 ? m_selText : text, audio == -2 ? m_selAudio : audio);
}

void MediaStreams::sendSelect(int text, int audio)
{
    if (!m_pipeline)
        return;
    if (!m_haveSelection) {
        // without the current video selection the video would be dropped: do nothing
        LOG << "GStreamer selection unknown: track change ignored";
        return;
    }
    if (text == m_selText && audio == m_selAudio)
        return;
    GList *ids = nullptr;
    for (const QString &id : m_selectedOther)
        ids = g_list_append(ids, g_strdup(id.toUtf8().constData()));
    if (audio >= 0 && audio < m_audioIds.size())
        ids = g_list_append(ids, g_strdup(m_audioIds.at(audio).toUtf8().constData()));
    if (text >= 0 && text < m_textIds.size())
        ids = g_list_append(ids, g_strdup(m_textIds.at(text).toUtf8().constData()));
    m_pending = true;
    m_sentAudio = audio;
    LOG << "select-streams → audio" << audio << "| text" << text;
    gst_element_send_event(m_pipeline, gst_event_new_select_streams(ids));
    g_list_free_full(ids, g_free);
    // safety net: unlock after 3 s if GStreamer does not confirm
    const int number = ++m_requestNumber;
    QTimer::singleShot(3000, this, [this, number]() {
        if (m_pending && number == m_requestNumber) { LOG << "no confirmation within 3 s"; release(); }
    });
}

// End of a request: send what was asked in the meantime
void MediaStreams::release()
{
    m_pending = false;
    const int t = m_wantText, a = m_wantAudio;
    m_wantText = m_wantAudio = -2;
    if ((t >= 0 && t != m_selText) || (a >= 0 && a != m_selAudio))
        sendSelect(t >= 0 ? t : m_selText, a >= 0 ? a : m_selAudio);
}

void MediaStreams::updateCurrent()
{
    const int eff = m_silent ? -1 : m_selText;
    if (eff != m_current) {
        m_current = eff;
        emit currentTextChanged();
    }
    if (m_selAudio != m_curAudio) {
        m_curAudio = m_selAudio;
        emit currentAudioChanged();
    }
}

int MediaStreams::applySilent()
{
    if (!m_pipeline || !GST_IS_BIN(m_pipeline))
        return 0;
    int count = 0;
    GstIterator *it = gst_bin_iterate_recurse(GST_BIN(m_pipeline));
    GValue item = G_VALUE_INIT;
    bool done = false;
    while (!done) {
        switch (gst_iterator_next(it, &item)) {
        case GST_ITERATOR_OK: {
            GstElement *e = GST_ELEMENT(g_value_get_object(&item));
            const char *type = G_OBJECT_TYPE_NAME(e);
            if (strstr(type, "Overlay") && g_object_class_find_property(G_OBJECT_GET_CLASS(e), "silent")) {
                g_object_set(e, "silent", m_silent ? TRUE : FALSE, NULL);
                ++count;
            }
            g_value_reset(&item);
            break;
        }
        case GST_ITERATOR_RESYNC:
            gst_iterator_resync(it);
            count = 0;
            break;
        default:
            done = true;
            break;
        }
    }
    g_value_unset(&item);
    gst_iterator_free(it);
    return count;
}

void MediaStreams::next()
{
    if (m_labels.isEmpty())
        return;
    selectText(m_current + 1 < m_labels.size() ? m_current + 1 : -1);
}

void MediaStreams::nextAudio()
{
    if (m_audioLabels.size() < 2)
        return;
    // during a selection, start from the requested track so that quick taps add up
    const int from = !m_pending ? m_curAudio : (m_wantAudio >= 0 ? m_wantAudio : m_sentAudio);
    selectAudio(from + 1 < m_audioLabels.size() ? from + 1 : 0);
}
