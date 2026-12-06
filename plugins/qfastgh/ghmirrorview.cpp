/**
 * @file ghmirrorview.cpp
 * @brief 镜像配置页实现。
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
#include "ghmirrorview.h"

#include "ghconfig.h"
#include "ghservice.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using namespace gh;

namespace {
/// 只允许「行间插入」的重排表格。
/// QTableWidget 在拖到行中央（OnItem）时走覆盖/互换分支，该分支在 Qt 6.11
/// 会以非法索引触发 dataChanged 并崩溃；行间插入（Above/Below）是安全的。
class MirrorTable : public QTableWidget {
public:
    using QTableWidget::QTableWidget;

protected:
    void dragMoveEvent(QDragMoveEvent *e) override {
        QTableWidget::dragMoveEvent(e);
        if (dropIndicatorPosition() == QAbstractItemView::OnItem)
            e->ignore();
    }
    void dropEvent(QDropEvent *e) override {
        if (dropIndicatorPosition() == QAbstractItemView::OnItem) {
            e->ignore();
            return;
        }
        QTableWidget::dropEvent(e);
    }
};
} // namespace

GhMirrorView::GhMirrorView(GhConfig *config, GhService *service, QWidget *parent)
    : QWidget(parent), m_config(config), m_service(service) {
    buildUi();
    refreshSchemes();

    connect(m_config, &GhConfig::schemesChanged, this, [this]() {
        refreshSchemes(); // 内部已包含 refreshMirrors
    });
    connect(m_service, &GhService::mirrorTested, this,
            [this](const QString &id, bool ok, int ms, const QString &note) {
                m_testing.remove(id);
                MirrorScheme *s = m_config->scheme(currentSchemeId());
                if (s) {
                    for (MirrorItem &m : s->mirrors) {
                        if (m.id != id)
                            continue;
                        m.lastTestMs = ms;
                        m.lastTestOk = ok;
                        m.lastTestNote = note;
                        break;
                    }
                }
                for (int i = 0; i < m_table->rowCount(); ++i) {
                    if (m_table->item(i, 0)->data(Qt::UserRole).toString() != id)
                        continue;
                    m_table->item(i, 4)->setText(ok ? QStringLiteral("%1 ms").arg(ms)
                                                   : QStringLiteral("失败"));
                    m_table->item(i, 5)->setText(note);
                    break;
                }
                if (m_testRemaining > 0)
                    --m_testRemaining;
                // 每个结果都立即落盘（保留部分测速结果），但界面合并刷新，
                // 避免连续几十个结果引发大量重建/重入。
                if (s) {
                    if (m_config->autoSortAfterTest())
                        sortMirrorsByResult();
                    m_config->saveSchemeMirrors(s->id, false);
                    scheduleRefresh();
                }
                if (m_testRemaining > 0)
                    pumpTests();
            });
}

void GhMirrorView::buildUi() {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto *schemeRow = new QHBoxLayout();
    schemeRow->addWidget(new QLabel(QStringLiteral("镜像源方案（同一时间只启用一个）"), this));
    m_schemeCombo = new QComboBox(this);
    schemeRow->addWidget(m_schemeCombo, 1);
    auto *newBtn = new QPushButton(QStringLiteral("新建…"), this);
    auto *copyBtn = new QPushButton(QStringLiteral("复制"), this);
    m_renameSchemeBtn = new QPushButton(QStringLiteral("重命名"), this);
    m_deleteSchemeBtn = new QPushButton(QStringLiteral("删除"), this);
    schemeRow->addWidget(newBtn);
    schemeRow->addWidget(copyBtn);
    schemeRow->addWidget(m_renameSchemeBtn);
    schemeRow->addWidget(m_deleteSchemeBtn);
    root->addLayout(schemeRow);

    m_table = new MirrorTable(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({QStringLiteral("名称"), QStringLiteral("启用"),
                                        QStringLiteral("基础地址"), QStringLiteral("优先级"),
                                        QStringLiteral("测速"), QStringLiteral("说明")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->setDragEnabled(true);
    m_table->setAcceptDrops(true);
    m_table->setDropIndicatorShown(true);
    m_table->setDragDropMode(QAbstractItemView::InternalMove);
    m_table->setDefaultDropAction(Qt::MoveAction);
    m_table->setDragDropOverwriteMode(false);
    root->addWidget(m_table, 2);

    auto *mirrorOps = new QHBoxLayout();
    auto *upBtn = new QPushButton(QStringLiteral("提高优先级"), this);
    auto *downBtn = new QPushButton(QStringLiteral("降低优先级"), this);
    auto *testBtn = new QPushButton(QStringLiteral("测速所选"), this);
    auto *testAllBtn = new QPushButton(QStringLiteral("全部测速"), this);
    m_autoSort = new QCheckBox(QStringLiteral("测速后自动排序"), this);
    m_autoSort->setChecked(m_config->autoSortAfterTest());
    mirrorOps->addWidget(upBtn);
    mirrorOps->addWidget(downBtn);
    mirrorOps->addWidget(testBtn);
    mirrorOps->addWidget(testAllBtn);
    mirrorOps->addWidget(m_autoSort);
    mirrorOps->addStretch();
    root->addLayout(mirrorOps);

    auto *formatBox = new QGroupBox(QStringLiteral("所选镜像的格式定义"), this);
    auto *form = new QFormLayout(formatBox);
    m_nameEdit = new QLineEdit(formatBox);
    m_baseEdit = new QLineEdit(formatBox);
    m_fileEdit = new QLineEdit(formatBox);
    m_apiEdit = new QLineEdit(formatBox);
    m_archiveEdit = new QLineEdit(formatBox);
    m_assetEdit = new QLineEdit(formatBox);
    form->addRow(QStringLiteral("名称"), m_nameEdit);
    form->addRow(QStringLiteral("基础地址 {base}"), m_baseEdit);
    form->addRow(QStringLiteral("文件格式"), m_fileEdit);
    form->addRow(QStringLiteral("API 格式"), m_apiEdit);
    form->addRow(QStringLiteral("归档格式"), m_archiveEdit);
    form->addRow(QStringLiteral("资产格式"), m_assetEdit);
    m_applyBtn = new QPushButton(QStringLiteral("应用修改"), formatBox);
    form->addRow(QString(), m_applyBtn);
    root->addWidget(formatBox);

    m_hint = new QLabel(this);
    m_hint->setWordWrap(true);
    m_hint->setText(QStringLiteral(
        "占位符：{base} {owner} {repo} {branch} {path} {api} {ref} {rawUrl} {apiUrl} "
        "{archiveUrl} {url}。留空表示该类型请求跳过此镜像。内置方案的定义不可修改，"
        "但可拖动调整优先级与启用状态；导出仅包含当前启用的方案。"));
    root->addWidget(m_hint);

    auto *jsonRow = new QHBoxLayout();
    auto *reloadBtn = new QPushButton(QStringLiteral("从 JSON 重载"), this);
    auto *importBtn = new QPushButton(QStringLiteral("导入 JSON"), this);
    auto *exportBtn = new QPushButton(QStringLiteral("导出 JSON"), this);
    auto *openBtn = new QPushButton(QStringLiteral("打开配置文件"), this);
    jsonRow->addWidget(reloadBtn);
    jsonRow->addWidget(importBtn);
    jsonRow->addWidget(exportBtn);
    jsonRow->addWidget(openBtn);
    jsonRow->addStretch();
    root->addLayout(jsonRow);

    connect(m_schemeCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (m_loading || index < 0)
            return;
        m_config->setActiveSchemeId(m_schemeCombo->itemData(index).toString());
        refreshMirrors();
    });
    connect(newBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("新建镜像源方案"),
                                                   QStringLiteral("方案名："), QLineEdit::Normal,
                                                   QStringLiteral("我的镜像"), &ok);
        if (!ok)
            return;
        m_config->addScheme(name);
        m_config->setActiveSchemeId(m_config->schemes().last().id);
    });
    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        const MirrorScheme *src = m_config->scheme(currentSchemeId());
        if (!src)
            return;
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, QStringLiteral("复制镜像源方案"), QStringLiteral("新方案名："),
            QLineEdit::Normal, QStringLiteral("%1 - 副本").arg(src->name), &ok);
        if (!ok)
            return;
        m_config->addScheme(name, src->id);
        m_config->setActiveSchemeId(m_config->schemes().last().id);
    });
    connect(m_renameSchemeBtn, &QPushButton::clicked, this, [this]() {
        const MirrorScheme *s = m_config->scheme(currentSchemeId());
        if (!s)
            return;
        if (s->builtin) {
            QMessageBox::information(this, QStringLiteral("内置方案"),
                                     QStringLiteral("内置方案不可重命名；可先「复制」再修改。"));
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("重命名方案"),
                                                   QStringLiteral("方案名："), QLineEdit::Normal,
                                                   s->name, &ok);
        if (ok)
            m_config->renameScheme(s->id, name);
    });
    connect(m_deleteSchemeBtn, &QPushButton::clicked, this, [this]() {
        const MirrorScheme *s = m_config->scheme(currentSchemeId());
        if (!s)
            return;
        if (s->builtin) {
            QMessageBox::information(this, QStringLiteral("内置方案"),
                                     QStringLiteral("内置方案不可删除。"));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("删除方案"),
                                  QStringLiteral("确定删除方案「%1」？").arg(s->name)) !=
            QMessageBox::Yes)
            return;
        QString err;
        if (!m_config->removeScheme(s->id, &err))
            QMessageBox::warning(this, QStringLiteral("无法删除"), err);
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() {
        loadEditor(currentRow());
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_loading || !item || item->column() != 1)
            return;
        MirrorScheme *s = m_config->scheme(currentSchemeId());
        if (!s)
            return;
        const int row = item->row();
        if (row < 0 || row >= m_table->rowCount())
            return;
        QTableWidgetItem *idItem = m_table->item(row, 0);
        if (!idItem)
            return;
        const QString id = idItem->data(Qt::UserRole).toString();
        for (MirrorItem &m : s->mirrors) {
            if (m.id != id)
                continue;
            m.enabled = (item->checkState() == Qt::Checked);
            break;
        }
        // 内部拖动/重建期间会触发 itemChanged；此时不能同步刷表，
        // 否则会在模型移动过程中重建表格并导致崩溃。
        m_config->saveSchemeMirrors(s->id, false);
    });
    connect(upBtn, &QPushButton::clicked, this, [this]() { moveMirror(-1); });
    connect(downBtn, &QPushButton::clicked, this, [this]() { moveMirror(1); });
    connect(testBtn, &QPushButton::clicked, this, &GhMirrorView::testSelected);
    connect(testAllBtn, &QPushButton::clicked, this, [this]() {
        MirrorScheme *s = m_config->scheme(currentSchemeId());
        if (!s)
            return;
        if (!m_testing.isEmpty() || !m_testQueue.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("测速进行中"),
                                     QStringLiteral("请等待当前测速完成后再试。"));
            return;
        }
        m_testQueue.clear();
        m_testing.clear();
        for (const MirrorItem &m : s->mirrors)
            if (m.enabled)
                m_testQueue.append(m.id);
        m_testRemaining = m_testQueue.size();
        pumpTests();
    });
    connect(m_autoSort, &QCheckBox::toggled, this, [this](bool on) {
        m_config->setAutoSortAfterTest(on);
    });
    connect(m_applyBtn, &QPushButton::clicked, this, &GhMirrorView::applyEditor);
    connect(m_table->model(), &QAbstractItemModel::rowsMoved, this,
            [this]() { QTimer::singleShot(0, this, &GhMirrorView::applyRowOrder); });
    connect(reloadBtn, &QPushButton::clicked, this, [this]() {
        QString err;
        if (!m_config->reloadMirrors(&err))
            QMessageBox::warning(this, QStringLiteral("重载失败"), err);
        else
            refreshSchemes();
    });
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("导入镜像 JSON"), QString(),
            QStringLiteral("JSON (*.json);;所有文件 (*)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_config->importMirrors(path, &err))
            QMessageBox::warning(this, QStringLiteral("导入失败"), err);
        else
            refreshSchemes();
    });
    connect(exportBtn, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出镜像 JSON"), QStringLiteral("mirrors.json"),
            QStringLiteral("JSON (*.json);;所有文件 (*)"));
        if (path.isEmpty())
            return;
        QString err;
        if (!m_config->exportMirrors(path, &err))
            QMessageBox::warning(this, QStringLiteral("导出失败"), err);
    });
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        m_config->saveMirrors();
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_config->mirrorsFilePath()));
    });
}

void GhMirrorView::refreshSchemes() {
    m_loading = true;
    const QString keep = m_config->activeSchemeId();
    m_schemeCombo->clear();
    for (const MirrorScheme &s : m_config->schemes())
        m_schemeCombo->addItem(s.name, s.id);
    const int idx = m_schemeCombo->findData(keep);
    if (idx >= 0)
        m_schemeCombo->setCurrentIndex(idx);
    const bool builtin = builtinActive();
    m_renameSchemeBtn->setEnabled(!builtin);
    m_deleteSchemeBtn->setEnabled(!builtin);
    m_loading = false;
    refreshMirrors();
}

void GhMirrorView::refreshMirrors() {
    m_loading = true;
    // 重建期间屏蔽表格信号，避免选中变化在重建过程中触发编辑器/重入。
    QSignalBlocker blocker(m_table);
    QString keepId;
    if (QTableWidgetItem *item = m_table->item(qMax(0, m_table->currentRow()), 0))
        keepId = item->data(Qt::UserRole).toString();

    m_table->setRowCount(0);
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    if (!s) {
        m_loading = false;
        loadEditor(-1);
        return;
    }
    m_table->setRowCount(s->mirrors.size());
    for (int i = 0; i < s->mirrors.size(); ++i) {
        const MirrorItem &m = s->mirrors.at(i);
        auto *nameItem = new QTableWidgetItem(m.name);
        nameItem->setData(Qt::UserRole, m.id);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 0, nameItem);

        auto *enabledItem = new QTableWidgetItem();
        enabledItem->setFlags((enabledItem->flags() & ~Qt::ItemIsEditable) |
                              Qt::ItemIsUserCheckable);
        enabledItem->setCheckState(m.enabled ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(i, 1, enabledItem);

        auto *baseItem = new QTableWidgetItem(m.base);
        baseItem->setFlags(baseItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 2, baseItem);
        m_table->setItem(i, 3, new QTableWidgetItem(QString::number(m.priority)));
        m_table->item(i, 3)->setFlags(m_table->item(i, 3)->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 4,
                         new QTableWidgetItem(m.lastTestOk ? QStringLiteral("%1 ms").arg(m.lastTestMs)
                                                           : QStringLiteral("-")));
        m_table->item(i, 4)->setFlags(m_table->item(i, 4)->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, 5, new QTableWidgetItem(m.lastTestNote));
        m_table->item(i, 5)->setFlags(m_table->item(i, 5)->flags() & ~Qt::ItemIsEditable);
    }
    m_table->resizeColumnsToContents();
    m_loading = false;

    int row = 0;
    for (int i = 0; i < m_table->rowCount(); ++i)
        if (m_table->item(i, 0) &&
            m_table->item(i, 0)->data(Qt::UserRole).toString() == keepId) {
            row = i;
            break;
        }
    if (m_table->rowCount() > 0)
        m_table->selectRow(row);
    loadEditor(m_table->rowCount() > 0 ? row : -1);
}

void GhMirrorView::scheduleRefresh() {
    if (m_refreshPending)
        return;
    m_refreshPending = true;
    QTimer::singleShot(100, this, [this]() {
        m_refreshPending = false;
        refreshMirrors();
    });
}

int GhMirrorView::currentRow() const { return m_table->currentRow(); }

QString GhMirrorView::currentSchemeId() const {
    return m_schemeCombo->currentData().toString();
}

bool GhMirrorView::builtinActive() const {
    const MirrorScheme *s = m_config->scheme(currentSchemeId());
    return s && s->builtin;
}

void GhMirrorView::loadEditor(int row) {
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    const bool valid = s && row >= 0 && row < s->mirrors.size();
    const bool editable = valid && !s->builtin;
    m_nameEdit->setEnabled(editable);
    m_baseEdit->setEnabled(editable);
    m_fileEdit->setEnabled(editable);
    m_apiEdit->setEnabled(editable);
    m_archiveEdit->setEnabled(editable);
    m_assetEdit->setEnabled(editable);
    m_applyBtn->setEnabled(editable);
    if (!valid) {
        m_nameEdit->clear();
        m_baseEdit->clear();
        m_fileEdit->clear();
        m_apiEdit->clear();
        m_archiveEdit->clear();
        m_assetEdit->clear();
        return;
    }
    const MirrorItem &m = s->mirrors.at(row);
    m_nameEdit->setText(m.name);
    m_baseEdit->setText(m.base);
    m_fileEdit->setText(m.formatFile);
    m_apiEdit->setText(m.formatApi);
    m_archiveEdit->setText(m.formatArchive);
    m_assetEdit->setText(m.formatAsset);
}

void GhMirrorView::applyEditor() {
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    const int row = currentRow();
    if (!s || row < 0 || row >= s->mirrors.size())
        return;
    if (s->builtin) {
        QMessageBox::information(this, QStringLiteral("内置方案"),
                                 QStringLiteral("内置镜像源的定义不可修改；可先复制方案。"));
        return;
    }
    MirrorItem &m = s->mirrors[row];
    m.name = m_nameEdit->text().trimmed();
    m.base = m_baseEdit->text().trimmed();
    m.formatFile = m_fileEdit->text().trimmed();
    m.formatApi = m_apiEdit->text().trimmed();
    m.formatArchive = m_archiveEdit->text().trimmed();
    m.formatAsset = m_assetEdit->text().trimmed();
    m_config->saveSchemeMirrors(s->id);
    refreshMirrors();
}

void GhMirrorView::applyRowOrder() {
    if (m_loading)
        return;
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    if (!s)
        return;
    QHash<QString, int> indexById;
    for (int i = 0; i < s->mirrors.size(); ++i)
        indexById.insert(s->mirrors.at(i).id, i);

    QString keepId;
    if (QTableWidgetItem *current = m_table->item(qMax(0, m_table->currentRow()), 0))
        keepId = current->data(Qt::UserRole).toString();

    QList<MirrorItem> ordered;
    QSet<QString> seen;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QString id = m_table->item(row, 0)->data(Qt::UserRole).toString();
        if (!indexById.contains(id) || seen.contains(id))
            return;
        seen.insert(id);
        ordered.append(s->mirrors.at(indexById.value(id)));
    }
    if (ordered.size() != s->mirrors.size())
        return;

    s->mirrors = ordered;
    for (int i = 0; i < s->mirrors.size(); ++i)
        s->mirrors[i].priority = i;
    m_config->saveSchemeMirrors(s->id);

    for (int i = 0; i < m_table->rowCount(); ++i) {
        if (m_table->item(i, 0)->data(Qt::UserRole).toString() == keepId) {
            m_table->selectRow(i);
            break;
        }
    }
    loadEditor(currentRow());
}

void GhMirrorView::moveMirror(int delta) {
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    const int row = currentRow();
    if (!s || row < 0 || row >= s->mirrors.size())
        return;
    const int target = row + delta;
    if (target < 0 || target >= s->mirrors.size())
        return;
    const QString movedId = s->mirrors.at(row).id;
    s->mirrors.swapItemsAt(row, target);
    for (int i = 0; i < s->mirrors.size(); ++i)
        s->mirrors[i].priority = i;
    m_config->saveSchemeMirrors(s->id);
    for (int i = 0; i < m_table->rowCount(); ++i) {
        if (m_table->item(i, 0)->data(Qt::UserRole).toString() == movedId) {
            m_table->selectRow(i);
            break;
        }
    }
    loadEditor(currentRow());
}

void GhMirrorView::testSelected() {
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    const int row = currentRow();
    if (!s || row < 0 || row >= s->mirrors.size())
        return;
    const QString id = s->mirrors.at(row).id;
    if (m_testing.contains(id))
        return;
    m_testQueue.append(id);
    ++m_testRemaining;
    pumpTests();
}

void GhMirrorView::pumpTests() {
    if (m_pumping)
        return;
    m_pumping = true;
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    if (s) {
        // 限制并发，避免一次发出过多请求导致崩溃。
        while (m_testing.size() < 6 && !m_testQueue.isEmpty()) {
            const QString id = m_testQueue.takeFirst();
            if (m_testing.contains(id))
                continue;
            const auto it = std::find_if(s->mirrors.cbegin(), s->mirrors.cend(),
                                         [&id](const MirrorItem &m) { return m.id == id; });
            if (it == s->mirrors.cend()) {
                if (m_testRemaining > 0)
                    --m_testRemaining;
                continue;
            }
            m_testing.insert(id);
            m_service->testMirror(*it);
        }
    }
    m_pumping = false;
}

void GhMirrorView::sortMirrorsByResult() {
    MirrorScheme *s = m_config->scheme(currentSchemeId());
    if (!s)
        return;
    std::stable_sort(s->mirrors.begin(), s->mirrors.end(),
                     [](const MirrorItem &a, const MirrorItem &b) {
                         if (a.lastTestOk != b.lastTestOk)
                             return a.lastTestOk;
                         if (a.lastTestOk && b.lastTestOk && a.lastTestMs != b.lastTestMs)
                             return a.lastTestMs < b.lastTestMs;
                         return false;
                     });
    for (int i = 0; i < s->mirrors.size(); ++i)
        s->mirrors[i].priority = i;
}
