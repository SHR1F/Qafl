/*
 *  Copyright (C) 2025 KeePassXC Team <team@keepassxc.org>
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

#include "NativeMessageInstaller.h"
#include "BrowserSettings.h"
#include "config-keepassx.h"
#include "core/Config.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

using namespace BrowserShared;

namespace
{
    const QString HOST_NAME = QStringLiteral("org.keepassxc.keepassxc_browser");
    const QString QAFL_HOST_NAME = QStringLiteral("com.qafl.browser");
    const QStringList ALLOWED_EXTENSIONS = QStringList() << QStringLiteral("keepassxc-browser@keepassxc.org");
    const QStringList QAFL_ALLOWED_ORIGINS =
        QStringList() << QStringLiteral("chrome-extension://gdnodhclpbldnmepjfikjbghfkcnkpnn/");
    const QStringList ALLOWED_ORIGINS = QStringList()
                                        << QStringLiteral("chrome-extension://pdffhmdngciaglkoonimfcmckehcpafo/")
                                        << QStringLiteral("chrome-extension://oboonakemofpalcgghocfoadofidjkkk/")
                                        << QStringLiteral("chrome-extension://gdnodhclpbldnmepjfikjbghfkcnkpnn/"); // QAFL-HOOK: Qafl Browser MV3 extension
#if defined(Q_OS_MACOS)
    const QString TARGET_DIR_CHROME = QStringLiteral("/Library/Application Support/Google/Chrome/NativeMessagingHosts");
    const QString TARGET_DIR_CHROMIUM = QStringLiteral("/Library/Application Support/Chromium/NativeMessagingHosts");
    const QString TARGET_DIR_FIREFOX = QStringLiteral("/Library/Application Support/Mozilla/NativeMessagingHosts");
    const QString TARGET_DIR_VIVALDI = QStringLiteral("/Library/Application Support/Vivaldi/NativeMessagingHosts");
    const QString TARGET_DIR_TOR_BROWSER =
        QStringLiteral("/Library/Application Support/TorBrowser-Data/Browser/Mozilla/NativeMessagingHosts");
    const QString TARGET_DIR_BRAVE =
        QStringLiteral("/Library/Application Support/BraveSoftware/Brave-Browser/NativeMessagingHosts");
    const QString TARGET_DIR_EDGE = QStringLiteral("/Library/Application Support/Microsoft Edge/NativeMessagingHosts");
#elif defined(Q_OS_WIN)
    const QString TARGET_DIR_CHROME = QStringLiteral(
        "HKEY_CURRENT_USER\\Software\\Google\\Chrome\\NativeMessagingHosts\\org.keepassxc.keepassxc_browser");
    const QString TARGET_DIR_CHROMIUM =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Chromium\\NativeMessagingHosts\\org.keepassxc.keepassxc_browser");
    const QString TARGET_DIR_FIREFOX =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Mozilla\\NativeMessagingHosts\\org.keepassxc.keepassxc_browser");
    const QString TARGET_DIR_VIVALDI = TARGET_DIR_CHROME;
    const QString TARGET_DIR_TOR_BROWSER = TARGET_DIR_FIREFOX;
    const QString TARGET_DIR_BRAVE = TARGET_DIR_CHROME;
    const QString TARGET_DIR_EDGE = QStringLiteral(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Edge\\NativeMessagingHosts\\org.keepassxc.keepassxc_browser");
    const QString QAFL_TARGET_DIR_CHROME = QStringLiteral(
        "HKEY_CURRENT_USER\\Software\\Google\\Chrome\\NativeMessagingHosts\\com.qafl.browser");
    const QString QAFL_TARGET_DIR_CHROMIUM =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Chromium\\NativeMessagingHosts\\com.qafl.browser");
    const QString QAFL_TARGET_DIR_FIREFOX =
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Mozilla\\NativeMessagingHosts\\com.qafl.browser");
    const QString QAFL_TARGET_DIR_VIVALDI = QAFL_TARGET_DIR_CHROME;
    const QString QAFL_TARGET_DIR_TOR_BROWSER = QAFL_TARGET_DIR_FIREFOX;
    const QString QAFL_TARGET_DIR_BRAVE = QAFL_TARGET_DIR_CHROME;
    const QString QAFL_TARGET_DIR_EDGE = QStringLiteral(
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.qafl.browser");
#else
    const QString TARGET_DIR_CHROME = QStringLiteral("/google-chrome/NativeMessagingHosts");
    const QString TARGET_DIR_CHROMIUM = QStringLiteral("/chromium/NativeMessagingHosts");
    const QString TARGET_DIR_FIREFOX = QStringLiteral("/.mozilla/native-messaging-hosts");
    const QString TARGET_DIR_VIVALDI = QStringLiteral("/vivaldi/NativeMessagingHosts");
    const QString TARGET_DIR_TOR_BROWSER = QStringLiteral(
        "/torbrowser/tbb/x86_64/tor-browser/Browser/TorBrowser/Data/Browser/.mozilla/native-messaging-hosts");
    const QString TARGET_DIR_BRAVE = QStringLiteral("/BraveSoftware/Brave-Browser/NativeMessagingHosts");
    const QString TARGET_DIR_EDGE = QStringLiteral("/microsoft-edge/NativeMessagingHosts");
#endif

    // QAFL-HOOK: a test run must never rewrite the owner's real browser registrations.
    // ctest sets QAFL_NATIVE_MESSAGING_TEST_ROOT for every test. When it is set, registry
    // keys move under HKCU\Software\QaflTests\ and manifest files under that folder.
    // A test binary started by hand (outside ctest) has no such variable, so any executable
    // whose name starts with "test" is treated as a test run and redirected to a temp folder.
    QString nativeMessagingTestRoot()
    {
        const auto root = qEnvironmentVariable("QAFL_NATIVE_MESSAGING_TEST_ROOT");
        if (!root.isEmpty()) {
            return root;
        }
        static const bool isTestBinary = QFileInfo(QCoreApplication::applicationFilePath())
                                             .baseName()
                                             .startsWith(QStringLiteral("test"), Qt::CaseInsensitive);
        return isTestBinary ? QDir::tempPath() + QStringLiteral("/qafl-native-messaging-tests") : QString();
    }

    QString redirectRegistryForTests(const QString& key)
    {
        static const QString softwareKey = QStringLiteral("HKEY_CURRENT_USER\\Software\\");
        if (nativeMessagingTestRoot().isEmpty() || !key.startsWith(softwareKey)) {
            return key;
        }
        return softwareKey + QStringLiteral("QaflTests\\") + key.mid(softwareKey.size());
    }

    QString redirectFileForTests(const QString& path)
    {
        const QString root = nativeMessagingTestRoot();
        if (root.isEmpty() || path.isEmpty()) {
            return path;
        }
        QString relative = QDir::fromNativeSeparators(path);
        relative.remove(QLatin1Char(':'));
        while (relative.startsWith(QLatin1Char('/'))) {
            relative.remove(0, 1);
        }
        return QDir(root).filePath(relative);
    }
} // namespace

/**
 * Checks if the selected browser has native messaging host properly installed
 *
 * @param browser Selected browser
 * @return bool Script is installed correctly
 */
