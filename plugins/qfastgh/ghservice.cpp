/**
 * @file ghservice.cpp
 * @brief qfastgh 网络服务实现。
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
#include "ghservice.h"

#include "ghconfig.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUrl>

using namespace gh;

namespace {
constexpr int kMaxRelay = 3;

QString moduleName(Module m) {
    switch (m) {
    case Module::Meta: return QStringLiteral("基本信息");
    case Module::Readme: return QStringLiteral("README");
    case Module::Tree: return QStringLiteral("文件树");
    case Module::Tags: return QStringLiteral("Tag");
    case Module::Releases: return QStringLiteral("Release");
    case Module::File: return QStringLiteral("文件");
    case Module::Branches: return QStringLiteral("分支");
    }
    return QString();
}

QString moduleKey(Module m) {
    switch (m) {
    case Module::Meta: return QStringLiteral("meta");
    case Module::Readme: return QStringLiteral("readme");
    case Module::Tree: return QStringLiteral("tree");
    case Module::Tags: return QStringLiteral("tags");
    case Module::Releases: return QStringLiteral("releases");
    case Module::File: return QStringLiteral("file");
    case Module::Branches: return QStringLiteral("branches");
    }
    return QString();
}

QNetworkRequest makeRequest(const QUrl &url, bool api) {
    QNetworkRequest req(url);
    // 伪装成 Chrome 浏览器，避免被代理站拦截
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36"));

    if (api) {
        req.setRawHeader("Accept", "application/vnd.github+json");
    } else {
        // 普通文件请求使用浏览器常用的 Accept
        req.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,image/apng,*/*;q=0.8,application/signed-exchange;v=b3;q=0.7");
    }
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");

    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    return req;
}

