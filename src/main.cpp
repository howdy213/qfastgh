/**
 * @file main.cpp
 * @brief Program entry point: application initialization and main flow control.
 * @author howdy213
 * @date 2026-08-20
 * @version 2.0.0
 *
 * Copyright 2025-2026 howdy213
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
#include "lightwidgetwindow.h"

#include "WECore/metadata/WEvent.h"
#include "WECore/plugin/wpluginconfigwidget.h"
#include "WECore/system/winstanceguard.h"
#include "WECore/system/wlocalserver.h"
#include "WECore/system/wurlscheme.h"
#include "WECore/utils/wpath.h"
#include "WECore/config/WConfig.h"
#include "WECore/config/WConfigDocument.h"
#include "WECore/config/WConfigItemInfo.h"
#include "WECore/config/WConfigTemplate.h"
#include "WECore/config/WCoreSettings.h"
#include "WECore/style/wstyle.h"
#include "WECore/we/we.h"
#include "WECore/widget/wwidgetmanager.h"

#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <memory>
#include <QFontDatabase>
#include <QLabel>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QStringList>
#include <QStyleFactory>
#include <QSystemTrayIcon>
#include <QTranslator>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantMap>
#include <QVariant>
#include <QFileInfo>
#include <QProcess>
#include <WECore/utils/wshellexecute.h>

using namespace we::Consts;
using namespace we;

// Forward declarations
QStringList processParams(int argc, char *argv[], bool &pluginManagerMode);
we::config::WConfig *initConfigManager(WEBase *base);
bool handleQtEnvironment(we::config::WConfig *config);
bool installTranslation(we::config::WConfig *config);
void installApplicationFont();
bool applyStyle(we::config::WConfig *config);
void openPluginManagerWindow(LightWidget *base);
bool initMainPlugin(LightWidget *base, QStringList params,
                    we::config::WConfig *config);
bool claimSingleInstance(we::config::WConfig *config,
                         const QStringList &params);
bool startCommunication(LightWidget *base, const QStringList &params);
void deliverArguments(LightWidget *base, const QStringList &arguments,
                      bool urlsOnly);

// 重启支持：新进程带 --restart-wait <pid> 启动，先等旧进程完全退出，确保
// QLockFile 与 QLocalServer 的单实例名都已释放，否则新进程会被判定为重复实例。
static qint64 g_restartWaitPid = 0;
static QLockFile *g_instanceLock = nullptr;
static bool g_restartRequested = false;
static constexpr auto kRestartTopic = "we.application.restart";

static void waitForProcessExit(qint64 pid, int timeoutMs) {
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!handle)
        return;
    WaitForSingleObject(handle, static_cast<DWORD>(timeoutMs));
    CloseHandle(handle);
#else
    Q_UNUSED(pid);
    Q_UNUSED(timeoutMs);
#endif
}

// 释放单实例锁后拉起新实例并退出当前进程。先启动再解锁：拉起失败时锁仍在，
// 不会让后面任意进程都误判为单实例。
static void requestRestart() {
    if (g_restartRequested)
        return;
    g_restartRequested = true;

    const QString exe = QCoreApplication::applicationFilePath();
    const QString workDir = QFileInfo(exe).absolutePath();
    const QStringList args{QStringLiteral("--restart-wait"),
                           QString::number(QCoreApplication::applicationPid())};
    if (!QProcess::startDetached(exe, args, workDir)) {
        g_restartRequested = false;
        qWarning() << "restart: failed to start a new instance";
        return;
    }

    if (g_instanceLock)
        g_instanceLock->unlock();
    QCoreApplication::quit();
}

static void installRestartHandler(LightWidget *base) {
    auto *widgetManager = base ? base->getWEClass()->widgetManager() : nullptr;
    if (!widgetManager)
        return;
    widgetManager->subscribe(QString::fromLatin1(kRestartTopic), qApp,
                             SubscribeFunc([](const WEvent &) {
                                 requestRestart();
                             }));
}

/**
 * @brief Application entry point.
 * @param argc Number of command line arguments.
 * @param argv Command line arguments.
 * @return Exit code: 0 for a normal exit, non-zero on error or when the user
 *         quit early.
 */