bool NativeMessageInstaller::isBrowserEnabled(SupportedBrowsers browser)
{
#ifdef Q_OS_WIN
    QSettings settings(getTargetPath(browser), QSettings::NativeFormat);
    return !settings.value("Default").isNull();
#else
    return QFile::exists(getNativeMessagePath(browser));
#endif
}

/**
 * Installs native messaging JSON script for the selected browser
 *
 * @param browser Selected browser
 * @param enabled Is browser integration enabled
 */
void NativeMessageInstaller::setBrowserEnabled(SupportedBrowsers browser, bool enabled)
{
    if (enabled) {
#ifdef Q_OS_WIN
        // Create registry keys for both the legacy and Qafl host names
        QSettings settings(getTargetPath(browser), QSettings::NativeFormat);
        settings.setValue("Default", getNativeMessagePath(browser));
        QSettings qaflSettings(getQaflTargetPath(browser), QSettings::NativeFormat);
        qaflSettings.setValue("Default", getQaflNativeMessagePath(browser));
#endif
        // Always create the script files
        const bool legacyOk = createNativeMessageFile(browser, HOST_NAME);
        const bool qaflOk = createQaflNativeMessageFile(browser);
        if (!legacyOk || !qaflOk) {
            QMessageBox::critical(
                nullptr,
                QObject::tr("Browser Plugin Failure"),
                QObject::tr("Could not save the native messaging script file for %1.").arg(getBrowserName(browser)),
                QMessageBox::Ok);
        }
    } else {
        // Remove the script files
        QFile::remove(getNativeMessagePath(browser));
        QFile::remove(getQaflNativeMessagePath(browser));
#ifdef Q_OS_WIN
        // Remove the registry entries
        QSettings settings(getTargetPath(browser), QSettings::NativeFormat);
        settings.remove("Default");
        QSettings qaflSettings(getQaflTargetPath(browser), QSettings::NativeFormat);
        qaflSettings.remove("Default");
#endif
    }
}

