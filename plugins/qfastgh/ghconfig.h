/**
 * @file ghconfig.h
 * @brief qfastgh 配置：设置由 WConfig 持久化，镜像方案独立为可重载/导出的 JSON。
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
#ifndef GHCONFIG_H
#define GHCONFIG_H

#include "ghmodel.h"

#include <QObject>
#include <QStringList>

namespace we::config {
class WConfig;
class WConfigTemplate;
} // namespace we::config

class GhConfig : public QObject {
    Q_OBJECT
public:
    explicit GhConfig(const QString &configDir, const QString &dataDir,
                      QObject *parent = nullptr);
    ~GhConfig() override;

    bool initialize();

    we::config::WConfig *config() const { return m_config; }
    QString configFilePath() const;
    /// 方案目录（一份方案一个 JSON 文件）。
    QString mirrorsFilePath() const;
    QString schemeFilePath(const QString &id) const;

    // ---- 设置（WConfig）----
    bool autoLoad(gh::Module module) const;
    bool cacheEnabled(gh::Module module) const;
    bool persistCache() const;
    bool autoSortAfterTest() const;
    void setAutoLoad(gh::Module module, bool on);
    void setCacheEnabled(gh::Module module, bool on);
    void setPersistCache(bool on);
    void setAutoSortAfterTest(bool on);

    // ---- 镜像方案 ----
    QList<gh::MirrorScheme> schemes() const { return m_schemes; }
    gh::MirrorScheme *scheme(const QString &id);
    QString activeSchemeId() const;
    void setActiveSchemeId(const QString &id);
    gh::MirrorScheme *activeScheme();
    QList<gh::MirrorItem> enabledMirrors() const;

    QString addScheme(const QString &name, const QString &copyFromId = QString());
    bool removeScheme(const QString &id, QString *error = nullptr);
    bool renameScheme(const QString &id, const QString &name);
    void saveSchemeMirrors(const QString &schemeId, bool notify = true);
    bool saveMirrors(QString *error = nullptr);
    bool reloadMirrors(QString *error = nullptr);
    bool exportMirrors(const QString &path, QString *error = nullptr);
    bool importMirrors(const QString &path, QString *error = nullptr);

    // ---- 项目历史 ----
    QStringList projectHistory() const { return m_projects; }
    void addProject(const QString &fullName);
    void removeProject(const QString &fullName);

signals:
    void settingsChanged();
    void schemesChanged();
    void projectsChanged();

private:
    void buildTemplate();
    void loadBuiltinSchemes();
    void loadMirrors();
    void loadProjects();
    void saveProjects();

    QString m_configDir;
    QString m_dataDir;
    we::config::WConfigTemplate *m_template = nullptr;
    we::config::WConfig *m_config = nullptr;
    QList<gh::MirrorScheme> m_schemes;
    QStringList m_projects;
};

#endif // GHCONFIG_H
