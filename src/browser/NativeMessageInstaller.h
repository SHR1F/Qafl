/*
 *  Copyright (C) 2017 Sami Vänttinen <sami.vanttinen@protonmail.com>
 *  Copyright (C) 2017 KeePassXC Team <team@keepassxc.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef NATIVEMESSAGEINSTALLER_H
#define NATIVEMESSAGEINSTALLER_H

#include "BrowserShared.h"
#include <QtGlobal>

class QJsonObject;

class NativeMessageInstaller
{
public:
    NativeMessageInstaller() = default;

    void setBrowserEnabled(BrowserShared::SupportedBrowsers browser, bool enabled);
    bool isBrowserEnabled(BrowserShared::SupportedBrowsers browser);

    QString getProxyPath() const;
    QString getInstalledProxyPath() const;
    void updateBinaryPaths();

    // Builds the native messaging manifest for a host name. The Qafl host
    // (com.qafl.browser) is restricted to the Qafl extension origin only;
    // the legacy host keeps its existing allowed origins for the official
    // KeePassXC-Browser extension. Exposed for tests.
    static QString qaflManifestPath(const QString& legacyManifestPath);
    static QJsonObject buildHostManifest(const QString& hostName,
                                         const QString& proxyPath,
                                         bool firefoxBased,
                                         const QString& customExtensionId = {});

private:
    QString getTargetPath(BrowserShared::SupportedBrowsers browser) const;
    QString getQaflTargetPath(BrowserShared::SupportedBrowsers browser) const;
    QString getBrowserName(BrowserShared::SupportedBrowsers browser) const;
    QString getNativeMessagePath(BrowserShared::SupportedBrowsers browser) const;
    // QAFL-HOOK: unredirected locations; the getters above move them aside in tests.
    QString getRealTargetPath(BrowserShared::SupportedBrowsers browser) const;
    QString getRealQaflTargetPath(BrowserShared::SupportedBrowsers browser) const;
    QString getRealNativeMessagePath(BrowserShared::SupportedBrowsers browser) const;
    QString getQaflNativeMessagePath(BrowserShared::SupportedBrowsers browser) const;
    QJsonObject constructFile(BrowserShared::SupportedBrowsers browser);
    QJsonObject constructQaflFile(BrowserShared::SupportedBrowsers browser);
    bool createNativeMessageFile(BrowserShared::SupportedBrowsers browser, const QString& hostName);
    bool createQaflNativeMessageFile(BrowserShared::SupportedBrowsers browser);

    friend class TestBrowser;

    Q_DISABLE_COPY(NativeMessageInstaller);
};

#endif // NATIVEMESSAGEINSTALLER_H
