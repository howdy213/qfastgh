/**
 * @file ghmainview.cpp
 * @brief qfastgh 主界面实现。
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
#include "ghmainview.h"

#include "ghconfig.h"
#include "ghservice.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

using namespace gh;

namespace {
QString humanSize(qint64 bytes) {
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}
} // namespace

GhMainView::GhMainView(GhConfig *config, GhService *service,
                       GhService *downloadService, const RepoRef &repo,
                       const QString &branch, QWidget *parent)
    : QWidget(parent), m_config(config), m_service(service),
      m_downloadService(downloadService), m_repo(repo), m_branch(branch) {
    buildUi();

    connect(m_service, &GhService::metaReady, this, [this](const RepoMeta &meta) {
        // 有缓存时即使未勾选即时加载也直接展示。
        m_metaRequested = true;
        updateMeta(meta);
        m_metaStack->setCurrentIndex(1);
    });
    connect(m_service, &GhService::readmeReady, this, [this](const QString &text, bool cache) {
        Q_UNUSED(cache);
        m_readmeRequested = true;
        m_readme->setPlainText(text);
        m_readmeStack->setCurrentIndex(1);
        updateStatusSummary();
    });
    connect(m_service, &GhService::treeReady, this,
            [this](const QList<TreeEntry> &entries, bool cache) {
                Q_UNUSED(cache);
                m_treeRequested = true;
                populateTree(entries);
                m_treeStack->setCurrentIndex(1);
                updateStatusSummary();
            });
    connect(m_service, &GhService::tagsReady, this, [this](const QStringList &tags, bool cache) {
        m_tags = tags;
        m_tagRequested = true;
        populateTags(tags, cache);
        m_tagStack->setCurrentIndex(1);
        updateStatusSummary();
    });
    connect(m_service, &GhService::releasesReady, this,
            [this](const QList<ReleaseInfo> &releases, bool cache) {
                m_releases = releases;
                m_tagRequested = true;
                populateReleases(releases, cache);
                m_tagStack->setCurrentIndex(1);
                updateStatusSummary();
            });
    connect(m_service, &GhService::fileReady, this,
            [this](const QString &path, const QByteArray &data, bool cache) {
                Q_UNUSED(cache);
                showFile(path, data, cache);
            });
    connect(m_service, &GhService::moduleFailed, this,
            [this](const QString &module, const QString &error) {
                m_status->setText(tr("%1 加载失败：%2").arg(module, error));
            });
    connect(m_service, &GhService::moduleLoaded, this,
            [this](Module module, bool fromCache, const QDateTime &at,
                   const QString &extra) {
                const QString text = sourceText(fromCache, at);
                switch (module) {
                case Module::Meta: m_metaSource->setText(text); break;
                case Module::Readme: m_readmeSource->setText(text); break;
                case Module::Tree: m_treeSource->setText(text); break;
                case Module::Tags:
                case Module::Releases: m_tagSource->setText(text); break;
                case Module::File:
                    if (extra == m_currentPath)
                        m_fileSource->setText(text);
                    break;
                default: break;
                }
                updateStatusSummary();
            });
    connect(m_service, &GhService::sourceUsed, this,
            [this](Module module, const QString &source) {
                m_sources.insert(static_cast<int>(module), source);
            });
    connect(m_service, &GhService::logMessage, this,
            [this](const QString &message) { m_status->setText(message); });
    connect(m_config, &GhConfig::settingsChanged, this, [this]() {
        m_status->setText(tr("设置已更新；新设置将在下次加载仓库时生效。"));
    });

    resetForRepo();
    m_service->loadRepository(m_repo, m_branch);
}

void GhMainView::updateStatusSummary() {
    const auto state = [](bool loaded, bool requested) {
        if (loaded)
            return tr("已加载");
        return requested ? tr("加载中/等待") : tr("未加载");
    };
    const auto withSource = [this](Module module, const QString &base) {
        const QString src = m_sources.value(static_cast<int>(module));
        return src.isEmpty() ? base : QStringLiteral("%1（%2）").arg(base, src);
    };
    QStringList parts;
    parts << tr("基本信息：%1").arg(
        withSource(Module::Meta, m_metaRequested ? tr("已加载") : tr("未加载")));
    parts << tr("README：%1").arg(
        withSource(Module::Readme,
                   state(m_readmeRequested && !m_readme->toPlainText().isEmpty(),
                         m_readmeRequested)));
    parts << tr("文件树：%1").arg(
        withSource(Module::Tree,
                   state(m_treeRequested && m_tree->topLevelItemCount() > 0,
                         m_treeRequested)));
    QString tagBase = m_tagRequested && m_tagTable->rowCount() > 0 ? tr("已加载") : tr("未加载");
    QString tagSource = m_sources.value(static_cast<int>(Module::Tags));
    if (tagSource.isEmpty())
        tagSource = m_sources.value(static_cast<int>(Module::Releases));
    parts << tr("Tag/Release：%1").arg(tagSource.isEmpty()
                                           ? tagBase
                                           : QStringLiteral("%1（%2）").arg(tagBase, tagSource));
    if (!m_currentPath.isEmpty())
        parts << tr("文件：%1").arg(withSource(Module::File, m_currentPath));
    m_status->setText(parts.join(QStringLiteral("  |  ")));
}

void GhMainView::buildUi() {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 8);
    root->setSpacing(6);

    m_repoHeader = new QLabel(this);
    m_repoHeader->setStyleSheet(
        QStringLiteral("font-size:16px;font-weight:600;"));
    m_repoHeader->setText(
        QStringLiteral("%1 @ %2")
            .arg(m_repo.fullName(),
                 m_branch.isEmpty() ? tr("默认分支") : m_branch));
    root->addWidget(m_repoHeader);

    auto *tabs = new QTabWidget(this);
    tabs->addTab(buildInfoTab(), QStringLiteral("基本信息与 README"));
    tabs->addTab(buildFilesTab(), QStringLiteral("文件树与文件内容"));
    tabs->addTab(buildTagsTab(), QStringLiteral("Tag / Release"));
    root->addWidget(tabs, 1);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    //m_status->setStyleSheet(QStringLiteral("color:palette(mid);"));
    root->addWidget(m_status);
}

QString GhMainView::sourceText(bool fromCache, const QDateTime &at) {
    return QStringLiteral("%1 · %2")
        .arg(fromCache ? tr("本地缓存") : tr("网络"),
             at.isValid() ? at.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                          : QStringLiteral("-"));
}

QWidget *GhMainView::sectionHeader(const QString &title, QPushButton **retry,
                                   QLabel **source, QWidget *parent) {
    auto *header = new QWidget(parent);
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(0, 0, 0, 0);
    auto *label = new QLabel(title, header);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    row->addWidget(label);
    row->addStretch();
    if (source) {
        *source = new QLabel(QStringLiteral("未加载"), header);
        //(*source)->setStyleSheet(QStringLiteral("color:palette(mid);"));
        row->addWidget(*source);
    }
    if (retry) {
        *retry = new QPushButton(QStringLiteral("重试"), header);
        row->addWidget(*retry);
    }
    return header;
}

QWidget *GhMainView::centeredLoadButton(QWidget *parent, QPushButton **outButton) {
    auto *wrap = new QWidget(parent);
    auto *v = new QVBoxLayout(wrap);
    v->addStretch();
    auto *row = new QHBoxLayout();
    row->addStretch();
    auto *btn = new QPushButton(QStringLiteral("加载"), wrap);
    btn->setMinimumWidth(120);
    row->addWidget(btn);
    row->addStretch();
    v->addLayout(row);
    v->addStretch();
    if (outButton)
        *outButton = btn;
    return wrap;
}

QWidget *GhMainView::makeLoadPage(Module module, QWidget *content) {
    auto *stack = new QStackedWidget(this);
    QPushButton *btn = nullptr;
    stack->addWidget(centeredLoadButton(stack, &btn));
    stack->addWidget(content);
    stack->setCurrentIndex(0);
    m_stacks.insert(static_cast<int>(module), stack);
    connect(btn, &QPushButton::clicked, this, [this, module]() { requestModule(module); });
    return stack;
}

QWidget *GhMainView::buildInfoTab() {
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    auto *metaWidget = new QWidget(page);
    auto *mv = new QVBoxLayout(metaWidget);
    m_metaTitle = new QLabel(metaWidget);
    m_metaTitle->setStyleSheet(QStringLiteral("font-size:18px;font-weight:700;"));
    m_metaDesc = new QLabel(metaWidget);
    m_metaDesc->setWordWrap(true);
    m_metaInfo = new QLabel(metaWidget);
    m_metaInfo->setWordWrap(true);
    mv->addWidget(m_metaTitle);
    mv->addWidget(m_metaDesc);
    mv->addWidget(m_metaInfo);
    m_metaFields = new QTreeWidget(metaWidget);
    m_metaFields->setHeaderLabels({QStringLiteral("字段"), QStringLiteral("值")});
    m_metaFields->setRootIsDecorated(true);
    m_metaFields->setUniformRowHeights(true);
    m_metaFields->setMaximumHeight(260);
    m_metaFields->hide();
    mv->addWidget(m_metaFields);
    mv->addStretch();
    m_metaStack = qobject_cast<QStackedWidget *>(makeLoadPage(Module::Meta, metaWidget));
    QPushButton *metaRetry = nullptr;
    v->addWidget(sectionHeader(QStringLiteral("基本信息"), &metaRetry, &m_metaSource, page));
    v->addWidget(m_metaStack);
    connect(metaRetry, &QPushButton::clicked, this,
            [this]() { retryModule(Module::Meta); });

    m_readme = new QPlainTextEdit(page);
    m_readme->setReadOnly(true);
    m_readme->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::Monospace);
    m_readme->setFont(mono);
    m_readmeStack = qobject_cast<QStackedWidget *>(makeLoadPage(Module::Readme, m_readme));
    QPushButton *readmeRetry = nullptr;
    v->addWidget(sectionHeader(QStringLiteral("README"), &readmeRetry, &m_readmeSource,
                               page));
    v->addWidget(m_readmeStack, 1);
    connect(readmeRetry, &QPushButton::clicked, this,
            [this]() { retryModule(Module::Readme); });
    return page;
}

QWidget *GhMainView::buildFilesTab() {
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);

    QPushButton *treeRetry = nullptr;
    v->addWidget(sectionHeader(QStringLiteral("文件树"), &treeRetry, &m_treeSource, page));
    connect(treeRetry, &QPushButton::clicked, this,
            [this]() { retryModule(Module::Tree); });

    auto *splitter = new QSplitter(Qt::Horizontal, page);
    m_tree = new QTreeWidget(splitter);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setIndentation(12);
    m_treeStack = qobject_cast<QStackedWidget *>(makeLoadPage(Module::Tree, m_tree));
    splitter->addWidget(m_treeStack);

    auto *right = new QWidget(splitter);
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QHBoxLayout();
    m_filePath = new QLabel(QStringLiteral("未选择文件"), right);
    m_filePath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bar->addWidget(m_filePath, 1);
    m_fileSource = new QLabel(QStringLiteral("未加载"), right);
    //m_fileSource->setStyleSheet(QStringLiteral("color:palette(mid);"));
    bar->addWidget(m_fileSource);
    auto *fileRetryBtn = new QPushButton(QStringLiteral("重试"), right);
    bar->addWidget(fileRetryBtn);
    auto *downloadBtn = new QPushButton(QStringLiteral("下载此文件"), right);
    bar->addWidget(downloadBtn);
    rv->addLayout(bar);
    m_fileContent = new QPlainTextEdit(right);
    m_fileContent->setReadOnly(true);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::Monospace);
    m_fileContent->setFont(mono);
    rv->addWidget(m_fileContent, 1);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    v->addWidget(splitter, 1);

    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
        if (item->data(0, Qt::UserRole + 1).toBool())
            return; // 目录
        const QString path = item->data(0, Qt::UserRole).toString();
        if (!path.isEmpty()) {
            m_filePath->setText(path);
            m_fileSource->setText(QStringLiteral("正在获取…"));
            m_fileContent->setPlainText(QStringLiteral("加载中…"));
            m_service->fetchFile(path);
        }
    });
    connect(downloadBtn, &QPushButton::clicked, this, [this]() {
        if (m_currentPath.isEmpty() || !m_repo.isValid())
            return;
        GhService *downloader = m_downloadService ? m_downloadService : m_service;
        const QString suggested = QFileInfo(m_currentPath).fileName();
        saveToFile(suggested, [this, downloader](const QString &path) {
            downloader->downloadFile(m_repo, m_branch, m_currentPath, path);
            m_status->setText(tr("已加入下载：%1").arg(path));
        });
    });
    connect(fileRetryBtn, &QPushButton::clicked, this, [this]() {
        if (m_currentPath.isEmpty())
            return;
        m_fileSource->setText(QStringLiteral("正在通过网络重新获取…"));
        m_service->fetchFile(m_currentPath, true);
    });
    return page;
}

QWidget *GhMainView::buildTagsTab() {
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);

    auto *content = new QWidget(page);
    auto *cv = new QVBoxLayout(content);
    cv->setContentsMargins(0, 0, 0, 0);

    auto *actions = new QHBoxLayout();
    auto *archiveBtn = new QPushButton(QStringLiteral("下载当前分支源码 zip"), content);
    actions->addWidget(archiveBtn);
    actions->addStretch();
    m_tagSource = new QLabel(QStringLiteral("未加载"), content);
    //m_tagSource->setStyleSheet(QStringLiteral("color:palette(mid);"));
    actions->addWidget(m_tagSource);
    auto *tagRetryBtn = new QPushButton(QStringLiteral("重试"), content);
    actions->addWidget(tagRetryBtn);
    connect(tagRetryBtn, &QPushButton::clicked, this,
            [this]() { retryModule(Module::Tags); });
    cv->addLayout(actions);

    auto *splitter = new QSplitter(Qt::Horizontal, content);
    m_tagTable = new QTableWidget(splitter);
    m_tagTable->setColumnCount(4);
    m_tagTable->setHorizontalHeaderLabels(
        {QStringLiteral("Tag"), QStringLiteral("类型"), QStringLiteral("时间"),
         QStringLiteral("资产数")});
    m_tagTable->horizontalHeader()->setStretchLastSection(true);
    m_tagTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tagTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tagTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    splitter->addWidget(m_tagTable);

    auto *right = new QWidget(splitter);
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->addWidget(new QLabel(QStringLiteral("Release 资产"), right));
    m_assetTable = new QTableWidget(right);
    m_assetTable->setColumnCount(2);
    m_assetTable->setHorizontalHeaderLabels({QStringLiteral("资产"), QStringLiteral("大小")});
    m_assetTable->horizontalHeader()->setStretchLastSection(true);
    m_assetTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_assetTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_assetTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    rv->addWidget(m_assetTable, 1);

    auto *rightActions = new QHBoxLayout();
    auto *assetBtn = new QPushButton(QStringLiteral("下载所选资产"), right);
    auto *tagZipBtn = new QPushButton(QStringLiteral("下载所选 Tag 源码 zip"), right);
    rightActions->addWidget(assetBtn);
    rightActions->addWidget(tagZipBtn);
    rv->addLayout(rightActions);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    cv->addWidget(splitter, 1);

    connect(m_tagTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        m_assetTable->setRowCount(0);
        const auto rows = m_tagTable->selectionModel()->selectedRows();
        if (rows.isEmpty())
            return;
        const int releaseIndex = m_tagTable->item(rows.first().row(), 0)
                                     ->data(Qt::UserRole + 1)
                                     .toInt();
        if (releaseIndex < 0 || releaseIndex >= m_releases.size())
            return;
        const QList<AssetInfo> assets = m_releases.at(releaseIndex).assets;
        m_assetTable->setRowCount(assets.size());
        for (int i = 0; i < assets.size(); ++i) {
            auto *nameItem = new QTableWidgetItem(assets.at(i).name);
            nameItem->setData(Qt::UserRole, assets.at(i).downloadUrl);
            nameItem->setData(Qt::UserRole + 1, assets.at(i).name);
            m_assetTable->setItem(i, 0, nameItem);
            m_assetTable->setItem(i, 1, new QTableWidgetItem(humanSize(assets.at(i).size)));
        }
    });
    connect(assetBtn, &QPushButton::clicked, this, &GhMainView::downloadSelectedAsset);
    connect(tagZipBtn, &QPushButton::clicked, this, &GhMainView::downloadArchiveForSelection);
    connect(archiveBtn, &QPushButton::clicked, this, [this]() {
        const QString ref = m_branch.isEmpty() ? QStringLiteral("main") : m_branch;
        GhService *downloader = m_downloadService ? m_downloadService : m_service;
        saveToFile(QStringLiteral("%1-%2.zip").arg(m_repo.repo, ref),
                   [this, downloader, ref](const QString &path) {
                       downloader->downloadArchive(m_repo, m_branch, ref, path);
                       m_status->setText(tr("已加入下载：%1").arg(path));
                   });
    });

    m_tagStack = qobject_cast<QStackedWidget *>(makeLoadPage(Module::Tags, content));
    v->addWidget(m_tagStack, 1);
    return page;
}

void GhMainView::resetForRepo() {
    m_metaRequested = m_config->autoLoad(Module::Meta);
    m_readmeRequested = m_config->autoLoad(Module::Readme);
    m_treeRequested = m_config->autoLoad(Module::Tree);
    m_tagRequested = m_config->autoLoad(Module::Tags) || m_config->autoLoad(Module::Releases);

    m_tags.clear();
    m_releases.clear();
    m_sources.clear();
    {
        QSignalBlocker tagBlocker(m_tagTable);
        QSignalBlocker assetBlocker(m_assetTable);
        m_tagTable->setRowCount(0);
        m_assetTable->setRowCount(0);
    }
    m_tree->clear();
    m_readme->clear();
    m_metaTitle->clear();
    m_metaDesc->clear();
    m_metaInfo->clear();
    m_metaFields->clear();
    m_metaFields->hide();
    m_fileContent->clear();
    m_filePath->setText(QStringLiteral("未选择文件"));
    m_currentPath.clear();
    m_currentFile.clear();
    m_metaSource->setText(QStringLiteral("未加载"));
    m_readmeSource->setText(QStringLiteral("未加载"));
    m_treeSource->setText(QStringLiteral("未加载"));
    m_tagSource->setText(QStringLiteral("未加载"));
    m_fileSource->setText(QStringLiteral("未加载"));

    const auto setPage = [this](Module module, bool requested) {
        if (QStackedWidget *s = m_stacks.value(static_cast<int>(module), nullptr))
            s->setCurrentIndex(requested ? 1 : 0);
    };
    setPage(Module::Meta, m_metaRequested);
    setPage(Module::Readme, m_readmeRequested);
    setPage(Module::Tree, m_treeRequested);
    setPage(Module::Tags, m_tagRequested);
    updateStatusSummary();
}

void GhMainView::requestModule(Module module) {
    switch (module) {
    case Module::Meta: m_metaRequested = true; break;
    case Module::Readme: m_readmeRequested = true; break;
    case Module::Tree: m_treeRequested = true; break;
    case Module::Tags:
    case Module::Releases:
        m_tagRequested = true;
        if (QStackedWidget *s = m_stacks.value(static_cast<int>(Module::Tags), nullptr))
            s->setCurrentIndex(1);
        m_service->fetchTags();
        m_service->fetchReleases();
        return;
    case Module::File:
    case Module::Branches: return;
    }
    if (QStackedWidget *s = m_stacks.value(static_cast<int>(module), nullptr))
        s->setCurrentIndex(1);
    switch (module) {
    case Module::Meta: m_service->fetchMeta(); break;
    case Module::Readme: m_service->fetchReadme(); break;
    case Module::Tree: m_service->fetchTree(); break;
    default: break;
    }
}

void GhMainView::retryModule(Module module) {
    if (module == Module::File)
        return;
    const auto showContent = [this](Module m) {
        if (QStackedWidget *s = m_stacks.value(static_cast<int>(m), nullptr))
            s->setCurrentIndex(1);
    };
    m_status->setText(tr("正在忽略缓存重新获取…"));
    switch (module) {
    case Module::Meta:
        m_metaRequested = true;
        showContent(module);
        m_service->fetchMeta(true);
        break;
    case Module::Readme:
        m_readmeRequested = true;
        showContent(module);
        m_service->fetchReadme(true);
        break;
    case Module::Tree:
        m_treeRequested = true;
        showContent(module);
        m_service->fetchTree(true);
        break;
    case Module::Tags:
    case Module::Releases:
        m_tagRequested = true;
        showContent(Module::Tags);
        m_service->fetchTags(true);
        m_service->fetchReleases(true);
        break;
    case Module::File:
    case Module::Branches:
        break;
    }
}

void GhMainView::updateMeta(const RepoMeta &meta) {
    m_metaTitle->setText(meta.fullName);
    m_metaDesc->setText(meta.description.isEmpty() ? tr("（无描述）") : meta.description);
    m_metaInfo->setText(tr("★ %1    Fork %2    语言：%3    默认分支：%4    更新于 %5")
                            .arg(meta.stars)
                            .arg(meta.forks)
                            .arg(meta.language.isEmpty() ? QStringLiteral("-") : meta.language,
                                 meta.defaultBranch, meta.updatedAt.left(10)));
    m_metaStack->setCurrentIndex(1);
    populateMetaFields(meta.raw);
    updateStatusSummary();
}

void GhMainView::populateMetaFields(const QJsonObject &raw) {
    m_metaFields->clear();
    m_metaFields->hide();
    if (raw.isEmpty())
        return;

    std::function<void(QTreeWidgetItem *, const QString &, const QJsonValue &)> addValue;
    addValue = [&](QTreeWidgetItem *parent, const QString &key, const QJsonValue &value) {
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_metaFields);
        item->setText(0, key);
        if (value.isObject()) {
            item->setText(1, QStringLiteral("{…}"));
            const QJsonObject obj = value.toObject();
            for (auto it = obj.begin(); it != obj.end(); ++it)
                addValue(item, it.key(), it.value());
            item->setExpanded(true);
        } else if (value.isArray()) {
            const QJsonArray arr = value.toArray();
            item->setText(1, QStringLiteral("[%1 项]").arg(arr.size()));
            for (int i = 0; i < arr.size(); ++i)
                addValue(item, QString::number(i), arr.at(i));
        } else if (value.isBool()) {
            item->setText(1, value.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
        } else if (value.isNull() || value.isUndefined()) {
            item->setText(1, QStringLiteral("null"));
        } else if (value.isDouble()) {
            const double number = value.toDouble();
            if (qFuzzyCompare(number + 1.0, std::floor(number) + 1.0))
                item->setText(1, QString::number(static_cast<qint64>(number)));
            else
                item->setText(1, QString::number(number));
        } else {
            item->setText(1, value.toString());
        }
    };

    for (auto it = raw.begin(); it != raw.end(); ++it)
        addValue(nullptr, it.key(), it.value());
    m_metaFields->resizeColumnToContents(0);
    m_metaFields->show();
}

void GhMainView::populateTree(const QList<TreeEntry> &entries) {
    m_tree->clear();
    QHash<QString, QTreeWidgetItem *> dirs;
    std::function<QTreeWidgetItem *(const QString &)> ensureDir;
    ensureDir = [&](const QString &path) -> QTreeWidgetItem * {
        if (path.isEmpty())
            return nullptr;
        if (dirs.contains(path))
            return dirs.value(path);
        const int slash = path.lastIndexOf(QLatin1Char('/'));
        const QString parentPath = slash > 0 ? path.left(slash) : QString();
        QTreeWidgetItem *parent = ensureDir(parentPath);
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        item->setText(0, slash > 0 ? path.mid(slash + 1) : path);
        item->setData(0, Qt::UserRole, path);
        item->setData(0, Qt::UserRole + 1, true);
        dirs.insert(path, item);
        return item;
    };

    for (const TreeEntry &e : entries) {
        if (e.directory) {
            ensureDir(e.path);
            continue;
        }
        const int slash = e.path.lastIndexOf(QLatin1Char('/'));
        const QString parentPath = slash > 0 ? e.path.left(slash) : QString();
        QTreeWidgetItem *parent = ensureDir(parentPath);
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        item->setText(0, slash > 0 ? e.path.mid(slash + 1) : e.path);
        item->setData(0, Qt::UserRole, e.path);
        item->setData(0, Qt::UserRole + 1, false);
    }
    // 默认全部折叠，避免大仓库展开时卡顿。
}

void GhMainView::showFile(const QString &path, const QByteArray &data, bool fromCache) {
    m_currentPath = path;
    m_currentFile = data;
    m_filePath->setText(path);
    const bool binary = data.left(1024).contains('\0');
    if (binary) {
        m_fileContent->setPlainText(
            tr("（二进制文件，%1 字节，可点击右上角「下载此文件」保存。）").arg(data.size()));
    } else {
        m_fileContent->setPlainText(QString::fromUtf8(data));
    }
    m_status->setText(fromCache ? tr("文件已从缓存载入：%1").arg(path)
                                : tr("文件已载入：%1").arg(path));
}

void GhMainView::populateTags(const QStringList &tags, bool fromCache) {
    Q_UNUSED(fromCache);
    m_tags = tags;
    rebuildTagTable();
}

void GhMainView::populateReleases(const QList<ReleaseInfo> &releases, bool fromCache) {
    Q_UNUSED(fromCache);
    m_releases = releases;
    rebuildTagTable();
    updateStatusSummary();
}

void GhMainView::rebuildTagTable() {
    {
        // 重建期间屏蔽两个表：清空行会触发选中变化，进而在模型重置过程中
        // 修改资产表，Qt 会报 invalid index range。
        QSignalBlocker tagBlocker(m_tagTable);
        QSignalBlocker assetBlocker(m_assetTable);
        m_tagTable->setRowCount(0);
        const int total = m_releases.size() + m_tags.size();
        m_tagTable->setRowCount(total);
        int row = 0;
        for (int i = 0; i < m_releases.size(); ++i) {
            const ReleaseInfo &r = m_releases.at(i);
            auto *tagItem = new QTableWidgetItem(r.tagName);
            tagItem->setData(Qt::UserRole, r.tagName);
            tagItem->setData(Qt::UserRole + 1, i);
            m_tagTable->setItem(row, 0, tagItem);
            m_tagTable->setItem(row, 1, new QTableWidgetItem(QStringLiteral("Release")));
            m_tagTable->setItem(row, 2, new QTableWidgetItem(r.publishedAt.left(10)));
            m_tagTable->setItem(row, 3,
                                new QTableWidgetItem(QString::number(r.assets.size())));
            ++row;
        }
        for (const QString &tag : m_tags) {
            bool inRelease = false;
            for (const ReleaseInfo &r : m_releases)
                if (r.tagName == tag) {
                    inRelease = true;
                    break;
                }
            if (inRelease)
                continue;
            auto *tagItem = new QTableWidgetItem(tag);
            tagItem->setData(Qt::UserRole, tag);
            tagItem->setData(Qt::UserRole + 1, -1);
            m_tagTable->setItem(row, 0, tagItem);
            m_tagTable->setItem(row, 1, new QTableWidgetItem(QStringLiteral("Tag")));
            m_tagTable->setItem(row, 2, new QTableWidgetItem(QString()));
            m_tagTable->setItem(row, 3, new QTableWidgetItem(QStringLiteral("0")));
            ++row;
        }
        m_tagTable->setRowCount(row);
    }
    // 重建完成后主动选中第一行，统一刷新一次资产列表。
    if (m_tagTable->rowCount() > 0)
        m_tagTable->selectRow(0);
}

void GhMainView::downloadSelectedAsset() {
    const auto rows = m_assetTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        m_status->setText(tr("请先选择 Release 资产。"));
        return;
    }
    const QTableWidgetItem *item = m_assetTable->item(rows.first().row(), 0);
    const QString url = item->data(Qt::UserRole).toString();
    const QString name = item->data(Qt::UserRole + 1).toString();
    if (url.isEmpty())
        return;
    saveToFile(name, [this, name, url](const QString &path) {
        GhService *downloader = m_downloadService ? m_downloadService : m_service;
        downloader->downloadAsset(name, url, path);
        m_status->setText(tr("已加入下载：%1").arg(path));
    });
}

void GhMainView::downloadArchiveForSelection() {
    const auto rows = m_tagTable->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        m_status->setText(tr("请先选择一个 Tag。"));
        return;
    }
    const QString tag = m_tagTable->item(rows.first().row(), 0)->data(Qt::UserRole).toString();
    if (tag.isEmpty())
        return;
    saveToFile(QStringLiteral("%1-%2.zip").arg(m_repo.repo, tag),
               [this, tag](const QString &path) {
                   GhService *downloader =
                       m_downloadService ? m_downloadService : m_service;
                   downloader->downloadArchive(m_repo, m_branch, tag, path);
                   m_status->setText(tr("已加入下载：%1").arg(path));
               });
}

void GhMainView::saveToFile(const QString &suggested,
                            const std::function<void(const QString &)> &ok) {
    const QString path = QFileDialog::getSaveFileName(
        this, tr("保存文件"), QDir::home().filePath(suggested));
    if (!path.isEmpty())
        ok(path);
}
