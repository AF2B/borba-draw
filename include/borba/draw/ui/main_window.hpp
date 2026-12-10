#pragma once

#include <QDir>
#include <QLockFile>
#include <QMainWindow>
#include <QStringList>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "borba/draw/domain/raster.hpp"
#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/document_controller.hpp"
#include "borba/draw/ui/theme.hpp"

class QAction;
class QActionGroup;
class QLabel;
class QMenu;
class QPushButton;
class QTimer;

namespace borba::draw::ui {

class Ruler;
class UpdateChecker;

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
class SymbolsPanel;

/// An image before and after a picture edit.
/// Object name of the timer that writes the recovery copy, for tests.
inline constexpr auto AUTOSAVE_TIMER_NAME = "autosave";
/// Object name of the button that installs a newer release, for tests.
inline constexpr auto UPDATE_BUTTON_NAME = "update";
/// Object name of the box that answers a check for updates asked for by hand, for tests.
inline constexpr auto UPDATE_ANSWER_NAME = "updateAnswer";
/// Object name Qt gives the button that shows the tools a toolbar has no room for.
inline constexpr auto OVERFLOW_BUTTON_NAME = "qt_toolbar_ext_button";
/// Object name of the canvas's right-click menu, for tests.
inline constexpr auto CONTEXT_MENU_NAME = "contextMenu";
/// Object name of the status bar message, for tests.
inline constexpr auto MESSAGE_LABEL_NAME = "message";

struct PictureEdit {
    std::shared_ptr<const domain::ImageData> before;
    domain::ImageGeometry after;
};

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    /// @param parent the owning widget
    explicit MainWindow(QWidget* parent = nullptr);

    /// Opens a drawing, or imports an SVG into the current one.
    /// @param path a .bdraw or .svg file
    void open_path(const QString& path);

    /// Shows the window where it was left. On the first start, or when no connected screen
    /// shows that place whole any more, it opens maximized instead, whatever the screen size.
    void show_placed();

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
    void build_bitmap_menu();
    /// Replaces the pixels of every selected image with `edit` of them, as one step each. The
    /// work runs on its own thread, the window stays responsive, and each result lands if its
    /// image is still there unchanged.
    /// @param edit the change, or nothing to leave an image alone
    void edit_selected_images(
        const std::function<std::optional<domain::Raster>(const domain::Raster&)>& edit);
    /// A change of an image's pixels, which may depend on where the image shape lies.
    using PictureChange =
        std::function<std::optional<domain::Raster>(const domain::Raster&, const domain::Shape&)>;
    /// Runs `change` over the pixels of each image shape on its own thread; each result lands
    /// as a step of its own if its image is still there unchanged.
    /// @param images the image shapes, as they are now
    /// @param change the change, or nothing to leave an image alone
    void run_picture_job(std::vector<domain::Shape> images, PictureChange change);
    /// Queues the pixels an eraser swept for rubbing out, one sweep after the other.
    /// @param pictures the image shapes reached
    /// @param area the area swept, in page coordinates
    void rub_pictures(std::vector<domain::ShapeId> pictures, domain::Path area);
    /// Starts rubbing out the next queued sweep, once no picture edit is under way.
    void rub_next_sweep();
    /// Puts the pixels a picture edit made into the drawing.
    /// @param results the image and its new pixels, by shape
    void land_picture_edits(std::vector<std::pair<domain::ShapeId, PictureEdit>> results);
    void crop_image();
    void resample_images();
    void image_info();
    /// Opens the canvas's right-click menu: what can be done with the selection, or, with
    /// nothing selected, undo, paste and select all.
    /// @param global where the menu goes, on screen
    void show_context_menu(QPoint global);
    void add_file_extras(QMenu* file);
    void add_object_extras(QMenu* object);
    void import_files();
    /// The shapes of each readable file; failures are reported and skipped.
    std::vector<PendingPlacement> read_imports(const QStringList& paths);
    /// Places files at once, the first one's top-left corner at `top_left`, the next ones
    /// stepped down and to the right.
    void place_imports(std::vector<PendingPlacement> pending, domain::Point top_left);
    void export_dxf();
    void export_gcode();
    void build_production_menu();
    void add_path_extras(QMenu* object);
    void add_select_same(QMenu* edit);
    void round_corners();
    void hatch_selection();
    void trim_image_margins();
    void print_life_size();
    void set_real_size();
    void correct_perspective();
    void production_sheet();
    void nest_selection();
    void add_bridges();
    void clean_up_for_cutting();
    void generate_part();
    void insert_qr_code();
    void blend_selection();
    void export_selection();
    void export_layers();
    void print_pdf();
    void trace_image();
    /// Lets the person drag an area over a picture, then traces only what it holds.
    /// @param shape rectangle or free lasso
    void trace_area(AreaShape shape);
    /// Traces the part of the picture under an outline, placed exactly over it.
    /// @param outline the area, in page coordinates
    void trace_outline(const std::vector<domain::Point>& outline);
    void grid_array();
    void circular_array();
    void contour();
    void fit_text_to_path();
    void autosave();
    /// Finishes a recovery copy written in the background.
    /// @param written whether the copy reached the disk
    void land_recovery_copy(bool written);
    /// Waits for the recovery copy being written, if any.
    void finish_recovery_copy();
    void offer_recovery();
    /// Opens the newest recovery copy that can be read, sets aside the ones that cannot.
    /// @param folder where the copies are
    /// @param copies their names, newest first
    void recover_latest(const QDir& folder, const QStringList& copies);
    void forget_recovery();
    /// The update button (hidden until a newer release is found) and the checks behind it.
    void build_updates();
    /// Shows the update button for the release found.
    void show_update();
    /// The update button was clicked: downloads the package, or opens the release page.
    void start_update();
    /// Help > Check for Updates: asks now, and answers in a box of its own whatever comes of
    /// it, so the command never seems to do nothing.
    void check_for_updates_now();
    /// Answers a check asked for by hand.
    /// @param text the answer
    /// @param offer_install whether the box offers to install the release found
    /// @param failed whether the check went wrong (a warning rather than a notice)
    void answer_update_check(const QString& text, bool offer_install, bool failed);
    /// Installs the downloaded package and opens BorbaDraw again with the drawing as it was.
    /// @param package the downloaded package
    void install_update(const QString& package);
    /// Puts the drawing, and the release being installed, where the next BorbaDraw finds them.
    /// @param target_major the major version being installed
    /// @return false when it could not be written (the update then stops)
    bool keep_drawing_for_update(int target_major);
    /// After an update: tells whether the release really took over, then opens the drawing
    /// kept by the BorbaDraw that updated, if any.
    void resume_after_update();
    /// Closes without asking, and quits even with a dialog open: the drawing was kept for the
    /// BorbaDraw opening next.
    void quit_for_update();
    /// What to say when BorbaDraw opens after an update that did not take over.
    /// @param target_major the version that was being installed
    /// @param installer_code the Windows installer's exit code, when known
    [[nodiscard]] static QString
    unfinished_update(int target_major, std::optional<int> installer_code);
    void set_theme(theme::Mode mode);
    void command_palette();
    void build_tools();
    void build_docks();
    void build_status();
    void refresh();
    void refresh_title();
    void refresh_recent();
    void remember_recent(const QString& path);
    /// Takes a file off the recent files.
    /// @param path the file no longer offered
    void forget_recent(const QString& path);

