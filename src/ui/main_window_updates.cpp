// The main window's part of updates: the button that appears when a newer BorbaDraw is
// released, installing it, and finding the drawing again once BorbaDraw has reopened.
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QMenuBar>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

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
constexpr auto RESUME_FOLDER = "update";
constexpr auto RESUME_FILE = "drawing.bdraw";

int running_major() {
    return infra::major_of_version(QCoreApplication::applicationVersion()).value_or(0);
}

QString resume_folder() {
    return QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.filePath(
        QString::fromLatin1(RESUME_FOLDER));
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
    connect(updates_, &UpdateChecker::found, this, &MainWindow::show_update);
    connect(updates_, &UpdateChecker::downloaded, this, &MainWindow::install_update);
    connect(updates_, &UpdateChecker::up_to_date, this, [this] {
        if (std::exchange(update_requested_, false)) {
            controller_.inform(tr("BorbaDraw is up to date."));
        }
    });
    // A check of its own that fails (no internet) stays quiet: the button just does not show.
    connect(updates_, &UpdateChecker::failed, this, [this](const QString& reason) {
        if (std::exchange(update_requested_, false)) {
            show_failure(reason);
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
        tr("BorbaDraw %1 is out. Click to install it: your drawing is kept and BorbaDraw opens "
           "again.")
            .arg(release->tag));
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

void MainWindow::install_update(const QString& package) {
    const infra::InstallKind kind = updates_->install_kind();
    const auto command = infra::install_command(kind, package);
    if (!command || !keep_drawing_for_update()) {
        update_requested_ = false;
        show_update();
        return;
    }
    switch (kind) {
    case infra::InstallKind::WindowsInstaller:
        // The installer replaces this very program, so it runs once BorbaDraw is gone, and
        // opens BorbaDraw again when it is done.
        if (QProcess::startDetached(command->program, command->arguments)) {
            quit_for_update();
            return;
        }
        break;
    case infra::InstallKind::PacmanPackage: {
        const auto& release = updates_->available();
        update_button_->setText(tr("Installing %1...").arg(release ? release->tag : QString{}));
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

bool MainWindow::keep_drawing_for_update() {
    QSettings settings;
    settings.remove(QString::fromLatin1(RESUME_GROUP));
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
    QSettings settings;
    const QString file = settings.value(QString::fromLatin1(RESUME_FILE_KEY)).toString();
    const QString path = settings.value(QString::fromLatin1(RESUME_PATH_KEY)).toString();
    const bool modified = settings.value(QString::fromLatin1(RESUME_MODIFIED_KEY)).toBool();
    settings.remove(QString::fromLatin1(RESUME_GROUP));
    // A drawing opened meanwhile (a file double-clicked) wins over the one kept.
    if (file.isEmpty() || !controller_.file_path().isEmpty() || controller_.editor().modified()) {
        return;
    }
    auto document = infra::load_document(file);
    if (modified) {
        QFile::remove(file);
    }
    if (!document) {
        show_failure(messages::describe(document.error()));
        return;
    }
    controller_.open(std::move(*document), path);
    if (modified) {
        controller_.editor().mark_unsaved();
        controller_.touch();
    }
    canvas_->fit_page();
    controller_.inform(tr("BorbaDraw %1 is installed; your drawing is back as you left it.")
                           .arg(QCoreApplication::applicationVersion()));
}

void MainWindow::quit_for_update() {
    updating_ = true;
    close();
}

} // namespace borba::draw::ui
