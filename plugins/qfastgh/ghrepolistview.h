/**
 * @file ghrepolistview.h
 * @brief 项目列表页：输入 GitHub 地址或从历史记录中打开仓库。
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
#ifndef GHREPOLISTVIEW_H
#define GHREPOLISTVIEW_H

#include <QWidget>

class GhConfig;
class GhService;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class GhRepoListView : public QWidget {
    Q_OBJECT
public:
    explicit GhRepoListView(GhConfig *config, const QString &dataDir,
                            QWidget *parent = nullptr);

signals:
    /// 打开仓库；branch 非空时表示打开该分支（独立仓库）。
    void openRequested(const QString &fullName, const QString &branch);

private:
    void refreshHistory();
    void openCurrent();
    /// 枚举当前输入仓库的分支（缓存优先，force=true 手动刷新）。
    void loadBranches(bool force);
    void openSelectedBranch();

    GhConfig *m_config = nullptr;
    GhService *m_branchService = nullptr;
    QLineEdit *m_input = nullptr;
    QListWidget *m_history = nullptr;
    QListWidget *m_branches = nullptr;
    QLabel *m_branchStatus = nullptr;
    QPushButton *m_branchRefresh = nullptr;
    QLabel *m_status = nullptr;
    QString m_branchRepoKey;
    QString m_branchFullName;
};

#endif // GHREPOLISTVIEW_H
