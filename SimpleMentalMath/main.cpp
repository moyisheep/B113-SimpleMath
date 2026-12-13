#include "App.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <string>

namespace {

int ShowError(const std::string& message) {
    SDL_Log("%s", message.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Simple Mental Math",
        message.c_str(), nullptr);
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return ShowError(std::string(u8"SDL 初始化失败：") + SDL_GetError());
    }

    SDL_Window* window = SDL_CreateWindow(u8"心算突破 · Mental Math", 1280, 800,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        const std::string error = SDL_GetError();
        SDL_Quit();
        return ShowError(std::string(u8"窗口创建失败：") + error);
    }
    SDL_SetWindowMinimumSize(window, 900, 640);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        const std::string error = SDL_GetError();
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ShowError(std::string(u8"渲染器创建失败：") + error);
    }
    SDL_SetRenderVSync(renderer, 1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer)
        || !ImGui_ImplSDLRenderer3_Init(renderer)) {
        ImGui::DestroyContext();
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ShowError(u8"Dear ImGui SDL3 后端初始化失败。");
    }

    char* preferencePath = SDL_GetPrefPath("SimpleMentalMath", "MentalMath");
    std::string databasePath = preferencePath ? preferencePath : "";
    SDL_free(preferencePath);
    databasePath += "mental_math.db";
    const float displayScale = std::max(1.0f, SDL_GetWindowDisplayScale(window));

    smm::App app;
    if (!app.Initialize(window, renderer, databasePath, displayScale)) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ShowError(u8"应用初始化失败，请检查数据目录与 SQLite 数据库权限。");
    }

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) running = false;
            if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
                && event.window.windowID == SDL_GetWindowID(window)) {
                running = false;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F11
                && !event.key.repeat) {
                const bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(window, !fullscreen);
            }
        }

        if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
            SDL_Delay(100);
            continue;
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        app.Render();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 12, 17, 30, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    app.Shutdown();
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
