// Desktop front end: an SDL2 window with the mouse standing in for the pen.
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/app.h"

namespace {
// The reMarkable 2 screen in portrait. The window shows it scaled to fit.
constexpr int kWidth = 1404, kHeight = 1872;

const char kHelp[] =
    "Left drag             pen (with Alt: eraser)\n"
    "Right drag            one finger: rotate (or Shift + left drag)\n"
    "Middle drag           two fingers: move\n"
    "Wheel, + / -          zoom\n"
    "Ctrl+Z                undo\n"
    "Ctrl+Shift+Z, Ctrl+Y  redo\n"
    "[ / ]                 pen pressure\n"
    "Esc                   save and quit\n";

int64_t now() { return static_cast<int64_t>(SDL_GetTicks64()) * 1000; }

std::string sketchDirectory() {
    if (const char* directory = std::getenv("ORBILINE_DIR")) return directory;
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.local/share/orbiline";
}

int fail(const char* what) {
    std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
    SDL_Quit();
    return 1;
}

void upload(SDL_Texture* texture, const Canvas& canvas, Rect r, int top) {
    static std::vector<uint32_t> buffer;
    buffer.resize(static_cast<size_t>(r.width()) * r.height());
    uint32_t* out = buffer.data();
    for (int y = r.y0; y < r.y1; ++y) {
        const uint8_t* row = canvas.row(y);
        for (int x = r.x0; x < r.x1; ++x) *out++ = 0xFF000000u | row[x] * 0x010101u;
    }
    SDL_Rect dst{r.x0, r.y0 + top, r.width(), r.height()};
    SDL_UpdateTexture(texture, &dst, buffer.data(), r.width() * 4);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        std::fputs(kHelp, stdout);
        return std::string(argv[1]) == "--help" ? 0 : 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return fail("SDL_Init");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");

    SDL_Rect usable{0, 0, 1280, 800};
    SDL_GetDisplayUsableBounds(0, &usable);
    float fit = std::min({0.9f * usable.w / kWidth, 0.9f * usable.h / kHeight, 1.0f});
    SDL_Window* window = SDL_CreateWindow(
        "Orbiline", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, static_cast<int>(kWidth * fit),
        static_cast<int>(kHeight * fit), SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) return fail("SDL_CreateWindow");
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) return fail("SDL_CreateRenderer");
    // Also makes SDL report mouse positions in canvas pixels.
    SDL_RenderSetLogicalSize(renderer, kWidth, kHeight);
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                             SDL_TEXTUREACCESS_STATIC, kWidth, kHeight);
    if (!texture) return fail("SDL_CreateTexture");

    std::fputs(kHelp, stdout);
    std::fflush(stdout);

    App app(kWidth, kHeight, sketchDirectory());
    app.setFrameInterval(16000);
    float pressure = 0.35f;
    enum class Drag { None, Pen, OneFinger, TwoFingers } drag = Drag::None;
    bool running = true;

    auto fingers = [&](Vec2 p) {
        app.touch(1, p, now());
        if (drag == Drag::TwoFingers) app.touch(2, p + Vec2{200, 0}, now());
    };
    auto zoom = [&](float factor) {
        int x = 0, y = 0;
        SDL_GetMouseState(&x, &y);
        Vec2 at;
        SDL_RenderWindowToLogical(renderer, x, y, &at.x, &at.y);
        app.session().zoomAt(factor, at);
    };
    auto handle = [&](const SDL_Event& e) {
        switch (e.type) {
            case SDL_QUIT:
                running = false;
                break;
            case SDL_MOUSEBUTTONDOWN: {
                if (drag != Drag::None) break;
                Vec2 at{float(e.button.x), float(e.button.y)};
                bool shift = SDL_GetModState() & KMOD_SHIFT;
                if (e.button.button == SDL_BUTTON_MIDDLE) drag = Drag::TwoFingers;
                else if (e.button.button == SDL_BUTTON_RIGHT || shift) drag = Drag::OneFinger;
                else if (e.button.button == SDL_BUTTON_LEFT) drag = Drag::Pen;
                if (drag == Drag::Pen) app.penDown(at, pressure, now(), SDL_GetModState() & KMOD_ALT);
                else if (drag != Drag::None) fingers(at);
                SDL_CaptureMouse(SDL_TRUE);
                break;
            }
            case SDL_MOUSEMOTION: {
                Vec2 at{float(e.motion.x), float(e.motion.y)};
                if (drag == Drag::Pen) app.penMove(at, pressure, now());
                else if (drag != Drag::None) fingers(at);
                break;
            }
            case SDL_MOUSEBUTTONUP:
                if (drag == Drag::Pen) {
                    app.penUp(now());
                } else {
                    app.release(2, now());
                    app.release(1, now());
                }
                drag = Drag::None;
                SDL_CaptureMouse(SDL_FALSE);
                break;
            case SDL_MOUSEWHEEL:
                zoom(std::pow(1.1f, float(e.wheel.y)));
                break;
            case SDL_KEYDOWN: {
                bool command = e.key.keysym.mod & (KMOD_CTRL | KMOD_GUI);
                bool shift = e.key.keysym.mod & KMOD_SHIFT;
                switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_z:
                        if (command && shift) app.session().redo();
                        else if (command) app.session().undo();
                        break;
                    case SDLK_y:
                        if (command) app.session().redo();
                        break;
                    case SDLK_PLUS:
                    case SDLK_EQUALS:
                    case SDLK_KP_PLUS: zoom(1.1f); break;
                    case SDLK_MINUS:
                    case SDLK_KP_MINUS: zoom(1 / 1.1f); break;
                    case SDLK_LEFTBRACKET: pressure = std::max(pressure - 0.1f, 0.0f); break;
                    case SDLK_RIGHTBRACKET: pressure = std::min(pressure + 0.1f, 1.0f); break;
                    default: break;
                }
                break;
            }
            default:
                break;
        }
    };

    while (running) {
        app.update(now(), [&](const Canvas& canvas, Rect area, int top) {
            upload(texture, canvas, area, top);
        });
        app.takeCleanRequest(now());
        SDL_SetRenderDrawColor(renderer, 128, 128, 128, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        int64_t wait = app.wait(now());
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, wait < 0 ? -1 : static_cast<int>((wait + 999) / 1000))) {
            do handle(e);
            while (running && SDL_PollEvent(&e));
        }
    }

    bool saved = app.save();
    if (!saved) std::fprintf(stderr, "could not save the sketch\n");
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return saved ? 0 : 1;
}