/// 若 data 是 JS / meta 中转页，返回其跳转目标；否则返回空串。
/// 只有「能提取到跳转目标」时才判定为中转页，避免把仓库里正常的 .html 源码误判。
QString extractRelayTarget(const QByteArray &data) {
    if (data.isEmpty() || data.size() > 64 * 1024)
        return {};
    const QByteArray head = data.left(8192);
    const QByteArray lower = head.trimmed().toLower();
    if (!lower.startsWith("<!doctype") && !lower.startsWith("<html") &&
        !lower.startsWith("<script") && !lower.startsWith("<meta"))
        return {};

    const QString text = QString::fromUtf8(head);

    // window.location.replace('...') / location.href = '...' / location.assign('...')
    static const QRegularExpression jsRe(
        QStringLiteral(R"re((?:window\.)?location\s*(?:\.\s*(?:replace|assign|href)\s*[=(]\s*|=\s*)['"]([^'"]+)['"])re"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = jsRe.match(text); m.hasMatch())
        return m.captured(1);

    // <meta http-equiv="refresh" content="0;url=...">
    static const QRegularExpression metaRe(
        QStringLiteral(R"re(<meta[^>]*http-equiv\s*=\s*['"]refresh['"][^>]*content\s*=\s*['"][^'"]*?url\s*=\s*([^'";\s]+))re"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = metaRe.match(text); m.hasMatch())
        return m.captured(1);

    return {};
}

/// 中转页目标的可读描述：优先取 host，否则取去掉查询串的前缀。
QString describeRelayTarget(const QString &target) {
    const QUrl u(target);
    if (!u.host().isEmpty())
        return u.host();
    return u.toString(QUrl::RemoveQuery).left(80);
}

QString sourceHost(const QString &url) {
    const QUrl u(url);
    return u.host().isEmpty() ? url.left(60) : u.host();
}
} // namespace

GhService::GhService(GhConfig *config, const QString &dataDir, QObject *parent,
                     bool persistDownloads)
    : QObject(parent), m_config(config), m_dataDir(dataDir),
    m_persistDownloads(persistDownloads) {
    m_cacheDir = QDir(m_dataDir).filePath(QStringLiteral("cache"));
    QDir().mkpath(m_cacheDir);
    m_nam = new QNetworkAccessManager(this);
    if (m_persistDownloads)
        loadDownloadHistory();
}

GhService::~GhService() = default;

QString GhService::encodePath(const QString &path) {
    QStringList parts = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (QString &p : parts)
        p = QString::fromLatin1(QUrl::toPercentEncoding(p));
    return parts.join(QLatin1Char('/'));
}

QString GhService::expand(const QString &format, const MirrorItem &mirror,
                          const RepoRef &repo, const QString &branch, const Ctx &ctx) {
    if (format.isEmpty())
        return QString();
    QString base = mirror.base;
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    const QString b = branch.isEmpty() ? QStringLiteral("HEAD") : branch;
    const QString ref = ctx.ref.isEmpty() ? b : ctx.ref;
    const QString encoded = encodePath(ctx.path);
    const QString rawUrl = QStringLiteral(
                               "https://raw.githubusercontent.com/%1/%2/%3/%4")
                               .arg(repo.owner, repo.repo, b, encoded);
    const QString apiUrl = QStringLiteral("https://api.github.com/%1").arg(ctx.api);
    const QString archiveUrl =
        QStringLiteral("https://github.com/%1/%2/archive/%3.zip").arg(repo.owner, repo.repo, ref);

    QString out = format;
    out.replace(QStringLiteral("{base}"), base);
    out.replace(QStringLiteral("{owner}"), repo.owner);
    out.replace(QStringLiteral("{repo}"), repo.repo);
    out.replace(QStringLiteral("{branch}"), b);
    out.replace(QStringLiteral("{path}"), encoded);
    out.replace(QStringLiteral("{api}"), ctx.api);
    out.replace(QStringLiteral("{ref}"), ref);
    out.replace(QStringLiteral("{rawUrl}"), rawUrl);
    out.replace(QStringLiteral("{apiUrl}"), apiUrl);
    out.replace(QStringLiteral("{archiveUrl}"), archiveUrl);
    out.replace(QStringLiteral("{url}"), ctx.url);
    return out;
}

QStringList GhService::buildUrls(UrlKind kind, const Ctx &ctx) const {
    return buildUrls(kind, ctx, m_repo, m_branch);
}

QStringList GhService::buildUrls(UrlKind kind, const Ctx &ctx, const RepoRef &repo,
                                 const QString &branch) const {
    QStringList urls;
    if (!m_config || !repo.isValid()) {
        if (kind != UrlKind::Asset)
            return urls;
    }
    const QList<MirrorItem> mirrors = m_config->enabledMirrors();
    for (const MirrorItem &m : mirrors) {
        QString fmt;
        switch (kind) {
        case UrlKind::File: fmt = m.formatFile; break;
        case UrlKind::Api: fmt = m.formatApi; break;
        case UrlKind::Archive: fmt = m.formatArchive; break;
        case UrlKind::Asset: fmt = m.formatAsset; break;
        }
        const QString url = expand(fmt, m, repo, branch, ctx);
        if (!url.isEmpty() && !urls.contains(url))
            urls.append(url);
    }
    return urls;
}

QString GhService::cacheKey(Module module, const QString &extra) const {
    // 基本信息 (Meta) 与分支列表是仓库级属性，与当前分支无关，强制置空分支参数
    if (module == Module::Meta || module == Module::Branches) {
        return QStringLiteral("%1||%2|%3")
        .arg(m_repo.fullName(), moduleKey(module), extra);
    }
    // 其他模块（如 Readme/Tree/File）依赖分支，保留 m_branch
    return QStringLiteral("%1|%2|%3|%4")
        .arg(m_repo.fullName(), m_branch, moduleKey(module), extra);
}

QString GhService::cacheFilePath(Module module, const QString &extra) const {
    // 缓存目录：仓库级数据放在 owner@repo，按分支区分的内容放在
    // owner@repo@branch，避免不同分支的 README/文件树互相覆盖。
    QString folder = m_repo.fullName();
    folder.replace(QLatin1Char('/'), QLatin1Char('@'));
    if (module != Module::Meta && module != Module::Branches &&
        !m_branch.trimmed().isEmpty())
        folder += QLatin1Char('@') + m_branch.trimmed();
    const QString invalid = QStringLiteral("\\:*?\"<>|");
    for (const QChar &c : invalid)
        folder.replace(c, QLatin1Char('_'));
    if (folder.isEmpty())
        folder = QStringLiteral("unknown");
    const QString dir = QDir(m_cacheDir).filePath(folder);
    switch (module) {
    case Module::Meta: return QDir(dir).filePath(QStringLiteral("meta.json"));
    case Module::Branches: return QDir(dir).filePath(QStringLiteral("branches.json"));
    case Module::Readme: return QDir(dir).filePath(QStringLiteral("README.md"));
    case Module::Tree: return QDir(dir).filePath(QStringLiteral("tree.json"));
    case Module::Tags: return QDir(dir).filePath(QStringLiteral("tags.json"));
    case Module::Releases: return QDir(dir).filePath(QStringLiteral("releases.json"));
    case Module::File: {
        QString rel = encodePath(extra);
        if (rel.isEmpty())
            rel = QStringLiteral("file.bin");
        return QDir(dir).filePath(QStringLiteral("files/") + rel);
    }
    }
    return QString();
}

QDateTime GhService::cacheTime(Module module, const QString &extra) const {
    const QFileInfo info(cacheFilePath(module, extra));
    if (info.exists())
        return info.lastModified();
    return QDateTime::currentDateTime();
}

void GhService::emitLoaded(Module module, bool fromCache, const QString &extra) {
    emit moduleLoaded(module, fromCache,
                      fromCache ? cacheTime(module, extra) : QDateTime::currentDateTime(),
                      extra);
}

QByteArray GhService::cacheGet(Module module, const QString &extra, bool *hit) const {
    if (hit)
        *hit = false;
    if (!m_config || !m_config->cacheEnabled(module))
        return {};
    const QString key = cacheKey(module, extra);
    const auto it = m_memCache.constFind(key);
    if (it != m_memCache.constEnd()) {
        if (hit)
            *hit = true;
        return it.value();
    }
    if (m_config->persistCache()) {
        QFile f(cacheFilePath(module, extra));
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray data = f.readAll();
            if (!data.isEmpty()) {
                const_cast<GhService *>(this)->m_memCache.insert(key, data);
                if (hit)
                    *hit = true;
                return data;
            }
        }
    }
    return {};
}

void GhService::cachePut(Module module, const QString &extra, const QByteArray &data) {
    if (!m_config || !m_config->cacheEnabled(module) || data.isEmpty())
        return;
    const QString key = cacheKey(module, extra);
    m_memCache.insert(key, data);
    if (m_config->persistCache()) {
        const QString path = cacheFilePath(module, extra);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(data);
            f.commit();
        }
    }
}

bool GhService::hasCached(Module module, const QString &extra) const {
    if (!m_config || !m_config->cacheEnabled(module))
        return false;
    const QString key = cacheKey(module, extra);
    if (m_memCache.contains(key))
        return true;
    return m_config->persistCache() && QFile::exists(cacheFilePath(module, extra));
}

void GhService::clearMemoryCache() { m_memCache.clear(); }

void GhService::loadRepository(const RepoRef &repo, const QString &branch) {
    if (!repo.isValid())
        return;
    ++m_token;
    m_repo = repo;
    m_branch = branch.trimmed();
    m_metaResolved = false;
    m_waitingMeta = true;
    m_autoStarted = false;
    emit logMessage(QStringLiteral("加载仓库 %1").arg(repo.fullName()));

    bool hit = false;
    const QByteArray cached = cacheGet(Module::Meta, QString(), &hit);
    if (hit && !cached.isEmpty()) {
        const QJsonObject o = QJsonDocument::fromJson(cached).object();
        RepoMeta meta;
        meta.fullName = o.value("full_name").toString(repo.fullName());
        meta.description = o.value("description").toString();
        meta.stars = o.value("stargazers_count").toInt();
        meta.forks = o.value("forks_count").toInt();
        meta.language = o.value("language").toString();
        meta.defaultBranch = o.value("default_branch").toString(QStringLiteral("main"));
        meta.updatedAt = o.value("updated_at").toString();
        meta.raw = o;
        if (m_branch.isEmpty())
            m_branch = meta.defaultBranch;
        m_metaResolved = true;
        m_waitingMeta = false;
        emit metaReady(meta);
        emit sourceUsed(Module::Meta, tr("本地缓存"));
        emitLoaded(Module::Meta, true);
        afterMeta();
        return;
    }
    // 未勾选「加载仓库时显示基本信息」且无缓存时不自动拉取，由用户点击加载。
    if (m_config && !m_config->autoLoad(Module::Meta)) {
        m_waitingMeta = false;
        afterMeta();
        return;
    }
    fetchMeta();
}

void GhService::loadBranches(const RepoRef &repo, bool force) {
    if (!repo.isValid())
        return;
    // 分支枚举独立于内容加载：重置仓库上下文但不触发 README/文件树拉取。
    ++m_token;
    m_repo = repo;
    m_branch.clear();
    m_metaResolved = false;
    m_waitingMeta = false;
    m_autoStarted = true;
    fetchBranches(force);
}

void GhService::fetchBranches(bool force) {
    if (!m_repo.isValid())
        return;
    const QString key = repoBranchKey(m_repo, QString());
    bool hit = false;
    const QByteArray cached = cacheGet(Module::Branches, QString(), &hit);
    if (!force && hit && !cached.isEmpty()) {
        QStringList branches;
        for (const QJsonValue &v : QJsonDocument::fromJson(cached).array()) {
            const QString name = v.toObject().value("name").toString();
            if (!name.isEmpty())
                branches << name;
        }
        emit branchesReady(key, branches, true);
        emit sourceUsed(Module::Branches, tr("本地缓存"));
        emitLoaded(Module::Branches, true);
        return;
    }
    const int token = m_token;
    Ctx ctx;
    ctx.api = QStringLiteral("repos/%1/%2/branches?per_page=100")
                  .arg(m_repo.owner, m_repo.repo);
    runRequest(
        buildUrls(UrlKind::Api, ctx), token,
        [this, token, key](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::Branches, QString(), data);
            QStringList branches;
            for (const QJsonValue &v : QJsonDocument::fromJson(data).array()) {
                const QString name = v.toObject().value("name").toString();
                if (!name.isEmpty())
                    branches << name;
            }
            emit branchesReady(key, branches, false);
            emit sourceUsed(Module::Branches, sourceHost(finalUrl));
            emitLoaded(Module::Branches, false);
        },
        [this](const QString &err) {
            emit moduleFailed(moduleName(Module::Branches), err);
        });
}

void GhService::afterMeta() {    if (m_autoStarted)
        return;
    m_autoStarted = true;
    if (!m_config)
        return;
    // 即时加载：缓存命中时直接展示；未命中且勾选即时加载时才走网络。
    if (m_config->autoLoad(Module::Readme) || hasCached(Module::Readme))
        fetchReadme();
    if (m_config->autoLoad(Module::Tree) || hasCached(Module::Tree))
        fetchTree();
    if (m_config->autoLoad(Module::Tags) || hasCached(Module::Tags))
        fetchTags();
    if (m_config->autoLoad(Module::Releases) || hasCached(Module::Releases))
        fetchReleases();
}

void GhService::fetchMeta(bool force) {
    Q_UNUSED(force); // 基本信息始终走网络，重试即刷新。
    if (!m_repo.isValid())
        return;

    const int token = m_token;
    Ctx ctx;
    ctx.api = QStringLiteral("repos/%1/%2").arg(m_repo.owner, m_repo.repo);
    const QStringList urls = buildUrls(UrlKind::Api, ctx);

    if (urls.isEmpty()) {
        emit moduleFailed(moduleName(Module::Meta), tr("没有可用的镜像源，请先在「镜像配置」启用镜像。"));
        afterMeta();
        return;
    }

    runRequest(
        urls, token,
        [this, token](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;

            // 1. 严格校验返回内容是否为合法的 JSON 对象
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().contains("full_name")) {
                m_metaResolved = true;
                m_waitingMeta = false;
                emit moduleFailed(moduleName(Module::Meta), tr("API 返回格式错误或数据不完整"));
                afterMeta();
                return;
            }

            const QJsonObject o = doc.object();
            RepoMeta meta;
            meta.fullName = o.value("full_name").toString(m_repo.fullName());
            meta.description = o.value("description").toString();
            meta.stars = o.value("stargazers_count").toInt();
            meta.forks = o.value("forks_count").toInt();
            meta.language = o.value("language").toString();
            meta.defaultBranch = o.value("default_branch").toString(QStringLiteral("main"));
            meta.updatedAt = o.value("updated_at").toString();
            meta.raw = o;

            // 2. 优先更新 m_branch，确保后续缓存计算 Key 时分支是准确的
            if (m_branch.isEmpty())
                m_branch = meta.defaultBranch;

            // 3. 写入干净的缓存
            cachePut(Module::Meta, QString(), data);

            m_metaResolved = true;
            m_waitingMeta = false;

            // 4. 通知 UI 更新
            emit metaReady(meta);
            emit sourceUsed(Module::Meta, sourceHost(finalUrl));
            emitLoaded(Module::Meta, false);

            // 5. 触发后续模块（如 README/Tree）的加载
            afterMeta();
        },
        [this](const QString &err) {
            m_metaResolved = true;
            m_waitingMeta = false;
            emit moduleFailed(moduleName(Module::Meta), err);
            afterMeta();
        });
}

