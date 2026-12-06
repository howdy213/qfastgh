/**
 * @file qfastghplugin.cpp
 * @brief qfastgh 独立插件实现。
 *
 * @author howdy213
 *
 * Copyright 2025-2026 howdy213
 *
 * This file is part of qfastgh.
 *
 * qfastgh is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * qfastgh is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with qfastgh. If not, see <https://www.gnu.org/licenses/>.
 */
#include "qfastghplugin.h"

#include "ghconfig.h"
#include "ghservice.h"
#include "qfastghpage.h"
#include "qfastghuuid.h"

#include "WECore/def/wedef.h"
#include "WECore/plugin/wplugin.h"
#include "WECore/plugin/wplugindata.h"
#include "WECore/plugin/wpluginmessage.h"
#include "WECore/service/wserviceregistry.h"
#include "WECore/utils/wpath.h"
#include "WECore/we/webase.h"
#include "WECore/we/weclass.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMainWindow>
#include <QUrl>
#include <QUuid>
#include <QVariantMap>

using namespace we;
using namespace we::Consts;

QFastGhPlugin::QFastGhPlugin() = default;

QFastGhPlugin::~QFastGhPlugin() = default;

bool QFastGhPlugin::init(WMessage &msg) {
    if (m_inited)
        return false;
    m_inited = true;

    auto *weBase = qvariant_cast<WEBase *>(msg.map.value(Data::WEBase));
    auto *self = qvariant_cast<WPlugin *>(msg.map.value(Data::Plugin));
    PluginData::setData(weBase);
    PluginData::setPlugin(self);
    PluginData::setWidget(msg.object);

    if (self) {
        m_dataDir = self->dataDir().absolutePath();
        m_configDir = self->configDir().absolutePath();
    }
    if (m_dataDir.isEmpty()) {
        const QString root = we::WPath(weBase).ensureDataFolder(
            self ? self->localUuid() : QUuid());
        if (!root.isEmpty())
            m_dataDir = QDir(root).filePath(we::Consts::Package::DirData);
    }
    if (m_configDir.isEmpty())
        m_configDir = QDir(m_dataDir).filePath(QStringLiteral("config"));
    QDir().mkpath(m_dataDir);
    QDir().mkpath(m_configDir);

    // 独立运行（Init = "start"）才创建顶层窗口；作为库加载时由调用方内嵌页面。
    m_standalone = self && self->initArg() == QStringLiteral("start");
    if (m_standalone)
        openWindow();

    // 只注册调用接口，不贡献磁贴/页面服务。
    WServiceRegistry *serviceRegistry =
        weBase ? weBase->getWEClass()->serviceRegistry() : nullptr;
    if (serviceRegistry) {
        const QString serviceName =
            QStringLiteral("qfastgh.") + QString::fromLatin1(qfastgh::kPluginUuid);
        const QString topic = QStringLiteral("qfastgh.topic.") +
                              QString::fromLatin1(qfastgh::kPluginUuid);
        QVariantMap metadata;
        metadata.insert(QStringLiteral("name"), QStringLiteral("qfastgh"));
        metadata.insert(QStringLiteral("desc"),
                        QStringLiteral("GitHub repository explorer and downloader"));
        serviceRegistry->registerService(serviceName, topic, this,
                                         QStringLiteral("1.0"),
                                         QStringLiteral(QFASTGHINTERFACE_IID),
                                         metadata);
    }

    return true;
}

void QFastGhPlugin::ensureRuntime() {
    if (m_service)
        return;
    m_config = new GhConfig(m_configDir, m_dataDir, this);
    m_config->initialize();
    m_service = new GhService(m_config, m_dataDir, this);
    connect(m_service, &GhService::downloadUpdated, this,
            [this](const QString &id) { notifyDownload(id); });
}

void QFastGhPlugin::ensurePage() {
    ensureRuntime();
    if (!m_page) {
        m_page = new QFastGhPage(m_config, m_service, m_dataDir);
        if (m_window)
            m_window->setCentralWidget(m_page);
    }
}

void QFastGhPlugin::openWindow() {
    ensurePage();
    if (!m_standalone)
        return; // 内嵌模式：不弹窗，由调用方嵌入 page()
    if (!m_window) {
        m_window = new QMainWindow;
        m_window->setWindowTitle(QStringLiteral("qfastgh"));
        m_window->resize(1180, 760);
        m_window->setCentralWidget(m_page);
    }
    m_window->show();
    m_window->raise();
    m_window->activateWindow();
}

QWidget *QFastGhPlugin::page() {
    ensurePage();
    return m_page;
}

void QFastGhPlugin::openRepository(const QString &fullName) {
    ensurePage();
    if (!m_page)
        return;
    // 支持 owner/repo、owner/repo@branch、owner@repo@branch 三种写法。
    gh::RepoRef repo;
    QString branch;
    if (gh::parseRepoSpec(fullName, repo, branch))
        m_page->openRepository(repo.fullName(), branch);
    else
        m_page->openRepository(fullName);
    openWindow();
}

QString QFastGhPlugin::downloadUrl(const QString &url, const QString &savePath,
                                   const QString &name,
                                   qfastgh::DownloadCallback callback) {
    if (url.trimmed().isEmpty())
        return QString();
    ensureRuntime();

    QString target = savePath.trimmed();
    if (target.isEmpty() && m_window) {
        const QString suggested =
            name.trimmed().isEmpty() ? QFileInfo(QUrl(url).path()).fileName()
                                     : name.trimmed();
        target = QFileDialog::getSaveFileName(m_window, tr("保存文件"),
                                              QDir::home().filePath(suggested));
    }
    if (target.isEmpty()) {
        QString suggested = name.trimmed();
        if (suggested.isEmpty())
            suggested = QFileInfo(QUrl(url).path()).fileName();
        if (suggested.isEmpty())
            suggested = QStringLiteral("download.bin");
        target = QDir(QDir::tempPath()).filePath(suggested);
    }

    const QString id = m_service->downloadUrl(url, target, name);
    if (!id.isEmpty() && callback)
        m_callbacks.insert(id, callback);
    // 可能已在 startDownloadEx 内同步失败，立即回调一次。
    if (!id.isEmpty())
        notifyDownload(id);
    return id;
}

void QFastGhPlugin::notifyDownload(const QString &id) {
    if (!m_callbacks.contains(id) || !m_service)
        return;
    for (const gh::DownloadRecord &record : m_service->downloads()) {
        if (record.id != id)
            continue;
        const bool terminal = record.status == QStringLiteral("已完成") ||
                              record.status == QStringLiteral("失败") ||
                              record.status == QStringLiteral("已取消");
        if (!terminal)
            return;
        const qfastgh::DownloadCallback callback = m_callbacks.take(id);
        if (callback)
            callback(record.status == QStringLiteral("已完成"), record.savePath,
                     record.error);
        return;
    }
}

void QFastGhPlugin::recMsg(WMessage &msg) { Q_UNUSED(msg); }

bool QFastGhPlugin::deinit(WMessage &msg) {
    Q_UNUSED(msg);
    m_callbacks.clear();
    if (m_window) {
        delete m_window; // 同时销毁 m_page
        m_window = nullptr;
        m_page = nullptr;
    } else if (m_page) {
        // 被调用方内嵌时页面归对方所有，不在此销毁。
        if (!m_page->parent())
            delete m_page;
        m_page = nullptr;
    }
    return true;
}
