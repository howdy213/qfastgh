/**
 * @file lightwidgetwindow.h
 * @brief Tab shell of the LightWidget host.
 *
 * Used when the host has no main widget to show (for instance in plugin
 * manager mode or when every main widget is disabled). The package manager is
 * the tab that opens automatically, so the user can repair the installation
 * right away.
 *
 * @author howdy213
 * @date 2026-10-31
 * @version 2.1.0
 *
 * Copyright 2025-2026 howdy213
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#ifndef LIGHTWIDGETWINDOW_H
#define LIGHTWIDGETWINDOW_H

#include <QMainWindow>

class QTabWidget;

namespace we {

class WPluginConfigManager;

/**
 * @brief Tabbed window with the package manager as its automatically opened tab.
 */
class LightWidgetWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit LightWidgetWindow(WPluginConfigManager *configManager,
                               QWidget *parent = nullptr);
    ~LightWidgetWindow() override;

    QTabWidget *tabs() const { return m_tabs; }

    /// Creates the package manager tab if needed and makes it current.
    void showPackageManager();

private:
    QTabWidget *m_tabs = nullptr;
    QWidget *m_packagePage = nullptr;
    WPluginConfigManager *m_configManager = nullptr;
};

} // namespace we

#endif // LIGHTWIDGETWINDOW_H
