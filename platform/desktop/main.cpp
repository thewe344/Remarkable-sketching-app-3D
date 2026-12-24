// Desktop front end: an SDL2 window with the mouse standing in for the pen.
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/session.h"
#include "render/canvas.h"
#include "render/scene_renderer.h"
#include "render/toolbar.h"

namespace {
// The reMarkable 2 screen in portrait. The window shows it scaled to fit.
constexpr int kWidth = 1404, kHeight = 1872;

const char kHelp[] =
    "Left drag          pen\n"
    "Right drag         orbit (or Shift + left drag)\n"
    "Wheel, + / -       zoom\n"
    "G                  draw a new guide; again to keep the current one\n"
    "H                  show or hide the guide\n"
    "Ctrl+Z             undo\n"
    "Ctrl+Shift+Z, Ctrl+Y  redo\n"
    "[ / ]              pen pressure\n"
    "R                  reset the view\n"
    "Esc                quit\n";

int fail(const char* what) {
    std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
    SDL_Quit();
    return 1;
}

void upload(SDL_Texture* texture, Canvas& canvas, std::vector<uint32_t>& buffer) {
    Rect r = canvas.takeDirty();
    if (r.empty()) return;
    buffer.resize(static_cast<size_t>(r.width()) * r.height());
    uint32_t* out = buffer.data();
    for (int y = r.y0; y < r.y1; ++y) {
        const uint8_t* row = canvas.row(y);
        for (int x = r.x0; x < r.x1; ++x) *out++ = 0xFF000000u | row[x] * 0x010101u;
    }
    SDL_Rect dst{r.x0, r.y0, r.width(), r.height()};
    SDL_UpdateTexture(texture, &dst, buffer.data(), r.width() * 4);
}

std::string title(const Session& s, float pressure) {
    const char* what = s.mode() == Session::Mode::Guide ? "draw a line to make a guide"
                                                        : "draw on the guide";
    return std::string("Orbiline - ") + what + " - pressure " +
           std::to_string(static_cast<int>(std::lround(pressure * 100))) + "%";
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

    Session session(kWidth, kHeight);
    Canvas canvas(kWidth, kHeight);
    SceneRenderer scene;
    std::vector<uint32_t> uploadBuffer;
    float pressure = 0.35f;
    bool drawing = false, orbiting = false, running = true;
    std::string shownTitle;
    Uint32 lastTick = SDL_GetTicks();

    auto handle = [&](const SDL_Event& e) {
        switch (e.type) {
            case SDL_QUIT:
                running = false;
                break;
            case SDL_MOUSEBUTTONDOWN: {
                bool shift = SDL_GetModState() & KMOD_SHIFT;
                if (drawing || orbiting) break;
                if (e.button.button == SDL_BUTTON_RIGHT ||
                    (e.button.button == SDL_BUTTON_LEFT && shift)) {
                    orbiting = true;
                } else if (e.button.button == SDL_BUTTON_LEFT) {
                    Vec2 at{float(e.button.x), float(e.button.y)};
                    if (Toolbar::press(at, session)) break;
                    drawing = true;
                    session.penDown(at, pressure);
                }
                SDL_CaptureMouse(SDL_TRUE);
                break;
            }
            case SDL_MOUSEMOTION:
                if (drawing)
                    session.penMove({float(e.motion.x), float(e.motion.y)}, pressure);
                else if (orbiting)
                    session.orbit({float(e.motion.xrel), float(e.motion.yrel)});
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT)
                    break;
                if (drawing && e.button.button != SDL_BUTTON_LEFT) break;
                if (drawing) session.penUp();
                drawing = orbiting = false;
                SDL_CaptureMouse(SDL_FALSE);
                break;
            case SDL_MOUSEWHEEL:
                session.zoom(std::pow(1.1f, float(e.wheel.y)));
                break;
            case SDL_KEYDOWN: {
                bool command = e.key.keysym.mod & (KMOD_CTRL | KMOD_GUI);
                bool shift = e.key.keysym.mod & KMOD_SHIFT;
                switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_z:
                        if (command && shift) session.redo();
                        else if (command) session.undo();
                        break;
                    case SDLK_y:
                        if (command) session.redo();
                        break;
                    case SDLK_g:
                        if (session.mode() == Session::Mode::Draw) session.newGuide();
                        else session.cancelGuide();
                        break;
                    case SDLK_h: session.toggleGuideVisible(); break;
                    case SDLK_r: session.resetView(); break;
                    case SDLK_PLUS:
                    case SDLK_EQUALS:
                    case SDLK_KP_PLUS: session.zoom(1.1f); break;
                    case SDLK_MINUS:
                    case SDLK_KP_MINUS: session.zoom(1 / 1.1f); break;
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
        SDL_Event e;
        if (session.animating() ? SDL_PollEvent(&e) : SDL_WaitEvent(&e)) {
            do handle(e);
            while (running && SDL_PollEvent(&e));
        }
        // Capped so that the first frame after an idle wait does not skip the turn.
        Uint32 now = SDL_GetTicks();
        session.tick(std::min((now - lastTick) / 1000.0f, 0.033f));
        lastTick = now;

        if (scene.update(session, canvas)) Toolbar::draw(session, canvas);
        upload(texture, canvas, uploadBuffer);
        SDL_SetRenderDrawColor(renderer, 128, 128, 128, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        std::string t = title(session, pressure);
        if (t != shownTitle) SDL_SetWindowTitle(window, (shownTitle = t).c_str());
        if (session.animating()) SDL_Delay(1);  // in case there is no vsync
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
