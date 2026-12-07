#pragma once

#include <QObject>
#include <QString>

#include "borba/draw/application/editor.hpp"

namespace borba::draw::ui {

/// Point size of a new text.
inline constexpr double DEFAULT_FONT_SIZE_PT = 24.0;

/// Style and settings that new shapes start with.
struct DrawingDefaults {
    domain::Style style;
    domain::Font font{
        "Inter", DEFAULT_FONT_SIZE_PT, domain::FontWeight::Regular, domain::FontSlant::Upright};
    domain::PolygonSides sides = domain::PolygonSides::standard();
};

/// The editor seen from Qt: forwards outcomes as signals so every view refreshes from one
/// place, and keeps the file the document belongs to.
class DocumentController final : public QObject {
    Q_OBJECT

public:
    /// @param algebra the boolean operations engine, outliving the controller
    /// @param text the typesetting engine, outliving the controller
    /// @param parent the owning object
    DocumentController(
        const domain::PathAlgebra& algebra,
        const domain::TextEngine& text,
        QObject* parent = nullptr);

    [[nodiscard]] application::Editor& editor() {
        return editor_;
    }

    [[nodiscard]] const domain::Document& document() const {
        return editor_.document();
    }

    /// Reports the outcome of a command: `changed` on success, `failed` otherwise.
    /// @param result what the editor returned
    /// @return whether the command succeeded
    template <class Value> bool apply(const application::EditResult<Value>& result) {
        if (!result) {
            report(result.error());
            return false;
        }
        Q_EMIT changed();
        return true;
    }

    /// Announces a change that did not go through `apply` (selection, undo).
    void touch();

    /// Whether the document itself changed since `seen` was taken, updating `seen`: widgets
    /// that show only the document skip the many changes that only touch the selection.
    /// @param seen the document generation the caller last showed
    [[nodiscard]] bool document_changed_since(std::uint64_t& seen) const {
        const std::uint64_t now = editor_.generation();
        const bool changed = now != seen;
        seen = now;
        return changed;
    }

    /// A generation no document ever has: widgets start with it so their first look refreshes.
    static constexpr std::uint64_t NEVER_SEEN = ~std::uint64_t{0};

    /// @param error why something failed
    void report(const application::EditError& error);

    /// @param message a message for the status bar
    void inform(const QString& message);

    [[nodiscard]] const QString& file_path() const {
        return file_path_;
    }

    /// @param path the file the document now belongs to; empty for a new document
    void set_file_path(QString path);

    [[nodiscard]] DrawingDefaults& defaults() {
        return defaults_;
    }

    /// Starts a new A4 document.
    void start_new();

    /// Replaces the document with one read from `path`.
    /// @param document the document read
    /// @param path where it came from
    void open(domain::Document document, QString path);

Q_SIGNALS:
    /// Document, selection or file changed: every view refreshes.
    void changed();
    /// A command failed; the text says why.
    void failed(const QString& message);
    /// Something worth a line in the status bar.
    void informed(const QString& message);

private:
    application::Editor editor_;
    QString file_path_;
    DrawingDefaults defaults_;
};

} // namespace borba::draw::ui
