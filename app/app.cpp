#include "app/app.h"

#include <algorithm>
#include <cstdio>

#include "core/file.h"
#include "render/brush.h"

namespace {
constexpr int kHintHeight = 44, kButtonHeight = 84, kBarHeight = kHintHeight + 2 * kButtonHeight;
constexpr int kTextScale = 3;
constexpr int kCubeSize = 250, kCubeMargin = 6;
constexpr int kColumns = 3, kRows = 3, kPerPage = kColumns * kRows;
constexpr int kListTop = 130, kCellMargin = 14, kCaptionHeight = 70;
// AppLoad opens its title bar when a finger swipes down from here.
constexpr float kSwipeZone = 100;
constexpr int64_t kSaveDelay = 4000000;
constexpr int64_t kPenLinger = 500000;
constexpr int64_t kCleanDelay = 300000;
// Holding the pen still this long, within this distance, corrects the line.
constexpr int64_t kRestTime = 600000;
constexpr float kRestPx = 5;

void centredText(Canvas& canvas, Rect r, const char* s, int scale, bool black) {
    canvas.text(r.x0 + (r.width() - textWidth(s, scale)) / 2,
                r.y0 + (r.height() - textHeight(scale)) / 2, s, scale, black);
}

void frame(Canvas& canvas, Rect r, int thickness) {
    canvas.fill(r, true);
    canvas.fill({r.x0 + thickness, r.y0 + thickness, r.x1 - thickness, r.y1 - thickness}, false);
}
}  // namespace

App::App(int width, int height, const std::string& directory)
    : library_(directory), scene_(width, height - kBarHeight), bar_(width, kBarHeight),
      session_(width, height - kBarHeight),
      cube_({width - kCubeSize - kCubeMargin, height - kBarHeight - kCubeSize - kCubeMargin, width - kCubeMargin,
             height - kBarHeight - kCubeMargin}),
      gesture_(session_) {
    savedRevision_ = session_.revision();
    if (!library_.list().empty()) openList();
}

// Input

void App::penDown(Vec2 p, float pressure, int64_t now, bool eraser) {
    gesture_.cancel();
    penDrawing_ = false;
    if (onBar(p)) {
        pressBar(p);
    } else if (screen_ == Screen::List) {
        pressList(p);
    } else if (cube_.contains(p)) {
        pressCube(p);
    } else {
        penDrawing_ = true;
        choice_ = Choice::None;
        session_.penDown(p, pressure, eraser);
        restAt_ = p;
        restSince_ = now;
    }
}

void App::penMove(Vec2 p, float pressure, int64_t now) {
    if (!penDrawing_) return;
    session_.penMove(p, pressure);
    if (length(p - restAt_) > kRestPx) {
        restAt_ = p;
        restSince_ = now;
    }
}

void App::penUp(int64_t) {
    if (penDrawing_) session_.penUp();
    penDrawing_ = false;
    restSince_ = -1;
}

void App::setPenNear(bool near, int64_t now) {
    if (penNear_ && !near) penLeft_ = now;
    penNear_ = near;
}

void App::touch(int id, Vec2 p, int64_t now) {
    bool penAround = penNear_ || penDrawing_ || (penLeft_ >= 0 && now - penLeft_ < kPenLinger);
    // A palm often lands before the pen is noticed, so this also ends a movement.
    bool swipe = gesture_.idle() && p.y < kSwipeZone;
    gesture_.touch(id, p, now, !penAround && !swipe);
}

void App::release(int id, int64_t now) {
    std::optional<Vec2> tap = gesture_.release(id, now);
    if (!tap) return;
    if (onBar(*tap)) pressBar(*tap);
    else if (screen_ == Screen::List) pressList(*tap);
    else if (cube_.contains(*tap)) pressCube(*tap);
}

void App::pressCube(Vec2 p) {
    ViewCube::Press press = cube_.press(session_.camera(), p);
    if (press.eye) session_.lookFrom(*press.eye);
    else session_.turn(press.x, press.y);
}

// Buttons

