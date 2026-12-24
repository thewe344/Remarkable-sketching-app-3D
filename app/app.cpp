#include "app/app.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include "app/help.h"
#include "core/file.h"
#include "render/brush.h"
#include "render/export.h"

namespace {
constexpr int kTopHeight = 98;
constexpr int kHintHeight = 48, kOptionsHeight = 104, kToolsHeight = 112;
constexpr int kDockHeight = kHintHeight + kOptionsHeight + kToolsHeight;
constexpr int kCubeSize = 250, kCubeMargin = 6;
constexpr int kColumns = 3, kRows = 3, kPerPage = kColumns * kRows;
constexpr int kCardMargin = 14, kCaptionHeight = 84;
constexpr int kExportScale = 2;
// AppLoad opens its title bar when a finger swipes down from here.
constexpr float kSwipeZone = 100;
constexpr int64_t kSaveDelay = 4000000;
constexpr int64_t kPenLinger = 500000;
constexpr int64_t kCleanDelay = 300000;
// Holding the pen still this long, within this distance, corrects the line.
constexpr int64_t kRestTime = 600000;
constexpr float kRestPx = 5;
constexpr float kTapPx = 40, kSwipePx = 150;
constexpr int64_t kDoubleTap = 450000;
constexpr int64_t kLostFinger = 1500000;

bool within(Rect r, Vec2 p) { return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1; }

void centredText(Canvas& canvas, Rect r, const std::string& s, Font font, bool black = true) {
    canvas.text(r.x0 + (r.width() - textWidth(s, font)) / 2, r.y0 + (r.height() - textHeight(font)) / 2, s, font,
                black);
}

void outline(Canvas& canvas, Rect r, int radius, int thickness) {
    canvas.roundRect(r, radius, true);
    canvas.roundRect({r.x0 + thickness, r.y0 + thickness, r.x1 - thickness, r.y1 - thickness}, radius - thickness, false);
}

Rect inset(Rect r, int by) { return {r.x0 + by, r.y0 + by, r.x1 - by, r.y1 - by}; }
}  // namespace

App::App(int width, int height, const std::string& directory)
    : library_(directory), top_(width, kTopHeight), scene_(width, height - kTopHeight - kDockHeight),
      dock_(width, kDockHeight), session_(width, scene_.height()),
      cube_({width - kCubeSize - kCubeMargin, scene_.height() - kCubeSize - kCubeMargin, width - kCubeMargin,
             scene_.height() - kCubeMargin}),
      gesture_(session_) {
    std::ifstream in(library_.directory() + "/settings");
    std::string text{std::istreambuf_iterator<char>(in), {}};
    applySettings(text);
    savedSettings_ = settings();
    savedRevision_ = session_.revision();
    if (!library_.list().empty()) openGallery();
    // The first time, before anything else.
    if (text.empty()) {
        beforeHelp_ = screen_;
        show(Screen::Help);
    }
}

// Settings, one "name number" on each line

std::string App::settings() const {
    std::ostringstream out;
    out << "version 1\nbrush " << int(session_.brush()) << "\n";
    for (int i = 0; i < kBrushes; ++i) out << "size" << i << " " << session_.brushSize(static_cast<::Brush>(i)) << "\n";
    const Session::Look& look = session_.look();
    out << "eraser " << session_.eraserSize() << "\nwhole " << session_.eraseWhole() << "\ntone " << session_.tone()
        << "\nsnap " << session_.snap() << "\nperspective " << look.perspective << "\ngrid " << look.grid << "\ndepth "
        << look.depthCue << "\nlight " << look.light << "\n";
    return out.str();
}

void App::applySettings(const std::string& text) {
    std::istringstream in(text);
    std::string name;
    int value = 0, brush = 0;
    Session::Look look = session_.look();
    while (in >> name >> value) {
        auto choice = [&](int count) { return std::clamp(value, 0, count - 1); };
        if (name == "brush") brush = choice(kBrushes);
        if (name.size() == 5 && name.compare(0, 4, "size") == 0 && name[4] >= '0' && name[4] < '0' + kBrushes) {
            session_.setBrush(static_cast<::Brush>(name[4] - '0'));
            session_.setBrushSize(choice(kBrushSizeCount));
        }
        if (name == "eraser") session_.setEraserSize(choice(kEraserSizeCount));
        if (name == "whole" && bool(value) != session_.eraseWhole()) session_.toggleEraseWhole();
        if (name == "tone") session_.setTone(choice(kToneCount));
        if (name == "snap" && bool(value) != session_.snap()) session_.toggleSnap();
        if (name == "perspective") look.perspective = value;
        if (name == "grid") look.grid = value;
        if (name == "depth") look.depthCue = value;
        if (name == "light") look.light = value;
    }
    session_.setBrush(static_cast<::Brush>(brush));
    session_.setLook(look);
}

