/**
 * @file qfastghpage.h
 * @brief qfastgh 页面宿主：项目列表 / 仓库 Tabs / 镜像 / 下载 / 设置。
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
#ifndef QFASTGHPAGE_H
#define QFASTGHPAGE_H

#include <QWidget>

class GhConfig;
class GhDownloadView;
class GhRepoListView;
class GhService;
class GhWorkspaceView;
class NavSideBar;
class QStackedWidget;

class QFastGhPage : public QWidget {
    Q_OBJECT
public:
    explicit QFastGhPage(GhConfig *config, GhService *service, const QString &dataDir,
                         QWidget *parent = nullptr);

    GhConfig *config() const { return m_config; }
    GhService *service() const { return m_service; }

    /// 供外部接口使用：打开仓库并切换到「仓库」页；branch 为空表示默认分支。
    void openRepository(const QString &fullName, const QString &branch = QString());

private:
    GhConfig *m_config = nullptr;
    GhService *m_service = nullptr;
    QStackedWidget *m_stack = nullptr;
    NavSideBar *m_sidebar = nullptr;
    GhRepoListView *m_repoList = nullptr;
    GhWorkspaceView *m_workspace = nullptr;
    GhDownloadView *m_downloadView = nullptr;
};

#endif // QFASTGHPAGE_H