void GhService::fetchReadme(bool force) {
    if (!m_repo.isValid())
        return;
    bool hit = false;
    const QByteArray cached = cacheGet(Module::Readme, QString(), &hit);
    if (!force && hit && !cached.isEmpty()) {
        emit readmeReady(QString::fromUtf8(cached), true);
        emit sourceUsed(Module::Readme, tr("本地缓存"));
        emitLoaded(Module::Readme, true);
        return;
    }
    const QStringList candidates = {QStringLiteral("README.md"), QStringLiteral("README.MD"),
                                    QStringLiteral("readme.md"), QStringLiteral("README.rst")};
    fetchReadmeCandidate(candidates, 0, m_token);
}

void GhService::fetchReadmeCandidate(const QStringList &candidates, int index, int token) {
    if (index >= candidates.size()) {
        if (token == m_token)
            emit moduleFailed(moduleName(Module::Readme), tr("未找到 README 文件。"));
        return;
    }
    Ctx ctx;
    ctx.path = candidates.at(index);
    const QStringList urls = buildUrls(UrlKind::File, ctx);
    runRequest(
        urls, token,
        [this, token, candidates, index](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::Readme, QString(), data);
            emit readmeReady(QString::fromUtf8(data), false);
            emit sourceUsed(Module::Readme, sourceHost(finalUrl));
            emitLoaded(Module::Readme, false);
            Q_UNUSED(candidates);
            Q_UNUSED(index);
        },
        [this, token, candidates, index](const QString &) {
            if (token != m_token)
                return;
            fetchReadmeCandidate(candidates, index + 1, token);
        });
}

