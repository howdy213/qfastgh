/**
 * @file ghmainview.h
 * @brief 单个仓库视图：基本信息/README、文件树/文件、Tag/Release。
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
#ifndef GHMAINVIEW_H
#define GHMAINVIEW_H

#include "ghmodel.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QWidget>

#include <functional>

class GhConfig;
class GhService;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTreeWidget;

class GhMainView : public QWidget {
    Q_OBJECT
public:
    explicit GhMainView(GhConfig *config, GhService *service,
                        GhService *downloadService, const gh::RepoRef &repo,
                        const QString &branch, QWidget *parent = nullptr);

    const gh::RepoRef &repo() const { return m_repo; }
    /// 本页对应的分支（空串表示仓库默认分支）。
    QString branch() const { return m_branch; }

private:
    void buildUi();
    QWidget *buildInfoTab();
    QWidget *buildFilesTab();
    QWidget *buildTagsTab();
    QWidget *makeLoadPage(gh::Module module, QWidget *content);
    static QWidget *centeredLoadButton(QWidget *parent, QPushButton **outButton);
    static QWidget *sectionHeader(const QString &title, QPushButton **retry,
                                  QLabel **source, QWidget *parent);

    void resetForRepo();
    void requestModule(gh::Module module);
    void retryModule(gh::Module module);
    static QString sourceText(bool fromCache, const QDateTime &at);
    void updateStatusSummary();

    void updateMeta(const gh::RepoMeta &meta);
    void populateMetaFields(const QJsonObject &raw);
    void populateTree(const QList<gh::TreeEntry> &entries);
    void showFile(const QString &path, const QByteArray &data, bool fromCache);
    void populateTags(const QStringList &tags, bool fromCache);
    void populateReleases(const QList<gh::ReleaseInfo> &releases, bool fromCache);
    void downloadSelectedAsset();
    void downloadArchiveForSelection();
    void rebuildTagTable();
    void saveToFile(const QString &suggested, const std::function<void(const QString &)> &ok);

    GhConfig *m_config = nullptr;
    GhService *m_service = nullptr;
    /// 下载统一由一个服务执行（历史只在它那里持久化）。
    GhService *m_downloadService = nullptr;
    gh::RepoRef m_repo;
    QString m_branch;

    QLabel *m_status = nullptr;
    /// 顶部显示「仓库@分支」，明确当前 Tab 对应的分支。
    QLabel *m_repoHeader = nullptr;

    QStackedWidget *m_metaStack = nullptr;
    QLabel *m_metaTitle = nullptr;
    QLabel *m_metaDesc = nullptr;
    QLabel *m_metaInfo = nullptr;
    QTreeWidget *m_metaFields = nullptr;
    QStackedWidget *m_readmeStack = nullptr;
    QPlainTextEdit *m_readme = nullptr;
    QLabel *m_metaSource = nullptr;
    QLabel *m_readmeSource = nullptr;
    QLabel *m_treeSource = nullptr;
    QLabel *m_tagSource = nullptr;
    QLabel *m_fileSource = nullptr;

    QStackedWidget *m_treeStack = nullptr;
    QTreeWidget *m_tree = nullptr;
    QLabel *m_filePath = nullptr;
    QPlainTextEdit *m_fileContent = nullptr;
    QByteArray m_currentFile;
    QString m_currentPath;

    QStackedWidget *m_tagStack = nullptr;
    QTableWidget *m_tagTable = nullptr;
    QTableWidget *m_assetTable = nullptr;
    QList<gh::ReleaseInfo> m_releases;
    QStringList m_tags;
    QHash<int, QStackedWidget *> m_stacks;
    QHash<int, QString> m_sources;

    bool m_metaRequested = false;
    bool m_readmeRequested = false;
    bool m_treeRequested = false;
    bool m_tagRequested = false;
    bool m_loading = false;
};

#endif // GHMAINVIEW_H