std::vector<std::vector<App::Button>> App::buttons() const {
    using Mode = Session::Mode;
    if (screen_ == Screen::List)
        return {{{Action::New, "NEW SKETCH"},
                 {Action::Previous, page_ > 0 ? "PREVIOUS" : ""},
                 {Action::Next, page_ + 1 < pageCount() ? "NEXT" : ""},
                 {Action::Delete, "DELETE", deleting_}}};
    if (choice_ == Choice::Brush) {
        std::vector<std::vector<Button>> rows(2);
        for (int i = 0; i < kBrushes; ++i)
            rows[0].push_back({Action::PickBrush, kBrushNames[i], int(session_.brush()) == i, i});
        for (int i = 0; i < kBrushSizeCount; ++i)
            rows[1].push_back({Action::PickSize, "SIZE", session_.brushSize() == i, i});
        rows[1].push_back({Action::Done, "DONE"});
        return rows;
    }
    if (choice_ == Choice::Tone) {
        std::vector<std::vector<Button>> rows(2);
        for (int i = 0; i < kToneCount; ++i)
            rows[0].push_back({Action::PickTone, kToneNames[i], session_.tone() == i, i});
        rows[1].push_back({Action::Done, "DONE"});
        return rows;
    }
    Mode mode = session_.mode();
    bool guide = session_.document().guide().has_value();
    return {{{Action::Brush, kBrushNames[int(session_.brush())], mode == Mode::Draw},
             {Action::Eraser, "ERASER", mode == Mode::Erase},
             {Action::Fill, "FILL", mode == Mode::Fill},
             {Action::Extrude, "PULL", mode == Mode::Extrude},
             {Action::Surface, "SURFACE", mode == Mode::Guide},
             {Action::Mirror, "MIRROR", session_.mirror()},
             {Action::Depth, "DEPTH", session_.depthCue()},
             {Action::Light, "LIGHT", session_.light()}},
            {{Action::Sketches, "SKETCHES"},
             {Action::Undo, "UNDO"},
             {Action::Redo, "REDO"},
             {Action::Snap, "SNAP", session_.snap()},
             {Action::Reset, "RESET VIEW"},
             {Action::Dots, !guide ? "" : session_.guideVisible() ? "HIDE DOTS" : "SHOW DOTS"}}};
}

const char* App::hint() const {
    if (saveFailed_) return "COULD NOT SAVE. THE TABLET MAY BE FULL.";
    if (screen_ == Screen::List) {
        if (marked_ >= 0) return "TAP THE SAME SKETCH AGAIN TO DELETE IT";
        if (deleting_) return "TAP THE SKETCH TO DELETE";
        return "TAP A SKETCH TO OPEN IT";
    }
    if (*session_.note()) return session_.note();
    if (choice_ == Choice::Brush) return "CHOOSE A BRUSH AND A WIDTH";
    if (choice_ == Choice::Tone) return "CHOOSE THE GREY FOR FILL AND PULL";
    switch (session_.mode()) {
        case Session::Mode::Guide: return "DRAW A LINE. IT IS STRETCHED INTO A SURFACE.";
        case Session::Mode::Erase: return "RUB OUT INK, OR TAP A FACE TO REMOVE IT.";
        case Session::Mode::Fill: return "TAP INSIDE A CLOSED LINE, OR DRAW ROUND AN AREA. FILL AGAIN: GREYS.";
        case Session::Mode::Extrude: return "TURN TO THE SIDE, THEN DRAG FROM A LINE TO PULL IT INTO A SOLID.";
        case Session::Mode::Draw: break;
    }
    if (session_.document().guide() && session_.guideVisible())
        return "ON THE DOTS, INK FOLLOWS THE SURFACE. BESIDE THEM, IT IS FLAT.";
    if (session_.snap()) return "SNAP: LINES GO STRAIGHT AND JOIN CORNERS. TURN WITH THE CUBE.";
    return "HOLD THE PEN STILL AT THE END OF A LINE TO MAKE IT EXACT.";
}

Rect App::buttonArea(size_t row, size_t rows, size_t index, size_t count) const {
    int height = (bar_.height() - kHintHeight) / static_cast<int>(rows);
    int top = kHintHeight + static_cast<int>(row) * height;
    int n = static_cast<int>(count), i = static_cast<int>(index);
    return {i * bar_.width() / n + 3, top, (i + 1) * bar_.width() / n - 3, top + height - 6};
}