void GhService::fetchTree(bool force) {
    if (!m_repo.isValid())
        return;
    bool hit = false;
    QByteArray cached = cacheGet(Module::Tree, QString(), &hit);
    if (!force && hit && !cached.isEmpty()) {
        QList<TreeEntry> entries;
        const QJsonArray arr = QJsonDocument::fromJson(cached).object().value("tree").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            TreeEntry e;
            e.path = o.value("path").toString();
            e.directory = (o.value("type").toString() == QStringLiteral("tree"));
            if (!e.path.isEmpty())
                entries.append(e);
        }
        emit treeReady(entries, true);
        emit sourceUsed(Module::Tree, tr("本地缓存"));
        emitLoaded(Module::Tree, true);
        return;
    }
    const int token = m_token;
    Ctx ctx;
    ctx.api = QStringLiteral("repos/%1/%2/git/trees/%3?recursive=1")
                  .arg(m_repo.owner, m_repo.repo, m_branch.isEmpty() ? QStringLiteral("HEAD") : m_branch);
    runRequest(
        buildUrls(UrlKind::Api, ctx), token,
        [this, token](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::Tree, QString(), data);
            QList<TreeEntry> entries;
            const QJsonArray arr = QJsonDocument::fromJson(data).object().value("tree").toArray();
            for (const QJsonValue &v : arr) {
                const QJsonObject o = v.toObject();
                TreeEntry e;
                e.path = o.value("path").toString();
                e.directory = (o.value("type").toString() == QStringLiteral("tree"));
                if (!e.path.isEmpty())
                    entries.append(e);
            }
            emit treeReady(entries, false);
            emit sourceUsed(Module::Tree, sourceHost(finalUrl));
            emitLoaded(Module::Tree, false);
        },
        [this](const QString &err) { emit moduleFailed(moduleName(Module::Tree), err); });
}

void GhService::fetchTags(bool force) {
    if (!m_repo.isValid())
        return;
    bool hit = false;
    const QByteArray cached = cacheGet(Module::Tags, QString(), &hit);
    if (!force && hit && !cached.isEmpty()) {
        QStringList tags;
        for (const QJsonValue &v : QJsonDocument::fromJson(cached).array())
            tags << v.toObject().value("name").toString();
        emit tagsReady(tags, true);
        emit sourceUsed(Module::Tags, tr("本地缓存"));
        emitLoaded(Module::Tags, true);
        return;
    }
    const int token = m_token;
    Ctx ctx;
    ctx.api = QStringLiteral("repos/%1/%2/tags?per_page=100").arg(m_repo.owner, m_repo.repo);
    runRequest(
        buildUrls(UrlKind::Api, ctx), token,
        [this, token](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::Tags, QString(), data);
            QStringList tags;
            for (const QJsonValue &v : QJsonDocument::fromJson(data).array())
                tags << v.toObject().value("name").toString();
            emit tagsReady(tags, false);
            emit sourceUsed(Module::Tags, sourceHost(finalUrl));
            emitLoaded(Module::Tags, false);
        },
        [this](const QString &err) { emit moduleFailed(moduleName(Module::Tags), err); });
}

