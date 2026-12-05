#include "borba/draw/application/history.hpp"

#include <utility>

namespace borba::draw::application {

namespace {

constexpr std::uint64_t FIRST_REVISION = 1;

} // namespace

History::History(domain::Document initial)
    : present_{std::move(initial), std::nullopt, FIRST_REVISION}
    , next_number_(FIRST_REVISION + 1) {}

void History::commit(domain::Document next, EditAction action) {
    past_.push_back(std::move(present_));
    if (past_.size() > LIMIT) {
        past_.erase(past_.begin());
    }
    present_ = Revision{std::move(next), action, next_number_++};
    future_.clear();
}

std::optional<EditAction> History::undo() {
    if (past_.empty()) {
        return std::nullopt;
    }
    const std::optional<EditAction> action = present_.action;
    future_.push_back(std::move(present_));
    present_ = std::move(past_.back());
    past_.pop_back();
    return action;
}

std::optional<EditAction> History::redo() {
    if (future_.empty()) {
        return std::nullopt;
    }
    past_.push_back(std::move(present_));
    present_ = std::move(future_.back());
    future_.pop_back();
    return present_.action;
}

std::optional<EditAction> History::next_undo() const {
    return past_.empty() ? std::nullopt : present_.action;
}

std::optional<EditAction> History::next_redo() const {
    return future_.empty() ? std::nullopt : future_.back().action;
}

void History::reset(domain::Document initial) {
    past_.clear();
    future_.clear();
    present_ = Revision{std::move(initial), std::nullopt, next_number_++};
}

void History::amend(domain::Document current) {
    present_.document = std::move(current);
}

} // namespace borba::draw::application