// Input

void App::penDown(Vec2 p, float pressure, int64_t now, bool eraser) {
    gesture_.cancel();
    panelFinger_.reset();
    penDrawing_ = false;
    if (screen_ != Screen::Drawing || onPanel(p) || cube_.contains(toScene(p))) {
        press(p);
        return;
    }
    penDrawing_ = true;
    options_ = Options::Tool;
    message_.clear();
    session_.penDown(toScene(p), pressure, eraser);
    restAt_ = p;
    restSince_ = now;
}

void App::penMove(Vec2 p, float pressure, int64_t now) {
    if (!penDrawing_) return;
    session_.penMove(toScene(p), pressure);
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
    if (panelFinger_ && now - panelFinger_->since > kLostFinger) panelFinger_.reset();
    if (panelFinger_) {
        if (penAround || panelFinger_->id != id) panelFinger_.reset();
        else panelFinger_->last = p, panelFinger_->since = now;
        return;
    }
    if (gesture_.idle() && !penAround && (screen_ != Screen::Drawing || onPanel(p))) {
        panelFinger_ = PanelFinger{id, p, p, now};
        return;
    }
    if (screen_ != Screen::Drawing) return;
    // A palm often lands before the pen is noticed, so this also ends a movement.
    bool swipe = gesture_.idle() && p.y < kSwipeZone;
    gesture_.touch(id, toScene(p), now, !penAround && !swipe && !(gesture_.idle() && onPanel(p)));
}

void App::release(int id, int64_t now) {
    if (panelFinger_ && panelFinger_->id == id) {
        Vec2 start = panelFinger_->start, moved = panelFinger_->last - start;
        panelFinger_.reset();
        if (length(moved) < kTapPx) press(start);
        else if (screen_ == Screen::Gallery && std::abs(moved.x) > kSwipePx && std::abs(moved.x) > 2 * std::abs(moved.y))
            turnPage(moved.x < 0 ? 1 : -1);
        return;
    }
    std::optional<Vec2> tap = gesture_.release(id, now);
    if (!tap || screen_ != Screen::Drawing) return;
    if (cube_.contains(*tap)) {
        pressCube(*tap);
        return;
    }
    if (session_.mode() == Session::Mode::Select) {
        session_.tapSelect(*tap);
        return;
    }
    bool second = tappedAt_ >= 0 && now - tappedAt_ < kDoubleTap && length(*tap - tapAt_) < 2 * kTapPx;
    if (second) session_.fitView();
    tappedAt_ = second ? -1 : now;
    tapAt_ = *tap;
}

void App::pressCube(Vec2 p) {
    ViewCube::Press press = cube_.press(session_.camera(), p);
    if (press.eye) session_.lookFrom(*press.eye);
    else session_.turn(press.x, press.y);
}

void App::press(Vec2 p) {
    if (!onPanel(p)) {
        if (screen_ == Screen::Drawing) pressCube(toScene(p));
        else if (screen_ == Screen::Gallery) pressGallery(toScene(p));
        else show(beforeHelp_);
        return;
    }
    bool top = p.y < top_.height();
    Vec2 at = top ? p : toScene(p) - Vec2{0, static_cast<float>(scene_.height())};
    for (const Row& row : rows())
        for (size_t i = 0; i < row.buttons.size(); ++i)
            if (row.top == top && within(row.cell(i), at) && row.buttons[i].enabled) {
                pressButton(row.buttons[i]);
                return;
            }
}

// Buttons

Rect App::Row::cell(size_t i) const {
    int n = static_cast<int>(buttons.size()), k = static_cast<int>(i);
    int width = std::min(area.width(), widest * n), left = area.x0 + (area.width() - width) / 2;
    return {left + k * width / n, area.y0, left + (k + 1) * width / n, area.y1};
}