void GhService::fetchReleases(bool force) {
    if (!m_repo.isValid())
        return;
    bool hit = false;
    const QByteArray cached = cacheGet(Module::Releases, QString(), &hit);
    if (!force && hit && !cached.isEmpty()) {
        QList<ReleaseInfo> releases;
        for (const QJsonValue &v : QJsonDocument::fromJson(cached).array()) {
            const QJsonObject o = v.toObject();
            ReleaseInfo r;
            r.tagName = o.value("tag_name").toString();
            r.name = o.value("name").toString();
            r.publishedAt = o.value("published_at").toString();
            for (const QJsonValue &av : o.value("assets").toArray()) {
                const QJsonObject ao = av.toObject();
                AssetInfo a;
                a.name = ao.value("name").toString();
                a.size = static_cast<qint64>(ao.value("size").toDouble());
                a.downloadUrl = ao.value("browser_download_url").toString();
                r.assets.append(a);
            }
            releases.append(r);
        }
        emit releasesReady(releases, true);
        emit sourceUsed(Module::Releases, tr("本地缓存"));
        emitLoaded(Module::Releases, true);
        return;
    }
    const int token = m_token;
    Ctx ctx;
    ctx.api = QStringLiteral("repos/%1/%2/releases?per_page=30").arg(m_repo.owner, m_repo.repo);
    runRequest(
        buildUrls(UrlKind::Api, ctx), token,
        [this, token](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::Releases, QString(), data);
            QList<ReleaseInfo> releases;
            for (const QJsonValue &v : QJsonDocument::fromJson(data).array()) {
                const QJsonObject o = v.toObject();
                ReleaseInfo r;
                r.tagName = o.value("tag_name").toString();
                r.name = o.value("name").toString();
                r.publishedAt = o.value("published_at").toString();
                for (const QJsonValue &av : o.value("assets").toArray()) {
                    const QJsonObject ao = av.toObject();
                    AssetInfo a;
                    a.name = ao.value("name").toString();
                    a.size = static_cast<qint64>(ao.value("size").toDouble());
                    a.downloadUrl = ao.value("browser_download_url").toString();
                    r.assets.append(a);
                }
                releases.append(r);
            }
            emit releasesReady(releases, false);
            emit sourceUsed(Module::Releases, sourceHost(finalUrl));
            emitLoaded(Module::Releases, false);
        },
        [this](const QString &err) { emit moduleFailed(moduleName(Module::Releases), err); });
}

void GhService::fetchFile(const QString &path, bool force) {
    if (!m_repo.isValid() || path.isEmpty())
        return;
    bool hit = false;
    const QByteArray cached = cacheGet(Module::File, path, &hit);
    if (!force && hit) {
        emit fileReady(path, cached, true);
        emit sourceUsed(Module::File, tr("本地缓存"));
        emitLoaded(Module::File, true, path);
        return;
    }
    Ctx ctx;
    ctx.path = path;
    const int token = m_token;
    runRequest(
        buildUrls(UrlKind::File, ctx), token,
        [this, token, path](const QByteArray &data, const QString &finalUrl) {
            if (token != m_token)
                return;
            cachePut(Module::File, path, data);
            emit fileReady(path, data, false);
            emit sourceUsed(Module::File, sourceHost(finalUrl));
            emitLoaded(Module::File, false, path);
        },
        [this, path](const QString &err) {
            emit moduleFailed(tr("文件 %1").arg(path), err);
        });
}

void GhService::runRequest(const QStringList &urls, int token,
                           std::function<void(const QByteArray &, const QString &)> onOk,
                           std::function<void(const QString &)> onFail) {
    if (urls.isEmpty()) {
        onFail(tr("没有可用的镜像源。"));
        return;
    }
    auto index = std::make_shared<int>(0);
    auto lastError = std::make_shared<QString>();
    auto runner = std::make_shared<std::function<void()>>();

    // 请求单个 URL；若遇到中转页则跟随其目标，最多 kMaxRelay 层。
    // ok/fail 由调用方传入，便于 runner 决定是完成还是换下一个镜像。
    auto fetch = std::make_shared<std::function<void(
        const QString &, int,
        std::function<void(const QByteArray &, const QString &)>,
        std::function<void(const QString &)>)>>();

    *fetch = [this, token, fetch](
                 const QString &url, int depth,
                 std::function<void(const QByteArray &, const QString &)> ok,
                 std::function<void(const QString &)> fail) {
        const bool isApi = url.contains(QStringLiteral("api.github.com"), Qt::CaseInsensitive);
        QNetworkReply *reply = m_nam->get(makeRequest(QUrl(url), isApi));
        QObject::connect(reply, &QNetworkReply::finished, reply,
                         [this, token, fetch, reply, url, depth, ok, fail]() {
                             reply->deleteLater();
                             if (token != m_token)
                                 return;
                             if (reply->error() != QNetworkReply::NoError) {
                                 fail(reply->errorString());
                                 return;
                             }
                             const int code =
                                 reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                                     .toInt();
                             if (code < 200 || code >= 300) {
                                 fail(QStringLiteral("HTTP %1").arg(code));
                                 return;
                             }
                             const QByteArray data = reply->readAll();
                             const QString target = extractRelayTarget(data);
                             if (target.isEmpty()) {
                                 ok(data, url);
                                 return;
                             }
                             if (depth >= kMaxRelay) {
                                 fail(tr("中转页层数超过上限：%1")
                                          .arg(describeRelayTarget(target)));
                                 return;
                             }
                             const QUrl next = reply->url().resolved(QUrl(target));
                             if (!next.isValid()) {
                                 fail(tr("中转页目标无效：%1").arg(target));
                                 return;
                             }
                             if (next == reply->url()) {
                                 fail(tr("中转页指向自身：%1").arg(next.toString()));
                                 return;
                             }
                             (*fetch)(next.toString(), depth + 1, ok, fail);
                         });
    };

    *runner = [this, urls, token, index, lastError, runner, fetch, onOk, onFail]() {
        if (token != m_token)
            return;
        if (*index >= urls.size()) {
            onFail(*lastError);
            return;
        }
        const QString url = urls.at(*index);
        ++(*index);
        (*fetch)(url, 0,
                 [this, token, onOk](const QByteArray &data, const QString &finalUrl) {
                     if (token != m_token)
                         return;
                     onOk(data, finalUrl);
                 },
                 [lastError, runner](const QString &err) {
                     *lastError = err;
                     (*runner)();
                 });
    };
    (*runner)();
}

