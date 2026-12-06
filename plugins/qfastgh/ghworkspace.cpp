/**
 * @file ghworkspace.cpp
 * @brief 「仓库」页实现：多仓库 Tab。
 *
 * @author howdy213
 *
 * Copyright 2025-2026 qfastgh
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
#include "ghworkspace.h"

#include "ghconfig.h"
#include "ghmainview.h"
#include "ghservice.h"

#include <QTabWidget>
#include <QVBoxLayout>

#include <memory>

using namespace gh;

GhWorkspaceView::GhWorkspaceView(GhConfig *config, const QString &dataDir,
                                 GhService *downloadService, QWidget *parent)
    : QWidget(parent), m_config(config), m_dataDir(dataDir),
      m_downloadService(downloadService) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    m_tabs = new QTabWidget(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    root->addWidget(m_tabs);

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &GhWorkspaceView::closeTab);
}

bool GhWorkspaceView::openRepository(const QString &text, const QString &branch) {
    RepoRef repo;
    QString parsedBranch;
    if (!parseRepoSpec(text, repo, parsedBranch))
        return false;
    const QString tabBranch = branch.trimmed().isEmpty() ? parsedBranch
                                                         : branch.trimmed();

    // 仓库必须带分支：没有显式分支时先解析默认分支，再作为独立仓库打开。
    if (tabBranch.isEmpty()) {
        resolveDefaultBranch(repo);
        return true;
    }

    // 每个分支视为独立仓库：Tab 以 owner@repo@branch 为键。
    const QString key = repoBranchKey(repo, tabBranch);
    if (GhMainView *existing = m_pages.value(key, nullptr)) {
        m_tabs->setCurrentWidget(existing);
        return true;
    }

    auto *service = new GhService(m_config, m_dataDir, this, false);
    auto *page = new GhMainView(m_config, service, m_downloadService, repo,
                                tabBranch, m_tabs);
    m_pages.insert(key, page);
    m_services.insert(page, service);
    const int index =
        m_tabs->addTab(page, repo.fullName() + QLatin1Char('@') + tabBranch);
    m_tabs->setCurrentIndex(index);
    // 历史项同样带分支，不同分支各自独立记录。
    m_config->addProject(repo.fullName() + QLatin1Char('@') + tabBranch);
    emit serviceCreated(service);
    return true;
}

void GhWorkspaceView::resolveDefaultBranch(const RepoRef &repo) {
    const QString fullName = repo.fullName();
    if (m_resolving.contains(fullName))
        return;
    m_resolving.insert(fullName);

    auto *service = new GhService(m_config, m_dataDir, this, false);
    auto done = std::make_shared<bool>(false);
    const auto finish = [this, service, repo, fullName, done](const QString &branch) {
        if (*done)
            return;
        *done = true;
        m_resolving.remove(fullName);
        // 解析失败时退回 main，仍保证 Tab 一定带分支。
        openRepository(repo.fullName(),
                       branch.trimmed().isEmpty() ? QStringLiteral("main")
                                                  : branch.trimmed());
        service->deleteLater();
    };
    connect(service, &GhService::metaReady, this,
            [finish](const RepoMeta &meta) { finish(meta.defaultBranch); });
    connect(service, &GhService::moduleFailed, this,
            [finish](const QString &, const QString &) { finish(QString()); });

    service->loadRepository(repo);
    // 缓存未命中且用户关闭了「即时加载基本信息」时，loadRepository 不会发请求。
    if (service->currentBranch().isEmpty() && m_config &&
        !m_config->autoLoad(Module::Meta))
        service->fetchMeta();
}

void GhWorkspaceView::closeTab(int index) {
    auto *page = qobject_cast<GhMainView *>(m_tabs->widget(index));
    if (!page)
        return;
    m_pages.remove(repoBranchKey(page->repo(), page->branch()));
    GhService *service = m_services.take(page);
    m_tabs->removeTab(index);
    delete page;
    delete service;
}