/**
 * Updates the paths to native messaging host for each browser that has been enabled
 */
void NativeMessageInstaller::updateBinaryPaths()
{
    for (int i = 0; i < SupportedBrowsers::MAX_SUPPORTED; ++i) {
        if (isBrowserEnabled(static_cast<SupportedBrowsers>(i))) {
            setBrowserEnabled(static_cast<SupportedBrowsers>(i), true);
        }
    }
}

/**
 * Returns the target path for each browser. Windows uses a registry path instead of a file path
 *
 * @param browser Selected browser
 * @return QString Current target path for the selected browser
 */
QString NativeMessageInstaller::getTargetPath(SupportedBrowsers browser) const
{
    return redirectRegistryForTests(getRealTargetPath(browser));
}

QString NativeMessageInstaller::getRealTargetPath(SupportedBrowsers browser) const
{
    switch (browser) {
    case SupportedBrowsers::CHROME:
        return TARGET_DIR_CHROME;
    case SupportedBrowsers::CHROMIUM:
        return TARGET_DIR_CHROMIUM;
    case SupportedBrowsers::FIREFOX:
        return TARGET_DIR_FIREFOX;
    case SupportedBrowsers::VIVALDI:
        return TARGET_DIR_VIVALDI;
    case SupportedBrowsers::TOR_BROWSER:
        return TARGET_DIR_TOR_BROWSER;
    case SupportedBrowsers::BRAVE:
        return TARGET_DIR_BRAVE;
    case SupportedBrowsers::EDGE:
        return TARGET_DIR_EDGE;
    case SupportedBrowsers::CUSTOM:
        return browserSettings()->customBrowserLocation();
    default:
        return {};
    }
}

QString NativeMessageInstaller::getQaflTargetPath(SupportedBrowsers browser) const
{
#ifdef Q_OS_WIN
    return redirectRegistryForTests(getRealQaflTargetPath(browser));
#else
    return getTargetPath(browser);
#endif
}

QString NativeMessageInstaller::getRealQaflTargetPath(SupportedBrowsers browser) const
{
#ifdef Q_OS_WIN
    switch (browser) {
    case SupportedBrowsers::CHROME:
        return QAFL_TARGET_DIR_CHROME;
    case SupportedBrowsers::CHROMIUM:
        return QAFL_TARGET_DIR_CHROMIUM;
    case SupportedBrowsers::FIREFOX:
        return QAFL_TARGET_DIR_FIREFOX;
    case SupportedBrowsers::VIVALDI:
        return QAFL_TARGET_DIR_VIVALDI;
    case SupportedBrowsers::TOR_BROWSER:
        return QAFL_TARGET_DIR_TOR_BROWSER;
    case SupportedBrowsers::BRAVE:
        return QAFL_TARGET_DIR_BRAVE;
    case SupportedBrowsers::EDGE:
        return QAFL_TARGET_DIR_EDGE;
    case SupportedBrowsers::CUSTOM:
        return browserSettings()->customBrowserLocation();
    default:
        return {};
    }
#else
    return getRealTargetPath(browser);
#endif
}

