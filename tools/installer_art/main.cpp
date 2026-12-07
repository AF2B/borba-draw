// Draws the two pictures of the Windows installer in the BORBA look: the banner across the top
// of the inner pages and the side panel of the welcome and finish pages. Windows Installer
// draws its own black text over the white part of both, so the brand stays where no text goes.
//
// Usage: borbadraw_installer_art <fonts folder> <output folder> <version>
#include <QColor>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>
#include <array>
#include <cstdio>

#include "borba/draw/domain/color.hpp"

namespace {

namespace brand = borba::draw::domain::brand;

constexpr int EXPECTED_ARGUMENTS = 4;

// Sizes Windows Installer stretches the pictures to (WixUI: 493 x 58 and 493 x 312 pixels).
constexpr int BANNER_WIDTH = 493;
constexpr int BANNER_HEIGHT = 58;
constexpr int DIALOG_WIDTH = 493;
constexpr int DIALOG_HEIGHT = 312;

// The welcome and finish texts start 180 pixels in: the panel ends before them.
constexpr int PANEL_WIDTH = 164;
// The inner pages wrap their description from 25 to 305 dialog units, 4/3 pixels each: the
// text may reach 407 pixels in, so the banner's dark block starts past it.
constexpr int BANNER_TEXT_END = 407;
constexpr int BANNER_TEXT_GAP = 4;
constexpr int BANNER_BLOCK_WIDTH = BANNER_WIDTH - BANNER_TEXT_END - BANNER_TEXT_GAP;
constexpr int BANNER_SIDE = 6;
constexpr int MARGIN = 18;
constexpr int BORDER = 1;

constexpr int WORDMARK_PIXELS = 22;
constexpr int BANNER_WORDMARK_PIXELS = 16;
constexpr int TITLE_PIXELS = 17;
constexpr int LABEL_PIXELS = 9;
constexpr int LABEL_GAP = 6;
constexpr int BLACK_WEIGHT = 900;
constexpr int BOLD_WEIGHT = 700;
constexpr double LABEL_TRACKING = 0.6;

constexpr auto SANS = "Inter";
constexpr auto MONO = "JetBrains Mono";
constexpr auto WORDMARK = "BORBA";
constexpr auto WORDMARK_DOT = ".";
constexpr auto PRODUCT = "BorbaDraw";
constexpr auto PICTURE_FORMAT = "BMP";
constexpr auto BANNER_FILE = "banner.bmp";
constexpr auto DIALOG_FILE = "dialog.bmp";
constexpr std::array FONT_FILES{"Inter.ttf", "JetBrainsMono.ttf"};

QColor qt_colour(borba::draw::domain::Color colour) {
    return QColor{colour.red(), colour.green(), colour.blue()};
}

QFont font(const char* family, int pixels, int weight) {
    QFont chosen{QString::fromLatin1(family)};
    chosen.setPixelSize(pixels);
    chosen.setWeight(static_cast<QFont::Weight>(weight));
    return chosen;
}

/// The tagline under the product name, in Portuguese: "VETOR, CORTE, TRACO" with its middle
/// dots and cedilla written as code points so the source stays plain ASCII.
QString tagline() {
    constexpr char16_t MIDDLE_DOT = 0x00B7;
    constexpr char16_t C_CEDILLA = 0x00C7;
    return QStringLiteral("VETOR %1 CORTE %1 TRA%2O").arg(QChar{MIDDLE_DOT}, QChar{C_CEDILLA});
}

/// How wide the BORBA wordmark is at a given height.
/// @param pixels the height of the letters
/// @return its width in pixels, full stop included
int wordmark_width(int pixels) {
    const QFontMetrics metrics{font(SANS, pixels, BLACK_WEIGHT)};
    return metrics.horizontalAdvance(
        QString::fromLatin1(WORDMARK) + QString::fromLatin1(WORDMARK_DOT));
}

/// Whether the banner's wordmark fits its dark block with room on both sides.
bool banner_wordmark_fits() {
    return wordmark_width(BANNER_WORDMARK_PIXELS) <= BANNER_BLOCK_WIDTH - (2 * BANNER_SIDE);
}

/// The BORBA wordmark: the name in white, its full stop in Electric Blue.
/// @param painter where it is drawn
/// @param baseline_left the left end of its baseline
/// @param pixels the height of the letters
void draw_wordmark(QPainter& painter, QPoint baseline_left, int pixels) {
    const QFont mark = font(SANS, pixels, BLACK_WEIGHT);
    const QString name = QString::fromLatin1(WORDMARK);
    painter.setFont(mark);
    painter.setPen(qt_colour(brand::WHITE));
    painter.drawText(baseline_left, name);
    const int name_width = QFontMetrics{mark}.horizontalAdvance(name);
    painter.setPen(qt_colour(brand::ELECTRIC_BLUE));
    painter.drawText(
        QPoint{baseline_left.x() + name_width, baseline_left.y()},
        QString::fromLatin1(WORDMARK_DOT));
}

/// A small mono label in Electric Blue, spaced out as the brand's technical labels are.
void draw_label(QPainter& painter, QPoint baseline_left, const QString& text) {
    QFont label = font(MONO, LABEL_PIXELS, BOLD_WEIGHT);
    label.setLetterSpacing(QFont::AbsoluteSpacing, LABEL_TRACKING);
    painter.setFont(label);
    painter.setPen(qt_colour(brand::ELECTRIC_BLUE));
    painter.drawText(baseline_left, text);
}

QImage banner() {
    QImage picture{BANNER_WIDTH, BANNER_HEIGHT, QImage::Format_RGB32};
    picture.fill(qt_colour(brand::WHITE));
    QPainter painter{&picture};
    painter.setRenderHint(QPainter::TextAntialiasing);

    const int block_left = BANNER_WIDTH - BANNER_BLOCK_WIDTH;
    painter.fillRect(block_left, 0, BANNER_BLOCK_WIDTH, BANNER_HEIGHT, qt_colour(brand::MIDNIGHT));
    painter.fillRect(block_left - BORDER, 0, BORDER, BANNER_HEIGHT, qt_colour(brand::MUTED));

    const int baseline = ((BANNER_HEIGHT + BANNER_WORDMARK_PIXELS) / 2) - BORDER;
    const int left =
        block_left + ((BANNER_BLOCK_WIDTH - wordmark_width(BANNER_WORDMARK_PIXELS)) / 2);
    draw_wordmark(painter, QPoint{left, baseline}, BANNER_WORDMARK_PIXELS);
    return picture;
}

QImage dialog(const QString& version) {
    QImage picture{DIALOG_WIDTH, DIALOG_HEIGHT, QImage::Format_RGB32};
    picture.fill(qt_colour(brand::WHITE));
    QPainter painter{&picture};
    painter.setRenderHint(QPainter::TextAntialiasing);

    painter.fillRect(0, 0, PANEL_WIDTH, DIALOG_HEIGHT, qt_colour(brand::MIDNIGHT));
    painter.fillRect(PANEL_WIDTH, 0, BORDER, DIALOG_HEIGHT, qt_colour(brand::MUTED));

    draw_wordmark(painter, QPoint{MARGIN, MARGIN + WORDMARK_PIXELS}, WORDMARK_PIXELS);

    const int label_baseline = DIALOG_HEIGHT - MARGIN;
    const int title_baseline = label_baseline - LABEL_PIXELS - (2 * LABEL_GAP);
    const int version_baseline = title_baseline - TITLE_PIXELS - LABEL_GAP;
    draw_label(painter, QPoint{MARGIN, version_baseline}, QStringLiteral("V") + version);
    painter.setFont(font(SANS, TITLE_PIXELS, BOLD_WEIGHT));
    painter.setPen(qt_colour(brand::WHITE));
    painter.drawText(QPoint{MARGIN, title_baseline}, QString::fromLatin1(PRODUCT));
    draw_label(painter, QPoint{MARGIN, label_baseline}, tagline());
    return picture;
}

bool load_fonts(const QDir& folder) {
    for (const char* file : FONT_FILES) {
        if (QFontDatabase::addApplicationFont(folder.filePath(QString::fromLatin1(file))) < 0) {
            std::fprintf(stderr, "cannot load the font %s\n", file);
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    const QGuiApplication application{argc, argv};
    if (argc != EXPECTED_ARGUMENTS) {
        std::fputs(
            "usage: borbadraw_installer_art <fonts folder> <output folder> <version>\n", stderr);
        return 2;
    }
    const QStringList arguments = QGuiApplication::arguments();
    if (!load_fonts(QDir{arguments.at(1)})) {
        return 1;
    }
    if (!banner_wordmark_fits()) {
        std::fputs("the wordmark does not fit the banner's dark block\n", stderr);
        return 1;
    }
    const QDir output{arguments.at(2)};
    if (!output.mkpath(QStringLiteral("."))) {
        std::fputs("cannot create the output folder\n", stderr);
        return 1;
    }
    const bool saved =
        banner().save(output.filePath(QString::fromLatin1(BANNER_FILE)), PICTURE_FORMAT) &&
        dialog(arguments.at(3))
            .save(output.filePath(QString::fromLatin1(DIALOG_FILE)), PICTURE_FORMAT);
    if (!saved) {
        std::fputs("cannot write the pictures\n", stderr);
        return 1;
    }
    return 0;
}