void App::pressBar(Vec2 p) {
    using Mode = Session::Mode;
    auto rows = buttons();
    float y = p.y - scene_.height() - kHintHeight;
    if (y < 0) return;
    size_t row = std::min(static_cast<size_t>(y * rows.size() / (bar_.height() - kHintHeight)), rows.size() - 1);
    int count = static_cast<int>(rows[row].size());
    const Button& button = rows[row][std::clamp(static_cast<int>(p.x * count / bar_.width()), 0, count - 1)];
    if (!*button.label) return;
    bool wasDeleting = deleting_;
    deleting_ = false;
    marked_ = -1;
    // A second press puts a tool away.
    auto choose = [&](Mode mode) { session_.setMode(session_.mode() == mode ? Mode::Draw : mode); };
    switch (button.action) {
        case Action::None: break;
        case Action::Brush:
            if (session_.mode() == Mode::Draw) choice_ = Choice::Brush;
            session_.setMode(Mode::Draw);
            break;
        case Action::Eraser: choose(Mode::Erase); break;
        case Action::Fill:
            if (session_.mode() == Mode::Fill) choice_ = Choice::Tone;
            session_.setMode(Mode::Fill);
            break;
        case Action::Extrude: choose(Mode::Extrude); break;
        case Action::Surface: choose(Mode::Guide); break;
        case Action::Mirror: session_.toggleMirror(); break;
        case Action::Depth: session_.toggleDepthCue(); break;
        case Action::Light: session_.toggleLight(); break;
        case Action::Sketches:
            if (save()) openList();
            break;
        case Action::Undo: session_.undo(); break;
        case Action::Redo: session_.redo(); break;
        case Action::Dots: session_.toggleGuideVisible(); break;
        case Action::Snap: session_.toggleSnap(); break;
        case Action::Reset: session_.resetView(); break;
        case Action::PickBrush: session_.setBrush(static_cast<::Brush>(button.value)); break;
        case Action::PickSize: session_.setBrushSize(button.value); break;
        case Action::PickTone: session_.setTone(button.value); break;
        case Action::Done: choice_ = Choice::None; break;
        case Action::New: newSketch(); break;
        case Action::Previous: --page_; break;
        case Action::Next: ++page_; break;
        case Action::Delete: deleting_ = !wasDeleting; break;
    }
    if (screen_ == Screen::List) listChanged_ = true;
}

// The list of sketches

int App::pageCount() const { return std::max((int(entries_.size()) + kPerPage - 1) / kPerPage, 1); }

Rect App::cell(int index) const {
    int w = scene_.width() / kColumns, h = (scene_.height() - kListTop) / kRows;
    int x = index % kColumns * w, y = kListTop + index / kColumns * h;
    return {x + kCellMargin, y + kCellMargin, x + w - kCellMargin, y + h - kCellMargin};
}

void App::pressList(Vec2 p) {
    for (int i = 0; i < kPerPage; ++i) {
        size_t entry = page_ * kPerPage + i;
        Rect r = cell(i);
        if (entry >= entries_.size() || p.x < r.x0 || p.x >= r.x1 || p.y < r.y0 || p.y >= r.y1)
            continue;
        if (!deleting_) {
            openSketch(entries_[entry].path);
            return;
        }
        if (marked_ != static_cast<int>(entry)) {
            marked_ = static_cast<int>(entry);
        } else {
            library_.remove(entries_[entry].path);
            openList();
        }
        listChanged_ = true;
        return;
    }
}

void App::openList() {
    entries_ = library_.list();
    choice_ = Choice::None;
    screen_ = Screen::List;
    page_ = std::min(page_, pageCount() - 1);
    deleting_ = false;
    marked_ = -1;
    listChanged_ = true;
}

void App::openSketch(const std::string& path) {
    std::optional<Sketch> sketch = loadSketch(path);
    if (!sketch) return;  // its cell says that it cannot be read
    Camera camera = sketch->camera(scene_.width(), scene_.height());
    session_.open(std::move(sketch->document), camera);
    path_ = path;
    seenChanges_ = savedChanges_ = session_.document().changes();
    savedRevision_ = session_.revision();
    screen_ = Screen::Drawing;
}

void App::newSketch() {
    session_.open({}, Camera(scene_.width(), scene_.height()));
    path_.clear();
    seenChanges_ = savedChanges_ = session_.document().changes();
    savedRevision_ = session_.revision();
    screen_ = Screen::Drawing;
}

