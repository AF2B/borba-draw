// Test entry point for interface suites: a Qt application with the BORBA theme installed.
// BORBADRAW_LANGUAGE=pt_BR runs the suite with the Brazilian Portuguese translation.
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <cstdlib>

#include <catch2/catch_session.hpp>

#include "borba/draw/ui/theme.hpp"

int main(int argc, char** argv) {
    QApplication application{argc, argv};
    // Settings of this run only, in a folder removed when it ends: nothing a test saves (a tool
    // size, a window place) reaches the next run or the person's own settings. INI files on
    // every platform, so Windows does not fall back to the registry.
    const QTemporaryDir settings_home;
    if (!settings_home.isValid()) {
        return EXIT_FAILURE;
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_home.path());
    QApplication::setOrganizationName(QStringLiteral("BORBA-tests"));
    QApplication::setApplicationName(QStringLiteral("BorbaDraw-tests"));
    // Windows under test never ask the internet for a newer release.
    QSettings{}.setValue(QStringLiteral("updates/automatic"), false);
    QTranslator translator;
    const QByteArray language = qgetenv("BORBADRAW_LANGUAGE");
    if (!language.isEmpty() && translator.load(
                                   QStringLiteral("borbadraw_") + QString::fromLatin1(language),
                                   QStringLiteral(":/i18n"))) {
        QApplication::installTranslator(&translator);
    }
    borba::draw::ui::theme::install(application);
    return Catch::Session().run(argc, argv);
}
