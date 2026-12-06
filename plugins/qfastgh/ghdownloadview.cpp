/**
 * @file ghdownloadview.cpp
 * @brief 下载列表实现。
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
#include "ghdownloadview.h"

#include "ghservice.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace gh;

namespace {

QString humanSize(qint64 bytes) {
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString speedText(qint64 bytesPerSecond) {
    if (bytesPerSecond <= 0)
        return QString();
    return QStringLiteral("%1/s").arg(humanSize(bytesPerSecond));
}

} // namespace

GhDownloadView::GhDownloadView(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({QStringLiteral("文件"), QStringLiteral("状态"),
                                        QStringLiteral("进度"), QStringLiteral("速度"),
                                        QStringLiteral("大小"), QStringLiteral("来源"),
                                        QStringLiteral("保存路径"), QStringLiteral("说明")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    root->addWidget(m_table, 1);

    auto *ops = new QHBoxLayout();
    auto *newBtn = new QPushButton(QStringLiteral("新建下载任务"), this);
    auto *cancelBtn = new QPushButton(QStringLiteral("取消所选"), this);
    auto *openFolderBtn = new QPushButton(QStringLiteral("打开所在文件夹"), this);
    auto *openFileBtn = new QPushButton(QStringLiteral("打开文件"), this);
    auto *clearBtn = new QPushButton(QStringLiteral("清空历史"), this);
    ops->addWidget(newBtn);
    ops->addWidget(cancelBtn);
    ops->addWidget(openFolderBtn);
    ops->addWidget(openFileBtn);
    ops->addWidget(clearBtn);
    ops->addStretch();
    root->addLayout(ops);

    connect(newBtn, &QPushButton::clicked, this, [this]() {
        if (m_services.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("暂无下载服务"),
                                     QStringLiteral("请先打开一个仓库或稍后重试。"));
            return;
        }
        bool ok = false;
        const QString url = QInputDialog::getText(
            this, QStringLiteral("新建下载任务"),
            QStringLiteral("GitHub 地址："), QLineEdit::Normal,
            QStringLiteral("https://github.com/"), &ok).trimmed();
        if (!ok || url.isEmpty())
            return;
        QString suggested = QFileInfo(QUrl(url).path()).fileName();
        if (suggested.isEmpty())
            suggested = QStringLiteral("download.bin");
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("保存到"), QDir::home().filePath(suggested));
        if (path.isEmpty())
            return;
        m_services.first()->downloadUrl(url, path, suggested);
        refresh();
    });
    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedId();
        if (!id.isEmpty())
            for (GhService *service : m_services)
                service->cancelDownload(id);
    });
    connect(openFolderBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedId();
        for (const DownloadRecord &r : allRecords()) {
            if (r.id == id && !r.savePath.isEmpty()) {
                QDesktopServices::openUrl(
                    QUrl::fromLocalFile(QFileInfo(r.savePath).absolutePath()));
                return;
            }
        }
    });
    connect(openFileBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedId();
        for (const DownloadRecord &r : allRecords()) {
            if (r.id == id && !r.savePath.isEmpty()) {
                if (QFileInfo::exists(r.savePath))
                    QDesktopServices::openUrl(QUrl::fromLocalFile(r.savePath));
                else
                    QMessageBox::information(this, QStringLiteral("提示"),
                                             QStringLiteral("文件尚未完成或已被移动。"));
                return;
            }
        }
    });
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(this, QStringLiteral("清空历史"),
                                  QStringLiteral("清空已完成/失败的下载记录？（进行中的保留）")) ==
            QMessageBox::Yes) {
            for (GhService *service : m_services)
                service->clearDownloadHistory();
            refresh();
        }
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        const QString id = selectedId();
        for (const DownloadRecord &r : allRecords()) {
            if (r.id == id && QFileInfo::exists(r.savePath)) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(r.savePath));
                return;
            }
        }
    });

    refresh();
}

void GhDownloadView::attachService(GhService *service) {
    if (!service || m_services.contains(service))
        return;
    m_services.append(service);
    connect(service, &GhService::downloadAdded, this,
            [this](const QString &) { refresh(); });
    connect(service, &GhService::downloadUpdated, this,
            [this](const QString &) { refresh(); });
    refresh();
}

QList<DownloadRecord> GhDownloadView::allRecords() const {
    // 多个服务可能各自加载过同一份历史（例如主服务与仓库 Tab），按 id 去重，
    // 并优先采用“已结束”的状态，避免重复行或已完成仍显示进行中。
    QList<DownloadRecord> records;
    QHash<QString, int> index;
    for (GhService *service : m_services) {
        for (const DownloadRecord &r : service->downloads()) {
            const auto it = index.constFind(r.id);
            if (it == index.constEnd()) {
                index.insert(r.id, records.size());
                records.append(r);
            } else if (records.at(it.value()).status == QStringLiteral("进行中") &&
                       r.status != QStringLiteral("进行中")) {
                records[it.value()] = r;
            }
        }
    }
    return records;
}

void GhDownloadView::refresh() {
    const QString keep = selectedId();
    const QList<DownloadRecord> records = allRecords();
    m_table->setRowCount(records.size());
    for (int i = 0; i < records.size(); ++i) {
        const DownloadRecord &r = records.at(i);
        auto *nameItem = new QTableWidgetItem(r.name);
        nameItem->setData(Qt::UserRole, r.id);
        m_table->setItem(i, 0, nameItem);
        m_table->setItem(i, 1, new QTableWidgetItem(r.status));

        auto *bar = new QProgressBar(m_table);
        bar->setTextVisible(true);
        bar->setFixedHeight(18);
        bar->setAlignment(Qt::AlignCenter);
        if (r.status == QStringLiteral("已完成")) {
            bar->setRange(0, 100);
            bar->setValue(100);
            bar->setFormat(QStringLiteral("100%"));
        } else if (r.status == QStringLiteral("进行中")) {
            if (r.total > 0) {
                bar->setRange(0, 100);
                bar->setValue(static_cast<int>(r.received * 100 / r.total));
                bar->setFormat(QStringLiteral("%p% · %1").arg(humanSize(r.received)));
            } else {
                bar->setRange(0, 0); // 未知总长度：忙碌指示
                bar->setFormat(QStringLiteral("已接收 %1").arg(humanSize(r.received)));
            }
        } else {
            const int percent = r.total > 0
                                    ? static_cast<int>(r.received * 100 / r.total)
                                    : 0;
            bar->setRange(0, 100);
            bar->setValue(percent);
            bar->setFormat(r.status);
        }
        m_table->setCellWidget(i, 2, bar);

        m_table->setItem(i, 3, new QTableWidgetItem(
                                   r.status == QStringLiteral("进行中") ? speedText(r.speed)
                                                                        : QString()));
        QString sizeText = humanSize(r.received);
        if (r.total > 0)
            sizeText = QStringLiteral("%1 / %2").arg(humanSize(r.received),
                                                      humanSize(r.total));
        m_table->setItem(i, 4, new QTableWidgetItem(sizeText));
        m_table->setItem(i, 5, new QTableWidgetItem(r.mirror));
        m_table->setItem(i, 6, new QTableWidgetItem(r.savePath));
        m_table->setItem(i, 7, new QTableWidgetItem(r.error));
        if (r.id == keep)
            m_table->selectRow(i);
    }
    m_table->resizeColumnsToContents();
    m_table->setColumnWidth(2, 200);
}

QString GhDownloadView::selectedId() const {
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(rows.first().row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}
