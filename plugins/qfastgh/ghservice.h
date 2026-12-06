/**
 * @file ghservice.h
 * @brief qfastgh 网络服务：镜像 URL 构建、回退、缓存与下载队列。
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
#ifndef GHSERVICE_H
#define GHSERVICE_H

#include "ghmodel.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>

#include <functional>

class GhConfig;
class QNetworkAccessManager;
class QNetworkReply;
class QFile;

class GhService : public QObject {
    Q_OBJECT
public:
    explicit GhService(GhConfig *config, const QString &dataDir,
                       QObject *parent = nullptr, bool persistDownloads = true);
    ~GhService() override;

    gh::RepoRef currentRepo() const { return m_repo; }
    QString currentBranch() const { return m_branch; }
    QList<gh::DownloadRecord> downloads() const { return m_downloads; }

    void loadRepository(const gh::RepoRef &repo, const QString &branch = QString());
    /// 只枚举某个仓库的分支（不加载仓库内容）。结果按 owner@repo 缓存，
    /// force=true 时忽略缓存并手写刷新。
    void loadBranches(const gh::RepoRef &repo, bool force = false);
    void clearMemoryCache();

    // 懒加载入口（视图在「加载」按钮中调用）。force=true 时忽略缓存直接走网络。
    void fetchMeta(bool force = false);
    void fetchReadme(bool force = false);
    void fetchTree(bool force = false);
    void fetchTags(bool force = false);
    void fetchReleases(bool force = false);
    void fetchFile(const QString &path, bool force = false);

    // 下载（会优先使用缓存，不重复拉取）。
    // 仓库/分支显式传入：下载统一由一个下载服务执行，页面服务只负责浏览，
    // 这样历史记录只落在一处，也不会跨分支混用缓存。
    void downloadFile(const gh::RepoRef &repo, const QString &branch,
                      const QString &path, const QString &savePath);
    void downloadArchive(const gh::RepoRef &repo, const QString &branch,
                         const QString &ref, const QString &savePath);
    void downloadAsset(const QString &name, const QString &url, const QString &savePath);
    /// 按任意链接下载（供外部接口调用）；返回任务 id。
    QString downloadUrl(const QString &url, const QString &savePath, const QString &name);
    void cancelDownload(const QString &id);
    void clearDownloadHistory();

    // 镜像测速。
    void testMirror(const gh::MirrorItem &mirror);

    // 某模块是否已有缓存（用于「加载」按钮显示）。
    bool hasCached(gh::Module module, const QString &extra = QString()) const;

signals:
    void metaReady(const gh::RepoMeta &meta);
    void readmeReady(const QString &text, bool fromCache);
    void treeReady(const QList<gh::TreeEntry> &entries, bool fromCache);
    void tagsReady(const QStringList &tags, bool fromCache);
    void releasesReady(const QList<gh::ReleaseInfo> &releases, bool fromCache);
    /// 分支枚举结果；repoKey 为 owner@repo。
    void branchesReady(const QString &repoKey, const QStringList &branches,
                       bool fromCache);
    void fileReady(const QString &path, const QByteArray &data, bool fromCache);
    /// 内容来源与读取时间：本地缓存时间取缓存文件修改时间，网络则为当前时间。
    void moduleLoaded(gh::Module module, bool fromCache, const QDateTime &at,
                      const QString &extra = QString());
    /// 本次内容实际使用的镜像主机（本地缓存时为“本地缓存”）。
    void sourceUsed(gh::Module module, const QString &source);
    void moduleFailed(const QString &module, const QString &error);
    void logMessage(const QString &message);

    void downloadAdded(const QString &id);
    void downloadUpdated(const QString &id);
    void mirrorTested(const QString &mirrorId, bool ok, int ms, const QString &note);

private:
    enum class UrlKind { File, Api, Archive, Asset };
    struct ActiveDownload;

    struct Ctx {
        QString path;
        QString api;
        QString ref;
        QString url;
    };

    QStringList buildUrls(UrlKind kind, const Ctx &ctx) const;
    /// 使用指定的仓库/分支构建候选地址（下载走这条，避免依赖服务当前仓库）。
    QStringList buildUrls(UrlKind kind, const Ctx &ctx, const gh::RepoRef &repo,
                          const QString &branch) const;
    static QString expand(const QString &format, const gh::MirrorItem &mirror,
                          const gh::RepoRef &repo, const QString &branch, const Ctx &ctx);
    static QString encodePath(const QString &path);

    QString cacheKey(gh::Module module, const QString &extra) const;
    QByteArray cacheGet(gh::Module module, const QString &extra, bool *hit) const;
    void cachePut(gh::Module module, const QString &extra, const QByteArray &data);
    QString cacheFilePath(gh::Module module, const QString &extra) const;
    QDateTime cacheTime(gh::Module module, const QString &extra) const;
    void emitLoaded(gh::Module module, bool fromCache, const QString &extra = QString());

    void runRequest(const QStringList &urls, int token,
                    std::function<void(const QByteArray &, const QString &url)> onOk,
                    std::function<void(const QString &)> onFail);
    void fetchReadmeCandidate(const QStringList &candidates, int index, int token);
    void afterMeta();

    void startDownload(const QString &name, UrlKind kind, const Ctx &ctx,
                       const QString &savePath, bool useCacheData,
                       const QByteArray &cachedData, const gh::RepoRef &repo,
                       const QString &branch);
    QString startDownloadEx(const QString &name, UrlKind kind, const Ctx &ctx,
                            const QString &savePath, bool useCacheData,
                            const QByteArray &cachedData,
                            const gh::RepoRef &repo, const QString &branch);
    /// 把活动下载的当前状态同步进 m_downloads（不负责发信号）。
    void syncActiveRecord(ActiveDownload *ad);
    void fetchBranches(bool force);
    void beginAttempt(ActiveDownload *ad);
    void handleAttemptFailure(ActiveDownload *ad, const QString &error);
    void saveDownloadHistory();
    void loadDownloadHistory();
    void updateRecord(const QString &id);

    GhConfig *m_config = nullptr;
    QString m_dataDir;
    QString m_cacheDir;
    QNetworkAccessManager *m_nam = nullptr;

    gh::RepoRef m_repo;
    QString m_branch;
    int m_token = 0;
    bool m_waitingMeta = false;
    bool m_metaResolved = false;
    bool m_autoStarted = false;

    QHash<QString, QByteArray> m_memCache;
    QList<gh::DownloadRecord> m_downloads;

    struct ActiveDownload {
        gh::DownloadRecord record;
        QFile *file = nullptr;
        QNetworkReply *reply = nullptr;
        QStringList urls;
        int index = 0;
        int followDepth = 0;
        QElapsedTimer clock;        ///< 本次尝试的计时器
        qint64 lastSampleBytes = 0; ///< 上次速度采样时的已接收字节
        qint64 lastSampleMs = 0;    ///< 上次速度采样时刻（ms）
        qint64 lastEmitMs = 0;      ///< 上次通知 UI 的时刻（ms）
    };
    QHash<QString, ActiveDownload *> m_active;
    bool m_persistDownloads = true;
};

#endif // GHSERVICE_H
