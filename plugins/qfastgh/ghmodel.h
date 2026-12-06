/**
 * @file ghmodel.h
 * @brief qfastgh 的纯数据结构（与 UI、网络实现解耦）。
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
#ifndef GHMODEL_H
#define GHMODEL_H

#include <QList>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace gh {

/// 仓库引用：owner/repo。
struct RepoRef {
    QString owner;
    QString repo;

    QString fullName() const { return owner + QLatin1Char('/') + repo; }
    bool isValid() const { return !owner.isEmpty() && !repo.isEmpty(); }
};

/// 解析 owner/repo、GitHub 链接或 .git 地址。
inline bool parseRepoText(const QString &text, RepoRef &repo) {
    const QString t = text.trimmed();
    if (t.isEmpty())
        return false;
    if (t.startsWith(QStringLiteral("http://")) || t.startsWith(QStringLiteral("https://"))) {
        const QUrl url(t);
        const QStringList segs = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (segs.size() >= 2) {
            repo.owner = segs.at(0);
            repo.repo = segs.at(1);
            if (repo.repo.endsWith(QStringLiteral(".git")))
                repo.repo.chop(4);
            return repo.isValid();
        }
        return false;
    }
    const QStringList parts = t.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        repo.owner = parts.at(0);
        repo.repo = parts.at(1);
        if (repo.repo.endsWith(QStringLiteral(".git")))
            repo.repo.chop(4);
    }
    return repo.isValid();
}

/// 解析 owner/repo、GitHub 链接或 .git 地址；若带分支后缀则一并拆出。
/// 支持三种写法：`owner/repo`、`owner/repo@branch`、`owner@repo@branch`。
inline bool parseRepoSpec(const QString &text, RepoRef &repo, QString &branch) {
    branch.clear();
    const QString t = text.trimmed();
    if (t.isEmpty())
        return false;

    // 链接本身可能含 @（凭证），分支只从纯文本写法里识别。
    if (t.startsWith(QStringLiteral("http://")) ||
        t.startsWith(QStringLiteral("https://")))
        return parseRepoText(t, repo);

    const QStringList parts = t.split(QLatin1Char('@'), Qt::SkipEmptyParts);
    if (parts.size() >= 3) {
        // owner@repo@branch
        repo.owner = parts.at(0);
        repo.repo = parts.at(1);
        branch = parts.at(2);
        if (repo.repo.endsWith(QStringLiteral(".git")))
            repo.repo.chop(4);
        return repo.isValid() && !branch.isEmpty();
    }
    if (parts.size() == 2) {
        if (parts.at(0).contains(QLatin1Char('/'))) {
            // owner/repo@branch
            if (!parseRepoText(parts.at(0), repo))
                return false;
            branch = parts.at(1);
            return !branch.isEmpty();
        }
        // owner@repo（无分支）
        repo.owner = parts.at(0);
        repo.repo = parts.at(1);
        if (repo.repo.endsWith(QStringLiteral(".git")))
            repo.repo.chop(4);
        return repo.isValid();
    }
    return parseRepoText(t, repo);
}

/// 分支唯一标识：owner@repo@branch（无分支时为 owner@repo）。
inline QString repoBranchKey(const RepoRef &repo, const QString &branch) {
    QString key = repo.fullName();
    key.replace(QLatin1Char('/'), QLatin1Char('@'));
    if (!branch.trimmed().isEmpty())
        key += QLatin1Char('@') + branch.trimmed();
    return key;
}

/// 仓库基本信息（来自 api.github.com/repos/...）。
struct RepoMeta {
    QString fullName;
    QString description;
    int stars = 0;
    int forks = 0;
    QString language;
    QString defaultBranch = QStringLiteral("main");
    QString updatedAt;
    /// GitHub API 返回的完整原始对象，供界面展示全部字段。
    QJsonObject raw;
};

/// 文件树的一项。
struct TreeEntry {
    QString path;
    bool directory = false;
};

/// Tag / Release 列表使用的精简结构。
struct AssetInfo {
    QString name;
    qint64 size = 0;
    QString downloadUrl;
};

struct ReleaseInfo {
    QString tagName;
    QString name;
    QString publishedAt;
    QList<AssetInfo> assets;
};

/// 镜像项：一条链接构造规则。
/// 各 *Format 支持占位符：
///   {base} {owner} {repo} {branch} {path} {api} {ref} {rawUrl} {apiUrl} {archiveUrl} {url}
/// 留空表示该类请求跳过该镜像。
struct MirrorItem {
    QString id;
    QString name;
    QString base;
    QString formatFile;
    QString formatApi;
    QString formatArchive;
    QString formatAsset;
    bool enabled = true;
    int priority = 0;
    int lastTestMs = -1;
    bool lastTestOk = false;
    QString lastTestNote;
};

/// 镜像源方案（可内置、可复制、可增删）。
struct MirrorScheme {
    QString id;
    QString name;
    bool builtin = false;
    QList<MirrorItem> mirrors;
};

/// 加载的模块类别，用于懒加载与缓存开关。
enum class Module { Meta, Readme, Tree, Tags, Releases, File, Branches };

/// 下载记录（当前/历史）。
struct DownloadRecord {
    QString id;
    QString name;
    QString url;
    QString mirror;
    QString savePath;
    QString status; ///< 进行中 / 已完成 / 失败 / 已取消 / 已中断
    qint64 received = 0;
    qint64 total = 0;
    qint64 speed = 0; ///< 最近一次采样速度（字节/秒），非进行中时为 0
    QString error;
};

} // namespace gh

#endif // GHMODEL_H
