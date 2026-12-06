/**
 * @file qfastghplugin.h
 * @brief qfastgh 独立插件入口：不向 Suite 贡献磁贴，仅通过 WServiceRegistry
 *        暴露 QFastGhInterface（打开窗口 / 打开仓库 / 按链接下载）。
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
#ifndef QFASTGHPLUGIN_H
#define QFASTGHPLUGIN_H

#include "WECore/plugin/wplugininterface.h"
#include "qfastghinterface.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QtPlugin>

class QFastGhPage;
class GhConfig;
class GhService;
class QMainWindow;

class QFastGhPlugin : public QObject,
                      public WPluginInterface,
                      public qfastgh::QFastGhInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID WPluginInterface_iid FILE "metadata.json")
    Q_INTERFACES(WPluginInterface qfastgh::QFastGhInterface)

public:
    QFastGhPlugin();
    ~QFastGhPlugin() override;

    bool init(we::WMessage &msg) override;
    void recMsg(we::WMessage &msg) override;
    bool deinit(we::WMessage &msg) override;

    // QFastGhInterface
    void openWindow() override;
    QWidget *page() override;
    void openRepository(const QString &fullName) override;
    QString downloadUrl(const QString &url, const QString &savePath,
                        const QString &name,
                        qfastgh::DownloadCallback callback) override;

private:
    void ensureRuntime();
    void ensurePage();
    void notifyDownload(const QString &id);

    QPointer<QFastGhPage> m_page;
    QMainWindow *m_window = nullptr;
    GhConfig *m_config = nullptr;
    GhService *m_service = nullptr;
    QString m_dataDir;
    QString m_configDir;
    QHash<QString, qfastgh::DownloadCallback> m_callbacks;
    bool m_inited = false;
    bool m_standalone = false;
};

#endif // QFASTGHPLUGIN_H
