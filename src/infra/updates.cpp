#include "borba/draw/infra/updates.hpp"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace borba::draw::infra {

namespace {

constexpr QLatin1StringView TAG_PREFIX{"v"};
constexpr QLatin1StringView DIGEST_PREFIX{"sha256:"};
constexpr QLatin1StringView WINDOWS_PACKAGE_SUFFIX{"-x64.msi"};
constexpr QLatin1StringView PACMAN_PACKAGE_SUFFIX{"-x86_64.pkg.tar.zst"};
constexpr char16_t VERSION_SEPARATOR = u'.';

/// The suffix of the package a build installs from; nothing for a manual install.
std::optional<QLatin1StringView> package_suffix(InstallKind kind) {
    switch (kind) {
    case InstallKind::WindowsInstaller:
        return WINDOWS_PACKAGE_SUFFIX;
    case InstallKind::PacmanPackage:
        return PACMAN_PACKAGE_SUFFIX;
    case InstallKind::Manual:
        return std::nullopt;
    }
    return std::nullopt;
}

/// Exit codes of msiexec (Windows Installer error codes).
constexpr int MSI_SUCCESS = 0;
constexpr int MSI_USER_EXIT = 1602;
constexpr int MSI_ANOTHER_INSTALL = 1618;
constexpr int MSI_RESTART_STARTED = 1641;
constexpr int MSI_RESTART_REQUIRED = 3010;

/// A Windows path in double quotes, for a command line written out; Windows paths hold no
/// double quote.
QString quoted(const QString& path) {
    return QStringLiteral("\"%1\"").arg(path);
}

/// A PowerShell string literal: single quotes, a single quote inside doubled.
QString literal(const QString& text) {
    QString escaped = text;
    escaped.replace(u'\'', QStringLiteral("''"));
    return QStringLiteral("'%1'").arg(escaped);
}

/// The low byte of a UTF-16 code unit, and how far the high one is shifted.
constexpr char16_t LOW_BYTE = 0xFF;
constexpr unsigned BYTE_BITS = 8;

/// A script as PowerShell's -EncodedCommand takes it: UTF-16 little-endian, in Base64.
QString encoded(const QString& script) {
    QByteArray bytes;
    bytes.reserve(script.size() * 2);
    for (const QChar unit : script) {
        const char16_t code = unit.unicode();
        bytes.append(static_cast<char>(code & LOW_BYTE));
        bytes.append(static_cast<char>(code >> BYTE_BITS));
    }
    return QString::fromLatin1(bytes.toBase64());
}

std::optional<int> whole_number(const QString& text) {
    bool read = false;
    const int number = text.toInt(&read);
    if (!read || text.startsWith(u'+') || text.startsWith(u'-')) {
        return std::nullopt;
    }
    return number;
}

std::optional<ReleaseAsset> package_among(const QJsonArray& assets, QLatin1StringView suffix) {
    for (const auto& value : assets) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value(QLatin1StringView{"name"}).toString();
        if (!name.endsWith(suffix)) {
            continue;
        }
        const QString digest = asset.value(QLatin1StringView{"digest"}).toString();
        return ReleaseAsset{
            name,
            QUrl{asset.value(QLatin1StringView{"browser_download_url"}).toString()},
            digest.startsWith(DIGEST_PREFIX)
                ? std::optional{digest.mid(DIGEST_PREFIX.size()).toLatin1()}
                : std::nullopt};
    }
    return std::nullopt;
}

} // namespace

std::optional<int> major_of_tag(const QString& tag) {
    if (!tag.startsWith(TAG_PREFIX)) {
        return std::nullopt;
    }
    return whole_number(tag.mid(TAG_PREFIX.size()));
}

std::optional<int> major_of_version(const QString& version) {
    return whole_number(version.section(VERSION_SEPARATOR, 0, 0));
}

std::expected<Release, ReleaseError> read_latest_release(const QByteArray& json, InstallKind kind) {
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return std::unexpected(ReleaseError::Malformed);
    }
    const QJsonObject release = document.object();
    const QString tag = release.value(QLatin1StringView{"tag_name"}).toString();
    const std::optional<int> major = major_of_tag(tag);
    if (!major) {
        return std::unexpected(ReleaseError::Untagged);
    }
    const std::optional<QLatin1StringView> suffix = package_suffix(kind);
    return Release{
        *major,
        tag,
        QUrl{release.value(QLatin1StringView{"html_url"}).toString()},
        suffix ? package_among(release.value(QLatin1StringView{"assets"}).toArray(), *suffix)
               : std::nullopt};
}

bool is_newer(const Release& release, int running_major) {
    return release.major > running_major;
}

bool matches_sha256(const QByteArray& bytes, const QByteArray& sha256) {
    const QByteArray actual = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    return actual == sha256.toLower();
}

std::optional<Command> install_command(InstallKind kind, const InstallRequest& request) {
    switch (kind) {
    case InstallKind::WindowsInstaller:
        return Command{
            QStringLiteral("msiexec.exe"),
            {QStringLiteral("/i"),
             quoted(request.package),
             QStringLiteral("/passive"),
             QStringLiteral("/norestart"),
             QString::fromLatin1(UPDATE_PROPERTY),
             QStringLiteral("INSTALLFOLDER=") + quoted(request.folder),
             QStringLiteral("/l*v"),
             quoted(request.log)},
            Quoting::AsWritten};
    case InstallKind::PacmanPackage:
        return Command{
            QStringLiteral("pkexec"),
            {QStringLiteral("pacman"),
             QStringLiteral("-U"),
             QStringLiteral("--noconfirm"),
             request.package}};
    case InstallKind::Manual:
        return std::nullopt;
    }
    return std::nullopt;
}

Command reopen_command(const ReopenRequest& request) {
    // The handle is taken at once: PowerShell gives no exit code for a process it did not start
    // unless it holds one before the process ends. An installer already gone leaves no code.
    const QString script =
        QStringLiteral(
            "$code = ''\n"
            "try {\n"
            "  $installer = Get-Process -Id %1 -ErrorAction Stop\n"
            "  $null = $installer.Handle\n"
            "  $installer.WaitForExit()\n"
            "  $code = $installer.ExitCode\n"
            "} catch {}\n"
            "try { Set-Content -LiteralPath %2 -Value $code -Encoding Ascii } catch {}\n"
            "Start-Process -FilePath %3\n")
            .arg(
                QString::number(request.installer),
                literal(request.result),
                literal(request.program));
    return Command{
        QStringLiteral("powershell.exe"),
        {QStringLiteral("-NoProfile"),
         QStringLiteral("-NonInteractive"),
         QStringLiteral("-WindowStyle"),
         QStringLiteral("Hidden"),
         QStringLiteral("-EncodedCommand"),
         encoded(script)}};
}

InstallOutcome outcome_of_installer(int code) {
    switch (code) {
    case MSI_SUCCESS:
        return InstallOutcome::Installed;
    case MSI_RESTART_REQUIRED:
    case MSI_RESTART_STARTED:
        return InstallOutcome::RestartNeeded;
    case MSI_USER_EXIT:
        return InstallOutcome::Cancelled;
    case MSI_ANOTHER_INSTALL:
        return InstallOutcome::Busy;
    default:
        return InstallOutcome::Failed;
    }
}

} // namespace borba::draw::infra