std::vector<App::Button> App::options() const {
    std::vector<Button> out;
    if (options_ == Options::View) {
        const Session::Look& look = session_.look();
        return {{Action::Perspective, Icon::Perspective, "Perspective", look.perspective},
                {Action::Grid, Icon::Grid, "Grid", look.grid},
                {Action::Depth, Icon::Depth, "Depth", look.depthCue},
                {Action::Light, Icon::Light, "Light", look.light},
                {Action::Fit, Icon::Fit, "Fit"},
                {Action::Home, Icon::Home, "Reset"}};
    }
    if (options_ == Options::Export)
        return {{Action::Picture, Icon::Picture, "Picture"}, {Action::Model, Icon::Model, "3D model"}};
    switch (session_.mode()) {
        case Session::Mode::Draw:
            for (int i = 0; i < kBrushes; ++i)
                out.push_back({Action::Brush, Icon::Draw, kBrushNames[i], int(session_.brush()) == i, true, i});
            for (int i = 0; i < kBrushSizeCount; ++i)
                out.push_back({Action::Size, Icon::Draw, "", session_.brushSize() == i, true, i});
            break;
        case Session::Mode::Erase:
            for (int i = 0; i < kEraserSizeCount; ++i)
                out.push_back({Action::EraserSize, Icon::Erase, "", session_.eraserSize() == i, true, i});
            out.push_back({Action::EraseWhole, Icon::Whole, "Whole lines", session_.eraseWhole()});
            break;
        case Session::Mode::Fill:
        case Session::Mode::Extrude:
            for (int i = 0; i < kToneCount; ++i)
                out.push_back({Action::Tone, Icon::Fill, kToneNames[i], session_.tone() == i, true, i});
            break;
        case Session::Mode::Guide:
            out.push_back({Action::Dots, Icon::Dots, "Show surface",
                           session_.guideVisible() && session_.document().guide(), session_.document().guide().has_value()});
            break;
        case Session::Mode::Select: {
            bool any = !session_.selection().empty();
            out = {{Action::Copy, Icon::Copy, "Copy", false, any},       {Action::Turn, Icon::Turn, "Turn 90", false, any},
                   {Action::Flip, Icon::Flip, "Flip", false, any},       {Action::Delete, Icon::Delete, "Delete", false, any},
                   {Action::All, Icon::All, "Select all"},               {Action::Deselect, Icon::None, "Deselect", false, any}};
            break;
        }
    }
    return out;
}

std::vector<App::Row> App::rows() const {
    using Mode = Session::Mode;
    int width = dock_.width();
    constexpr int kSide = 12;
    Rect top{kSide, 0, width - kSide, kTopHeight - 3};
    Rect tools{kSide, kHintHeight + kOptionsHeight, width - kSide, kDockHeight};
    Rect options{kSide, kHintHeight, width - kSide, kHintHeight + kOptionsHeight};
    if (screen_ == Screen::Help) return {{true, top, {{}, {}, {}, {}, {}, {}, {}, {}, {Action::CloseHelp, Icon::Close, "Close"}}, width}};
    if (screen_ == Screen::Gallery) {
        std::vector<Row> rows{{true, top, {{}, {}, {}, {}, {}, {}, {}, {}, {Action::Help, Icon::Help, "Help"}}, width}};
        if (!deleted_.empty()) rows.push_back({false, options, {{Action::Restore, Icon::Undo, "Bring back"}}, 220});
        if (pageCount() > 1)
            rows.push_back({false, tools,
                            {{Action::Previous, Icon::Left, "Previous", false, page_ > 0},
                             {Action::Next, Icon::Right, "Next", false, page_ + 1 < pageCount()}},
                            220});
        return rows;
    }
    Mode mode = session_.mode();
    auto tool = [&](Mode m, Icon icon, const char* label) { return Button{Action::Tool, icon, label, mode == m, true, int(m)}; };
    return {{true, top,
             {{Action::Sketches, Icon::Sketches, "Sketches"},
              {Action::Undo, Icon::Undo, "Undo", false, session_.document().canUndo()},
              {Action::Redo, Icon::Redo, "Redo", false, session_.document().canRedo()},
              {Action::Snap, Icon::Snap, "Snap", session_.snap()},
              {Action::Mirror, Icon::Mirror, "Mirror", session_.mirror()},
              {Action::View, Icon::View, "View", options_ == Options::View},
              {Action::Export, Icon::Export, "Export", options_ == Options::Export},
              {Action::Help, Icon::Help, "Help"}},
             width},
            {false, options, this->options(), 200},
            {false, tools,
             {tool(Mode::Draw, Icon::Draw, "Draw"), tool(Mode::Erase, Icon::Erase, "Erase"),
              tool(Mode::Select, Icon::Select, "Select"), tool(Mode::Fill, Icon::Fill, "Fill"),
              tool(Mode::Extrude, Icon::Pull, "Pull"), tool(Mode::Guide, Icon::Surface, "Surface")},
             width}};
}

