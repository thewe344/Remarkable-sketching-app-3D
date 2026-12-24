#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "app/library.h"
#include "app/view_cube.h"
#include "core/gesture.h"
#include "core/session.h"
#include "render/canvas.h"
#include "render/icon.h"
#include "render/scene_renderer.h"

// The whole application apart from the platform: the drawing screen with its bar on top and
// its dock below, the gallery of sketches, the help page, settings and automatic saving. Positions are screen pixels and times
// are microseconds from any fixed start.
class App {
public:
    App(int width, int height, const std::string& directory);

    void penDown(Vec2 p, float pressure, int64_t now, bool eraser = false);
    void penMove(Vec2 p, float pressure, int64_t now);
    void penUp(int64_t now);
    // Fingers are ignored while the pen is near, and shortly afterwards.
    void setPenNear(bool near, int64_t now);
    void touch(int id, Vec2 p, int64_t now);  // put down or moved
    void release(int id, int64_t now);

    // Shows an area of a canvas whose top edge is at `top` on the screen.
    using Show = std::function<void(const Canvas& canvas, Rect area, int top)>;
    // Does what is due and shows what changed.
    void update(int64_t now, const Show& show);
    // Microseconds until update() has something to do without new input, or -1.
    int64_t wait(int64_t now) const;

    // True once each time the view has come to rest and the screen should be cleaned of
    // the traces that fast refreshes leave.
    bool takeCleanRequest(int64_t now);
    bool viewMoving(int64_t now) const { return session_.animating() || dragging() || gesture_.moving(now); }
    int framesDrawn() const { return frames_; }  // of a moving view, since it last rested

    // Writes the open sketch if it changed. False if that failed.
    bool save();

    void zoomAt(float factor, Vec2 p) { session_.zoomAt(factor, toScene(p)); }  // for a mouse wheel
    Session& session() { return session_; }
    int sceneTop() const { return top_.height(); }  // where the drawing begins
    void setFrameInterval(int64_t us) { frameInterval_ = us; }

private:
    enum class Screen { Drawing, Gallery, Help };
    enum class Action {
        None,
        Sketches, Undo, Redo, Snap, Mirror, View, Export, Help, CloseHelp,       // on top
        Tool,                                                                    // value: Session::Mode
        Brush, Size, EraserSize, EraseWhole, Tone, Dots,                         // options of tools
        Copy, Turn, Flip, Delete, All, Deselect,
        Perspective, Grid, Depth, Light, Fit, Home, Picture, Model,              // view and export
        Previous, Next, Restore                                                  // gallery
    };
    struct Button {
        Action action = Action::None;  // None leaves a gap
        Icon icon = Icon::Plus;
        std::string label;
        bool on = false, enabled = true;
        int value = 0;
    };
    // A row of equally wide buttons, on the bar on top or in the dock.
    struct Row {
        bool top;
        Rect area;
        std::vector<Button> buttons;
        int widest;  // buttons are no wider, and then the row is centred
        Rect cell(size_t i) const;
    };
    enum class Options { Tool, View, Export };

    Vec2 toScene(Vec2 p) const { return p - Vec2{0, static_cast<float>(top_.height())}; }
    bool onPanel(Vec2 p) const { return p.y < top_.height() || p.y >= top_.height() + scene_.height(); }
    bool dragging() const { return session_.livePull() || session_.liveTransform(); }
    std::vector<Row> rows() const;
    std::vector<Button> options() const;
    std::string title() const;
    std::string hint() const;
    void press(Vec2 p);  // anywhere but on the drawing
    void pressButton(const Button& button);
    void pressCube(Vec2 p);
    void pressGallery(Vec2 p);
    void show(Screen screen);
    void openGallery();
    void openSketch(const std::string& path);
    void newSketch();
    void exportAs(Action what);
    void drawPanels();
    void drawButton(Canvas& canvas, Rect r, const Button& button);
    bool drawSample(Canvas& canvas, Rect r, const Button& button);
    void drawGallery();
    void drawCard(Rect r, const Library::Entry& entry);
    void turnPage(int by);
    Rect cell(int index) const;
    static Rect cardButton(Rect card, int which);  // 0 copies, 1 deletes
    int pageCount() const;
    std::string settings() const;
    void applySettings(const std::string& text);

    Library library_;
    Canvas top_, scene_, dock_;
    Session session_;
    SceneRenderer renderer_;
    ViewCube cube_;
    TouchGesture gesture_;
    Screen screen_ = Screen::Drawing, beforeHelp_ = Screen::Drawing;
    bool pageChanged_ = false;  // the gallery or the help page must be drawn

    std::string path_;  // of the open sketch; empty until it is first saved
    uint64_t savedChanges_ = 0;
    uint64_t savedRevision_ = 0;
    uint64_t seenChanges_ = 0;
    int64_t saveAt_ = -1;
    bool saveFailed_ = false;
    std::string savedSettings_;
    std::string message_;  // shown until the next action

    std::vector<Library::Entry> entries_;
    int page_ = 0;
    std::string deleted_;  // the sketch that can be brought back

    Options options_ = Options::Tool;
    std::string shownPanels_;
    bool penNear_ = false, penDrawing_ = false;
    int64_t penLeft_ = -1;
    // Where the pen has been resting, and since when; -1 if resting does nothing more.
    Vec2 restAt_;
    int64_t restSince_ = -1;
    // A finger that was put down on something other than the drawing.
    struct PanelFinger {
        int id;
        Vec2 start, last;
        int64_t since;
    };
    std::optional<PanelFinger> panelFinger_;
    Vec2 tapAt_;
    int64_t tappedAt_ = -1;
    int64_t frameInterval_ = 16000;
    int64_t lastFrame_ = 0;
    int64_t lastTick_ = -1;
    int64_t cleanAt_ = -1;
    bool wantClean_ = false;
    bool wasMoving_ = false;
    int frames_ = 0;
};