int main(int argc, char *argv[]) {
    bool pluginManagerMode = false;
    QStringList params = processParams(argc, argv, pluginManagerMode);

    // 重启拉起的新进程先等旧进程退出，避免单实例锁 / 本地服务名尚未释放。
    if (g_restartWaitPid > 0)
        waitForProcessExit(g_restartWaitPid, 15000);

    // Create the LightWidget instance and initialize the core system.
    auto lw = new LightWidget;
    if (!WE::init(lw))
        return 0;
    if (!lw->init())
        return 0;

    auto config = initConfigManager(lw);

    // Qt environment variables must be set before QApplication exists.
    handleQtEnvironment(config);

    QApplication a(argc, argv);
    installApplicationFont();
    a.setWindowIcon(QIcon(":/icons/icon/we.png"));

    // Another instance owns this installation: forward the arguments and exit.
    if (!claimSingleInstance(config, params))
        return 0;

    // Translation needs QApplication; rebuild the template afterwards so the
    // display names use the active language.
    installTranslation(config);
    config = initConfigManager(lw);

    applyStyle(config);

    // Claim the instance name and install the URL protocols.
    if (!startCommunication(lw, params))
        return 0;

    installRestartHandler(lw);

    lw->startPluginWatch();

    // Plugin manager mode: open the tab shell and keep running.
    if (pluginManagerMode) {
        openPluginManagerWindow(lw);
        return a.exec();
    }

    // Flag plugins that crashed a previous run before loading anything.
    lw->startPluginRecovery();

    if (!initMainPlugin(lw, params, config)) {
        // No main widget: fall back to the host shell so it can be repaired.
        openPluginManagerWindow(lw);
        return a.exec();
    }

    // A URL passed on the command line is also published on the event bus.
    if (!params.isEmpty())
        deliverArguments(lw, params, true);

    return a.exec();
}

/**
 * @brief Parses the command line into the run mode and the remaining arguments.
 */
QStringList processParams(int argc, char *argv[], bool &pluginManagerMode) {
    QStringList params;
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == "-pluginmanager" || arg == "--pluginmanager") {
            pluginManagerMode = true;
            continue;
        }
        if (arg == "--restart-wait") {
            if (i + 1 < argc)
                g_restartWaitPid =
                    QString::fromLocal8Bit(argv[++i]).toLongLong();
            continue;
        }
        params.append(arg);
    }
    return params;
}

/**
 * @brief Initializes the global configuration document.
 */
we::config::WConfig *initConfigManager(WEBase *base) {
    using namespace we::config;
    QString path = WPath().getModuleFolder() + Config::ConfigPath;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        file.close();

    // Rebuilt on every call so the titles follow the active translator; the
    // template must outlive the config that points at it.
    static std::unique_ptr<WConfigTemplate> rootTemplate;
    if (!rootTemplate)
        rootTemplate = std::make_unique<WConfigTemplate>();
    else
        rootTemplate->clear();
    WConfigTemplate *rootTemplatePtr = rootTemplate.get();
    // The shared Basic/DefaultMain and Basic/UrlScheme entries live in
    // WCoreSettings::buildTemplate so standalone plugin settings show the same
    // complete Basic section as the host.
    WCoreSettings::buildTemplate(*rootTemplatePtr);
    rootTemplatePtr->addString(
        QString::fromUtf8(Config::Basic), Config::CustomUrlScheme,
        WConfigItemInfo().defaultValue(QString()).displayName(
            QObject::tr("Custom URL scheme")));

    we::config::WConfig *config = base->getWEClass()->configManager();
    config->initialize(path, rootTemplatePtr);
    config->setDisplayFilter(
        QString::fromUtf8(Config::Basic), WConfigFilterMode::Blacklist,
        {QString::fromLatin1(Config::CustomUrlScheme)});
    return config;
}

static bool hasBaseConfig(we::config::WConfig *config, const char *key) {
    return config->contains(we::config::WCoreSettings::path(key));
}

static QVariant baseConfigValue(we::config::WConfig *config, const char *key) {
    return config->value(we::config::WCoreSettings::path(key));
}

/**
 * @brief Sets the Qt environment variables from the configuration. Must run
 *        before QApplication is created.
 */
bool handleQtEnvironment(we::config::WConfig *config) {
    if (/*qEnvironmentVariableIsEmpty("QT_FONT_DPI")*/ true) {
        if (hasBaseConfig(config, Config::Font))
            qputenv("QT_FONT_DPI",
                    baseConfigValue(config, Config::Font).toString().toUtf8());
        if (hasBaseConfig(config, Config::Scale))
            qputenv("QT_SCALE_FACTOR",
                    baseConfigValue(config, Config::Scale).toString().toUtf8());
    }
    return true;
}

/**
 * @brief Installs the UI translation selected by the Language entry.
 */
bool installTranslation(we::config::WConfig *config) {
    static QTranslator translator;
    QString language = hasBaseConfig(config, Config::Language)
                           ? baseConfigValue(config, Config::Language).toString()
                           : QString();
    if (language.isEmpty())
        language = "zh_CN";
    if (language == "en_US")
        return true; // English is the source language.
    if (!translator.load(":/i18n/WECore_" + language))
        qWarning() << "Failed to load the translation file:" << language;
    else
        QCoreApplication::installTranslator(&translator);
    return true;
}

