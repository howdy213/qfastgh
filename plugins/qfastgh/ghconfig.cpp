/**
 * @file ghconfig.cpp
 * @brief qfastgh 配置实现。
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
#include "ghconfig.h"

#include "WECore/config/WConfig.h"
#include "WECore/config/WConfigItemInfo.h"
#include "WECore/config/WConfigTemplate.h"
#include "WECore/config/WCoreSettings.h"
#include "WECore/plugin/wplugin.h"
#include "WECore/plugin/wplugindata.h"
#include "WECore/style/WStyle.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>

using namespace gh;

namespace {
constexpr int kVersion = 1;
constexpr auto kPathLoadMeta = "Load/Meta";
constexpr auto kPathLoadReadme = "Load/Readme";
constexpr auto kPathLoadTree = "Load/Tree";
constexpr auto kPathLoadTags = "Load/Tags";
constexpr auto kPathCacheMeta = "Cache/Meta";
constexpr auto kPathCacheReadme = "Cache/Readme";
constexpr auto kPathCacheTree = "Cache/Tree";
constexpr auto kPathCacheTags = "Cache/Tags";
constexpr auto kPathCacheReleases = "Cache/Releases";
constexpr auto kPathCacheFiles = "Cache/Files";
constexpr auto kPathCacheBranches = "Cache/Branches";
constexpr auto kPathCachePersist = "Cache/Persist";
constexpr auto kPathActiveScheme = "Mirror/ActiveScheme";
constexpr auto kPathAutoSort = "Mirror/AutoSortAfterTest";

QString mirrorId() {
    return QStringLiteral("m-") +
           QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
}
QString schemeId() {
    return QStringLiteral("s-") +
           QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
}

MirrorScheme builtinScheme() {
    // 内置方案只保留 jsDelivr 与 GitHub Raw 直连；其余站点需用户导入 JSON。
    MirrorScheme s;
    s.id = QStringLiteral("builtin-all");
    s.name = QStringLiteral("内置 · jsDelivr 与直连");
    s.builtin = true;
    int priority = 0;

    MirrorItem jsdelivr;
    jsdelivr.id = mirrorId();
    jsdelivr.name = QStringLiteral("jsDelivr");
    jsdelivr.base = QStringLiteral("https://cdn.jsdelivr.net");
    jsdelivr.formatFile = QStringLiteral(
        "https://cdn.jsdelivr.net/gh/{owner}/{repo}@{branch}/{path}");
    jsdelivr.priority = priority++;
    s.mirrors.append(jsdelivr);

    MirrorItem direct;
    direct.id = mirrorId();
    direct.name = QStringLiteral("GitHub Raw（直连）");
    direct.base = QStringLiteral("https://raw.githubusercontent.com");
    direct.formatFile = QStringLiteral(
        "https://raw.githubusercontent.com/{owner}/{repo}/{branch}/{path}");
    direct.formatApi = QStringLiteral("https://api.github.com/{api}");
    direct.formatArchive =
        QStringLiteral("https://github.com/{owner}/{repo}/archive/{ref}.zip");
    direct.formatAsset = QStringLiteral("{url}");
    direct.priority = priority;
    s.mirrors.append(direct);
    return s;
}

QJsonObject mirrorToJson(const MirrorItem &m) {
    QJsonObject o;
    o["id"] = m.id;
    o["name"] = m.name;
    o["base"] = m.base;
    o["formatFile"] = m.formatFile;
    o["formatApi"] = m.formatApi;
    o["formatArchive"] = m.formatArchive;
    o["formatAsset"] = m.formatAsset;
    o["enabled"] = m.enabled;
    o["priority"] = m.priority;
    // 保留测速结果，部分测速后重启也能继续排序。
    o["lastTestMs"] = m.lastTestMs;
    o["lastTestOk"] = m.lastTestOk;
    o["lastTestNote"] = m.lastTestNote;
    return o;
}

MirrorItem mirrorFromJson(const QJsonObject &o) {
    MirrorItem m;
    m.id = o.value("id").toString();
    m.name = o.value("name").toString();
    m.base = o.value("base").toString();
    m.formatFile = o.value("formatFile").toString();
    m.formatApi = o.value("formatApi").toString();
    m.formatArchive = o.value("formatArchive").toString();
    m.formatAsset = o.value("formatAsset").toString();
    m.enabled = o.value("enabled").toBool(true);
    m.priority = o.value("priority").toInt();
    m.lastTestMs = o.value("lastTestMs").toInt(-1);
    m.lastTestOk = o.value("lastTestOk").toBool(false);
    m.lastTestNote = o.value("lastTestNote").toString();
    if (m.id.isEmpty())
        m.id = mirrorId();
    return m;
}

QString autoPath(Module m) {
    switch (m) {
    case Module::Meta:
        return QString::fromLatin1(kPathLoadMeta);
    case Module::Readme:
        return QString::fromLatin1(kPathLoadReadme);
    case Module::Tree:
        return QString::fromLatin1(kPathLoadTree);
    case Module::Tags:
    case Module::Releases:
        return QString::fromLatin1(kPathLoadTags);
    case Module::File:
        return QString();
    case Module::Branches:
        return QString();
    }
    return QString();
}

QString cachePath(Module m) {
    switch (m) {
    case Module::Meta:
        return QString::fromLatin1(kPathCacheMeta);
    case Module::Readme:
        return QString::fromLatin1(kPathCacheReadme);
    case Module::Tree:
        return QString::fromLatin1(kPathCacheTree);
    case Module::Tags:
        return QString::fromLatin1(kPathCacheTags);
    case Module::Releases:
        return QString::fromLatin1(kPathCacheReleases);
    case Module::File:
        return QString::fromLatin1(kPathCacheFiles);
    case Module::Branches:
        return QString::fromLatin1(kPathCacheBranches);
    }
    return QString();
}
} // namespace

GhConfig::GhConfig(const QString &configDir, const QString &dataDir,
                   QObject *parent)
    : QObject(parent), m_configDir(configDir), m_dataDir(dataDir) {}

GhConfig::~GhConfig() = default;

void GhConfig::buildTemplate() {
    m_template = new we::config::WConfigTemplate;

    using we::config::WConfigItemInfo;
    m_template->addBool(
        "Load", "Meta",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("加载仓库时展示基本信息")).description(
            tr("加载仓库时立即读取仓库名称、简介等基本信息。")));
    m_template->addBool(
        "Load", "Readme",
        WConfigItemInfo().defaultValue(false).displayName(
            tr("加载仓库时显示 README")).description(
            tr("加载仓库时读取并显示 README 文档。")));
    m_template->addBool(
        "Load", "Tree",
        WConfigItemInfo().defaultValue(false).displayName(
            tr("加载仓库时显示文件树")).description(
            tr("加载仓库时读取根目录文件树；文件较多时可能较慢。")));
    m_template->addBool(
        "Load", "Tags",
        WConfigItemInfo().defaultValue(false).displayName(
            tr("加载仓库时显示 Tag / Release")).description(
            tr("加载仓库时读取 Tag 与 Release 列表。")));

    m_template->addBool(
        "Cache", "Meta",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存基本信息")).description(
            tr("缓存仓库名称、简介等基本信息，再次打开时优先使用缓存。")));
    m_template->addBool(
        "Cache", "Readme",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存 README")).description(
            tr("缓存 README 内容，避免重复下载。")));
    m_template->addBool(
        "Cache", "Tree",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存文件树")).description(
            tr("缓存文件树，浏览目录时无需重复请求。")));
    m_template->addBool(
        "Cache", "Tags",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存 Tag 列表")).description(
            tr("缓存仓库的 Tag 列表。")));
    m_template->addBool(
        "Cache", "Releases",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存 Release 列表")).description(
            tr("缓存仓库的 Release 列表。")));
    m_template->addBool(
        "Cache", "Files",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存浏览过的文件")).description(
            tr("缓存浏览过的文件内容，重复查看时直接读取本地。")));
    m_template->addBool(
        "Cache", "Branches",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存仓库分支列表")).description(
            tr("缓存仓库的分支列表。")));
    m_template->addBool(
        "Cache", "Persist",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("缓存落盘（重启后仍可用）")).description(
            tr("把缓存写入本地文件，重启程序后仍然有效。")));

    m_template->addString(
        "Mirror", "ActiveScheme",
        WConfigItemInfo()
            .defaultValue(QStringLiteral("builtin-all"))
            .displayName(tr("当前镜像源方案"))
            .description(tr("选择加载仓库时使用的镜像源方案。")));
    m_template->addBool(
        "Mirror", "AutoSortAfterTest",
        WConfigItemInfo().defaultValue(true).displayName(
            tr("测速完成后按延迟自动排序")).description(
            tr("镜像测速完成后，按延迟从低到高自动排序。")));

    // About page: the item is a container-only "display" host. The settings view
    // fills it with the version/author information (see GhSettingsView).
    m_template->addCustom("About", "Content", QStringLiteral("display"));

    m_template->setViewerMeta("Load", tr("加载"),
                              tr("哪些内容在加载仓库时立即拉取"));
    m_template->setViewerMeta("Cache", tr("缓存"), tr("已加载内容的缓存策略"));
    m_template->setViewerMeta("Mirror", tr("镜像"), tr("镜像源方案选择"));
    m_template->setViewerMeta("About", tr("关于"),
                              tr("版本、作者与项目主页"));

    // Also merge the shared base settings when the plugin is started on its own
    // (Init = "start"), which effectively makes it the active main window.
    if (PPlugin &&
        (PPlugin->isActiveMainWidget() ||
         PPlugin->initArg() == QStringLiteral("start"))) {
        we::config::WCoreSettings::buildTemplate(*m_template);
        we::style::WStyle::buildTemplate(
            *m_template, QString::fromLatin1(we::Consts::Config::Style));
    }
}

bool GhConfig::initialize() {
    QDir().mkpath(m_configDir);
    QDir().mkpath(m_dataDir);
    buildTemplate();
    m_config = new we::config::WConfig(this);
    m_config->initialize(configFilePath(), m_template);
    loadMirrors();
    loadProjects();
    return true;
}

QString GhConfig::configFilePath() const {
    return QDir(m_configDir).filePath(QStringLiteral("settings.json"));
}

QString GhConfig::mirrorsFilePath() const {
    return QDir(m_configDir).filePath(QStringLiteral("schemes"));
}

QString GhConfig::schemeFilePath(const QString &id) const {
    return QDir(mirrorsFilePath()).filePath(id + QStringLiteral(".json"));
}

bool GhConfig::autoLoad(Module module) const {
    const QString path = autoPath(module);
    if (!m_config || path.isEmpty())
        return false;
    return m_config->value(path, true).toBool();
}

bool GhConfig::cacheEnabled(Module module) const {
    const QString path = cachePath(module);
    if (!m_config || path.isEmpty())
        return false;
    return m_config->value(path, true).toBool();
}

bool GhConfig::persistCache() const {
    return m_config
               ? m_config->value(QString::fromLatin1(kPathCachePersist), false)
                     .toBool()
               : false;
}

bool GhConfig::autoSortAfterTest() const {
    return m_config ? m_config->value(QString::fromLatin1(kPathAutoSort), true)
                          .toBool()
                    : true;
}

void GhConfig::setAutoLoad(Module module, bool on) {
    const QString path = autoPath(module);
    if (m_config && !path.isEmpty()) {
        m_config->setValue(path, on);
        m_config->save();
        emit settingsChanged();
    }
}

void GhConfig::setCacheEnabled(Module module, bool on) {
    const QString path = cachePath(module);
    if (m_config && !path.isEmpty()) {
        m_config->setValue(path, on);
        m_config->save();
        emit settingsChanged();
    }
}

void GhConfig::setPersistCache(bool on) {
    if (m_config) {
        m_config->setValue(QString::fromLatin1(kPathCachePersist), on);
        m_config->save();
        emit settingsChanged();
    }
}

void GhConfig::setAutoSortAfterTest(bool on) {
    if (m_config) {
        m_config->setValue(QString::fromLatin1(kPathAutoSort), on);
        m_config->save();
        emit settingsChanged();
    }
}

void GhConfig::loadBuiltinSchemes() { m_schemes = {builtinScheme()}; }

void GhConfig::loadMirrors() {
    QDir().mkpath(mirrorsFilePath());
    m_schemes.clear();

    const QDir dir(mirrorsFilePath());
    const QStringList files =
        dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString &fileName : files) {
        QFile f(dir.filePath(fileName));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.contains(QStringLiteral("mirrors")))
            continue;
        // 内置方案始终由代码生成，忽略磁盘上的旧内置文件。
        if (o.value(QStringLiteral("builtin")).toBool(false))
            continue;
        MirrorScheme s;
        s.id = o.value(QStringLiteral("id")).toString();
        s.name = o.value(QStringLiteral("name")).toString();
        s.builtin = o.value(QStringLiteral("builtin")).toBool(false);
        for (const QJsonValue &mv : o.value(QStringLiteral("mirrors")).toArray())
            s.mirrors.append(mirrorFromJson(mv.toObject()));
        if (s.id.isEmpty())
            s.id = schemeId();
        if (s.name.isEmpty())
            s.name = tr("未命名方案");
        m_schemes.append(s);
    }

    // 兼容旧的 mirrors.json：迁移其中自定义（非内置）方案。
    if (files.isEmpty()) {
        QFile legacy(QDir(m_configDir).filePath(QStringLiteral("mirrors.json")));
        if (legacy.open(QIODevice::ReadOnly)) {
            const QJsonArray arr = QJsonDocument::fromJson(legacy.readAll())
                                       .object()
                                       .value(QStringLiteral("schemes"))
                                       .toArray();
            for (const QJsonValue &v : arr) {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("builtin")).toBool(false))
                    continue;
                MirrorScheme s;
                s.id = schemeId();
                s.name = o.value(QStringLiteral("name")).toString(tr("导入方案"));
                for (const QJsonValue &mv :
                     o.value(QStringLiteral("mirrors")).toArray())
                    s.mirrors.append(mirrorFromJson(mv.toObject()));
                m_schemes.append(s);
            }
        }
    }

    // 内置方案始终存在且只有一个，由代码生成并放在最前。
    m_schemes.prepend(builtinScheme());

    // 去重 id，避免文件覆盖。
    QSet<QString> seen;
    for (MirrorScheme &s : m_schemes) {
        while (seen.contains(s.id))
            s.id = schemeId();
        seen.insert(s.id);
    }

    saveMirrors();
    if (scheme(activeSchemeId()) == nullptr)
        setActiveSchemeId(m_schemes.first().id);
}

QString GhConfig::activeSchemeId() const {
    if (!m_config)
        return QString();
    return m_config->value(QString::fromLatin1(kPathActiveScheme)).toString();
}

void GhConfig::setActiveSchemeId(const QString &id) {
    if (!m_config || id.isEmpty() || scheme(id) == nullptr)
        return;
    m_config->setValue(QString::fromLatin1(kPathActiveScheme), id);
    m_config->save();
    emit schemesChanged();
    emit settingsChanged();
}

MirrorScheme *GhConfig::scheme(const QString &id) {
    for (MirrorScheme &s : m_schemes)
        if (s.id == id)
            return &s;
    return nullptr;
}

MirrorScheme *GhConfig::activeScheme() { return scheme(activeSchemeId()); }

QList<MirrorItem> GhConfig::enabledMirrors() const {
    QList<MirrorItem> out;
    const auto it = std::find_if(
        m_schemes.cbegin(), m_schemes.cend(),
        [this](const MirrorScheme &s) { return s.id == activeSchemeId(); });
    if (it == m_schemes.cend())
        return out;
    for (const MirrorItem &m : it->mirrors)
        if (m.enabled)
            out.append(m);
    std::sort(out.begin(), out.end(),
              [](const MirrorItem &a, const MirrorItem &b) {
        return a.priority < b.priority;
    });
    return out;
}

QString GhConfig::addScheme(const QString &name, const QString &copyFromId) {
    MirrorScheme s;
    s.id = schemeId();
    s.name = name.trimmed().isEmpty() ? tr("新方案") : name.trimmed();
    if (const MirrorScheme *src = scheme(copyFromId)) {
        for (const MirrorItem &m : src->mirrors) {
            MirrorItem copy = m;
            copy.id = mirrorId();
            copy.lastTestMs = -1;
            copy.lastTestOk = false;
            copy.lastTestNote.clear();
            s.mirrors.append(copy);
        }
        s.name = name.trimmed().isEmpty() ? tr("%1 - 副本").arg(src->name)
                                          : name.trimmed();
    }
    m_schemes.append(s);
    saveMirrors();
    emit schemesChanged();
    return s.id;
}

bool GhConfig::removeScheme(const QString &id, QString *error) {
    const MirrorScheme *target = scheme(id);
    if (target && target->builtin) {
        if (error)
            *error = tr("内置镜像源方案不可删除。");
        return false;
    }
    if (m_schemes.size() <= 1) {
        if (error)
            *error = tr("至少保留一个镜像源方案。");
        return false;
    }
    for (int i = 0; i < m_schemes.size(); ++i) {
        if (m_schemes.at(i).id == id) {
            const bool wasActive = (activeSchemeId() == id);
            m_schemes.removeAt(i);
            if (wasActive)
                setActiveSchemeId(m_schemes.first().id);
            saveMirrors();
            emit schemesChanged();
            return true;
        }
    }
    return false;
}

bool GhConfig::renameScheme(const QString &id, const QString &name) {
    MirrorScheme *s = scheme(id);
    const QString trimmed = name.trimmed();
    if (!s || s->builtin || trimmed.isEmpty() || trimmed == s->name)
        return false;
    s->name = trimmed;
    saveMirrors();
    emit schemesChanged();
    return true;
}

void GhConfig::saveSchemeMirrors(const QString &schemeIdValue, bool notify) {
    const MirrorScheme *s = scheme(schemeIdValue);
    if (s) {
        QJsonObject root;
        root["version"] = kVersion;
        root["id"] = s->id;
        root["name"] = s->name;
        root["builtin"] = s->builtin;
        QJsonArray mirrorsArr;
        for (const MirrorItem &m : s->mirrors)
            mirrorsArr.append(mirrorToJson(m));
        root["mirrors"] = mirrorsArr;

        QDir().mkpath(mirrorsFilePath());
        QSaveFile f(schemeFilePath(s->id));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
            f.commit();
        }
    }
    if (notify)
        emit schemesChanged();
}

bool GhConfig::saveMirrors(QString *error) {
    QDir().mkpath(mirrorsFilePath());
    QSet<QString> keep;
    for (const MirrorScheme &s : std::as_const(m_schemes))
        keep.insert(s.id + QStringLiteral(".json"));

    // 一份方案一个配置文件：删除已移除方案的旧文件。
    const QDir dir(mirrorsFilePath());
    for (const QString &fileName :
         dir.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        if (!keep.contains(fileName))
            QFile::remove(dir.filePath(fileName));
    }

    for (const MirrorScheme &s : std::as_const(m_schemes)) {
        QJsonObject root;
        root["version"] = kVersion;
        root["id"] = s.id;
        root["name"] = s.name;
        root["builtin"] = s.builtin;
        QJsonArray mirrorsArr;
        for (const MirrorItem &m : s.mirrors)
            mirrorsArr.append(mirrorToJson(m));
        root["mirrors"] = mirrorsArr;

        QSaveFile f(schemeFilePath(s.id));
        if (!f.open(QIODevice::WriteOnly)) {
            if (error)
                *error = f.errorString();
            return false;
        }
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        if (!f.commit()) {
            if (error)
                *error = f.errorString();
            return false;
        }
    }
    return true;
}

bool GhConfig::reloadMirrors(QString *error) {
    Q_UNUSED(error);
    loadMirrors();
    emit schemesChanged();
    return true;
}

bool GhConfig::exportMirrors(const QString &path, QString *error) {
    const MirrorScheme *s = activeScheme();
    if (!s) {
        if (error)
            *error = tr("没有可导出的方案。");
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QJsonObject root;
    root["version"] = kVersion;
    root["id"] = s->id;
    root["name"] = s->name;
    root["builtin"] = s->builtin;
    QJsonArray mirrorsArr;
    for (const MirrorItem &m : s->mirrors)
        mirrorsArr.append(mirrorToJson(m));
    root["mirrors"] = mirrorsArr;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool GhConfig::importMirrors(const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    const QJsonObject root = doc.object();
    QJsonArray arr;
    if (root.contains(QStringLiteral("mirrors")))
        arr.append(root);
    else
        arr = root.value(QStringLiteral("schemes")).toArray();
    if (arr.isEmpty()) {
        if (error)
            *error = tr("文件中没有有效的镜像方案。");
        return false;
    }

    QString lastId;
    for (const QJsonValue &v : std::as_const(arr)) {
        const QJsonObject o = v.toObject();
        MirrorScheme s;
        s.id = schemeId();
        s.name = o.value(QStringLiteral("name")).toString(tr("导入方案"));
        s.builtin = false;
        for (const QJsonValue &mv : o.value(QStringLiteral("mirrors")).toArray())
            s.mirrors.append(mirrorFromJson(mv.toObject()));
        if (s.mirrors.isEmpty())
            continue;
        m_schemes.append(s);
        lastId = s.id;
    }
    if (lastId.isEmpty()) {
        if (error)
            *error = tr("方案中没有镜像项。");
        return false;
    }
    saveMirrors();
    setActiveSchemeId(lastId);
    emit schemesChanged();
    return true;
}

void GhConfig::loadProjects() {
    m_projects.clear();
    QFile f(QDir(m_dataDir).filePath(QStringLiteral("projects.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &v : arr)
        if (!v.toString().isEmpty() && !m_projects.contains(v.toString()))
            m_projects.append(v.toString());
}

void GhConfig::saveProjects() {
    QDir().mkpath(m_dataDir);
    QSaveFile f(QDir(m_dataDir).filePath(QStringLiteral("projects.json")));
    if (!f.open(QIODevice::WriteOnly))
        return;
    QJsonArray arr;
    for (const QString &p : std::as_const(m_projects))
        arr.append(p);
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    f.commit();
}

void GhConfig::addProject(const QString &fullName) {
    const QString trimmed = fullName.trimmed();
    if (trimmed.isEmpty() || !trimmed.contains('/'))
        return;
    m_projects.removeAll(trimmed);
    m_projects.prepend(trimmed);
    while (m_projects.size() > 50)
        m_projects.removeLast();
    saveProjects();
    emit projectsChanged();
}

void GhConfig::removeProject(const QString &fullName) {
    if (m_projects.removeAll(fullName) > 0) {
        saveProjects();
        emit projectsChanged();
    }
}