bool App::save() {
    saveAt_ = -1;
    if (screen_ == Screen::List) return true;
    const Document& document = session_.document();
    bool changed = document.changes() != savedChanges_;
    // The view is worth keeping too, but not a new file.
    if (!changed && (path_.empty() || session_.revision() == savedRevision_)) return true;
    if (document.empty() && path_.empty()) return true;
    std::string path = path_.empty() ? library_.newPath() : path_;
    saveFailed_ = !saveSketch(path, Sketch::from(document, session_.camera()));
    if (saveFailed_) return false;
    path_ = path;
    savedChanges_ = document.changes();
    savedRevision_ = session_.revision();
    return true;
}

// Drawing

void App::drawList() {
    scene_.clear();
    scene_.text(40, 50, "SKETCHES", 6, true);
    char text[64];
    std::snprintf(text, sizeof text, "PAGE %d / %d", page_ + 1, pageCount());
    scene_.text(500, 68, text, 3, true);
    if (entries_.empty())
        centredText(scene_, {0, kListTop, scene_.width(), scene_.height()}, "NO SKETCHES YET", 4, true);
    for (int i = 0; i < kPerPage && page_ * kPerPage + i < int(entries_.size()); ++i) {
        int index = page_ * kPerPage + i;
        const Library::Entry& entry = entries_[index];
        Rect r = cell(i);
        frame(scene_, r, index == marked_ ? 10 : 2);

        Rect picture{r.x0 + 12, r.y0 + 12, r.x1 - 12, r.y1 - kCaptionHeight};
        if (std::optional<Sketch> sketch = loadSketch(entry.path)) {
            Canvas small(picture.width(), picture.height());
            Session view(small.width(), small.height());
            Camera camera = sketch->camera(small.width(), small.height());
            view.open(std::move(sketch->document), camera);
            view.toggleGuideVisible();
            SceneRenderer().update(view, small);
            scene_.copy(small, picture.x0, picture.y0);
        } else {
            centredText(scene_, picture, "CANNOT READ", 3, true);
        }
        std::snprintf(text, sizeof text, "SKETCH %d", entry.number);
        scene_.text(r.x0 + 20, r.y1 - 58, text, 3, true);
        std::tm local{};
        localtime_r(&entry.modified, &local);
        std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &local);
        scene_.text(r.x0 + 20, r.y1 - 28, text, 2, true);
    }
}

void App::drawBar() {
    auto rows = buttons();
    std::string content = hint();
    for (const auto& row : rows)
        for (const Button& b : row) content += std::string("|") + b.label + (b.on ? "*" : "");
    if (choice_ == Choice::Brush) content += std::to_string(int(session_.brush()));
    if (content == shownBar_) return;
    shownBar_ = content;

    bar_.fill({0, 0, bar_.width(), bar_.height()}, false);
    bar_.fill({0, 0, bar_.width(), 2}, true);
    centredText(bar_, {0, 0, bar_.width(), kHintHeight}, hint(), 3, true);
    for (size_t row = 0; row < rows.size(); ++row) {
        for (size_t i = 0; i < rows[row].size(); ++i) {
            const Button& b = rows[row][i];
            if (!*b.label) continue;
            Rect r = buttonArea(row, rows.size(), i, rows[row].size());
            bool sample = b.action == Action::PickBrush || b.action == Action::PickSize || b.action == Action::PickTone;
            if (sample) {
                frame(bar_, r, b.on ? 7 : 2);
                drawSample(r, b);
            } else {
                if (b.on) bar_.fill(r, true);
                else frame(bar_, r, 2);
                centredText(bar_, r, b.label, kTextScale, !b.on);
            }
        }
    }
}

