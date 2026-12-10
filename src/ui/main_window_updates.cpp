// The main window's part of updates: the button that appears when a newer BorbaDraw is
// released, installing it, and finding the drawing again once BorbaDraw has reopened.
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <optional>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/updates.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/update_checker.hpp"

namespace borba::draw::ui {

namespace {

/// The first check waits for the window to settle.
constexpr int FIRST_CHECK_DELAY_MS = 10'000;
/// Then BorbaDraw asks again every six hours while it stays open.
constexpr int CHECK_INTERVAL_MS = 6 * 60 * 60 * 1000;
constexpr auto RESUME_GROUP = "update";
constexpr auto RESUME_FILE_KEY = "update/resumeFile";
constexpr auto RESUME_PATH_KEY = "update/resumePath";
constexpr auto RESUME_MODIFIED_KEY = "update/resumeModified";
constexpr auto RESUME_TARGET_KEY = "update/targetMajor";
constexpr auto RESUME_FOLDER = "update";
constexpr auto RESUME_FILE = "drawing.bdraw";
/// Written by the waiter that opens BorbaDraw again: the Windows installer's exit code.
constexpr auto INSTALLER_RESULT_FILE = "installer-result.txt";
/// The Windows installer's log of the last update.
constexpr auto INSTALLER_LOG_FILE = "install.log";

int running_major() {
    return infra::major_of_version(QCoreApplication::applicationVersion()).value_or(0);
}

QString resume_folder() {
    return QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.filePath(
        QString::fromLatin1(RESUME_FOLDER));
}

QString in_resume_folder(const char* name) {
    return QDir::toNativeSeparators(QDir{resume_folder()}.filePath(QString::fromLatin1(name)));
}

/// Takes the exit code the waiter wrote, so it is read once; nothing when it wrote none.
std::optional<int> take_installer_code() {
    QFile file{in_resume_folder(INSTALLER_RESULT_FILE)};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    bool read = false;
    const int code = QString::fromLatin1(file.readAll()).trimmed().toInt(&read);
    file.close();
    file.remove();
    return read ? std::optional{code} : std::nullopt;
}

/// Starts a command on its own, with its arguments as it asks.
/// @return its process id, or nothing when it could not be started
std::optional<qint64> start_detached(const infra::Command& command) {
    QProcess process;
    process.setProgram(command.program);
#ifdef Q_OS_WIN
    switch (command.quoting) {
    case infra::Quoting::PerArgument:
        process.setArguments(command.arguments);
        break;
    case infra::Quoting::AsWritten:
        process.setNativeArguments(command.arguments.join(u' '));
        break;
    }
#else
    // Only Windows has a command line of its own; elsewhere every argument arrives as one.
    process.setArguments(command.arguments);
#endif
    qint64 pid = 0;
    if (!process.startDetached(&pid)) {
        return std::nullopt;
    }
    return pid;
}

/// What a BorbaDraw that started an update left for the one opening after it.
struct KeptUpdate {
    QString file;  ///< The drawing to open; empty when none was open.
    QString path;  ///< The file the drawing belongs to; empty for a new drawing.
    bool modified; ///< Whether `file` is a copy holding unsaved work.
    /// The major version being installed; absent when an older BorbaDraw started the update.
    std::optional<int> target_major;
    /// The Windows installer's exit code; absent elsewhere, or when it could not be told.
    std::optional<int> installer_code;
};

/// Takes what the last update left, so that it is acted on once.
std::optional<KeptUpdate> take_kept_update() {
    QSettings settings;
    if (!settings.contains(QString::fromLatin1(RESUME_PATH_KEY)) &&
        !settings.contains(QString::fromLatin1(RESUME_TARGET_KEY))) {
        return std::nullopt;
    }
    bool read = false;
    const int target = settings.value(QString::fromLatin1(RESUME_TARGET_KEY)).toInt(&read);
    KeptUpdate kept{
        settings.value(QString::fromLatin1(RESUME_FILE_KEY)).toString(),
        settings.value(QString::fromLatin1(RESUME_PATH_KEY)).toString(),
        settings.value(QString::fromLatin1(RESUME_MODIFIED_KEY)).toBool(),
        read ? std::optional{target} : std::nullopt,
        take_installer_code()};
    settings.remove(QString::fromLatin1(RESUME_GROUP));
    return kept;
}

/// Drops the drawing kept for an update that did not happen.
void forget_drawing_kept_for_update() {
    QSettings settings;
    if (settings.value(QString::fromLatin1(RESUME_MODIFIED_KEY)).toBool()) {
        QFile::remove(settings.value(QString::fromLatin1(RESUME_FILE_KEY)).toString());
    }
    settings.remove(QString::fromLatin1(RESUME_GROUP));
}

} // namespace

bool automatic_update_checks() {
    return QSettings{}.value(QString::fromLatin1(AUTOMATIC_CHECKS_KEY), true).toBool();
}

void set_automatic_update_checks(bool allowed) {
    QSettings{}.setValue(QString::fromLatin1(AUTOMATIC_CHECKS_KEY), allowed);
}

void MainWindow::build_updates() {
    updates_ = new UpdateChecker{built_install_kind(), running_major(), this};
    update_button_ = new QPushButton{menuBar()};
    update_button_->setObjectName(QString::fromLatin1(UPDATE_BUTTON_NAME));
    update_button_->hide();
    menuBar()->setCornerWidget(update_button_, Qt::TopRightCorner);
    connect(update_button_, &QPushButton::clicked, this, &MainWindow::start_update);
    connect(updates_, &UpdateChecker::found, this, [this] {
        show_update();
        const auto& release = updates_->available();
        if (std::exchange(update_requested_, false) && release) {
            const bool manual = updates_->install_kind() == infra::InstallKind::Manual;
            answer_update_check(
                (manual ? tr("BorbaDraw %1 is out; this is BorbaDraw %2.\n\nOpen its release "
                             "page to download it?")
                        : tr("BorbaDraw %1 is out; this is BorbaDraw %2.\n\nInstall it now? Your "
                             "drawing is kept and BorbaDraw opens again."))
                    .arg(release->tag, QCoreApplication::applicationVersion()),
                true,
                false);
        }
    });
    connect(updates_, &UpdateChecker::downloaded, this, &MainWindow::install_update);
    connect(updates_, &UpdateChecker::download_progress, this, [this](int percent) {
        const auto& release = updates_->available();
        if (release) {
            update_button_->setText(tr("Downloading %1... %2%").arg(release->tag).arg(percent));
        }
    });
    // The latest release is the one running: nothing to install, so no button.
    connect(updates_, &UpdateChecker::up_to_date, this, [this] {
        update_button_->hide();
        if (std::exchange(update_requested_, false)) {
            const QString answer =
                tr("BorbaDraw %1 is up to date.").arg(QCoreApplication::applicationVersion());
            controller_.inform(answer);
            answer_update_check(
                answer + QStringLiteral("\n\n") + tr("There is no newer version to install."),
                false,
                false);
        }
    });
    // A check of its own that fails (no internet) stays quiet: the button just does not show.
    connect(updates_, &UpdateChecker::failed, this, [this](const QString& reason) {
        if (std::exchange(update_requested_, false)) {
            show_failure(reason);
            answer_update_check(reason, false, true);
        }
        if (updates_->available()) {
            show_update();
        }
    });

    const auto check_if_allowed = [this] {
        if (automatic_update_checks()) {
            updates_->check();
        }
    };
    auto* every_while = new QTimer{this};
    connect(every_while, &QTimer::timeout, this, check_if_allowed);
    every_while->start(CHECK_INTERVAL_MS);
    QTimer::singleShot(FIRST_CHECK_DELAY_MS, this, check_if_allowed);
}

void MainWindow::show_update() {
    const auto& release = updates_->available();
    if (!release) {
        return;
    }
    update_button_->setText(tr("Update to %1").arg(release->tag));
    update_button_->setToolTip(
        tr("BorbaDraw %1 is out; this is BorbaDraw %2. Click to install it: your drawing is "
           "kept and BorbaDraw opens again.")
            .arg(release->tag, QCoreApplication::applicationVersion()));
    update_button_->setEnabled(true);
    update_button_->show();
}

void MainWindow::start_update() {
    const auto& release = updates_->available();
    if (!release) {
        return;
    }
    if (updates_->install_kind() == infra::InstallKind::Manual) {
        QDesktopServices::openUrl(release->page);
        return;
    }
    update_requested_ = true;
    update_button_->setEnabled(false);
    update_button_->setText(tr("Downloading %1...").arg(release->tag));
    updates_->download();
}

void MainWindow::check_for_updates_now() {
    if (updates_->downloading()) {
        const auto& release = updates_->available();
        answer_update_check(
            tr("BorbaDraw %1 is already being downloaded; it installs as soon as it arrives.")
                .arg(release ? release->tag : QString{}),
            false,
            false);
        return;
    }
    update_requested_ = true;
    controller_.inform(tr("Checking for updates..."));
    updates_->check();
}

void MainWindow::answer_update_check(const QString& text, bool offer_install, bool failed) {
    // Not modal: the answer may come while the person is drawing, and must not stop them.
    auto* box = new QMessageBox{
        failed ? QMessageBox::Warning : QMessageBox::Information,
        tr("Check for Updates"),
        text,
        QMessageBox::NoButton,
        this};
    box->setObjectName(QString::fromLatin1(UPDATE_ANSWER_NAME));
    box->setAttribute(Qt::WA_DeleteOnClose);
    if (offer_install) {
        const bool manual = updates_->install_kind() == infra::InstallKind::Manual;
        const QPushButton* install = box->addButton(
            manual ? tr("Open the Release Page") : tr("Install Now"), QMessageBox::AcceptRole);
        box->addButton(tr("Later"), QMessageBox::RejectRole);
        connect(install, &QPushButton::clicked, this, &MainWindow::start_update);
    } else {
        box->addButton(QMessageBox::Ok);
    }
    box->open();
}

void MainWindow::install_update(const QString& package) {
    const infra::InstallKind kind = updates_->install_kind();
    QDir{resume_folder()}.mkpath(QStringLiteral("."));
    const auto command = infra::install_command(
        kind,
        infra::InstallRequest{
            QDir::toNativeSeparators(package),
            QDir::toNativeSeparators(QCoreApplication::applicationDirPath()),
            in_resume_folder(INSTALLER_LOG_FILE)});
    const auto& release = updates_->available();
    if (!command || !release) {
        update_requested_ = false;
        show_update();
        return;
    }
    if (!keep_drawing_for_update(release->major)) {
        // Nothing is installed: no BorbaDraw should open believing an update was under way.
        forget_drawing_kept_for_update();
        update_requested_ = false;
        show_update();
        return;
    }
    switch (kind) {
    case infra::InstallKind::WindowsInstaller:
        // The installer replaces this very program, so it runs once BorbaDraw is gone. BorbaDraw
        // starts it itself, while its window is in front, so that Windows asks for permission
        // in front too. A hidden waiter then opens BorbaDraw again once the installer is done,
        // installed or not: the installer cannot, as it finishes in a session of its own.
        if (const std::optional<qint64> installer = start_detached(*command)) {
            QFile::remove(in_resume_folder(INSTALLER_RESULT_FILE));
            const infra::ReopenRequest reopen{
                *installer,
                QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
                in_resume_folder(INSTALLER_RESULT_FILE)};
            if (!start_detached(infra::reopen_command(reopen))) {
                // The update still goes ahead; the drawing waits for the next start.
                qWarning("BorbaDraw will not open again by itself after the update");
            }
            quit_for_update();
            return;
        }
        break;
    case infra::InstallKind::PacmanPackage: {
        update_button_->setText(tr("Installing %1...").arg(release->tag));
        auto* installer = new QProcess{this};
        const auto settle = [this, installer](bool installed) {
            installer->deleteLater();
            if (installed && QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
                quit_for_update();
                return;
            }
            forget_drawing_kept_for_update();
            update_requested_ = false;
            show_failure(tr("The update was not installed."));
            show_update();
        };
        connect(
            installer, &QProcess::finished, this, [settle](int code, QProcess::ExitStatus status) {
                settle(status == QProcess::NormalExit && code == 0);
            });
        connect(installer, &QProcess::errorOccurred, this, [settle](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                settle(false);
            }
        });
        installer->start(command->program, command->arguments);
        return;
    }
    case infra::InstallKind::Manual:
        break;
    }
    forget_drawing_kept_for_update();
    update_requested_ = false;
    show_failure(tr("The installer could not be started."));
    show_update();
}

