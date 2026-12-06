/**
 * @file lightwidgetwindow.cpp
 * @brief Implementation of the LightWidget tab shell.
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
#include "lightwidgetwindow.h"

#include "WECore/def/wedef.h"
#include "WECore/plugin/wpluginconfigwidget.h"
#include "WECore/utils/wpath.h"

#include <QTabWidget>
#include <QVBoxLayout>

using namespace we;
using namespace we::Consts;

LightWidgetWindow::LightWidgetWindow(WPluginConfigManager *configManager,
                                     QWidget *parent)
    : QMainWindow(parent), m_configManager(configManager) {
    setWindowTitle(QStringLiteral("WidgetExplorer"));
    resize(900, 680);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    setCentralWidget(m_tabs);

    showPackageManager();
}

LightWidgetWindow::~LightWidgetWindow() = default;

void LightWidgetWindow::showPackageManager() {
    if (!m_packagePage && m_configManager) {
        auto *page = new QWidget(m_tabs);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *widget = new WPluginConfigWidget(m_configManager, page);
        // The root descriptor of the installation holds the plugin tree.
        widget->setRootJsonPath(WPath().getModuleFolder() +
                                QString::fromLatin1(Plugins::ConfigPath));
        layout->addWidget(widget);
        m_packagePage = page;
        m_tabs->addTab(page, QStringLiteral("Package manager"));
    }

    if (m_packagePage) {
        int index = m_tabs->indexOf(m_packagePage);
        if (index < 0)
            index = m_tabs->addTab(m_packagePage,
                                   QStringLiteral("Package manager"));
        m_tabs->setCurrentIndex(index);
    }
}