/**
 * Returns the browser name
 * Needed for Windows to separate Chromium- or Firefox-based scripts
 *
 * @param browser Selected browser
 * @return QString Name of the selected browser
 */
QString NativeMessageInstaller::getBrowserName(SupportedBrowsers browser) const
{
    switch (browser) {
    case SupportedBrowsers::CHROME:
        return QStringLiteral("chrome");
    case SupportedBrowsers::CHROMIUM:
        return QStringLiteral("chromium");
    case SupportedBrowsers::FIREFOX:
        return QStringLiteral("firefox");
    case SupportedBrowsers::VIVALDI:
        return QStringLiteral("vivaldi");
    case SupportedBrowsers::TOR_BROWSER:
        return QStringLiteral("tor-browser");
    case SupportedBrowsers::BRAVE:
        return QStringLiteral("brave");
    case SupportedBrowsers::EDGE:
        return QStringLiteral("edge");
    case SupportedBrowsers::CUSTOM:
        return QStringLiteral("custom");
    default:
        return {};
    }
}

/**
 * Returns the path of native messaging JSON script for the selected browser
 *
 * @param browser Selected browser
 * @return QString JSON script path for the selected browser
 */
QString NativeMessageInstaller::getNativeMessagePath(SupportedBrowsers browser) const
{
    return redirectFileForTests(getRealNativeMessagePath(browser));
}

QString NativeMessageInstaller::getRealNativeMessagePath(SupportedBrowsers browser) const
{
    QString basePath;
#if defined(Q_OS_WIN)
    // If portable settings file exists save the JSON scripts to the application folder
    if (Config::isPortable()) {
        basePath = Config::portableConfigDir();
    } else {
        basePath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    }
    return QStringLiteral("%1/%2_%3.json").arg(basePath, HOST_NAME, getBrowserName(browser));
#elif defined(KEEPASSXC_DIST_FLATPAK)
    // Flatpak sandboxes do not have access to the XDG_DATA_HOME and XDG_CONFIG_HOME variables
    // defined in the host, so we must hardcode them here.
    if (browser == SupportedBrowsers::TOR_BROWSER) {
        basePath = QDir::homePath() + "/.local/share";
    } else if (browser == SupportedBrowsers::FIREFOX) {
        basePath = QDir::homePath();
    } else {
        basePath = QDir::homePath() + "/.config";
    }
#elif defined(KEEPASSXC_DIST_SNAP)
    // Same as Flatpak above, with the exception that Snap also redefines $HOME
    // Therefore we must explicitly reference $SNAP_REAL_HOME
    if (browser == SupportedBrowsers::TOR_BROWSER) {
        basePath = qEnvironmentVariable("SNAP_REAL_HOME") + "/.local/share";
    } else if (browser == SupportedBrowsers::FIREFOX) {
        basePath = qEnvironmentVariable("SNAP_REAL_HOME");
    } else {
        basePath = qEnvironmentVariable("SNAP_REAL_HOME") + "/.config";
    }
#elif defined(Q_OS_LINUX) || (defined(Q_OS_UNIX) && !defined(Q_OS_MACOS))
    if (browser == SupportedBrowsers::TOR_BROWSER) {
        basePath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    } else if (browser == SupportedBrowsers::FIREFOX) {
        basePath = QDir::homePath();
    } else {
        basePath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    }
#else
    basePath = QDir::homePath();
#endif
    if (browser == SupportedBrowsers::CUSTOM) {
        return QString("%1/%2.json").arg(getRealTargetPath(browser), HOST_NAME);
    }

    return QStringLiteral("%1%2/%3.json").arg(basePath, getRealTargetPath(browser), HOST_NAME);
}

