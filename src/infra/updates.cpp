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

std::optional<Command> install_command(InstallKind kind, const QString& package) {
    switch (kind) {
    case InstallKind::WindowsInstaller:
        return Command{
            QStringLiteral("msiexec.exe"),
            {QStringLiteral("/i"),
             package,
             QStringLiteral("/passive"),
             QStringLiteral("/norestart"),
             QString::fromLatin1(REOPEN_PROPERTY)}};
    case InstallKind::PacmanPackage:
        return Command{
            QStringLiteral("pkexec"),
            {QStringLiteral("pacman"),
             QStringLiteral("-U"),
             QStringLiteral("--noconfirm"),
             package}};
    case InstallKind::Manual:
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace borba::draw::infra