std::string App::title() const {
    if (screen_ == Screen::Help) return "How it works";
    if (screen_ == Screen::Gallery) return "Sketches";
    return "";
}

std::string App::hint() const {
    if (saveFailed_) return "Could not save. The tablet may be full.";
    if (!message_.empty()) return message_;
    if (screen_ == Screen::Help) return "Tap anywhere to go on.";
    if (screen_ == Screen::Gallery) {
        if (pageCount() < 2) return "Tap a sketch to open it.";
        return "Page " + std::to_string(page_ + 1) + " of " + std::to_string(pageCount()) + ". Swipe to turn the page.";
    }
    if (*session_.note()) return session_.note();
    if (options_ == Options::Export) return "Saves a file on the tablet. The 3D model opens in Blender and other 3D apps.";
    if (options_ == Options::View && session_.look().grid) return "Ink lands on the grid. Tip the view to draw on the floor.";
    if (options_ == Options::View) return "Double tap with a finger also fits the sketch to the screen.";
    switch (session_.mode()) {
        case Session::Mode::Guide: return "Draw a line. It is stretched into a surface that you can draw on.";
        case Session::Mode::Erase: return "Rub out ink, or tap a face to remove it.";
        case Session::Mode::Fill: return "Tap inside a closed line, or draw round an area.";
        case Session::Mode::Extrude: return "See the line from its side, then drag from it to pull out a solid.";
        case Session::Mode::Select:
            if (session_.selection().empty()) return "Tap things, or draw a loop round them.";
            return "Drag inside the frame to move. Corner: resize. Top: rotate.";
        case Session::Mode::Draw: break;
    }
    if (session_.document().guide() && session_.guideVisible())
        return "On the dots, ink follows the surface. Beside them, it is flat.";
    if (session_.snap()) return "Straight lines snap to corners. Turn with one finger, or with the cube.";
    return "Hold the pen still at the end of a line to make it exact.";
}

void App::pressButton(const Button& button) {
    Session::Look look = session_.look();
    if (button.action != Action::None) message_.clear();
    switch (button.action) {
        case Action::None: break;
        case Action::Sketches:
            if (save()) openGallery();
            break;
        case Action::Undo: session_.undo(); break;
        case Action::Redo: session_.redo(); break;
        case Action::Snap: session_.toggleSnap(); break;
        case Action::Mirror: session_.toggleMirror(); break;
        case Action::View: options_ = options_ == Options::View ? Options::Tool : Options::View; break;
        case Action::Export: options_ = options_ == Options::Export ? Options::Tool : Options::Export; break;
        case Action::Help:
            beforeHelp_ = screen_;
            show(Screen::Help);
            break;
        case Action::CloseHelp: show(beforeHelp_); break;
        case Action::Tool:
            options_ = Options::Tool;
            session_.setMode(static_cast<Session::Mode>(button.value));
            break;
        case Action::Brush: session_.setBrush(static_cast<::Brush>(button.value)); break;
        case Action::Size: session_.setBrushSize(button.value); break;
        case Action::EraserSize: session_.setEraserSize(button.value); break;
        case Action::EraseWhole: session_.toggleEraseWhole(); break;
        case Action::Tone: session_.setTone(button.value); break;
        case Action::Dots: session_.toggleGuideVisible(); break;
        case Action::Copy: session_.copySelection(); break;
        case Action::Turn: session_.turnSelection(); break;
        case Action::Flip: session_.flipSelection(); break;
        case Action::Delete: session_.deleteSelection(); break;
        case Action::All: session_.selectAll(); break;
        case Action::Deselect: session_.clearSelection(); break;
        case Action::Perspective: look.perspective = !look.perspective; break;
        case Action::Grid: look.grid = !look.grid; break;
        case Action::Depth: look.depthCue = !look.depthCue; break;
        case Action::Light: look.light = !look.light; break;
        case Action::Fit: session_.fitView(); break;
        case Action::Home: session_.resetView(); break;
        case Action::Picture:
        case Action::Model: exportAs(button.action); break;
        case Action::Previous: turnPage(-1); break;
        case Action::Next: turnPage(1); break;
        case Action::Restore:
            library_.restore(deleted_);
            openGallery();
            break;
    }
    if (button.action >= Action::Perspective && button.action <= Action::Light) session_.setLook(look);
}

