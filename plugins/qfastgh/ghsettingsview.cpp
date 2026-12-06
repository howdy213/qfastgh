/**
 * @file ghsettingsview.cpp
 * @brief 设置页实现：直接复用 WConfigWidget。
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
#include "ghsettingsview.h"

#include "WECore/def/wedef.h"
#include "WECore/plugin/wplugin.h"
#include "WECore/plugin/wplugindata.h"
#include "ghconfig.h"

#include "WECore/config/WConfigItemWidget.h"
#include "WECore/config/WConfigWidget.h"
#include "WECore/config/WCoreSettings.h"

#include <QFont>
#include <QLabel>
#include <QVBoxLayout>

namespace {

// Content of the "About" page. The page itself comes from a container-only
// "display" item in the config template; this panel is what fills that host.
QWidget *buildAboutPanel(QWidget *parent) {
    auto *panel = new QWidget(parent);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    QString version;
    QString author;
    QString homepage;
    if (PPlugin) {
        version = PPlugin->version();
        author = PPlugin->author();
        homepage = PPlugin->getMetaData(
                       QString::fromLatin1(we::Consts::Plugin::Homepage))
                       .toString();
    }

    auto *title = new QLabel(QStringLiteral("qfastgh"), panel);
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto *desc = new QLabel(
        QStringLiteral("GitHub 仓库浏览与加速下载工具。"), panel);
    desc->setWordWrap(true);

    QString meta = QStringLiteral("版本：%1").arg(version.isEmpty() ? QStringLiteral("-") : version);
    if (!author.isEmpty())
        meta += QStringLiteral("<br/>作者：%1").arg(author);
    if (!homepage.isEmpty())
        meta += QStringLiteral("<br/>主页：<a href=\"%1\">%1</a>").arg(homepage);
    auto *metaLabel = new QLabel(meta, panel);
    metaLabel->setWordWrap(true);
    metaLabel->setOpenExternalLinks(true);
    metaLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);

    auto *license = new QLabel(
        QStringLiteral("本程序使用 GNU Lesser General Public License v3.0 发布。"),
        panel);
    license->setWordWrap(true);
    QFont licenseFont = license->font();
    licenseFont.setPointSize(licenseFont.pointSize() - 1);
    license->setFont(licenseFont);

    layout->addWidget(title);
    layout->addWidget(desc);
    layout->addWidget(metaLabel);
    layout->addWidget(license);
    layout->addStretch();
    return panel;
}

} // namespace

GhSettingsView::GhSettingsView(GhConfig *config, QWidget *parent)
    : QWidget(parent), m_config(config) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *configWidget = new we::config::WConfigWidget(m_config->config(), this);
    configWidget->setWindowFlags(Qt::Widget);
    configWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Fill the container-only "About/Content" display item with the info panel.
    configWidget->setItemAdjuster(
        QStringLiteral("About"), QStringLiteral("Content"),
        [](we::config::WConfigItemWidget *item) {
            QWidget *host = item ? item->editorWidget() : nullptr;
            if (!host || !host->layout() || host->layout()->count() > 0)
                return;
            host->layout()->addWidget(buildAboutPanel(host));
        });

    root->addWidget(configWidget);

    connect(configWidget, &QDialog::accepted, this, [this]() {
        if (PPlugin && PPlugin->isActiveMainWidget())
            we::config::WCoreSettings::syncToHost(m_config->config());
    });
}
