/**
 * @file qfastghpage.cpp
 * @brief qfastgh 页面宿主实现。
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
#include "qfastghpage.h"

#include "ghconfig.h"
#include "ghdownloadview.h"
#include "ghmirrorview.h"
#include "ghrepolistview.h"
#include "ghservice.h"
#include "ghsettingsview.h"
#include "ghworkspace.h"

#include "WECore/utils/navsidebar.h"

#include <QHBoxLayout>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

QFastGhPage::QFastGhPage(GhConfig *config, GhService *service, const QString &dataDir,
                         QWidget *parent)
    : QWidget(parent), m_config(config), m_service(service) {
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *sidebar = new NavSideBar(this);
    m_sidebar = sidebar;
    sidebar->setExpandable(true);
    //sidebar->setLogoText(QStringLiteral("GH"));

    m_stack = new QStackedWidget(this);
    m_repoList = new GhRepoListView(m_config, dataDir, m_stack);
    m_workspace = new GhWorkspaceView(m_config, dataDir, m_service, m_stack);
    m_downloadView = new GhDownloadView(m_stack);
    m_downloadView->attachService(m_service);

    m_stack->addWidget(m_repoList);
    m_stack->addWidget(m_workspace);
    m_stack->addWidget(new GhMirrorView(m_config, m_service, m_stack));
    m_stack->addWidget(m_downloadView);
    m_stack->addWidget(new GhSettingsView(m_config, m_stack));

    sidebar->addNavItem(QStringLiteral(":/qfastgh/icons/home.svg"),
                        QStringLiteral("项目列表"));
    sidebar->addNavItem(QStringLiteral(":/qfastgh/icons/repo.svg"),
                        QStringLiteral("仓库"));
    sidebar->addNavItem(QStringLiteral(":/qfastgh/icons/mirror.svg"),
                        QStringLiteral("镜像配置"));
    sidebar->addNavItem(QStringLiteral(":/qfastgh/icons/download.svg"),
                        QStringLiteral("下载列表"));
    sidebar->addFooterItem(QStringLiteral(":/qfastgh/icons/settings.svg"),
                           QStringLiteral("设置"));
    sidebar->connectStack(m_stack);

    connect(m_repoList, &GhRepoListView::openRequested, this,
            [this](const QString &fullName, const QString &branch) {
                // 延后到事件循环下一轮，避免在项目列表项的信号栈内刷新列表。
                QTimer::singleShot(0, this, [this, fullName, branch]() {
                    openRepository(fullName, branch);
                });
            });
    connect(m_workspace, &GhWorkspaceView::serviceCreated, m_downloadView,
            &GhDownloadView::attachService);

    root->addWidget(sidebar);
    root->addWidget(m_stack, 1);
}

void QFastGhPage::openRepository(const QString &fullName, const QString &branch) {
    if (m_workspace && m_workspace->openRepository(fullName, branch) && m_sidebar) {
        // 同时切换内容与侧边栏选中项（仓库为第 2 项）。
        m_sidebar->setCurrentIndex(1);
    }
}