void App::show(Screen screen) {
    screen_ = screen;
    pageChanged_ = wantClean_ = true;
    renderer_.invalidate();
}

// The gallery

int App::pageCount() const { return (int(entries_.size()) + kPerPage) / kPerPage; }  // with the card for a new one

Rect App::cell(int index) const {
    int w = scene_.width() / kColumns, h = scene_.height() / kRows;
    int x = index % kColumns * w, y = index / kColumns * h;
    return {x + kCardMargin, y + kCardMargin, x + w - kCardMargin, y + h - kCardMargin};
}

Rect App::cardButton(Rect card, int which) {
    int right = card.x1 - 8 - (1 - which) * 78;
    return {right - 74, card.y1 - kCaptionHeight + 4, right, card.y1 - 4};
}

void App::turnPage(int by) {
    int page = std::clamp(page_ + by, 0, pageCount() - 1);
    if (page == page_) return;
    page_ = page;
    message_.clear();
    pageChanged_ = wantClean_ = true;
}

void App::pressGallery(Vec2 p) {
    for (int i = 0; i < kPerPage; ++i) {
        Rect r = cell(i);
        int item = page_ * kPerPage + i;
        if (!within(r, p)) continue;
        if (item == 0) {
            newSketch();
            return;
        }
        if (item > int(entries_.size())) return;
        std::string path = entries_[item - 1].path;
        if (within(cardButton(r, 0), p)) {
            bool copied = !library_.duplicate(path).empty();
            page_ = 0;
            openGallery();
            message_ = copied ? "Copied. The copy is the first one." : "Could not copy it. The tablet may be full.";
        } else if (within(cardButton(r, 1), p)) {
            if (!library_.remove(path)) return;
            openGallery();
            deleted_ = path;
            message_ = "Sketch " + std::to_string(Library::number(path)) + " deleted.";
        } else {
            openSketch(path);
        }
        return;
    }
}

void App::openGallery() {
    entries_ = library_.list();
    options_ = Options::Tool;
    page_ = std::min(page_, pageCount() - 1);
    deleted_.clear();
    message_.clear();
    show(Screen::Gallery);
}

void App::openSketch(const std::string& path) {
    std::optional<Sketch> sketch = loadSketch(path);
    if (!sketch) {
        message_ = "That file is damaged, or from a newer version.";
        return;
    }
    Camera camera = sketch->camera(scene_.width(), scene_.height());
    session_.open(std::move(sketch->document), camera);
    path_ = path;
    seenChanges_ = savedChanges_ = session_.document().changes();
    savedRevision_ = session_.revision();
    message_.clear();
    show(Screen::Drawing);
}

void App::newSketch() {
    session_.open({}, Camera(scene_.width(), scene_.height()));
    path_.clear();
    seenChanges_ = savedChanges_ = session_.document().changes();
    savedRevision_ = session_.revision();
    message_.clear();
    show(Screen::Drawing);
}

