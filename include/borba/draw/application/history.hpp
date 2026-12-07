#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::application {

/// What an undoable step did; the interface names it in the Edit menu.
enum class EditAction : std::uint8_t {
    Draw,
    Paste,
    Import,
    Move,
    Transform,
    Fill,
    Stroke,
    Opacity,
    Delete,
    Duplicate,
    Group,
    Ungroup,
    Arrange,
    Align,
    Distribute,
    Combine,
    ConvertToCurves,
    EditNodes,
    EditText,
    EditShape,
    Layers,
    Guides,
    Page,
    Styles,
    PowerClip,
    Array,
    Knife,
    Erase,
    OutlineToObject,
    Offset,
    Trace,
    Pages,
    EditImage,
    Nest,
    Bridges,
    CleanUp,
    Blend,
    Envelope,
    Merge,
    BreakApart,
    JoinCurves,
    ReduceNodes,
    Corners,
    Hatch,
    Bend,
    MakeSymbol,
    PlaceSymbol,
    EditSymbol,
    FinishSymbol,
    RenameSymbol,
    RemoveSymbol,
    BreakSymbol,
};

/// Linear undo and redo over whole document states.
///
/// Documents are values: a step keeps the state before it, so undo is a swap and can never
/// leave the document half-edited.
class History {
public:
    /// Steps kept for undo; older ones are forgotten.
    static constexpr std::size_t LIMIT = 200;

    /// @param initial the state nothing can be undone past
    explicit History(domain::Document initial);

    [[nodiscard]] const domain::Document& current() const {
        return present_.document;
    }

    /// Identity of the current state: equal revisions mean equal documents.
    [[nodiscard]] std::uint64_t revision() const {
        return present_.number;
    }

    /// A number that changes whenever the current document does, by any route (edits, undo,
    /// redo, page changes): caches keyed on it never show a stale document.
    [[nodiscard]] std::uint64_t generation() const {
        return generation_;
    }

    /// Makes `next` current; the redo list is dropped.
    /// @param next the new state
    /// @param action what produced it
    void commit(domain::Document next, EditAction action);

    /// Goes back one step.
    /// @return the action undone, or nothing when there is none
    std::optional<EditAction> undo();

    /// Goes forward one step.
    /// @return the action redone, or nothing when there is none
    std::optional<EditAction> redo();

    [[nodiscard]] std::optional<EditAction> next_undo() const;

    [[nodiscard]] std::optional<EditAction> next_redo() const;

    /// The steps that can be undone, oldest first: the last one is the current state.
    [[nodiscard]] std::vector<EditAction> done() const;

    /// The steps that can be redone, the next one first.
    [[nodiscard]] std::vector<EditAction> undone() const;

    /// Forgets every step and starts again from `initial`.
    /// @param initial the new base state
    void reset(domain::Document initial);

    /// Replaces the current state without adding a step (view changes such as the active page).
    /// @param current the new current state
    void amend(domain::Document current);

private:
    struct Revision {
        domain::Document document;
        std::optional<EditAction> action;
        std::uint64_t number;
    };

    std::vector<Revision> past_;
    Revision present_;
    std::vector<Revision> future_;
    std::uint64_t next_number_;
    std::uint64_t generation_ = 0;
};

} // namespace borba::draw::application
