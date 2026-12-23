#pragma once

#include <QObject>
#include <QColor>
#include <QRectF>
#include <functional>
#include <memory>

class QImage;
class QPainter;
class QWidget;

namespace studio::glass {

// One outline in device-independent coordinates for the foreground, its
// material and the native blur mask (also for a downscaled, short work area).
struct Shape {
    QRectF box;
    qreal radius{};
};

enum class Finish { Pill, Desk, Translator };
void film(QPainter&, const Shape&, Finish, bool solid = false, QColor tint = {}, int transparency = 32, qreal pillWeight = 0.);
void tile(QPainter&, const QRectF&, bool highlighted);

inline constexpr float blurPixels = 30.f;
inline constexpr float saturation = 1.55f;
// Settings preview only. The input is a reduced copy of the bundled art.
QImage softenArtwork(const QImage&, int radius);
void paintArtwork(QPainter&, const Shape&, const QImage&, QRectF scene);

// Only the background gets blurred. The ordinary Qt widgets keep their
// per-pixel alpha, accessibility tree, keyboard focus and input handling.
class Backdrop final : public QObject {
public:
    using Outline = std::function<Shape()>;
    Backdrop(QWidget&, Outline);
    ~Backdrop() override;
    void refresh();
    void nativeMessage(void*);
    bool solid() const { return native_ && !showing_; }
private:
    struct Plane;
    bool eventFilter(QObject*, QEvent*) override;
    void conceal();
    void discard();
    QWidget& window_;
    Outline outline_;
    std::unique_ptr<Plane> plane_;
    bool native_ = false;
    bool showing_ = false;
    bool failed_ = false;
    bool changing_ = false;
    bool checking_ = false;
    int pendingChecks_ = 0;
};
} // namespace studio::glass
