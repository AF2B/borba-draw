#pragma once

#include <QLabel>

namespace borba::draw::ui {

/// The BORBA logo: the word in capitals followed by an Electric Blue dot. It sits in the
/// top-left corner of the header of every BORBA product, whatever the window title says.
inline constexpr auto WORDMARK_WORD = "BORBA";
inline constexpr auto WORDMARK_DOT = ".";
/// Object name the header looks the logo up by.
inline constexpr auto WORDMARK_OBJECT_NAME = "wordmark";

/// The logo as a clickable label; a click goes "home" (the About box).
class Wordmark final : public QLabel {
    Q_OBJECT

public:
    /// @param parent the owning widget
    explicit Wordmark(QWidget* parent = nullptr);

    /// The text shown, without markup: "BORBA.".
    [[nodiscard]] static QString plain_text();

Q_SIGNALS:
    /// The logo was clicked.
    void activated();

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;
};

} // namespace borba::draw::ui
