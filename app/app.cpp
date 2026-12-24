#include "app/app.h"

#include <algorithm>
#include <cstdio>

#include "core/file.h"

namespace {
constexpr int kHintHeight = 44, kButtonHeight = 96, kBarHeight = kHintHeight + kButtonHeight;
constexpr int kTextScale = 3;
constexpr int kColumns = 3, kRows = 3, kPerPage = kColumns * kRows;
constexpr int kListTop = 130, kCellMargin = 14, kCaptionHeight = 70;
// AppLoad opens its title bar when a finger swipes down from here.
constexpr float kSwipeZone = 100;
constexpr int64_t kSaveDelay = 4000000;
constexpr int64_t kPenLinger = 500000;
constexpr int64_t kCleanDelay = 300000;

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
      session_(width, height - kBarHeight), gesture_(session_) {
    savedRevision_ = session_.revision();
    if (!library_.list().empty()) openList();
}

// Input

void App::penDown(Vec2 p, float pressure, int64_t) {
    gesture_.cancel();
    penDrawing_ = false;
    if (onBar(p)) {
        pressBar(p);
    } else if (screen_ == Screen::List) {
        pressList(p);
    } else {
        penDrawing_ = true;
        session_.penDown(p, pressure);
    }
}

void App::penMove(Vec2 p, float pressure) {
    if (penDrawing_) session_.penMove(p, pressure);
}

void App::penUp(int64_t) {
    if (penDrawing_) session_.penUp();
    penDrawing_ = false;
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
}

// Buttons

std::vector<App::Button> App::buttons() const {
    if (screen_ == Screen::List)
        return {{Action::New, "NEW SKETCH", false},
                {Action::Previous, page_ > 0 ? "PREVIOUS" : "", false},
                {Action::Next, page_ + 1 < pageCount() ? "NEXT" : "", false},
                {Action::Delete, "DELETE", deleting_}};
    bool guide = session_.document().guide().has_value();
    return {{Action::Sketches, "SKETCHES", false},
            {Action::Undo, "UNDO", false},
            {Action::Redo, "REDO", false},
            {Action::Surface, "SURFACE", session_.mode() == Session::Mode::Guide},
            {Action::Dots, !guide ? "" : session_.guideVisible() ? "HIDE DOTS" : "SHOW DOTS", false},
            {Action::Reset, "RESET VIEW", false}};
}

const char* App::hint() const {
    if (saveFailed_) return "COULD NOT SAVE. THE TABLET MAY BE FULL.";
    if (screen_ == Screen::List) {
        if (marked_ >= 0) return "TAP THE SAME SKETCH AGAIN TO DELETE IT";
        if (deleting_) return "TAP THE SKETCH TO DELETE";
        return "TAP A SKETCH TO OPEN IT";
    }
    if (session_.mode() == Session::Mode::Guide) return "DRAW A LINE. IT IS STRETCHED INTO A SURFACE.";
    if (session_.document().guide() && session_.guideVisible())
        return "ON THE DOTS, INK FOLLOWS THE SURFACE. BESIDE THEM, IT IS FLAT.";
    return "START OR END ON A LINE TO JOIN IT.  1 FINGER: ROTATE.  2: MOVE, ZOOM.";
}

void App::pressBar(Vec2 p) {
    std::vector<Button> all = buttons();
    if (p.y < scene_.height() + kHintHeight) return;
    int i = std::clamp(static_cast<int>(p.x * all.size() / bar_.width()), 0, int(all.size()) - 1);
    if (!*all[i].label) return;
    bool wasDeleting = deleting_;
    deleting_ = false;
    marked_ = -1;
    switch (all[i].action) {
        case Action::None: break;
        case Action::Sketches:
            if (save()) openList();
            break;
        case Action::Undo: session_.undo(); break;
        case Action::Redo: session_.redo(); break;
        case Action::Surface:
            if (session_.mode() == Session::Mode::Guide) session_.cancelGuide();
            else session_.newGuide();
            break;
        case Action::Dots: session_.toggleGuideVisible(); break;
        case Action::Reset: session_.resetView(); break;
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
            SceneRenderer().update(view, small, true);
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
    std::vector<Button> all = buttons();
    std::string content = hint();
    for (const Button& b : all) content += std::string("|") + b.label + (b.on ? "*" : "");
    if (content == shownBar_) return;
    shownBar_ = content;

    bar_.fill({0, 0, bar_.width(), bar_.height()}, false);
    bar_.fill({0, 0, bar_.width(), 2}, true);
    centredText(bar_, {0, 0, bar_.width(), kHintHeight}, hint(), 3, true);
    int count = static_cast<int>(all.size());
    for (int i = 0; i < count; ++i) {
        Rect r{i * bar_.width() / count + 4, kHintHeight, (i + 1) * bar_.width() / count - 4,
               bar_.height() - 6};
        if (!*all[i].label) continue;
        if (all[i].on) bar_.fill(r, true);
        else frame(bar_, r, 2);
        centredText(bar_, r, all[i].label, kTextScale, !all[i].on);
    }
}

void App::update(int64_t now, const Show& show) {
    if (session_.document().changes() != seenChanges_) {
        seenChanges_ = session_.document().changes();
        saveAt_ = now + kSaveDelay;
    }
    if (saveAt_ >= 0 && now >= saveAt_ && !session_.penIsDown() && !viewMoving(now) && !penNear_)
        save();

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
