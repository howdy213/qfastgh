/**
 * @file ghdownloadview.h
 * @brief 下载列表：当前下载与历史记录。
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
#ifndef GHDOWNLOADVIEW_H
#define GHDOWNLOADVIEW_H

#include "ghmodel.h"

#include <QList>
#include <QWidget>

class GhService;
class QTableWidget;

class GhDownloadView : public QWidget {
    Q_OBJECT
public:
    explicit GhDownloadView(QWidget *parent = nullptr);

    /// 聚合多个服务（主服务 + 每个仓库 Tab）的下载记录。
    void attachService(GhService *service);

private:
    void refresh();
    QString selectedId() const;
    QList<gh::DownloadRecord> allRecords() const;

    QList<GhService *> m_services;
    QTableWidget *m_table = nullptr;
};

#endif // GHDOWNLOADVIEW_H