bool App::save() {
    saveAt_ = -1;
    std::string file = library_.directory() + "/settings", now = settings();
    if ((now != savedSettings_ || !std::ifstream(file)) && writeFile(file, now)) savedSettings_ = now;
    if (screen_ == Screen::Gallery || (screen_ == Screen::Help && beforeHelp_ == Screen::Gallery)) return true;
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

void App::exportAs(Action what) {
    const Document& document = session_.document();
    if (document.strokes().empty() && document.shapes().empty()) {
        message_ = "There is nothing to export yet.";
        return;
    }
    if (!save()) return;
    char name[40];
    std::snprintf(name, sizeof name, "sketch-%04d", Library::number(path_));
    std::string base = library_.directory() + "/exports/" + name;
    bool done = false;
    if (what == Action::Picture) {
        Canvas picture(scene_.width() * kExportScale, scene_.height() * kExportScale);
        Session view(picture.width(), picture.height());
        Session::Look look = session_.look();
        look.grid = false;
        view.setLook(look);
        Sketch sketch = Sketch::from(document, session_.camera());
        view.open(std::move(sketch.document), sketch.camera(picture.width(), picture.height()));
        view.toggleGuideVisible();
        SceneRenderer().update(view, picture);
        done = writeFile(base + ".png", encodePng(picture));
    } else {
        done = writeFile(base + ".mtl", objMaterials()) &&
               writeFile(base + ".obj", encodeObj(document, std::string(name) + ".mtl"));
    }
    if (done) message_ = std::string("Saved as exports/") + name + (what == Action::Picture ? ".png" : ".obj");
    else message_ = "Could not save it. The tablet may be full.";
}

// Drawing

void App::drawCard(Rect r, const Library::Entry& entry) {
    outline(scene_, r, 18, 2);
    Rect picture{r.x0 + 14, r.y0 + 14, r.x1 - 14, r.y1 - kCaptionHeight - 4};
    if (std::optional<Sketch> sketch = loadSketch(entry.path)) {
        Canvas small(picture.width(), picture.height());
        Session view(small.width(), small.height());
        Session::Look look = session_.look();
        look.grid = false;
        view.setLook(look);
        Camera camera = sketch->camera(small.width(), small.height());
        view.open(std::move(sketch->document), camera);
        view.toggleGuideVisible();
        SceneRenderer().update(view, small);
        scene_.copy(small, picture.x0, picture.y0);
    } else {
        centredText(scene_, picture, "Cannot read this", Font::Body);
    }
    scene_.fill({r.x0 + 14, r.y1 - kCaptionHeight, r.x1 - 14, r.y1 - kCaptionHeight + 1}, true);
    scene_.text(r.x0 + 20, r.y1 - 66, "Sketch " + std::to_string(entry.number), Font::Body);
    std::tm local{};
    localtime_r(&entry.modified, &local);
    char text[40];
    std::strftime(text, sizeof text, "%d %b %Y, %H:%M", &local);
    scene_.text(r.x0 + 20, r.y1 - 31, text, Font::Small);
    const Icon icons[] = {Icon::Copy, Icon::Delete};
    for (int i = 0; i < 2; ++i) {
        Rect b = cardButton(r, i);
        drawIcon(scene_, icons[i], {(b.x0 + b.x1) / 2.0f, (b.y0 + b.y1) / 2.0f}, 40);
    }
}

void App::drawGallery() {
    scene_.clear();
    for (int i = 0; i < kPerPage; ++i) {
        int item = page_ * kPerPage + i;
        Rect r = cell(i);
        if (item > int(entries_.size())) break;
        if (item > 0) {
            drawCard(r, entries_[item - 1]);
            continue;
        }
        outline(scene_, r, 18, 5);
        Vec2 middle{(r.x0 + r.x1) / 2.0f, (r.y0 + r.y1) / 2.0f - 30};
        drawIcon(scene_, Icon::Plus, middle, 120);
        centredText(scene_, {r.x0, static_cast<int>(middle.y) + 80, r.x1, static_cast<int>(middle.y) + 130}, "New sketch", Font::Body);
    }
}

void App::drawPanels() {
    std::vector<Row> rows = this->rows();
    std::string hint = this->hint(), content = title() + "|" + hint + "|" + std::to_string(int(session_.brush()));
    for (const Row& row : rows)
        for (const Button& b : row.buttons)
            content += "|" + std::to_string(int(b.action)) + b.label + (b.on ? "*" : "") + (b.enabled ? "" : "-");
    if (content == shownPanels_) return;
    shownPanels_ = content;

    int width = dock_.width();
    top_.fill({0, 0, width, kTopHeight}, false);
    dock_.fill({0, 0, width, kDockHeight}, false);
    top_.fill({0, kTopHeight - 2, width, kTopHeight}, true);
    dock_.fill({0, 0, width, 2}, true);
    if (std::string name = title(); !name.empty()) top_.text(36, (kTopHeight - textHeight(Font::Title)) / 2, name, Font::Title);
    centredText(dock_, {0, 4, width, kHintHeight}, hint, Font::Body);
    if (screen_ == Screen::Drawing) dock_.fill({20, kHintHeight + kOptionsHeight, width - 20, kHintHeight + kOptionsHeight + 1}, true);
    for (const Row& row : rows)
        for (size_t i = 0; i < row.buttons.size(); ++i)
            if (row.buttons[i].action != Action::None) drawButton(row.top ? top_ : dock_, inset(row.cell(i), 5), row.buttons[i]);
}

void App::drawButton(Canvas& canvas, Rect r, const Button& b) {
    if (drawSample(canvas, r, b)) return;
    if (b.on) canvas.roundRect(r, 14, true);
    int text = textHeight(Font::Small);
    drawIcon(canvas, b.icon, {(r.x0 + r.x1) / 2.0f, r.y0 + (r.height() - text - 10) / 2.0f}, 46, !b.on, !b.enabled);
    centredText(canvas, {r.x0, r.y1 - text - 12, r.x1, r.y1 - 6}, b.label, Font::Small, !b.on);
}

// Shows what a brush, a width or a grey looks like. False for other buttons.
bool App::drawSample(Canvas& canvas, Rect r, const Button& b) {
    bool line = b.action == Action::Brush || b.action == Action::Size;
    if (!line && b.action != Action::Tone && b.action != Action::EraserSize) return false;
    if (b.on) outline(canvas, r, 14, 4);
    bool named = !b.label.empty();
    int text = textHeight(Font::Small);
    if (named) centredText(canvas, {r.x0, r.y1 - text - 14, r.x1, r.y1 - 8}, b.label, Font::Small);
    float bottom = static_cast<float>(named ? r.y1 - text - 14 : r.y1);
    Vec2 middle{(r.x0 + r.x1) / 2.0f, (r.y0 + bottom) / 2 + (named ? 3 : 0)};
    if (b.action == Action::Tone) {
        std::vector<float> depth(static_cast<size_t>(canvas.width()) * canvas.height(), 1.0f);
        Vec2 half{52, 20};
        std::vector<Vec2> box{middle - half, {middle.x + half.x, middle.y - half.y}, middle + half, {middle.x - half.x, middle.y + half.y}};
        canvas.polygon(box, kTones[b.value], {}, 0, depth);
        for (int i = 0; i < 4; ++i) canvas.line(box[i], 1, box[(i + 1) % 4], 1);
        return true;
    }
    if (b.action == Action::EraserSize) {
        float radius = kEraserRadii[b.value];
        Ink white;
        white.white = true;
        canvas.line(middle, radius, middle, radius);
        canvas.line(middle, radius - 2.5f, middle, radius - 2.5f, white);
        return true;
    }
    ::Brush brush = b.action == Action::Brush ? static_cast<::Brush>(b.value) : session_.brush();
    float size = b.action == Action::Size ? kBrushSizes[b.value] : 1, limit = named ? 17.0f : 26.0f;
    float half = r.width() / 2.0f - 30;
    auto mark = [&](float t) {
        Mark m = markOf(brush, 0.15f + 0.75f * t, size);
        m.radius = std::min(m.radius, limit);
        return m;
    };
    constexpr int kSteps = 24;
    auto at = [&](float t) { return middle + Vec2{half * (2 * t - 1), (named ? 7 : 0) * std::sin(t * 2 * kPi)}; };
    for (int i = 0; i < kSteps; ++i) {
        float t = static_cast<float>(i) / kSteps, u = static_cast<float>(i + 1) / kSteps;
        Mark m = mark(t), n = mark(u);
        canvas.line(at(t), m.radius, at(u), n.radius, {m.density, n.density, m.grain});
    }
    return true;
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

    if (wantClean_) cleanAt_ = now + kCleanDelay;
    wantClean_ = false;
    bool moving = viewMoving(now);
    if (screen_ != Screen::Drawing) {
        if (pageChanged_ && screen_ == Screen::Gallery) drawGallery();
        if (pageChanged_ && screen_ == Screen::Help) drawHelp(scene_);
        pageChanged_ = false;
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
    if (screen_ != Screen::Drawing) wasMoving_ = false;
    drawPanels();

    int y = 0;
    for (Canvas* canvas : {&top_, &scene_, &dock_}) {
        Rect area = canvas->takeDirty();
        if (!area.empty()) show(*canvas, area, y);
        y += canvas->height();
    }
}

int64_t App::wait(int64_t now) const {
    int64_t due = -1;
    auto at = [&](int64_t t) { due = due < 0 ? t : std::min(due, t); };
    if (session_.animating()) at(lastFrame_ + frameInterval_);
    if (dragging() && lastFrame_ + frameInterval_ > now) at(lastFrame_ + frameInterval_);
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
