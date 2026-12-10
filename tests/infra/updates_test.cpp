#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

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
    const infra::InstallRequest request{
        QStringLiteral(R"(C:\Temp\Borba Draw\BorbaDraw-5.0.0-x64.msi)"),
        QStringLiteral(R"(D:\Apps\Borba Draw)"),
        QStringLiteral(R"(C:\Users\Someone\AppData\update\install.log)")};
    const auto msi = infra::install_command(InstallKind::WindowsInstaller, request);
    REQUIRE(msi);
    REQUIRE(msi->program == QStringLiteral("msiexec.exe"));
    REQUIRE(msi->quoting == infra::Quoting::AsWritten);
    // Written out as msiexec reads them: paths in double quotes, the property's value quoted.
    const QString line = msi->arguments.join(u' ');
    REQUIRE(line.contains(QStringLiteral(R"(/i "C:\Temp\Borba Draw\BorbaDraw-5.0.0-x64.msi")")));
    REQUIRE(line.contains(QStringLiteral(R"(INSTALLFOLDER="D:\Apps\Borba Draw")")));
    REQUIRE(line.contains(QStringLiteral(R"(/l*v "C:\Users\Someone\AppData\update\install.log")")));
    REQUIRE(msi->arguments.contains(QStringLiteral("/passive")));
    REQUIRE(msi->arguments.contains(QStringLiteral("/norestart")));
    REQUIRE(msi->arguments.contains(QString::fromLatin1(infra::UPDATE_PROPERTY)));

    const auto pacman = infra::install_command(InstallKind::PacmanPackage, request);
    REQUIRE(pacman);
    REQUIRE(pacman->program == QStringLiteral("pkexec"));
    REQUIRE(pacman->quoting == infra::Quoting::PerArgument);
    REQUIRE(pacman->arguments.last() == request.package);

    REQUIRE_FALSE(infra::install_command(InstallKind::Manual, request));
}

TEST_CASE("the waiter opens BorbaDraw again after the installer, whatever its paths", "[updates]") {
    const infra::ReopenRequest request{
        4242,
        QStringLiteral(R"(D:\O'Brien Apps\BorbaDraw\borbadraw.exe)"),
        QStringLiteral(R"(C:\Users\O'Brien\update\installer-result.txt)")};
    const infra::Command waiter = infra::reopen_command(request);
    REQUIRE(waiter.program == QStringLiteral("powershell.exe"));
    REQUIRE(waiter.quoting == infra::Quoting::PerArgument);
    REQUIRE(waiter.arguments.contains(QStringLiteral("-NoProfile")));
    REQUIRE(waiter.arguments.size() >= 2);
    REQUIRE(waiter.arguments.at(waiter.arguments.size() - 2) == QStringLiteral("-EncodedCommand"));

    const QByteArray bytes = QByteArray::fromBase64(waiter.arguments.last().toLatin1());
    REQUIRE(bytes.size() % 2 == 0);
    const QString script =
        QString::fromUtf16(reinterpret_cast<const char16_t*>(bytes.constData()), bytes.size() / 2);
    REQUIRE(script.contains(QStringLiteral("Get-Process -Id 4242")));
    REQUIRE(script.contains(QStringLiteral("$null = $installer.Handle")));
    // A single quote in a path is doubled inside PowerShell's single-quoted strings.
    REQUIRE(script.contains(
        QStringLiteral(R"(Start-Process -FilePath 'D:\O''Brien Apps\BorbaDraw\borbadraw.exe')")));
    REQUIRE(script.contains(
        QStringLiteral(R"(-LiteralPath 'C:\Users\O''Brien\update\installer-result.txt')")));
    // The result is written before BorbaDraw opens, so the BorbaDraw opening reads it.
    REQUIRE(
        script.indexOf(QStringLiteral("Set-Content")) <
        script.indexOf(QStringLiteral("Start-Process")));
}

TEST_CASE("the installer's exit code tells how an update went", "[updates]") {
    using infra::InstallOutcome;
    REQUIRE(infra::outcome_of_installer(0) == InstallOutcome::Installed);
    REQUIRE(infra::outcome_of_installer(3010) == InstallOutcome::RestartNeeded);
    REQUIRE(infra::outcome_of_installer(1641) == InstallOutcome::RestartNeeded);
    REQUIRE(infra::outcome_of_installer(1602) == InstallOutcome::Cancelled);
    REQUIRE(infra::outcome_of_installer(1618) == InstallOutcome::Busy);
    REQUIRE(infra::outcome_of_installer(1603) == InstallOutcome::Failed);
    REQUIRE(infra::outcome_of_installer(-1) == InstallOutcome::Failed);
}

#ifdef Q_OS_WIN
TEST_CASE("on Windows the waiter writes the installer's exit code", "[updates][windows]") {
    // A stand-in for msiexec that lives a few seconds and ends with "cancelled"; hostname.exe
    // stands in for BorbaDraw, opened again and gone at once.
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    QProcess stand_in;
    stand_in.setProgram(QStringLiteral("powershell.exe"));
    stand_in.setArguments(
        {QStringLiteral("-NoProfile"),
         QStringLiteral("-Command"),
         QStringLiteral("Start-Sleep -Seconds 3; exit 1602")});
    qint64 pid = 0;
    REQUIRE(stand_in.startDetached(&pid));
    const QString result = QDir::toNativeSeparators(folder.filePath(QStringLiteral("result.txt")));
    const infra::Command waiter = infra::reopen_command(
        {pid, QStandardPaths::findExecutable(QStringLiteral("hostname")), result});
    QProcess run;
    run.start(waiter.program, waiter.arguments);
    REQUIRE(run.waitForFinished(60'000));
    REQUIRE(run.exitCode() == 0);
    QFile written{result};
    REQUIRE(written.open(QIODevice::ReadOnly));
    REQUIRE(QString::fromLatin1(written.readAll()).trimmed() == QStringLiteral("1602"));
}
#endif
