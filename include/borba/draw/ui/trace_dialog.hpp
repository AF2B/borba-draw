#pragma once

#include <QDialog>
#include <QImage>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/domain/vectorize.hpp"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QTimer;

namespace borba::draw::ui {

/// What the user settled on in the trace dialog.
struct TraceChoice {
    domain::TraceResult result;                                    ///< The pieces, in image pixels.
    application::AnchorFate image = application::AnchorFate::Keep; ///< Whether the image stays.
    bool grouped = true;                                           ///< Pieces go in one group.
};

/// Side by side: the image and its tracing.
class TracePreview final : public QWidget {
public:
    /// @param parent the dialog
    explicit TracePreview(QWidget* parent);

    /// @param image the picture traced
    void set_image(QImage image);

    /// @param result the latest tracing, or nothing while it runs
    void set_result(std::optional<domain::TraceResult> result);

    /// @param shown whether the picture shows faintly under the tracing
    void set_image_under(bool shown);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage image_;
    std::optional<domain::TraceResult> result_;
    bool image_under_ = false;
};

/// Bitmap tracing with a live preview: presets, the subject's separation, clean-up and the
/// look of the curves. Tracing runs in the background and restarts on every change.
class TraceDialog final : public QDialog {
public:
    /// The tracing chosen, or nothing when cancelled.
    /// @param parent the window the dialog belongs to
    /// @param raster the picture traced
    static std::optional<TraceChoice> ask(QWidget* parent, domain::Raster raster);

    /// @param parent the window the dialog belongs to
    /// @param raster the picture traced
    TraceDialog(QWidget* parent, domain::Raster raster);
    ~TraceDialog() override;

    TraceDialog(const TraceDialog&) = delete;
    TraceDialog& operator=(const TraceDialog&) = delete;
    TraceDialog(TraceDialog&&) = delete;
    TraceDialog& operator=(TraceDialog&&) = delete;

    /// The latest tracing and the options around it; no pieces while tracing runs.
    [[nodiscard]] TraceChoice choice() const;

private:
    /// A tracing in the background.
    struct Job {
        std::shared_ptr<std::atomic<bool>> done;
        std::jthread thread;
    };

    void build_controls(QFormLayout* form);
    void show_preset(domain::TracePreset preset);
    void show_settings(const domain::TraceSettings& settings);
    [[nodiscard]] domain::TraceSettings settings() const;
    void update_rows();
    void schedule();
    void retrace();
    void finish_jobs();
    void show_result(
        std::uint64_t generation, std::optional<domain::TraceResult> result, double seconds);

    std::shared_ptr<const domain::Raster> raster_;
    std::vector<Job> jobs_;
    std::uint64_t generation_ = 0;
    std::optional<domain::TraceResult> result_;
    bool loading_ = false;

    TracePreview* preview_ = nullptr;
    QFormLayout* form_ = nullptr;
    QComboBox* preset_ = nullptr;
    QComboBox* mode_ = nullptr;
    QComboBox* separation_ = nullptr;
    QCheckBox* automatic_threshold_ = nullptr;
    QSlider* threshold_ = nullptr;
    QSlider* background_tolerance_ = nullptr;
    QSpinBox* colours_ = nullptr;
    QSlider* merge_ = nullptr;
    QCheckBox* remove_background_ = nullptr;
    QSpinBox* noise_ = nullptr;
    QSpinBox* speckle_ = nullptr;
    QCheckBox* fill_holes_ = nullptr;
    QSlider* smoothing_ = nullptr;
    QSlider* corners_ = nullptr;
    QSlider* accuracy_ = nullptr;
    QComboBox* detail_ = nullptr;
    QCheckBox* image_under_ = nullptr;
    QCheckBox* delete_image_ = nullptr;
    QCheckBox* group_ = nullptr;
    QLabel* status_ = nullptr;
    QPushButton* accept_ = nullptr;
    QTimer* debounce_ = nullptr;
};

} // namespace borba::draw::ui
