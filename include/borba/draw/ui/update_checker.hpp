#pragma once

#include <QObject>
#include <QUrl>
#include <optional>

#include "borba/draw/infra/updates.hpp"

class QNetworkAccessManager;
class QNetworkReply;

namespace borba::draw::ui {

/// Where the latest release of BorbaDraw is announced (GitHub API).
inline constexpr auto LATEST_RELEASE_ENDPOINT =
    "https://api.github.com/repos/AF2B/borba-draw/releases/latest";

/// Asks whether a newer BorbaDraw was released and downloads its package. Nothing runs on the
/// interface thread but the bookkeeping: the network works in the background.
class UpdateChecker final : public QObject {
    Q_OBJECT

public:
    /// @param kind how this build was installed
    /// @param running_major the major version running
    /// @param parent the owner
    UpdateChecker(infra::InstallKind kind, int running_major, QObject* parent = nullptr);

    /// Points the checker at another address (tests use a local file).
    /// @param endpoint where the latest release is read
    void set_endpoint(QUrl endpoint);

    /// How this build was installed.
    [[nodiscard]] infra::InstallKind install_kind() const {
        return kind_;
    }

    /// Asks for the latest release; `found` follows when it is newer, `up_to_date` otherwise.
    /// A check already under way is not repeated, and none starts while a package downloads.
    void check();

    /// Whether the package of the newer release is being downloaded.
    [[nodiscard]] bool downloading() const {
        return downloading_;
    }

    /// The newer release found by the last check, if any.
    [[nodiscard]] const std::optional<infra::Release>& available() const {
        return available_;
    }

    /// Downloads the package of the newer release and checks it against its published
    /// SHA-256; `downloaded` or `failed` follows.
    void download();

Q_SIGNALS:
    /// A newer release is available.
    void found();
    /// The latest release is the one running, or older.
    void up_to_date();
    /// Part of the package has arrived.
    /// @param percent how much of it, from 0 to 100
    void download_progress(int percent);
    /// The package is on disk, checked.
    /// @param path where it is
    void downloaded(const QString& path);
    /// The check or the download did not work.
    /// @param reason what went wrong, for the status bar
    void failed(const QString& reason);

private:
    void read_release(QNetworkReply* reply);
    void store_package(QNetworkReply* reply, const infra::ReleaseAsset& asset);

    infra::InstallKind kind_;
    int running_major_;
    QUrl endpoint_;
    QNetworkAccessManager* network_;
    std::optional<infra::Release> available_;
    bool checking_ = false;
    bool downloading_ = false;
};

/// Removes the packages downloaded by earlier updates, which have done their work.
void forget_downloaded_updates();

/// How this build was installed, as the build was configured (BORBADRAW_UPDATE_CHANNEL).
infra::InstallKind built_install_kind();

/// Settings key: whether BorbaDraw looks for a newer release on its own (true by default).
inline constexpr auto AUTOMATIC_CHECKS_KEY = "updates/automatic";

/// Whether BorbaDraw looks for a newer release on its own, at start and every few hours.
bool automatic_update_checks();

/// @param allowed whether BorbaDraw looks for a newer release on its own
void set_automatic_update_checks(bool allowed);

} // namespace borba::draw::ui
