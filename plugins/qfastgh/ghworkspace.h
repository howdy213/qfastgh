/**
 * @file ghworkspace.h
 * @brief 「仓库」页：每个仓库一个 Tab，各自持有独立的 GhService。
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
#ifndef GHWORKSPACE_H
#define GHWORKSPACE_H

#include "ghmodel.h"

#include <QHash>
#include <QSet>
#include <QWidget>

class GhConfig;
class GhMainView;
class GhService;
class QTabWidget;

class GhWorkspaceView : public QWidget {
    Q_OBJECT
public:
    explicit GhWorkspaceView(GhConfig *config, const QString &dataDir,
                             GhService *downloadService,
                             QWidget *parent = nullptr);

    /// 打开仓库；文本可带分支后缀（owner/repo@branch 或 owner@repo@branch），
    /// 每个分支作为一个独立仓库 Tab。未指定分支时先解析仓库默认分支再打开，
    /// 保证每个 Tab 都明确对应一个分支。
    bool openRepository(const QString &text, const QString &branch = QString());

signals:
    void serviceCreated(GhService *service);

private:
    void closeTab(int index);
    /// 异步解析仓库默认分支，成功后以该分支重新调用 openRepository。
    void resolveDefaultBranch(const gh::RepoRef &repo);

    GhConfig *m_config = nullptr;
    QString m_dataDir;
    GhService *m_downloadService = nullptr;
    QTabWidget *m_tabs = nullptr;
    QHash<QString, GhMainView *> m_pages;
    QHash<GhMainView *, GhService *> m_services;
    QSet<QString> m_resolving;
};

#endif // GHWORKSPACE_H
