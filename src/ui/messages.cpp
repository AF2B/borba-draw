#include "borba/draw/ui/messages.hpp"

#include <QCoreApplication>

namespace borba::draw::ui::messages {

namespace {

// lupdate only extracts literal arguments, so the "Messages" context is spelled out per call.

QString describe_document(domain::DocumentError error) {
    switch (error) {
    case domain::DocumentError::ShapeNotFound:
        return QCoreApplication::translate("Messages", "The object no longer exists.");
    case domain::DocumentError::LayerNotFound:
        return QCoreApplication::translate("Messages", "The layer no longer exists.");
    case domain::DocumentError::GuideNotFound:
        return QCoreApplication::translate("Messages", "The guide no longer exists.");
    case domain::DocumentError::LayerLocked:
        return QCoreApplication::translate("Messages", "The layer is locked.");
    case domain::DocumentError::LastLayer:
        return QCoreApplication::translate("Messages", "A drawing needs at least one layer.");
    case domain::DocumentError::DuplicateId:
        return QCoreApplication::translate(
            "Messages", "The drawing has two objects with the same id.");
    case domain::DocumentError::NoLayers:
        return QCoreApplication::translate("Messages", "The drawing has no layers.");
    case domain::DocumentError::InvalidPageSize:
        return QCoreApplication::translate("Messages", "The page size is out of range.");
    case domain::DocumentError::NotAGroup:
        return QCoreApplication::translate("Messages", "The object is not a group.");
    case domain::DocumentError::NothingToGroup:
        return QCoreApplication::translate("Messages", "Select at least two objects to group.");
    case domain::DocumentError::SheetNotFound:
        return QCoreApplication::translate("Messages", "The page no longer exists.");
    case domain::DocumentError::LastSheet:
        return QCoreApplication::translate("Messages", "A drawing needs at least one page.");
    case domain::DocumentError::StyleNotFound:
        return QCoreApplication::translate("Messages", "The style no longer exists.");
    case domain::DocumentError::SymbolNotFound:
        return QCoreApplication::translate("Messages", "The symbol no longer exists.");
    }
    return {};
}

QString describe_failure(application::EditFailure failure) {
    switch (failure) {
    case application::EditFailure::NothingSelected:
        return QCoreApplication::translate("Messages", "Select an object first.");
    case application::EditFailure::NeedsTwoShapes:
        return QCoreApplication::translate("Messages", "Select at least two objects.");
    case application::EditFailure::NotAGroup:
        return QCoreApplication::translate("Messages", "The selection has no group.");
    case application::EditFailure::NotAPath:
        return QCoreApplication::translate(
            "Messages", "Convert the object to curves first (Ctrl+Q).");
    case application::EditFailure::NotAText:
        return QCoreApplication::translate("Messages", "The object is not a text.");
    case application::EditFailure::EmptyResult:
        return QCoreApplication::translate("Messages", "The result would be empty.");
    case application::EditFailure::InvalidStyle:
        return QCoreApplication::translate("Messages", "The value is out of range.");
    case application::EditFailure::InvalidFontSize:
        return QCoreApplication::translate("Messages", "The font size is out of range.");
    case application::EditFailure::EmptyText:
        return QCoreApplication::translate("Messages", "A text needs at least one character.");
    case application::EditFailure::InvalidGradient:
        return QCoreApplication::translate(
            "Messages", "A gradient needs at least two colours in order.");
    case application::EditFailure::InvalidArray:
        return QCoreApplication::translate("Messages", "The array would make no copies.");
    case application::EditFailure::NothingToCut:
        return QCoreApplication::translate("Messages", "The line does not cross the selection.");
    case application::EditFailure::NothingToErase:
        return QCoreApplication::translate(
            "Messages", "The eraser crossed nothing it could rub out.");
    case application::EditFailure::NotAnImage:
        return QCoreApplication::translate("Messages", "Select an image.");
    case application::EditFailure::NoHoles:
        return QCoreApplication::translate("Messages", "The selection has no holes to bridge.");
    case application::EditFailure::NotEditingSymbol:
        return QCoreApplication::translate("Messages", "This page is not a symbol being edited.");
    case application::EditFailure::SymbolInsideItself:
        return QCoreApplication::translate("Messages", "A symbol cannot contain itself.");
    case application::EditFailure::NotASymbol:
        return QCoreApplication::translate("Messages", "Select an instance of a symbol.");
    }
    return {};
}

} // namespace

QString describe(const application::EditError& error) {
    if (const auto* document = std::get_if<domain::DocumentError>(&error)) {
        return describe_document(*document);
    }
    return describe_failure(std::get<application::EditFailure>(error));
}

QString describe(infra::FileError error) {
    switch (error) {
    case infra::FileError::CannotRead:
        return QCoreApplication::translate("Messages", "The file could not be read.");
    case infra::FileError::CannotWrite:
        return QCoreApplication::translate("Messages", "The file could not be written.");
    case infra::FileError::NotJson:
    case infra::FileError::NotBorbaDraw:
        return QCoreApplication::translate("Messages", "The file is not a BorbaDraw drawing.");
    case infra::FileError::UnsupportedVersion:
        return QCoreApplication::translate("Messages", "The file was made by a newer BorbaDraw.");
    case infra::FileError::Malformed:
    case infra::FileError::InvalidDocument:
        return QCoreApplication::translate("Messages", "The file is damaged.");
    case infra::FileError::NotSvg:
        return QCoreApplication::translate("Messages", "The file is not an SVG drawing.");
    case infra::FileError::InvalidSvg:
        return QCoreApplication::translate("Messages", "The SVG file is damaged.");
    case infra::FileError::NotPdf:
        return QCoreApplication::translate(
            "Messages", "The file is not a PDF or Illustrator drawing.");
    case infra::FileError::EncryptedPdf:
        return QCoreApplication::translate(
            "Messages", "The PDF is protected; save an unprotected copy and import that.");
    case infra::FileError::EmptyPdf:
        return QCoreApplication::translate(
            "Messages", "The PDF has no drawing BorbaDraw can read on its first page.");
    case infra::FileError::PostScript:
        return QCoreApplication::translate(
            "Messages", "EPS and old Illustrator files need Inkscape installed to be imported.");
    case infra::FileError::ConverterMissing:
        return QCoreApplication::translate(
            "Messages",
            "CorelDRAW, EPS and old Illustrator files need Inkscape (free, inkscape.org) "
            "installed to be imported.");
    case infra::FileError::ConversionFailed:
        return QCoreApplication::translate("Messages", "Inkscape could not convert the file.");
    }
    return {};
}

QString describe(application::EditAction action) {
    switch (action) {
    case application::EditAction::Draw:
        return QCoreApplication::translate("Messages", "Draw");
    case application::EditAction::Paste:
        return QCoreApplication::translate("Messages", "Paste");
    case application::EditAction::Import:
        return QCoreApplication::translate("Messages", "Import");
    case application::EditAction::Move:
        return QCoreApplication::translate("Messages", "Move");
    case application::EditAction::Transform:
        return QCoreApplication::translate("Messages", "Transform");
    case application::EditAction::Fill:
        return QCoreApplication::translate("Messages", "Fill");
    case application::EditAction::Stroke:
        return QCoreApplication::translate("Messages", "Outline");
    case application::EditAction::Opacity:
        return QCoreApplication::translate("Messages", "Opacity");
    case application::EditAction::Delete:
        return QCoreApplication::translate("Messages", "Delete");
    case application::EditAction::Duplicate:
        return QCoreApplication::translate("Messages", "Duplicate");
    case application::EditAction::Group:
        return QCoreApplication::translate("Messages", "Group");
    case application::EditAction::Ungroup:
        return QCoreApplication::translate("Messages", "Ungroup");
    case application::EditAction::Arrange:
        return QCoreApplication::translate("Messages", "Order");
    case application::EditAction::Align:
        return QCoreApplication::translate("Messages", "Align");
    case application::EditAction::Distribute:
        return QCoreApplication::translate("Messages", "Distribute");
    case application::EditAction::Combine:
        return QCoreApplication::translate("Messages", "Shaping");
    case application::EditAction::ConvertToCurves:
        return QCoreApplication::translate("Messages", "Convert to Curves");
    case application::EditAction::EditNodes:
        return QCoreApplication::translate("Messages", "Edit Nodes");
    case application::EditAction::EditText:
        return QCoreApplication::translate("Messages", "Edit Text");
    case application::EditAction::EditShape:
        return QCoreApplication::translate("Messages", "Edit Shape");
    case application::EditAction::Layers:
        return QCoreApplication::translate("Messages", "Layers");
    case application::EditAction::Guides:
        return QCoreApplication::translate("Messages", "Guides");
    case application::EditAction::Page:
        return QCoreApplication::translate("Messages", "Page Setup");
    case application::EditAction::Styles:
        return QCoreApplication::translate("Messages", "Styles");
    case application::EditAction::PowerClip:
        return QCoreApplication::translate("Messages", "PowerClip");
    case application::EditAction::Array:
        return QCoreApplication::translate("Messages", "Array");
    case application::EditAction::Knife:
        return QCoreApplication::translate("Messages", "Knife");
    case application::EditAction::Erase:
        return QCoreApplication::translate("Messages", "Erase");
    case application::EditAction::OutlineToObject:
        return QCoreApplication::translate("Messages", "Outline to Object");
    case application::EditAction::Offset:
        return QCoreApplication::translate("Messages", "Contour");
    case application::EditAction::Trace:
        return QCoreApplication::translate("Messages", "Trace");
    case application::EditAction::Pages:
        return QCoreApplication::translate("Messages", "Pages");
    case application::EditAction::EditImage:
        return QCoreApplication::translate("Messages", "Edit Image");
    case application::EditAction::Nest:
        return QCoreApplication::translate("Messages", "Nest on a Sheet");
    case application::EditAction::Bridges:
        return QCoreApplication::translate("Messages", "Bridges");
    case application::EditAction::CleanUp:
        return QCoreApplication::translate("Messages", "Clean Up for Cutting");
    case application::EditAction::Blend:
        return QCoreApplication::translate("Messages", "Blend");
    case application::EditAction::Envelope:
        return QCoreApplication::translate("Messages", "Envelope");
    case application::EditAction::Merge:
        return QCoreApplication::translate("Messages", "Combine");
    case application::EditAction::BreakApart:
        return QCoreApplication::translate("Messages", "Break Apart");
    case application::EditAction::JoinCurves:
        return QCoreApplication::translate("Messages", "Join Curves");
    case application::EditAction::ReduceNodes:
        return QCoreApplication::translate("Messages", "Reduce Nodes");
    case application::EditAction::Corners:
        return QCoreApplication::translate("Messages", "Corners");
    case application::EditAction::Hatch:
        return QCoreApplication::translate("Messages", "Engraving Hatch");
    case application::EditAction::Bend:
        return QCoreApplication::translate("Messages", "Bend");
    case application::EditAction::MakeSymbol:
        return QCoreApplication::translate("Messages", "New Symbol");
    case application::EditAction::PlaceSymbol:
        return QCoreApplication::translate("Messages", "Place Symbol");
    case application::EditAction::EditSymbol:
        return QCoreApplication::translate("Messages", "Edit Symbol");
    case application::EditAction::FinishSymbol:
        return QCoreApplication::translate("Messages", "Finish Editing Symbol");
    case application::EditAction::RenameSymbol:
        return QCoreApplication::translate("Messages", "Rename Symbol");
    case application::EditAction::RemoveSymbol:
        return QCoreApplication::translate("Messages", "Delete Symbol");
    case application::EditAction::BreakSymbol:
        return QCoreApplication::translate("Messages", "Break Link to Symbol");
    }
    return {};
}

QString describe(domain::brand::SwatchName name) {
    switch (name) {
    case domain::brand::SwatchName::Midnight:
        return QCoreApplication::translate("Messages", "Midnight Blue");
    case domain::brand::SwatchName::Popover:
        return QCoreApplication::translate("Messages", "Deep Midnight");
    case domain::brand::SwatchName::White:
        return QCoreApplication::translate("Messages", "White");
    case domain::brand::SwatchName::Grey:
        return QCoreApplication::translate("Messages", "Cool Grey");
    case domain::brand::SwatchName::ElectricBlue:
        return QCoreApplication::translate("Messages", "Electric Blue");
    case domain::brand::SwatchName::Muted:
        return QCoreApplication::translate("Messages", "Graphite");
    case domain::brand::SwatchName::Destructive:
        return QCoreApplication::translate("Messages", "Signal Red");
    case domain::brand::SwatchName::StatusOk:
        return QCoreApplication::translate("Messages", "Status Green");
    case domain::brand::SwatchName::Black:
        return QCoreApplication::translate("Messages", "Black");
    }
    return {};
}

QString layer_name(int number) {
    return QCoreApplication::translate("Messages", "Layer %1").arg(number);
}

} // namespace borba::draw::ui::messages
