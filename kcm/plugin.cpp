// SPDX-License-Identifier: GPL-3.0-or-later
// The Scrolling Speed page in KDE's System Settings. All of it is QML that talks
// to the service, so this only makes it known to System Settings.
#include <KPluginFactory>
#include <KQuickConfigModule>

class ScrollingSpeed : public KQuickConfigModule {
    Q_OBJECT
public:
    ScrollingSpeed(QObject *parent, const KPluginMetaData &data) : KQuickConfigModule(parent, data) {
        setButtons(NoAdditionalButton); // every change applies straight away
    }
};

K_PLUGIN_CLASS_WITH_JSON(ScrollingSpeed, "kcm_touchpadspeedcontrol.json")

#include "plugin.moc"