QString NativeMessageInstaller::getQaflNativeMessagePath(SupportedBrowsers browser) const
{
    return qaflManifestPath(getNativeMessagePath(browser));
}

/**
 * The Qafl manifest sits beside the legacy one, named after the Qafl host.
 * Only the file name is rewritten: on Windows it is "<host>_<browser>.json", elsewhere "<host>.json".
 */
QString NativeMessageInstaller::qaflManifestPath(const QString& legacyManifestPath)
{
    const QFileInfo legacy(legacyManifestPath);
    QString fileName = legacy.fileName();
    fileName.replace(HOST_NAME, QAFL_HOST_NAME);
    return QStringLiteral("%1/%2").arg(legacy.path(), fileName);
}

#ifdef KEEPASSXC_DIST_FLATPAK
/** Constructs a host accessible proxy path for use with flatpak
 *
 * @return path Path to host accessible wrapper script (org.keepassxc.KeePassXC)
 */
QString constructFlatpakPath()
{
    // Find and extract the host flatpak data directory (in /var)
    QString path;
    QSettings settings("/.flatpak-info", QSettings::IniFormat);
    settings.beginGroup("Instance");
    QString appPath = settings.value("app-path").toString();

    QRegularExpression re("^((?:/[\\.\\w-]*)+)+/app");
    QRegularExpressionMatch match = re.match(appPath);
    if (match.hasMatch()) {
        // Construct a proxy path that should work with all flatpak installations
        path = match.captured(1) + "/exports/bin/" + "org.keepassxc.KeePassXC";
    } else {
        // Fallback to the most common and default flatpak installation path
        path = "/var/lib/flatpak/exports/bin/org.keepassxc.KeePassXC";
    }
    settings.endGroup();

    return path;
}
#endif

/**
 * Returns the effective proxy path used to build the native messaging JSON script
 */
QString NativeMessageInstaller::getProxyPath() const
{
    QString result;
    if (browserSettings()->useCustomProxy()) {
        result = browserSettings()->customProxyLocation();
    } else {
        result = getInstalledProxyPath();
    }
    return result;
}

/**
 * Returns the original proxy path at the time of installation
 */
QString NativeMessageInstaller::getInstalledProxyPath() const
{
    QString path;
#if defined(KEEPASSXC_DIST_APPIMAGE)
    path = QProcessEnvironment::systemEnvironment().value("APPIMAGE");
#elif defined(KEEPASSXC_DIST_FLATPAK)
    path = constructFlatpakPath();
#elif defined(KEEPASSXC_DIST_SNAP)
    path = "/snap/bin/keepassxc.proxy";
#else
    path = QCoreApplication::applicationDirPath() + QStringLiteral("/keepassxc-proxy");
#ifdef Q_OS_WIN
    path.append(QStringLiteral(".exe"));
#endif // #ifdef Q_OS_WIN

#endif // #ifdef KEEPASSXC_DIST_APPIMAGE
    return QDir::toNativeSeparators(path);
}

/**
 * Constructs the JSON script file used with native messaging
 *
 * @param browser Browser (Chromium- and Firefox-based browsers need a different parameters for the script)
 * @param location Custom proxy location
 * @return script The JSON script file
 */