/**
 * @brief Registers the bundled UI font and makes it the default application
 *        font. Must run after QApplication exists and before any widget.
 */
void installApplicationFont() {
    const int fontId = QFontDatabase::addApplicationFont(
        QStringLiteral(":/fonts/HarmonyOS_Sans_SC_Light.ttf"));
    if (fontId < 0) {
        qWarning() << "Failed to load the bundled UI font.";
        return;
    }
    const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
    if (families.isEmpty())
        return;
    QFont appFont = QApplication::font();
    appFont.setFamilies(families);
    QApplication::setFont(appFont);
}

/**
 * @brief Applies the UI style described by the Style section. Must run after
 *        QApplication exists.
 */
bool applyStyle(we::config::WConfig *config) {
    if (!config)
        return false;
    we::config::WCoreSettings::applyStyle(config);
    return true;
}

/**
 * @brief Delivers forwarded arguments to the running application.
 *
 * Arguments naming a known URL scheme go to Topics::Url, everything else to
 * Topics::Arguments.
 */
void deliverArguments(LightWidget *base, const QStringList &arguments,
                      bool urlsOnly = false) {
    auto weclass = base->getWEClass();
    auto *widgetManager = weclass->widgetManager();
    if (!widgetManager)
        return;
    auto *urlScheme = weclass->urlScheme();

    QStringList plain;
    for (const QString &argument : arguments) {
        const QUrl url(argument);
        const QString scheme = url.scheme();
        const QString pluginId =
            urlScheme ? urlScheme->pluginForScheme(scheme) : QString();
        const bool ownScheme =
            urlScheme && !urlScheme->instanceScheme().isEmpty() &&
            scheme.compare(urlScheme->instanceScheme(), Qt::CaseInsensitive) == 0;
        if (scheme.isEmpty() || (!ownScheme && pluginId.isEmpty())) {
            plain << argument;
            continue;
        }
        WEvent event(QString::fromLatin1(Topics::Url));
        event.msg.map.insert(QString::fromLatin1(Data::Url),
                             QVariant::fromValue(url));
        event.msg.map.insert(QString::fromLatin1(Data::Plugin), pluginId);
        widgetManager->publish(event);
    }
    if (!urlsOnly && !plain.isEmpty()) {
        WEvent event(QString::fromLatin1(Topics::Arguments));
        event.msg.map.insert(QString::fromLatin1(Data::Arguments), plain);
        widgetManager->publish(event);
    }
}

/**
 * @brief Claims this installation for the process, forwarding the arguments.
 * @param config The global configuration, used to resolve the instance name.
 * @param params Arguments of this process, handed to the running instance.
 * @return false when another instance already owns the installation and has
 *         received the arguments; this process should exit.
 *
 * The lock file is the authoritative check; a name probe alone cannot keep the
 * program from starting twice because Windows creates local socket servers with
 * unlimited instances. The lock lives next to the executable, so two copies in
 * different folders do not block each other.
 *
 * The instance key is resolved through WUrlScheme::instanceSchemeFromConfig(),
 * the same function the running instance uses to pick its listen name, so the
 * two cannot disagree. If forwarding fails anyway, this returns true instead of
 * false so main() falls through to startCommunication(), which retries with the
 * authoritative key from a freshly initialized WUrlScheme and only starts a
 * second instance when even that fails. That is what keeps a "open we-xxxx://"
 * shortcut from silently dropping its URL.
 */
bool claimSingleInstance(we::config::WConfig *config,
                         const QStringList &params) {
    static QLockFile lockFile(WPath().getModuleFolder() +
                              QStringLiteral("we.lock"));
    g_instanceLock = &lockFile;
    // A lock left behind by a killed process is released by the OS together with
    // the process, so no grace period is needed.
    lockFile.setStaleLockTime(0);
    if (lockFile.tryLock(0))
        return true;

    // An instance already runs: deliver this process's command line to it. The
    // executable name is only the fallback for the very first start, when no
    // scheme has been stored yet.
    QString key = WUrlScheme::instanceSchemeFromConfig(config);
    if (key.isEmpty())
        key = WInstanceGuard::defaultKey();

    if (WInstanceGuard::sendArguments(key, params))
        return false;

    // The arguments could not be handed over: do not exit silently. Returning
    // true lets main() continue into startCommunication(), which owns a
    // WUrlScheme and the authoritative key; if that second attempt succeeds
    // main() exits without a duplicate instance, and if it fails as well a
    // warning is printed and the application starts normally.
    qWarning() << "main: cannot forward the arguments to the instance on"
               << key << "- falling through to startCommunication";
    return true;
}