bool MainWindow::keep_drawing_for_update(int target_major) {
    QSettings settings;
    settings.remove(QString::fromLatin1(RESUME_GROUP));
    settings.setValue(QString::fromLatin1(RESUME_TARGET_KEY), target_major);
    const QString path = controller_.file_path();
    if (controller_.editor().modified()) {
        // Unsaved work goes to a copy of its own; the person's file is left as they saved it.
        const QDir folder{resume_folder()};
        const QString copy = folder.filePath(QString::fromLatin1(RESUME_FILE));
        if (!folder.mkpath(QStringLiteral(".")) ||
            !infra::save_document(controller_.document(), copy)) {
            show_failure(
                tr("The drawing could not be kept for the update; save it and try again."));
            return false;
        }
        settings.setValue(QString::fromLatin1(RESUME_FILE_KEY), copy);
        settings.setValue(QString::fromLatin1(RESUME_MODIFIED_KEY), true);
    } else if (!path.isEmpty()) {
        settings.setValue(QString::fromLatin1(RESUME_FILE_KEY), path);
        settings.setValue(QString::fromLatin1(RESUME_MODIFIED_KEY), false);
    }
    settings.setValue(QString::fromLatin1(RESUME_PATH_KEY), path);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void MainWindow::resume_after_update() {
    const auto kept = take_kept_update();
    if (!kept) {
        return;
    }
    forget_downloaded_updates();
    // A drawing opened meanwhile (a file double-clicked) wins over the one kept.
    const bool reopen = !kept->file.isEmpty() && controller_.file_path().isEmpty() &&
                        !controller_.editor().modified();
    if (reopen) {
        auto document = infra::load_document(kept->file);
        if (kept->modified) {
            QFile::remove(kept->file);
        }
        if (!document) {
            show_failure(messages::describe(document.error()));
            return;
        }
        controller_.open(std::move(*document), kept->path);
        if (kept->modified) {
            controller_.editor().mark_unsaved();
            controller_.touch();
        }
        canvas_->fit_page();
    }
    // The installer may have been cancelled, or left the old program in place: say so rather
    // than announce a version that is not the one running.
    if (kept->target_major && running_major() < *kept->target_major) {
        show_failure(unfinished_update(*kept->target_major, kept->installer_code));
        return;
    }
    controller_.inform(
        reopen ? tr("BorbaDraw %1 is installed; your drawing is back as you left it.")
                     .arg(QCoreApplication::applicationVersion())
               : tr("BorbaDraw %1 is installed.").arg(QCoreApplication::applicationVersion()));
}

QString MainWindow::unfinished_update(int target_major, std::optional<int> installer_code) {
    const QString running = QCoreApplication::applicationVersion();
    const QString log = in_resume_folder(INSTALLER_LOG_FILE);
    if (!installer_code) {
        return tr("The update to v%1 did not finish: this is still BorbaDraw %2. Try again, or "
                  "install it from the release page.")
            .arg(target_major)
            .arg(running);
    }
    switch (infra::outcome_of_installer(*installer_code)) {
    case infra::InstallOutcome::Cancelled:
        return tr("The update to v%1 was cancelled: this is still BorbaDraw %2.")
            .arg(target_major)
            .arg(running);
    case infra::InstallOutcome::Busy:
        return tr("The update to v%1 did not start: another installation was running. Try again "
                  "once it is over.")
            .arg(target_major);
    // Installed, yet the old program runs: Windows put off replacing it until it restarts.
    case infra::InstallOutcome::RestartNeeded:
    case infra::InstallOutcome::Installed:
        return tr("The update to v%1 finishes when Windows restarts.").arg(target_major);
    case infra::InstallOutcome::Failed:
        break;
    }
    return tr("The update to v%1 failed (installer code %2): this is still BorbaDraw %3. What "
              "the installer did is in %4. Try again, or install it from the release page.")
        .arg(target_major)
        .arg(*installer_code)
        .arg(running, log);
}

void MainWindow::quit_for_update() {
    updating_ = true;
    // The installer waits for BorbaDraw to be gone: a dialog left open must not keep it alive.
    if (close()) {
        QCoreApplication::quit();
    }
}

} // namespace borba::draw::ui