void GhService::downloadFile(const RepoRef &repo, const QString &branch,
                             const QString &path, const QString &savePath) {
    Ctx ctx;
    ctx.path = path;
    // 仓库/分支由调用方显式提供：下载统一由一个服务执行，便于集中保存历史。
    startDownload(QFileInfo(path).fileName(), UrlKind::File, ctx, savePath, false,
                  {}, repo, branch);
}

void GhService::downloadArchive(const RepoRef &repo, const QString &branch,
                                const QString &ref, const QString &savePath) {
    Ctx ctx;
    ctx.ref = ref;
    startDownload(QStringLiteral("%1-%2.zip").arg(repo.repo, ref), UrlKind::Archive,
                  ctx, savePath, false, {}, repo, branch);
}

void GhService::downloadAsset(const QString &name, const QString &url,
                              const QString &savePath) {
    Ctx ctx;
    ctx.url = url;
    startDownload(name, UrlKind::Asset, ctx, savePath, false, {}, m_repo, m_branch);
}

QString GhService::downloadUrl(const QString &url, const QString &savePath,
                               const QString &name) {
    Ctx ctx;
    ctx.url = url;
    QString fileName = name.trimmed();
    if (fileName.isEmpty()) {
        fileName = QFileInfo(QUrl(url).path()).fileName();
        if (fileName.isEmpty())
            fileName = QStringLiteral("download.bin");
    }
    return startDownloadEx(fileName, UrlKind::Asset, ctx, savePath, false, {},
                           m_repo, m_branch);
}

void GhService::startDownload(const QString &name, UrlKind kind, const Ctx &ctx,
                              const QString &savePath, bool useCacheData,
                              const QByteArray &cachedData, const RepoRef &repo,
                              const QString &branch) {
    startDownloadEx(name, kind, ctx, savePath, useCacheData, cachedData, repo,
                    branch);
}

QString GhService::startDownloadEx(const QString &name, UrlKind kind, const Ctx &ctx,
                                   const QString &savePath, bool useCacheData,
                                   const QByteArray &cachedData,
                                   const RepoRef &repo, const QString &branch) {
    if (savePath.isEmpty())
        return {};
    DownloadRecord rec;
    rec.id = QStringLiteral("d-") +
             QCryptographicHash::hash(QString::number(QDateTime::currentMSecsSinceEpoch())
                                          .toUtf8(),
                                      QCryptographicHash::Sha1)
                 .toHex()
                 .left(10);
    rec.name = name;
    rec.savePath = savePath;
    rec.status = QStringLiteral("进行中");

    if (useCacheData && !cachedData.isEmpty()) {
        QSaveFile f(savePath);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(cachedData);
            if (f.commit()) {
                rec.status = QStringLiteral("已完成");
                rec.received = cachedData.size();
                rec.total = cachedData.size();
                rec.mirror = QStringLiteral("内存缓存");
                m_downloads.append(rec);
                emit downloadAdded(rec.id);
                emit logMessage(tr("已从缓存写出：%1").arg(savePath));
                saveDownloadHistory();
                return rec.id;
            }
        }
        rec.status = QStringLiteral("失败");
        rec.error = tr("无法写入目标文件。");
        m_downloads.append(rec);
        emit downloadAdded(rec.id);
        saveDownloadHistory();
        return rec.id;
    }

    auto *ad = new ActiveDownload;
    ad->record = rec;
    ad->urls = buildUrls(kind, ctx, repo, branch);
    if (ad->urls.isEmpty()) {
        ad->record.status = QStringLiteral("失败");
        ad->record.error = tr("没有可用的镜像源。");
        m_downloads.append(ad->record);
        const QString id = ad->record.id;
        emit downloadAdded(id);
        delete ad;
        saveDownloadHistory();
        return id;
    }
    ad->file = new QFile(savePath, this);
    // 以 ReadWrite | Truncate 打开：下载过程中需要回读文件头判断是否为
    // 中转页，并能在跟随/回退时 resize(0) 重置。
    if (!ad->file->open(QIODevice::ReadWrite | QIODevice::Truncate)) {
        ad->record.status = QStringLiteral("失败");
        ad->record.error = tr("无法写入目标文件。");
        m_downloads.append(ad->record);
        const QString id = ad->record.id;
        emit downloadAdded(id);
        delete ad->file;
        delete ad;
        saveDownloadHistory();
        return id;
    }
    m_downloads.append(ad->record);
    m_active.insert(ad->record.id, ad);
    emit downloadAdded(ad->record.id);
    const QString id = ad->record.id;
    beginAttempt(ad);
    return id;
}

