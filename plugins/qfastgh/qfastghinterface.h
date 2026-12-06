/**
 * @file qfastghinterface.h
 * @brief qfastgh 对外暴露的调用接口（供其他插件通过 WServiceRegistry 发现并使用）。
 *
 * 使用方式：
 *   auto services = PClass->serviceRegistry()->discover(QFASTGHINTERFACE_IID);
 *   auto *iface = qobject_cast<qfastgh::QFastGhInterface *>(services.value(0).provider);
 *   iface->openWindow();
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
#ifndef QFASTGHINTERFACE_H
#define QFASTGHINTERFACE_H

#include <QString>
#include <QtPlugin>

#include <functional>

class QWidget;

#define QFASTGHINTERFACE_IID "howdy213.qfastgh/1.0"

namespace qfastgh {

/// 下载完成回调。可能在工作线程以外的任意时刻触发；@p savePath 为最终落盘位置。
using DownloadCallback =
    std::function<void(bool ok, const QString &savePath, const QString &error)>;

/// qfastgh 对外的稳定调用面。
class QFastGhInterface {
public:
    virtual ~QFastGhInterface() = default;

    /// 打开（或前置）qfastgh 主窗口。内嵌模式下仅确保页面已创建。
    virtual void openWindow() = 0;

    /// 获取可直接嵌入到其他页面中的 qfastgh 页面控件（由插件持有）。
    virtual QWidget *page() = 0;

    /// 打开指定仓库（owner/repo 或 GitHub 链接）。
    virtual void openRepository(const QString &fullName) = 0;

    /// 按链接下载文件。返回下载任务 id。
    /// @p savePath 为空时由 qfastgh 弹出保存对话框（无窗口时写入临时目录）。
    /// @p callback 可为空。
    virtual QString downloadUrl(const QString &url, const QString &savePath,
                                const QString &name,
                                DownloadCallback callback = nullptr) = 0;
};

} // namespace qfastgh

Q_DECLARE_INTERFACE(qfastgh::QFastGhInterface, QFASTGHINTERFACE_IID)

#endif // QFASTGHINTERFACE_H