/**
 * @brief Sets up the custom URL protocols and the single instance lock.
 * @param base The LightWidget instance, used to reach the managers.
 * @param params Arguments of this process, forwarded when another instance runs.
 * @return false when another instance is running; it has then already received
 *         the arguments and this process is expected to exit.
 *
 * Must be called after QApplication exists: both the URL dispatcher and the
 * local socket need a running application object.
 */
bool startCommunication(LightWidget *base, const QStringList &params) {
    auto data = base->getWEBaseData();

    // The URL scheme is created or loaded first, because its value names the
    // instance: two WECore applications can never reach each other.
    auto *urlScheme = new WUrlScheme(qApp);
    urlScheme->initialize();
    QVariant urlSchemeValue;
    urlSchemeValue.setValue(urlScheme);
    data->addData(QString::fromLatin1(Public::UrlScheme), urlSchemeValue);

    // The instance guard claims the single instance name first, so a second
    // launch can forward its arguments and exit before it touches anything.
    auto *guard = new WInstanceGuard(qApp);
    QVariant guardValue;
    guardValue.setValue(guard);
    data->addData(QString::fromLatin1(Public::InstanceGuard), guardValue);

    QString key = urlScheme->instanceScheme();
    if (key.isEmpty())
        key = WInstanceGuard::defaultKey();

    if (!guard->listen(key)) {
        // A live instance owns the name: hand the arguments over and let the
        // caller exit. A send that fails as well means the name was merely left
        // behind by a killed process, so this instance carries on.
        if (WInstanceGuard::sendArguments(key, params))
            return false;
        qWarning() << "main: cannot claim the instance name" << key;
    }

    // Started only after the instance guard claimed the name: a busy port here
    // belongs to another program and the server may move to a free scheme.
    auto *localServer = new WLocalServer(
        urlScheme, base->getWEClass()->widgetManager(), qApp);
    QVariant localServerValue;
    localServerValue.setValue(localServer);
    data->addData(QString::fromLatin1(Public::LocalServer), localServerValue);

    // A scheme change also renames the single instance name, so the next launch
    // still finds this running instance.
    QObject::connect(urlScheme, &WUrlScheme::instanceSchemeChanged, guard,
                     [guard](const QString &scheme) {
                         if (!scheme.isEmpty())
                             guard->listen(scheme);
                     });

    QObject::connect(guard, &WInstanceGuard::argumentsReceived, qApp,
                     [base](const QStringList &arguments) {
                         deliverArguments(base, arguments);
                     });
    QObject::connect(urlScheme, &WUrlScheme::urlReceived, qApp,
                     [base](const QUrl &url, const QString &scheme,
                            const QString &pluginId) {
                         Q_UNUSED(scheme);
                         auto *widgetManager = base->getWEClass()->widgetManager();
                         if (!widgetManager)
                             return;
                         WEvent event(QString::fromLatin1(Topics::Url));
                         event.msg.map.insert(QString::fromLatin1(Data::Url),
                                              QVariant::fromValue(url));
                         event.msg.map.insert(QString::fromLatin1(Data::Plugin),
                                              pluginId);
                         widgetManager->publish(event);
                     });
    return true;
}

/**
 * @brief Opens the LightWidget tab shell with the package manager tab.
 * @param base The LightWidget instance.
 */
void openPluginManagerWindow(LightWidget *base) {
    auto *window = new LightWidgetWindow(base->pluginConfigManager(), nullptr);
    window->setAttribute(Qt::WA_DeleteOnClose, false);

    // Without a main widget the shell is the only host: a link that uses the
    // application's own scheme brings it to the foreground.
    auto *widgetManager = base->getWEClass()->widgetManager();
    if (widgetManager) {
        widgetManager->subscribe(
            QString::fromLatin1(Topics::Url), window,
            SubscribeFunc([window](const WEvent &event) {
                if (!event.msg.map.value(QString::fromLatin1(Data::Plugin))
                         .toString()
                         .isEmpty())
                    return;
                window->show();
                window->raise();
                window->activateWindow();
            }));
    }
    window->show();
}

/**
 * @brief Initializes and starts the main plugin.
 * @param base The LightWidget instance.
 * @param params The arguments parsed from the command line.
 * @param config The global configuration.
 * @return Whether a main widget was loaded.
 */
bool initMainPlugin(LightWidget *base, QStringList params,
                    we::config::WConfig *config) {
    QUuid defaultMain = QUuid();
    if (hasBaseConfig(config, Config::DefaultMain))
        defaultMain =
            QUuid(baseConfigValue(config, Config::DefaultMain).toString());

    return base->initMainPlugin(params, defaultMain);
}