// SPDX-License-Identifier: BSD-3-Clause
#include <QQmlExtensionPlugin>
#include <qqml.h>
#include "mediastreams.h"
#include "screencontrols.h"

class BigbobFunMediaStreamsPlugin : public QQmlExtensionPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QQmlExtensionInterface")
public:
    void registerTypes(const char *uri) override
    {
        Q_ASSERT(QLatin1String(uri) == QLatin1String("bigbob.fun.mediastreams"));
        qmlRegisterType<MediaStreams>(uri, 1, 0, "MediaStreams");
        qmlRegisterType<SystemVolume>(uri, 1, 0, "SystemVolume");
        qmlRegisterType<ScreenBrightness>(uri, 1, 0, "ScreenBrightness");
    }
};

#include "plugin.moc"
