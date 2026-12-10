#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QtGlobal>
#include <cstdint>
#include <expected>
#include <optional>

/// Updates: reading the latest release the project published, checking a downloaded package
/// and the command that installs it once BorbaDraw has quit, then opens BorbaDraw again.
namespace borba::draw::infra {

/// How this build of BorbaDraw was installed, hence how it updates itself.
enum class InstallKind : std::uint8_t {
    WindowsInstaller, ///< The .msi of a release: a newer .msi replaces it.
    PacmanPackage,    ///< The Arch package of a release: `pacman -U` replaces it.
    Manual,           ///< Built from source or copied by hand: the release page is opened.
};

/// A file attached to a release.
struct ReleaseAsset {
    QString name;
    QUrl download;
    /// SHA-256 of the file as published, in hexadecimal; absent on old releases.
    std::optional<QByteArray> sha256;
};

/// The latest release of the project.
struct Release {
    int major = 0; ///< The N of the tag `vN`.
    QString tag;   ///< The tag, such as `v5`.
    QUrl page;     ///< The release page, for people.
    /// The package this build installs from; absent for a manual install, or when the release
    /// does not carry one.
    std::optional<ReleaseAsset> package;
};

/// Why a release could not be read.
enum class ReleaseError : std::uint8_t {
    Malformed, ///< Not the JSON of a release.
    Untagged,  ///< The tag is not `vN`.
};

/// The major version of a release tag.
/// @param tag a tag such as `v5`
/// @return 5 for `v5`; nothing for anything else (`5`, `v5.1`, `v`, `beta`)
std::optional<int> major_of_tag(const QString& tag);

/// The major version of BorbaDraw's own version number.
/// @param version a version such as `4.0.0`
/// @return 4 for `4.0.0`; nothing when it does not start with a number
std::optional<int> major_of_version(const QString& version);

/// Reads the answer of the GitHub API for the latest release.
/// @param json the body of `GET /repos/{owner}/{repo}/releases/latest`
/// @param kind how this build was installed: picks the package among the assets
/// @return the release, or why it could not be read
std::expected<Release, ReleaseError> read_latest_release(const QByteArray& json, InstallKind kind);

/// Whether a release is newer than the running BorbaDraw.
/// @param release the latest release
/// @param running_major the major version running
bool is_newer(const Release& release, int running_major);

/// Whether downloaded bytes are the published file.
/// @param bytes what was downloaded
/// @param sha256 the published SHA-256, in hexadecimal (either case)
bool matches_sha256(const QByteArray& bytes, const QByteArray& sha256);

/// How the arguments of a command reach the program.
enum class Quoting : std::uint8_t {
    PerArgument, ///< Each argument arrives as one, quoted as the system needs.
    AsWritten,   ///< The arguments, joined by spaces, are the command line itself (Windows).
};

/// A program and its arguments.
struct Command {
    QString program;
    QStringList arguments;
    Quoting quoting = Quoting::PerArgument;
};

/// Property telling the BorbaDraw installer that BorbaDraw started it to update itself: it
/// waits for every BorbaDraw to quit before replacing the program. The name is kept from the
/// versions whose installer also opened BorbaDraw again, which their BorbaDraw still passes.
inline constexpr auto UPDATE_PROPERTY = "LAUNCHAFTERINSTALL=1";

/// What installing an update needs.
struct InstallRequest {
    QString package; ///< The downloaded package.
    /// The folder the running BorbaDraw is installed in: the update goes to the same one, so
    /// BorbaDraw opens again from where it was.
    QString folder;
    QString log; ///< Where the Windows installer writes what it did, for when it fails.
};

/// The command that installs a downloaded package.
///
/// Windows: msiexec with only its progress bar, into the folder BorbaDraw runs from, with a
/// log. BorbaDraw starts it and quits at once, since a running program cannot be replaced;
/// `reopen_command` opens BorbaDraw again once it is done. The arguments are written out
/// (`Quoting::AsWritten`): msiexec reads `PROPERTY="a value"`, not a quoted whole argument.
/// Arch: pacman through pkexec, which asks for the password. BorbaDraw waits for it while still
/// open, then opens again; if it is cancelled, nothing changed and BorbaDraw stays open.
/// @param kind how this build was installed
/// @param request the package, the folder and the log
/// @return the command; nothing for a manual install
std::optional<Command> install_command(InstallKind kind, const InstallRequest& request);

/// What the waiter started after the Windows installer needs.
struct ReopenRequest {
    qint64 installer = 0; ///< Process id of the msiexec installing the update.
    QString program;      ///< BorbaDraw itself, to open again.
    QString result;       ///< File the installer's exit code is written to.
};

/// The command that waits, hidden, for the Windows installer to finish, writes its exit code
/// to `request.result` (nothing when it could not be told) and opens BorbaDraw again, whether
/// the update was installed or not: BorbaDraw never stays closed after an update. A
/// PowerShell script, passed encoded so no path can break its quoting.
/// @param request the installer, BorbaDraw and the result file
/// @return the command
Command reopen_command(const ReopenRequest& request);

/// What the exit code of the Windows installer says about an update.
enum class InstallOutcome : std::uint8_t {
    Installed,     ///< Done.
    RestartNeeded, ///< Done once Windows restarts.
    Cancelled,     ///< The person cancelled it.
    Busy,          ///< Another installation was running; nothing changed.
    Failed,        ///< Anything else; the log says why.
};

/// @param code the exit code of msiexec
/// @return what it means for the update
InstallOutcome outcome_of_installer(int code);

} // namespace borba::draw::infra