    bool confirm_discard();
    void new_document();
    void open_document();
    /// Saves now and waits for the disk: for the questions that need to know it worked
    /// (closing, opening another drawing).
    bool save_document();
    bool save_document_as();
    /// Writes the drawing to `path` and waits for the disk. The drawing takes the name only once
    /// it is written, so a failed "Save As" leaves the name and the recent files as they were.
    /// @param path the file written
    /// @return whether it was written
    bool save_to(const QString& path);
    /// What a save does with the drawing's name once its file is written.
    enum class SaveTarget : std::uint8_t {
        Current, ///< Written to the file the drawing already has.
        NewName, ///< "Save As": the drawing takes the new name once it is written.
    };
    /// Saves without holding up the window: the drawing is encoded and written on another
    /// thread, and editing goes on meanwhile (Ctrl+S).
    void save_in_background();
    /// Asks for a file name, then saves in the background.
    void save_as_in_background();
    /// Writes a copy of the drawing as it is now to `path` on another thread.
    /// @param path the file written
    /// @param target whether the drawing takes `path` as its name once written
    void start_save(const QString& path, SaveTarget target);
    /// Finishes a save that ran in the background.
    /// @param path the file written
    /// @param target whether the drawing takes `path` as its name now that it is written
    /// @param revision the state of the drawing that was written
    /// @param failure why it was not written, if it was not
    void land_save(
        const QString& path,
        SaveTarget target,
        std::uint64_t revision,
        std::optional<infra::FileError> failure);
    /// Waits for the save running in the background, if any.
    void finish_save();
    /// Waits for the save running in the background, if any, and lands it at once.
    void settle_save();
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
    /// The menu bar commands the right-click menu offers again, kept as they are built.
    struct ContextActions {
        QAction* cut = nullptr;
        QAction* copy = nullptr;
        QAction* paste = nullptr;
        QAction* duplicate = nullptr;
        QAction* remove = nullptr;
        QAction* select_all = nullptr;
        QAction* group = nullptr;
        QAction* ungroup = nullptr;
        QAction* curves = nullptr;
        QAction* flip_horizontal = nullptr;
        QAction* flip_vertical = nullptr;
        QAction* rotate_clockwise = nullptr;
        QAction* rotate_counterclockwise = nullptr;
        QMenu* shaping = nullptr;
        QMenu* order = nullptr;
        QMenu* align = nullptr;
        QMenu* bitmaps = nullptr;
    };
    ContextActions context_;
    QLabel* message_ = nullptr;
    QLabel* position_ = nullptr;
    QLabel* zoom_ = nullptr;
    QMenu* view_menu_ = nullptr;
    QTimer* autosave_timer_ = nullptr;
    QString recovery_file_;
    std::unique_ptr<QLockFile> recovery_lock_;
    SymbolsPanel* symbols_ = nullptr;
    /// The picture edit under way, if any: one at a time.
    std::optional<std::jthread> picture_job_;
    /// Eraser sweeps over pictures waiting for the picture edit under way.
    std::deque<std::pair<std::vector<domain::ShapeId>, domain::Path>> pending_sweeps_;
    /// The recent files the Open Recent menu lists.
    QStringList shown_recent_;
    UpdateChecker* updates_ = nullptr;
    QPushButton* update_button_ = nullptr;
    /// The person asked (button or menu): failures and "up to date" are shown, not only found
    /// releases.
    bool update_requested_ = false;
    /// Closing for an update: the drawing is kept, no question is asked.
    bool updating_ = false;
    /// Whether the window took back the place it was left in at its last close.
    bool placement_restored_ = false;
    /// The save being written in the background, if any.
    std::optional<std::jthread> save_job_;
    /// The recovery copy being written, if any. Declared last so it is waited for first when
    /// the window goes away.
    std::optional<std::jthread> recovery_job_;
};

} // namespace borba::draw::ui
