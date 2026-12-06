#pragma once

#include <QLockFile>
#include <QMainWindow>
#include <QStringList>
#include <array>
#include <cstdint>
#include <memory>

#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/document_controller.hpp"
#include "borba/draw/ui/theme.hpp"

class QAction;
class QActionGroup;
class QLabel;
class QMenu;
class QTimer;

namespace borba::draw::ui {

class Ruler;

/// Language the interface is shown in.
enum class Language : std::uint8_t {
    PortugueseBrazil,
    English,
};

/// Code of a language in settings and translation files ("pt_BR", "en").
/// @param language the language
QString language_code(Language language);

/// The language saved in the settings; Brazilian Portuguese when none is.
Language saved_language();

/// The interface mode saved in the settings; dark when none is.
theme::Mode saved_theme();

/// The BorbaDraw window: header with the BORBA logo and menus, toolbox, rulers and canvas,
/// palette, properties and layers.
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    /// @param parent the owning widget
    explicit MainWindow(QWidget* parent = nullptr);

    /// Opens a drawing, or imports an SVG into the current one.
    /// @param path a .bdraw or .svg file
    void open_path(const QString& path);

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void build_menus();
    void build_file_menu();
    void build_edit_menu();
    void build_object_menu();
    void build_view_menu();
    void build_settings_menu();
    void build_help_menu();
    void build_page_menu();
    void add_file_extras(QMenu* file);
    void add_object_extras(QMenu* object);
    void import_image();
    void import_dxf();
    void export_dxf();
    void export_selection();
    void export_layers();
    void print_pdf();
    void trace_image();
    void grid_array();
    void circular_array();
    void contour();
    void fit_text_to_path();
    void autosave();
    void offer_recovery();
    void forget_recovery();
    void set_theme(theme::Mode mode);
    void command_palette();
    void build_tools();
    void build_docks();
    void build_status();
    void refresh();
    void refresh_title();
    void refresh_recent();
    void remember_recent(const QString& path);

    bool confirm_discard();
    void new_document();
    void open_document();
    bool save_document();
    bool save_document_as();
    void import_svg();
    void import_svg_from(const QString& path);
    void export_svg();
    void export_png();
    void export_pdf();
    void page_setup();
    void copy();
    void cut();
    void paste();
    void flip(domain::Axis axis);
    void rotate_quarter(double degrees);
    void set_grid_spacing();
    void apply_setting(bool CanvasSettings::* flag, bool value);
    void set_language(Language language);
    void show_failure(const QString& message);
    [[nodiscard]] QString suggested_path(const QString& extension) const;

    infra::QtPathAlgebra algebra_;
    infra::QtTextEngine text_engine_;
    DocumentController controller_;
    Canvas* canvas_ = nullptr;
    Ruler* top_ruler_ = nullptr;
    Ruler* left_ruler_ = nullptr;
    QWidget* ruler_corner_ = nullptr;
    QActionGroup* tool_group_ = nullptr;
    std::array<QAction*, ALL_TOOLS.size()> tool_actions_{};
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    QMenu* recent_menu_ = nullptr;
    QList<QAction*> selection_actions_;
    QLabel* message_ = nullptr;
    QLabel* position_ = nullptr;
    QLabel* zoom_ = nullptr;
    QMenu* view_menu_ = nullptr;
    QTimer* autosave_timer_ = nullptr;
    QString recovery_file_;
    std::unique_ptr<QLockFile> recovery_lock_;
};

} // namespace borba::draw::ui
