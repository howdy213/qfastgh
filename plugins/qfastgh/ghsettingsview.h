/**
 * @file ghsettingsview.h
 * @brief 设置页：直接内嵌 WECore 的 WConfig 页面。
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
#ifndef GHSETTINGSVIEW_H
#define GHSETTINGSVIEW_H

#include <QWidget>

class GhConfig;

class GhSettingsView : public QWidget {
    Q_OBJECT
public:
    explicit GhSettingsView(GhConfig *config, QWidget *parent = nullptr);

private:
    GhConfig *m_config = nullptr;
};

#endif // GHSETTINGSVIEW_H