void GhService::beginAttempt(ActiveDownload *ad) {
    if (!ad || ad->index >= ad->urls.size()) {
        if (ad)
            handleAttemptFailure(ad, ad->record.error);
        return;
    }
    // 每次尝试都从空文件开始：上一次可能已经 close + remove，或刚从中转页
    // resize(0) 回来，都需要重新打开并重置位置。
    if (!ad->file->isOpen()) {
        if (!ad->file->open(QIODevice::ReadWrite | QIODevice::Truncate)) {
            handleAttemptFailure(ad, tr("无法写入目标文件。"));
            return;
        }
    } else {
        ad->file->resize(0);
        ad->file->seek(0);
    }

    const QString url = ad->urls.at(ad->index);
    ad->record.url = url;
    ad->record.mirror = QUrl(url).host();
    ad->record.status = QStringLiteral("进行中");
    ad->record.error.clear();
    ad->record.received = 0;
    ad->record.total = 0;
    ad->record.speed = 0;
    // 速度采样与 UI 刷新节流：一次下载可能触发大量 readyRead，直接在每次
    // 回调里刷新界面会让大文件下载时界面卡顿。
    ad->clock.restart();
    ad->lastSampleBytes = 0;
    ad->lastSampleMs = 0;
    ad->lastEmitMs = 0;
    syncActiveRecord(ad);
    emit downloadUpdated(ad->record.id);

    QNetworkReply *reply = m_nam->get(makeRequest(QUrl(url), false));
    ad->reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, ad, reply]() {
        if (!m_active.contains(ad->record.id))
            return;
        // 总大小来自 Content-Length；镜像不返回时保持 0（界面显示“未知”）。
        if (ad->record.total <= 0) {
            const QVariant length =
                reply->header(QNetworkRequest::ContentLengthHeader);
            if (length.isValid())
                ad->record.total = length.toLongLong();
        }
        const QByteArray chunk = reply->readAll();
        if (ad->file)
            ad->file->write(chunk);
        ad->record.received += chunk.size();

        const qint64 elapsed = ad->clock.elapsed();
        if (elapsed - ad->lastSampleMs >= 300) {
            const qint64 deltaBytes = ad->record.received - ad->lastSampleBytes;
            const qint64 deltaMs = elapsed - ad->lastSampleMs;
            ad->record.speed = deltaMs > 0 ? deltaBytes * 1000 / deltaMs : 0;
            ad->lastSampleBytes = ad->record.received;
            ad->lastSampleMs = elapsed;
        }
        // 通知节流：约 200ms 一次，保证进度条与速度可见但不打满主线程。
        if (elapsed - ad->lastEmitMs >= 200) {
            ad->lastEmitMs = elapsed;
            updateRecord(ad->record.id);
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, ad, reply]() {
        reply->deleteLater();
        if (!m_active.contains(ad->record.id))
            return;
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || code < 200 || code >= 300) {
            ad->record.error = reply->error() != QNetworkReply::NoError
                                   ? reply->errorString()
                                   : QStringLiteral("HTTP %1").arg(code);
            if (ad->file) {
                ad->file->close();
                ad->file->remove();
            }
            ++ad->index;
            ad->record.received = 0;
            beginAttempt(ad);
            return;
        }
        const QByteArray rest = reply->readAll();
        if (ad->file) {
            ad->file->write(rest);
            ad->record.received += rest.size();

            // 中转页识别：只检查小文件（镜像中转页通常很小），大文件直接视为
            // 真实内容，避免把仓库里的正常 .html 误判或对大文件反复读取。
            if (ad->record.received > 0 && ad->record.received <= 64 * 1024) {
                ad->file->flush();
                ad->file->seek(0);
                const QByteArray head = ad->file->read(8192);
                if (const QString target = extractRelayTarget(head); !target.isEmpty()) {
                    if (ad->followDepth >= kMaxRelay) {
                        ad->record.error = tr("中转页层数超过上限：%1")
                                               .arg(describeRelayTarget(target));
                        ad->file->resize(0);
                        ad->file->close();
                        ++ad->index;
                        ad->record.received = 0;
                        ad->record.total = 0;
                        beginAttempt(ad);
                        return;
                    }
                    const QUrl next = reply->url().resolved(QUrl(target));
                    if (!next.isValid() || next == reply->url()) {
                        ad->record.error =
                            tr("中转页目标无效：%1").arg(target);
                        ad->file->resize(0);
                        ad->file->close();
                        ++ad->index;
                        ad->record.received = 0;
                        ad->record.total = 0;
                        beginAttempt(ad);
                        return;
                    }
                    // 把跳转目标作为下一个尝试（插在当前索引之后），
                    // 失败后仍会自动回退到原本的下一个镜像。
                    ad->urls.insert(ad->index + 1, next.toString());
                    ++ad->index;
                    ++ad->followDepth;
                    ad->file->resize(0);
                    ad->file->seek(0);
                    ad->record.received = 0;
                    ad->record.total = 0;
                    ad->record.mirror = next.host();
                    emit logMessage(tr("镜像返回中转页，正在跟随：%1")
                                        .arg(describeRelayTarget(target)));
                    emit downloadUpdated(ad->record.id);
                    beginAttempt(ad);
                    return;
                }
                ad->file->seek(ad->record.received);
            }
            ad->file->close();
        } else {
            ad->record.received += rest.size();
        }
        ad->record.total = ad->record.received;
        ad->record.speed = 0;
        ad->record.status = QStringLiteral("已完成");
        emit logMessage(tr("下载完成：%1").arg(ad->record.savePath));
        // 必须先把最终状态同步进 m_downloads，再从活动表移除；否则移除后
        // updateRecord 找不到活动对象，列表会一直停在“进行中”。
        syncActiveRecord(ad);
        m_active.remove(ad->record.id);
        emit downloadUpdated(ad->record.id);
        delete ad->file;
        ad->file = nullptr;
        delete ad;
        saveDownloadHistory();
    });
}

void GhService::syncActiveRecord(ActiveDownload *ad) {
    if (!ad)
        return;
    for (DownloadRecord &r : m_downloads) {
        if (r.id == ad->record.id) {
            r = ad->record;
            return;
        }
    }
}

void GhService::handleAttemptFailure(ActiveDownload *ad, const QString &error) {
    if (!ad)
        return;
    ad->record.status = QStringLiteral("失败");
    ad->record.speed = 0;
    ad->record.error = error.isEmpty() ? tr("所有镜像均失败。") : error;
    if (ad->file) {
        ad->file->close();
        delete ad->file;
        ad->file = nullptr;
    }
    syncActiveRecord(ad);
    m_active.remove(ad->record.id);
    emit downloadUpdated(ad->record.id);
    delete ad;
    saveDownloadHistory();
}

