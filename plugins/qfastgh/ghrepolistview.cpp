/**
 * @file ghrepolistview.cpp
 * @brief 项目列表页实现。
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
#include "ghrepolistview.h"

#include "ghconfig.h"
#include "ghservice.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using namespace gh;

GhRepoListView::GhRepoListView(GhConfig *config, const QString &dataDir,
                               QWidget *parent)
    : QWidget(parent), m_config(config) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(24, 20, 24, 20);
    root->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("项目列表"), this);
    title->setStyleSheet(QStringLiteral("font-size:20px;font-weight:600;"));
    root->addWidget(title);

    auto *desc = new QLabel(
        QStringLiteral("输入 owner/repo 或 GitHub 链接；带 @分支 时直接打开该分支"
                       "（每个分支都是一份独立仓库）。"),
        this);
    desc->setWordWrap(true);
    //desc->setStyleSheet(QStringLiteral("color:palette(mid);"));
    root->addWidget(desc);

    auto *inputRow = new QHBoxLayout();
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(
        QStringLiteral("例如 octocat/Hello-World 或 octocat/Hello-World@dev"));
    auto *openBtn = new QPushButton(QStringLiteral("打开仓库"), this);
    auto *branchBtn = new QPushButton(QStringLiteral("枚举分支"), this);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(branchBtn);
    inputRow->addWidget(openBtn);
    root->addLayout(inputRow);

    // ---- 分支枚举：结果按 owner@repo 缓存，手动刷新可强制走网络 ----
    auto *branchHead = new QHBoxLayout();
    auto *branchLabel = new QLabel(QStringLiteral("分支（双击打开）"), this);
    m_branchRefresh = new QPushButton(QStringLiteral("刷新分支"), this);
    branchHead->addWidget(branchLabel, 1);
    branchHead->addWidget(m_branchRefresh);
    root->addLayout(branchHead);

    m_branches = new QListWidget(this);
    m_branches->setMaximumHeight(170);
    root->addWidget(m_branches);

    m_branchStatus = new QLabel(this);
    m_branchStatus->setWordWrap(true);
    //m_branchStatus->setStyleSheet(QStringLiteral("color:palette(mid);"));
    root->addWidget(m_branchStatus);

    root->addWidget(new QLabel(QStringLiteral("最近打开"), this));
    m_history = new QListWidget(this);
    root->addWidget(m_history, 1);

    auto *ops = new QHBoxLayout();
    auto *removeBtn = new QPushButton(QStringLiteral("从历史中移除"), this);
    ops->addWidget(removeBtn);
    ops->addStretch();
    root->addLayout(ops);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    //m_status->setStyleSheet(QStringLiteral("color:palette(mid);"));
    root->addWidget(m_status);

    // 分支枚举使用独立服务：只发 API 请求，不加载仓库内容、不记录下载历史。
    m_branchService = new GhService(m_config, dataDir, this, false);
    connect(m_branchService, &GhService::branchesReady, this,
            [this](const QString &repoKey, const QStringList &branches,
                   bool fromCache) {
                if (repoKey != m_branchRepoKey)
                    return;
                m_branches->clear();
                for (const QString &name : branches) {
                    auto *item = new QListWidgetItem(name, m_branches);
                    item->setData(Qt::UserRole, name);
                }
                m_branchStatus->setText(
                    branches.isEmpty()
                        ? QStringLiteral("未枚举到分支。")
                        : QStringLiteral("%1 共 %2 个分支 · %3")
                              .arg(m_branchFullName)
                              .arg(branches.size())
                              .arg(fromCache ? QStringLiteral("缓存")
                                             : QStringLiteral("网络")));
            });
    connect(m_branchService, &GhService::moduleFailed, this,
            [this](const QString &module, const QString &error) {
                if (module == QStringLiteral("分支"))
                    m_branchStatus->setText(
                        QStringLiteral("分支枚举失败：%1").arg(error));
            });

    connect(openBtn, &QPushButton::clicked, this, &GhRepoListView::openCurrent);
    connect(m_input, &QLineEdit::returnPressed, this, &GhRepoListView::openCurrent);
    connect(branchBtn, &QPushButton::clicked, this,
            [this]() { loadBranches(false); });
    connect(m_branchRefresh, &QPushButton::clicked, this,
            [this]() { loadBranches(true); });
    connect(m_branches, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *) { openSelectedBranch(); });
    // 只在双击时打开一次，并在发出前取走字符串：打开动作会刷新历史列表，
    // 原 item 指针随后即失效，不能在后续信号里继续使用。
    connect(m_history, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *item) {
                if (!item)
                    return;
                const QString text = item->data(Qt::UserRole).toString();
                RepoRef repo;
                QString branch;
                if (!parseRepoSpec(text, repo, branch))
                    return;
                emit openRequested(repo.fullName(), branch);
            });
    connect(removeBtn, &QPushButton::clicked, this, [this]() {
        QListWidgetItem *item = m_history->currentItem();
        if (!item)
            return;
        m_config->removeProject(item->data(Qt::UserRole).toString());
    });
    connect(m_config, &GhConfig::projectsChanged, this, &GhRepoListView::refreshHistory);

    refreshHistory();
}

void GhRepoListView::refreshHistory() {
    m_history->clear();
    for (const QString &name : m_config->projectHistory()) {
        auto *item = new QListWidgetItem(name, m_history);
        item->setData(Qt::UserRole, name);
    }
}

void GhRepoListView::openCurrent() {
    RepoRef repo;
    QString branch;
    if (!parseRepoSpec(m_input->text(), repo, branch)) {
        m_status->setText(QStringLiteral("请输入 owner/repo 或有效的 GitHub 链接。"));
        return;
    }
    m_branchFullName = repo.fullName();
    m_branchRepoKey = repoBranchKey(repo, QString());
    m_status->setText(branch.isEmpty()
                          ? QStringLiteral("正在打开 %1 …").arg(repo.fullName())
                          : QStringLiteral("正在打开 %1@%2 …")
                                .arg(repo.fullName(), branch));
    emit openRequested(repo.fullName(), branch);
    // 同时枚举分支，便于继续打开同一仓库的其他分支。
    loadBranches(false);
}

void GhRepoListView::loadBranches(bool force) {
    RepoRef repo;
    QString ignored;
    if (!parseRepoSpec(m_input->text(), repo, ignored)) {
        m_branchStatus->setText(QStringLiteral("请先输入有效的 owner/repo。"));
        return;
    }
    m_branchFullName = repo.fullName();
    m_branchRepoKey = repoBranchKey(repo, QString());
    m_branchStatus->setText(QStringLiteral("正在枚举 %1 的分支…")
                                .arg(m_branchFullName));
    m_branchService->loadBranches(repo, force);
}

void GhRepoListView::openSelectedBranch() {
    QListWidgetItem *item = m_branches->currentItem();
    if (!item || m_branchFullName.isEmpty())
        return;
    const QString branch = item->data(Qt::UserRole).toString();
    if (branch.isEmpty())
        return;
    emit openRequested(m_branchFullName, branch);
}
