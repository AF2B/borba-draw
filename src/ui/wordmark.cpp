#include "borba/draw/ui/wordmark.hpp"

#include <QMouseEvent>

#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui {

namespace {

constexpr int WORDMARK_POINT_SIZE = 13;
constexpr int WORDMARK_PADDING_PX = 12;

} // namespace

Wordmark::Wordmark(QWidget* parent)
    : QLabel(parent) {
    setObjectName(QString::fromLatin1(WORDMARK_OBJECT_NAME));
    setTextFormat(Qt::RichText);
    setText(QStringLiteral("<span style=\"color:%1;\">%2</span><span style=\"color:%3;\">%4</span>")
                .arg(
                    theme::qt(domain::brand::WHITE).name(),
                    QString::fromLatin1(WORDMARK_WORD),
                    theme::qt(domain::brand::ELECTRIC_BLUE).name(),
                    QString::fromLatin1(WORDMARK_DOT)));
    QFont logo{QString::fromLatin1(theme::SANS_FAMILY)};
    logo.setPointSize(WORDMARK_POINT_SIZE);
    logo.setWeight(QFont::Black);
    setFont(logo);
    setContentsMargins(WORDMARK_PADDING_PX, 0, WORDMARK_PADDING_PX, 0);
    setCursor(Qt::PointingHandCursor);
    setToolTip(tr("About BorbaDraw"));
}

QString Wordmark::plain_text() {
    return QString::fromLatin1(WORDMARK_WORD) + QString::fromLatin1(WORDMARK_DOT);
}

void Wordmark::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        Q_EMIT activated();
    }
    QLabel::mouseReleaseEvent(event);
}

} // namespace borba::draw::ui
