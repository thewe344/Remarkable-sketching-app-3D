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
#include "render/scene_renderer.h"

// The whole application apart from the platform: the drawing screen, the list of
// sketches, the button bar and automatic saving. Positions are screen pixels and times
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
    bool viewMoving(int64_t now) const { return session_.animating() || session_.livePull() || gesture_.moving(now); }
    int framesDrawn() const { return frames_; }  // of a moving view, since it last rested

    // Writes the open sketch if it changed. False if that failed.
    bool save();

    Session& session() { return session_; }
    void setFrameInterval(int64_t us) { frameInterval_ = us; }

private:
    enum class Screen { Drawing, List };
    enum class Action {
        None,
        Brush, Eraser, Fill, Extrude, Surface, Mirror, Depth, Light,   // drawing, first row
        Sketches, Undo, Redo, Dots, Snap, Reset,                       // second row
        PickBrush, PickSize, PickTone, Done,                           // choices
        New, Previous, Next, Delete                                    // list
    };
    struct Button {
        Action action;
        const char* label;  // empty for a gap
        bool on = false;
        int value = 0;
    };

    bool onBar(Vec2 p) const { return p.y >= scene_.height(); }
    // Rows of equally wide buttons.
    std::vector<std::vector<Button>> buttons() const;
    Rect buttonArea(size_t row, size_t rows, size_t index, size_t count) const;  // on the bar
    void drawSample(Rect r, const Button& button);
    const char* hint() const;
    void pressBar(Vec2 p);
    void pressCube(Vec2 p);
    void pressList(Vec2 p);
    void openList();
    void openSketch(const std::string& path);
    void newSketch();
    void drawBar();
    void drawList();
    Rect cell(int index) const;
    int pageCount() const;

    Library library_;
    Canvas scene_, bar_;
    Session session_;
    SceneRenderer renderer_;
    ViewCube cube_;
    TouchGesture gesture_;
    Screen screen_ = Screen::Drawing;

    std::string path_;  // of the open sketch; empty until it is first saved
    uint64_t savedChanges_ = 0;
    uint64_t savedRevision_ = 0;
    uint64_t seenChanges_ = 0;
    int64_t saveAt_ = -1;
    bool saveFailed_ = false;

    std::vector<Library::Entry> entries_;
    int page_ = 0;
    bool deleting_ = false;
    int marked_ = -1;  // entry to delete if it is tapped again
    bool listChanged_ = false;

    enum class Choice { None, Brush, Tone } choice_ = Choice::None;
    std::string shownBar_;
    bool penNear_ = false, penDrawing_ = false;
    int64_t penLeft_ = -1;
    // Where the pen has been resting, and since when; -1 if resting does nothing more.
    Vec2 restAt_;
    int64_t restSince_ = -1;
    int64_t frameInterval_ = 16000;
    int64_t lastFrame_ = 0;
    int64_t lastTick_ = -1;
    int64_t cleanAt_ = -1;
    bool wasMoving_ = false;
    int frames_ = 0;
};
