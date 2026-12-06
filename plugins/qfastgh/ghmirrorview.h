/**
 * @file ghmirrorview.h
 * @brief 镜像配置页：方案选择/创建/复制、镜像启停与优先级、格式编辑、测速、JSON 重载与导出。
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
#ifndef GHMIRRORVIEW_H
#define GHMIRRORVIEW_H

#include <QSet>
#include <QStringList>
#include <QWidget>

class GhConfig;
class GhService;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class GhMirrorView : public QWidget {
    Q_OBJECT
public:
    explicit GhMirrorView(GhConfig *config, GhService *service, QWidget *parent = nullptr);

private:
    void buildUi();
    void refreshSchemes();
    void refreshMirrors();
    void loadEditor(int row);
    void applyEditor();
    int currentRow() const;
    QString currentSchemeId() const;
    bool builtinActive() const;
    void applyRowOrder();
    void moveMirror(int delta);
    void testSelected();
    void pumpTests();
    void sortMirrorsByResult();
    void scheduleRefresh();

    GhConfig *m_config = nullptr;
    GhService *m_service = nullptr;
    QComboBox *m_schemeCombo = nullptr;
    QTableWidget *m_table = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_baseEdit = nullptr;
    QLineEdit *m_fileEdit = nullptr;
    QLineEdit *m_apiEdit = nullptr;
    QLineEdit *m_archiveEdit = nullptr;
    QLineEdit *m_assetEdit = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_applyBtn = nullptr;
    QPushButton *m_renameSchemeBtn = nullptr;
    QPushButton *m_deleteSchemeBtn = nullptr;
    QCheckBox *m_autoSort = nullptr;
    QStringList m_testQueue;
    QSet<QString> m_testing;
    int m_testRemaining = 0;
    bool m_pumping = false;
    bool m_refreshPending = false;
    bool m_loading = false;
};

#endif // GHMIRRORVIEW_H
