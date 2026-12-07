// BorbaDraw entry point: application identity, BORBA theme, translations, main window.
#include <QApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/theme.hpp"

namespace {

constexpr auto ORGANIZATION = "BORBA";
constexpr auto APPLICATION = "BorbaDraw";
constexpr auto TRANSLATIONS_RESOURCE = ":/i18n";
constexpr auto APPLICATION_TRANSLATION = "borbadraw_";
constexpr auto QT_TRANSLATION = "qtbase_";

void install_translations(QTranslator& own, QTranslator& qt) {
    const QString code = borba::draw::ui::language_code(borba::draw::ui::saved_language());
    QLocale::setDefault(QLocale{code});
    if (own.load(
            QString::fromLatin1(APPLICATION_TRANSLATION) + code,
            QString::fromLatin1(TRANSLATIONS_RESOURCE))) {
        QApplication::installTranslator(&own);
    }
    if (qt.load(
            QString::fromLatin1(QT_TRANSLATION) + code,
            QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        QApplication::installTranslator(&qt);
    }
}

} // namespace

int main(int argc, char** argv) {
    QApplication application{argc, argv};
    QApplication::setOrganizationName(QString::fromLatin1(ORGANIZATION));
    QApplication::setApplicationName(QString::fromLatin1(APPLICATION));
    QApplication::setApplicationVersion(QString::fromLatin1(BORBADRAW_VERSION));
    QTranslator own;
    QTranslator qt;
    install_translations(own, qt);
    borba::draw::ui::theme::install(application, borba::draw::ui::saved_theme());

    borba::draw::ui::MainWindow window;
    const QStringList arguments = QApplication::arguments();
    if (arguments.size() > 1) {
        window.open_path(arguments.at(1));
    }
    window.show_placed();
    return QApplication::exec();
}
