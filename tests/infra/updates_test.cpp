#include <QCryptographicHash>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/updates.hpp"

using namespace borba::draw;
using infra::InstallKind;

namespace {

/// The shape of GitHub's answer for a release, with synthetic names and digests.
QByteArray release_json(const QString& tag, const QString& msi_digest) {
    return QStringLiteral(R"({
  "tag_name": "%1",
  "html_url": "https://github.com/AF2B/borba-draw/releases/tag/%1",
  "assets": [
    {"name": "BorbaDraw-%1-windows-x64.zip",
     "browser_download_url": "https://example.test/zip", "digest": "sha256:00"},
    {"name": "BorbaDraw-5.0.0-x64.msi",
     "browser_download_url": "https://example.test/msi", "digest": "%2"},
    {"name": "borba-draw-5.0.0-1-x86_64.pkg.tar.zst",
     "browser_download_url": "https://example.test/pkg"}
  ]
})")
        .arg(tag, msi_digest)
        .toUtf8();
}

} // namespace

TEST_CASE("release tags carry the major version alone", "[updates]") {
    REQUIRE(infra::major_of_tag(QStringLiteral("v5")) == 5);
    REQUIRE(infra::major_of_tag(QStringLiteral("v12")) == 12);
    REQUIRE_FALSE(infra::major_of_tag(QStringLiteral("5")));
    REQUIRE_FALSE(infra::major_of_tag(QStringLiteral("v5.1")));
    REQUIRE_FALSE(infra::major_of_tag(QStringLiteral("v")));
    REQUIRE_FALSE(infra::major_of_tag(QStringLiteral("v-1")));
    REQUIRE_FALSE(infra::major_of_tag(QStringLiteral("beta")));
    REQUIRE(infra::major_of_version(QStringLiteral("4.0.0")) == 4);
    REQUIRE_FALSE(infra::major_of_version(QStringLiteral("dev")));
}

TEST_CASE("the latest release picks the package of the install", "[updates]") {
    const QByteArray json = release_json(QStringLiteral("v5"), QStringLiteral("sha256:AbC123"));

    const auto windows = infra::read_latest_release(json, InstallKind::WindowsInstaller);
    REQUIRE(windows);
    REQUIRE(windows->major == 5);
    REQUIRE(windows->tag == QStringLiteral("v5"));
    REQUIRE(windows->page.toString().endsWith(QStringLiteral("/releases/tag/v5")));
    REQUIRE(windows->package);
    REQUIRE(windows->package->name == QStringLiteral("BorbaDraw-5.0.0-x64.msi"));
    REQUIRE(windows->package->download == QUrl{QStringLiteral("https://example.test/msi")});
    REQUIRE(windows->package->sha256 == QByteArray{"AbC123"});

    const auto arch = infra::read_latest_release(json, InstallKind::PacmanPackage);
    REQUIRE(arch);
    REQUIRE(arch->package);
    REQUIRE(arch->package->download == QUrl{QStringLiteral("https://example.test/pkg")});
    REQUIRE_FALSE(arch->package->sha256);

    const auto manual = infra::read_latest_release(json, InstallKind::Manual);
    REQUIRE(manual);
    REQUIRE_FALSE(manual->package);
}

TEST_CASE("answers that are not a vN release are refused", "[updates]") {
    REQUIRE(
        infra::read_latest_release("not json", InstallKind::Manual).error() ==
        infra::ReleaseError::Malformed);
    REQUIRE(
        infra::read_latest_release("[]", InstallKind::Manual).error() ==
        infra::ReleaseError::Malformed);
    REQUIRE(
        infra::read_latest_release(release_json(QStringLiteral("nightly"), {}), InstallKind::Manual)
            .error() == infra::ReleaseError::Untagged);
}

TEST_CASE("only a higher major version is an update", "[updates]") {
    const infra::Release release{5, QStringLiteral("v5"), {}, std::nullopt};
    REQUIRE(infra::is_newer(release, 4));
    REQUIRE_FALSE(infra::is_newer(release, 5));
    REQUIRE_FALSE(infra::is_newer(release, 6));
}

TEST_CASE("a download matches its published digest only", "[updates]") {
    const QByteArray bytes{"synthetic package bytes"};
    const QByteArray digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    REQUIRE(infra::matches_sha256(bytes, digest));
    REQUIRE(infra::matches_sha256(bytes, digest.toUpper()));
    REQUIRE_FALSE(infra::matches_sha256(bytes + "!", digest));
}

TEST_CASE("each install updates through its own installer", "[updates]") {
    const QString package = QStringLiteral("C:/Temp/Borba Draw/BorbaDraw-5.0.0-x64.msi");
    const auto msi = infra::install_command(InstallKind::WindowsInstaller, package);
    REQUIRE(msi);
    REQUIRE(msi->program == QStringLiteral("msiexec.exe"));
    REQUIRE(msi->arguments.contains(package));
    REQUIRE(msi->arguments.contains(QStringLiteral("/passive")));
    REQUIRE(msi->arguments.contains(QString::fromLatin1(infra::REOPEN_PROPERTY)));

    const auto pacman = infra::install_command(InstallKind::PacmanPackage, package);
    REQUIRE(pacman);
    REQUIRE(pacman->program == QStringLiteral("pkexec"));
    REQUIRE(pacman->arguments.last() == package);

    REQUIRE_FALSE(infra::install_command(InstallKind::Manual, package));
}