QJsonObject NativeMessageInstaller::buildHostManifest(const QString& hostName,
                                                       const QString& proxyPath,
                                                       bool firefoxBased,
                                                       const QString& customExtensionId)
{
    QJsonObject script;
    script["name"] = hostName;
    script["description"] = QStringLiteral("KeePassXC integration with native messaging support");
    script["path"] = proxyPath;
    script["type"] = QStringLiteral("stdio");

    QJsonArray arr;
    if (firefoxBased) {
        for (const QString& extension : ALLOWED_EXTENSIONS) {
            arr.append(extension);
        }
        script["allowed_extensions"] = arr;
    } else if (hostName == QAFL_HOST_NAME) {
        for (const QString& origin : QAFL_ALLOWED_ORIGINS) {
            arr.append(origin);
        }
#ifdef QT_DEBUG
        if (!customExtensionId.isEmpty()) {
            arr.append(QString("chrome-extension://%1/").arg(customExtensionId));
        }
#else
        Q_UNUSED(customExtensionId)
#endif
        script["allowed_origins"] = arr;
    } else {
        for (const QString& origin : ALLOWED_ORIGINS) {
            arr.append(origin);
        }
#ifdef QT_DEBUG
        if (!customExtensionId.isEmpty()) {
            arr.append(QString("chrome-extension://%1/").arg(customExtensionId));
        }
#else
        Q_UNUSED(customExtensionId)
#endif
        script["allowed_origins"] = arr;
    }

    return script;
}

QJsonObject NativeMessageInstaller::constructFile(SupportedBrowsers browser)
{
    const bool firefoxBased = browser == SupportedBrowsers::FIREFOX || browser == SupportedBrowsers::TOR_BROWSER
        || (browser == SupportedBrowsers::CUSTOM
            && browserSettings()->customBrowserType() == SupportedBrowsers::FIREFOX);
#ifdef QT_DEBUG
    const QString customId = browserSettings()->customExtensionId();
#else
    const QString customId;
#endif
    return buildHostManifest(HOST_NAME, getProxyPath(), firefoxBased, customId);
}

QJsonObject NativeMessageInstaller::constructQaflFile(SupportedBrowsers browser)
{
    const bool firefoxBased = browser == SupportedBrowsers::FIREFOX || browser == SupportedBrowsers::TOR_BROWSER
        || (browser == SupportedBrowsers::CUSTOM
            && browserSettings()->customBrowserType() == SupportedBrowsers::FIREFOX);
#ifdef QT_DEBUG
    const QString customId = browserSettings()->customExtensionId();
#else
    const QString customId;
#endif
    return buildHostManifest(QAFL_HOST_NAME, getProxyPath(), firefoxBased, customId);
}

/**
 * Saves a JSON script file
 *
 * @param browser Selected browser
 * @param script JSON native messaging script object
 * @return bool Write succeeds
 */
bool NativeMessageInstaller::createNativeMessageFile(SupportedBrowsers browser, const QString& hostName)
{
    const bool qafl = hostName == QAFL_HOST_NAME;
    auto path = qafl ? getQaflNativeMessagePath(browser) : getNativeMessagePath(browser);
    const QJsonObject expected = qafl ? constructQaflFile(browser) : constructFile(browser);

    // Make the parent directory path if necessary
    QDir().mkpath(QFileInfo(path).absolutePath());

    QFile scriptFile(path);
    if (!scriptFile.open(QIODevice::WriteOnly)) {
        if (!scriptFile.open(QIODevice::ReadOnly)) {
            qWarning() << "Browser Plugin: Failed to open native message file at " << scriptFile.fileName();
            qWarning() << scriptFile.errorString();
            return false;
        }

        // We failed to write to `scriptFile`, but we can read it, so we assume that it's a read-only file.
        // Consider success if the read-only file already contains the content we would have written.
        QJsonDocument expectedDoc(expected);
        QJsonDocument actualDoc = QJsonDocument::fromJson(scriptFile.readAll());

        if (expectedDoc != actualDoc) {
            qWarning() << "Browser Plugin: Unexpected (read-only) native message file at " << scriptFile.fileName();
            qWarning() << "Expected contents: " << expectedDoc;
            return false;
        }
    } else {
        QJsonDocument doc(expected);
        if (scriptFile.write(doc.toJson()) < 0) {
            qWarning() << "Browser Plugin: Failed to write native message file at " << scriptFile.fileName();
            qWarning() << scriptFile.errorString();
            return false;
        }
    }

    return true;
}

bool NativeMessageInstaller::createQaflNativeMessageFile(SupportedBrowsers browser)
{
    return createNativeMessageFile(browser, QAFL_HOST_NAME);
}
