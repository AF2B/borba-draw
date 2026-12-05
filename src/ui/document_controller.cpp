#include "borba/draw/ui/document_controller.hpp"

#include <utility>

#include "borba/draw/ui/messages.hpp"

namespace borba::draw::ui {

namespace {

constexpr int FIRST_LAYER_NUMBER = 1;

domain::Document blank_document() {
    return domain::Document::create(
        domain::PageSize::a4(), messages::layer_name(FIRST_LAYER_NUMBER).toStdString());
}

} // namespace

DocumentController::DocumentController(
    const domain::PathAlgebra& algebra, const domain::TextEngine& text, QObject* parent)
    : QObject(parent)
    , editor_(algebra, text, blank_document()) {}

void DocumentController::touch() {
    Q_EMIT changed();
}

void DocumentController::report(const application::EditError& error) {
    Q_EMIT failed(messages::describe(error));
}

void DocumentController::inform(const QString& message) {
    Q_EMIT informed(message);
}

void DocumentController::set_file_path(QString path) {
    file_path_ = std::move(path);
    Q_EMIT changed();
}

void DocumentController::start_new() {
    editor_.reset(blank_document());
    set_file_path({});
}

void DocumentController::open(domain::Document document, QString path) {
    editor_.reset(std::move(document));
    set_file_path(std::move(path));
}

} // namespace borba::draw::ui
