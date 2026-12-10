#include "borba/draw/ui/update_checker.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>

namespace borba::draw::ui {

namespace {

/// A check that has not answered by then is given up.
constexpr int CHECK_TIMEOUT_MS = 15'000;
/// A download that stalls this long is given up.
constexpr int DOWNLOAD_TIMEOUT_MS = 120'000;
constexpr qint64 WHOLE_PERCENT = 100;
constexpr auto DOWNLOAD_FOLDER = "BorbaDraw-update";
constexpr auto ACCEPT_HEADER = "Accept";
constexpr auto GITHUB_JSON = "application/vnd.github+json";

QDir download_folder() {
    return QDir{QDir{QStandardPaths::writableLocation(QStandardPaths::TempLocation)}.filePath(
        QString::fromLatin1(DOWNLOAD_FOLDER))};
}

QNetworkRequest request_to(const QUrl& url, int timeout_ms) {
    QNetworkRequest request{url};
    request.setRawHeader(ACCEPT_HEADER, GITHUB_JSON);
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("BorbaDraw/%1").arg(QCoreApplication::applicationVersion()));
    request.setTransferTimeout(timeout_ms);
    return request;
}

} // namespace

void forget_downloaded_updates() {
    QDir folder = download_folder();
    if (folder.exists()) {
        folder.removeRecursively();
    }
}

infra::InstallKind built_install_kind() {
#ifdef BORBADRAW_UPDATE_CHANNEL_MSI
    return infra::InstallKind::WindowsInstaller;
#elifdef BORBADRAW_UPDATE_CHANNEL_PACMAN
    return infra::InstallKind::PacmanPackage;
#else
    return infra::InstallKind::Manual;
#endif
}

UpdateChecker::UpdateChecker(infra::InstallKind kind, int running_major, QObject* parent)
    : QObject(parent)
    , kind_(kind)
    , running_major_(running_major)
    , endpoint_(QString::fromLatin1(LATEST_RELEASE_ENDPOINT))
    , network_(new QNetworkAccessManager{this}) {}

void UpdateChecker::set_endpoint(QUrl endpoint) {
    endpoint_ = std::move(endpoint);
}

void UpdateChecker::check() {
    if (checking_ || downloading_) {
        return;
    }
    checking_ = true;
    QNetworkReply* reply = network_->get(request_to(endpoint_, CHECK_TIMEOUT_MS));
    connect(reply, &QNetworkReply::finished, this, [this, reply] { read_release(reply); });
}

void UpdateChecker::read_release(QNetworkReply* reply) {
    reply->deleteLater();
    checking_ = false;
    if (reply->error() != QNetworkReply::NoError) {
        Q_EMIT failed(tr("Could not reach the update server."));
        return;
    }
    const auto release = infra::read_latest_release(reply->readAll(), kind_);
    if (!release) {
        Q_EMIT failed(tr("The update server gave an unexpected answer."));
        return;
    }
    if (!infra::is_newer(*release, running_major_)) {
        available_.reset();
        Q_EMIT up_to_date();
        return;
    }
    available_ = *release;
    Q_EMIT found();
}

void UpdateChecker::download() {
    if (downloading_ || !available_) {
        return;
    }
    if (!available_->package) {
        Q_EMIT failed(tr("This release has no installer for this computer."));
        return;
    }
    const infra::ReleaseAsset asset = *available_->package;
    // The package comes the way the announcement came (HTTPS from GitHub), never another way.
    if (asset.download.scheme() != endpoint_.scheme()) {
        Q_EMIT failed(tr("The update server gave an unexpected answer."));
        return;
    }
    downloading_ = true;
    QNetworkReply* reply = network_->get(request_to(asset.download, DOWNLOAD_TIMEOUT_MS));
    // The size is unknown (-1, or 0) until the server tells it: no percentage until then.
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0) {
            Q_EMIT download_progress(static_cast<int>(received * WHOLE_PERCENT / total));
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, asset] {
        store_package(reply, asset);
    });
}

void UpdateChecker::store_package(QNetworkReply* reply, const infra::ReleaseAsset& asset) {
    reply->deleteLater();
    downloading_ = false;
    if (reply->error() != QNetworkReply::NoError) {
        Q_EMIT failed(tr("The update could not be downloaded."));
        return;
    }
    const QByteArray bytes = reply->readAll();
    if (asset.sha256 && !infra::matches_sha256(bytes, *asset.sha256)) {
        Q_EMIT failed(tr("The downloaded update is damaged; try again later."));
        return;
    }
    // Only the file name of the asset is used: it never picks the folder.
    const QString name = QFileInfo{asset.name}.fileName();
    const QDir folder = download_folder();
    QSaveFile file{folder.filePath(name)};
    const bool saved = !name.isEmpty() && folder.mkpath(QStringLiteral(".")) &&
                       file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() &&
                       file.commit();
    if (!saved) {
        Q_EMIT failed(tr("The update could not be saved."));
        return;
    }
    Q_EMIT downloaded(file.fileName());
}

} // namespace borba::draw::ui
