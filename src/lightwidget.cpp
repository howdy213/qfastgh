/**
 * @file lightwidget.cpp
 * @brief Implementation file for the LightWidget class.
 * @author howdy213
 * @date 2026-08-20
 * @version 2.0.0
 *
 * @copyright Copyright 2025-2026 howdy213
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "lightwidget.h"
#include "WECore/service/wserviceregistry.h"
#include "WECore/plugin/wpluginscanner.h"
#include "WECore/plugin/wpluginloader.h"
#include "WECore/plugin/wpluginrecovery.h"
#include "WECore/plugin/wpluginwatcher.h"
#include "WECore/we/weclass.h"
#include "querymaindialog.h"

#include "WECore/utils/wpath.h"
#include "WECore/config/WConfig.h"
#include "WECore/plugin/wplugin.h"
#include "WECore/we/we.h"
#include "WECore/widget/wwidgetmanager.h"

#include <QMessageBox>

using namespace we::Consts;
using namespace we;

/**
 * @class LightWidgetPrivate
 * @brief Private implementation class for LightWidget.
 */
class LightWidgetPrivate {
public:
    WPluginScanner *sys = nullptr;
    WPluginWatcher *watcher = nullptr;
    WPluginRecovery *recovery = nullptr;
};

/**
 * @brief Initializes all plugins.
 *
 * Delegates to the framework loader so every host shares one load pipeline.
 */
void LightWidget::initAllPlugin() {
    auto data = WEBase::getWEBaseData();
    auto loader = data->getData<WPluginLoader *>(Public::PluginLoader);
    if (loader)
        loader->loadAll();
}

/**
 * @brief Initializes the shared data container for the widget system.
 * @param data Shared pointer to the data container.
 */
void LightWidget::initData(QSharedPointer<WEBaseData> data) {
    // The framework creates the single global configuration up front. It is a
    // WConfig tree so applications can mount their own sub-configs into it (or
    // show it standalone); main.cpp fills it with the application-level template
    // and loads config/config.json.
    QVariant config;
    config.setValue(new we::config::WConfig);
    data->addData(Public::Config, config);

    QVariant path;
    path.setValue(new WPath);
    data->addData(Public::Path, path);

    QVariant pluginManager;
    pluginManager.setValue(new WPluginManager);
    data->addData(Public::PManager, pluginManager);

    // The loader centralises the "elect main widget -> load main -> load rest"
    // pipeline; the host only supplies the tie-breaker below.
    QVariant pluginLoader;
    pluginLoader.setValue(
        new WPluginLoader(data->getData<WPluginManager *>(Public::PManager)));
    data->addData(Public::PluginLoader, pluginLoader);


    QVariant widgetManager;
    widgetManager.setValue(new WWidgetManager(this));
    data->addData(Public::WManager, widgetManager);

    QVariant serviceReg;
    serviceReg.setValue(new WServiceRegistry);
    data->addData(Public::ServiceRegistry, serviceReg);
}

/**
 * @brief Constructs a LightWidget object.
 */
LightWidget::LightWidget() : WEBase() {
    d = new LightWidgetPrivate;
    d->sys = new WPluginScanner;
}

/**
 * @brief Initializes the LightWidget system.
 * @return True if initialization succeeded, false otherwise.
 */
bool LightWidget::init() {
    auto data = WEBase::getWEBaseData();
    initData(data);
    d->sys->findAllPlugin();
    return true;
}

WPluginConfigManager *LightWidget::pluginConfigManager() {
    return d->sys ? d->sys->pluginConfigManager() : nullptr;
}

/**
 * @brief Starts hot-plug watching of the plugin directory.
 *
 * Must be called after QApplication exists: QFileSystemWatcher needs a running
 * application instance. The watcher shares the loader pipeline, so a plugin
 * copied in at runtime receives the same init context as the ones loaded at
 * boot.
 */
void LightWidget::startPluginWatch() {
    if (d->watcher)
        return;
    auto data = WEBase::getWEBaseData();
    d->watcher = new WPluginWatcher(
        data->getData<WPluginManager *>(Public::PManager),
        data->getData<WPluginLoader *>(Public::PluginLoader));
    d->watcher->watch(WPath().getModuleFolder() +
                      QString::fromLatin1(Plugins::ConfigFolder));
}

/**
 * @brief Detects plugins that crashed a previous run and supervises recovery.
 *
 * Uses the persisted load guard: a guard still set means the previous process
 * died while loading that plugin. From the second consecutive crash on, the
 * user is asked whether the plugin should be disabled temporarily.
 */
void LightWidget::startPluginRecovery() {
    if (d->recovery)
        return;
    auto data = WEBase::getWEBaseData();
    auto *manager = data->getData<WPluginManager *>(Public::PManager);
    auto *loader = data->getData<WPluginLoader *>(Public::PluginLoader);
    if (!manager)
        return;

    // LightWidget is not a QObject, so the recovery supervisor is parented to
    // the manager, whose lifetime spans the whole application.
    d->recovery = new WPluginRecovery(manager, loader, manager);
    d->recovery->setConfirmDisableHandler(
        [](const QString &pluginName, int crashCount) {
            const auto ret = QMessageBox::question(
                nullptr, QObject::tr("Plugin crash detected"),
                QObject::tr("The plugin \"%1\" has crashed %2 times while "
                            "loading.\nTemporarily disable it?")
                    .arg(pluginName)
                    .arg(crashCount),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            return ret == QMessageBox::Yes;
        });

    // Flag the plugins whose previous run did not finish loading.
    d->recovery->detectStartupCrashes();
}

/**
 * @brief Initializes the main plugin.
 * @param params Command-line parameters.
 * @param defualtWidget Path to the default widget plugin.
 * @return True if the main plugin was successfully initialized.
 */
bool LightWidget::initMainPlugin(QStringList params, QUuid defualtWidget) {
    auto data = WEBase::getWEBaseData();
    auto manager = data->getData<WPluginManager *>(Public::PManager);
    auto loader = data->getData<WPluginLoader *>(Public::PluginLoader);
    if (!manager || !loader)
        return false;

    // The framework elects the single main widget; the host only breaks a tie.
    loader->setMainChooser([manager](const QVector<QUuid> &candidates) -> QUuid {
        QueryMainDialog dlg;
        for (const QUuid &id : candidates) {
            if (WPlugin *plugin = manager->getPluginById(id))
                dlg.addMainWidget(plugin);
        }
        if (dlg.exec() != QDialog::Accepted)
            return QUuid();
        WPlugin *plugin = dlg.selectedPlugin();
        return plugin ? plugin->localUuid() : QUuid();
    });

    const QUuid mainId = loader->loadMainAndRest(
        defualtWidget, [&params](WMessage &msg) {
            msg.map.insert(Data::Params, params);
        });
    return !mainId.isNull();
}