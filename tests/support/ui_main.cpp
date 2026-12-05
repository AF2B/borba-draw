// Test entry point for interface suites: a Qt application with the BORBA theme installed.
// BORBADRAW_LANGUAGE=pt_BR runs the suite with the Brazilian Portuguese translation.
#include <QApplication>
#include <QTranslator>

#include <catch2/catch_session.hpp>

#include "borba/draw/ui/theme.hpp"

int main(int argc, char** argv) {
    QApplication application{argc, argv};
    QApplication::setOrganizationName(QStringLiteral("BORBA-tests"));
    QApplication::setApplicationName(QStringLiteral("BorbaDraw-tests"));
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