void GhService::cancelDownload(const QString &id) {
    ActiveDownload *ad = m_active.value(id, nullptr);
    if (!ad)
        return;
    if (ad->reply)
        ad->reply->abort();
    if (ad->file) {
        ad->file->close();
        ad->file->remove();
        delete ad->file;
        ad->file = nullptr;
    }
    ad->record.status = QStringLiteral("已取消");
    ad->record.speed = 0;
    syncActiveRecord(ad);
    m_active.remove(id);
    emit downloadUpdated(id);
    delete ad;
    saveDownloadHistory();
}

void GhService::updateRecord(const QString &id) {
    for (DownloadRecord &r : m_downloads) {
        if (r.id == id) {
            if (auto *ad = m_active.value(id, nullptr))
                r = ad->record;
            emit downloadUpdated(id);
            return;
        }
    }
}

void GhService::clearDownloadHistory() {
    for (int i = m_downloads.size() - 1; i >= 0; --i) {
        if (!m_active.contains(m_downloads.at(i).id))
            m_downloads.removeAt(i);
    }
    saveDownloadHistory();
}

void GhService::saveDownloadHistory() {
    if (!m_persistDownloads)
        return;
    QSaveFile f(QDir(m_dataDir).filePath(QStringLiteral("downloads.json")));
    if (!f.open(QIODevice::WriteOnly))
        return;
    QJsonArray arr;
    for (const DownloadRecord &r : std::as_const(m_downloads)) {
        QJsonObject o;
        o["id"] = r.id;
        o["name"] = r.name;
        o["url"] = r.url;
        o["mirror"] = r.mirror;
        o["savePath"] = r.savePath;
        o["status"] = r.status;
        o["received"] = static_cast<double>(r.received);
        o["total"] = static_cast<double>(r.total);
        o["speed"] = static_cast<double>(r.speed);
        o["error"] = r.error;
        arr.append(o);
    }
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    f.commit();
}

void GhService::loadDownloadHistory() {
    QFile f(QDir(m_dataDir).filePath(QStringLiteral("downloads.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    QSet<QString> seen;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        DownloadRecord r;
        r.id = o.value("id").toString();
        r.name = o.value("name").toString();
        r.url = o.value("url").toString();
        r.mirror = o.value("mirror").toString();
        r.savePath = o.value("savePath").toString();
        r.status = o.value("status").toString();
        if (r.status == QStringLiteral("进行中"))
            r.status = QStringLiteral("已中断");
        r.received = static_cast<qint64>(o.value("received").toDouble());
        r.total = static_cast<qint64>(o.value("total").toDouble());
        r.speed = 0;
        r.error = o.value("error").toString();
        if (r.id.isEmpty() || seen.contains(r.id))
            continue;
        seen.insert(r.id);
        m_downloads.append(r);
    }
    while (m_downloads.size() > 200)
        m_downloads.removeFirst();
}

void GhService::testMirror(const MirrorItem &mirror) {
    // 测速统一使用固定仓库 https://github.com/octocat/Hello-World
    Ctx ctx;
    ctx.path = QStringLiteral("README");
    QString fmt = mirror.formatFile;
    if (fmt.isEmpty()) {
        fmt = mirror.formatApi;
        ctx.api = QStringLiteral("repos/octocat/Hello-World");
    }
    if (fmt.isEmpty()) {
        emit mirrorTested(mirror.id, false, -1, tr("该镜像未配置文件/API 格式"));
        return;
    }
    const gh::RepoRef testRepo{QStringLiteral("octocat"), QStringLiteral("Hello-World")};
    const QString url = expand(fmt, mirror, testRepo, QStringLiteral("master"), ctx);
    if (url.isEmpty()) {
        emit mirrorTested(mirror.id, false, -1, tr("无法构建测试链接"));
        return;
    }

    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    auto attempt = std::make_shared<std::function<void(const QString &, int)>>();
    *attempt = [this, mirror, timer, attempt](const QString &targetUrl, int depth) {
        const bool isApi = targetUrl.contains(QStringLiteral("api.github.com"), Qt::CaseInsensitive);
        QNetworkRequest request = makeRequest(QUrl(targetUrl), isApi);
        request.setTransferTimeout(20000);
        QNetworkReply *reply = m_nam->get(request);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, mirror, timer, attempt, targetUrl, depth]() {
                    reply->deleteLater();
                    const int ms = static_cast<int>(timer->elapsed());
                    const int code =
                        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const bool httpOk =
                        reply->error() == QNetworkReply::NoError && code >= 200 && code < 400;
                    const bool timedOut = reply->error() == QNetworkReply::TimeoutError;

                    if (httpOk) {
                        const QByteArray data = reply->readAll();
                        if (const QString target = extractRelayTarget(data);
                            !target.isEmpty()) {
                            if (depth < kMaxRelay) {
                                const QUrl next =
                                    reply->url().resolved(QUrl(target));
                                if (next.isValid() && next != reply->url()) {
                                    (*attempt)(next.toString(), depth + 1);
                                    return;
                                }
                            }
                            emit mirrorTested(
                                mirror.id, false, -1,
                                tr("返回中转页（%1）")
                                    .arg(describeRelayTarget(target)));
                            return;
                        }
                        emit mirrorTested(mirror.id, true, ms,
                                          QStringLiteral("%1 ms").arg(ms));
                        return;
                    }

                    QString note;
                    if (timedOut)
                        note = tr("超时（20s）");
                    else if (reply->error() != QNetworkReply::NoError)
                        note = reply->errorString();
                    else
                        note = QStringLiteral("HTTP %1").arg(code);
                    emit mirrorTested(mirror.id, false, -1, note);
                });
    };
    (*attempt)(url, 0);
}