// Shows what a brush, a width or a grey looks like.
void App::drawSample(Rect r, const Button& b) {
    bool named = b.action != Action::PickSize;
    if (named) centredText(bar_, {r.x0, r.y1 - 32, r.x1, r.y1 - 8}, b.label, 2, true);
    if (b.action == Action::PickTone) {
        std::vector<float> depth(static_cast<size_t>(bar_.width()) * bar_.height(), 1.0f);
        Vec2 a{r.x0 + 20.0f, r.y0 + 12.0f}, c{r.x1 - 20.0f, r.y1 - 36.0f};
        bar_.polygon({a, {c.x, a.y}, c, {a.x, c.y}}, kTones[b.value], {}, 0, depth);
        return;
    }
    ::Brush brush = b.action == Action::PickBrush ? static_cast<::Brush>(b.value) : session_.brush();
    float size = b.action == Action::PickSize ? kBrushSizes[b.value] : 1;
    float middle = (r.y0 + (named ? r.y1 - 30 : r.y1)) / 2.0f, limit = named ? 18.0f : 32.0f;
    auto mark = [&](float t) {
        Mark m = markOf(brush, 0.15f + 0.75f * t, size);
        m.radius = std::min(m.radius, limit);
        return m;
    };
    constexpr int kSteps = 24;
    auto at = [&](float t) {
        return Vec2{r.x0 + 45 + (r.width() - 90) * t, middle + (named ? 5 : 0) * std::sin(t * 2 * kPi)};
    };
    for (int i = 0; i < kSteps; ++i) {
        float t = static_cast<float>(i) / kSteps, u = static_cast<float>(i + 1) / kSteps;
        Mark m = mark(t), n = mark(u);
        bar_.line(at(t), m.radius, at(u), n.radius, {m.density, n.density, m.grain});
    }
}

void App::update(int64_t now, const Show& show) {
    if (session_.document().changes() != seenChanges_) {
        seenChanges_ = session_.document().changes();
        saveAt_ = now + kSaveDelay;
    }
    if (saveAt_ >= 0 && now >= saveAt_ && !session_.penIsDown() && !viewMoving(now) && !penNear_)
        save();

    if (penDrawing_ && restSince_ >= 0 && now - restSince_ >= kRestTime) {
        session_.correct();
        restSince_ = -1;  // until the pen moves on
    }

    bool moving = viewMoving(now);
    if (screen_ == Screen::List) {
        if (listChanged_) drawList();
        listChanged_ = false;
    } else if (!moving || !wasMoving_ || now - lastFrame_ >= frameInterval_) {
        if (moving && !wasMoving_) frames_ = 0;
        if (session_.animating()) {
            session_.tick(lastTick_ < 0 ? 0 : (now - lastTick_) / 1e6f);
            lastTick_ = session_.animating() ? now : -1;
            moving = viewMoving(now);
        } else {
            lastTick_ = -1;
        }
        renderer_.update(session_, scene_, moving);
        // The cube lies on top of the drawing.
        Rect d = scene_.dirty(), c = cube_.area();
        if (d.x0 < c.x1 && c.x0 < d.x1 && d.y0 < c.y1 && c.y0 < d.y1) cube_.draw(session_.camera(), scene_);
        if (moving) {
            lastFrame_ = now;
            ++frames_;
        }
        if (moving) cleanAt_ = -1;
        else if (wasMoving_) cleanAt_ = now + kCleanDelay;
        wasMoving_ = moving;
    }
    if (screen_ == Screen::List) wasMoving_ = false;
    drawBar();

    Rect area = scene_.takeDirty();
    if (!area.empty()) show(scene_, area, 0);
    area = bar_.takeDirty();
    if (!area.empty()) show(bar_, area, scene_.height());
}

int64_t App::wait(int64_t now) const {
    int64_t due = -1;
    auto at = [&](int64_t t) { due = due < 0 ? t : std::min(due, t); };
    if (session_.animating()) at(lastFrame_ + frameInterval_);
    if (session_.livePull() && lastFrame_ + frameInterval_ > now) at(lastFrame_ + frameInterval_);
    if (penDrawing_ && restSince_ >= 0) at(restSince_ + kRestTime);
    if (gesture_.moving(now)) {
        at(gesture_.restsAt());
        // A finger position that has not been drawn yet.
        if (lastFrame_ + frameInterval_ > now) at(lastFrame_ + frameInterval_);
    }
    if (cleanAt_ >= 0) at(cleanAt_);
    // Saving also waits for pen and fingers to leave; look again then.
    bool busy = penNear_ || session_.penIsDown() || viewMoving(now);
    if (saveAt_ >= 0) at(busy ? std::max(saveAt_, now + 500000) : saveAt_);
    // The full picture after a movement is still to be drawn.
    if (screen_ == Screen::Drawing && wasMoving_ && !viewMoving(now)) at(now);
    return due < 0 ? -1 : std::max<int64_t>(due - now, 0);
}

bool App::takeCleanRequest(int64_t now) {
    if (cleanAt_ < 0 || now < cleanAt_) return false;
    cleanAt_ = -1;
    return !session_.penIsDown();
}
