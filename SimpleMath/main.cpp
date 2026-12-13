#include "App.h"

#include "Strings.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <string>

namespace {

int ShowError(const std::string& message) {
    SDL_Log("%s", message.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SimpleMath", message.c_str(), nullptr);
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return ShowError(std::string("SDL could not start: ") + SDL_GetError());
    }
    // Start-up messages are shown in the language of the operating system;
    // the application replaces this with the user's choice when it loads.
    smm::SetLanguage(smm::DetectSystemLanguage());

    // The window is created hidden, sized for the display and only then shown,
    // so it never flashes at the wrong size.
    SDL_Window* window = SDL_CreateWindow("SimpleMath", 920, 640,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window) {
        const std::string error = SDL_GetError();
        SDL_Quit();
        return ShowError(std::string(smm::Text(smm::T_ErrorWindow)) + error);
    }
    const float displayScale = smm::WindowDisplayScale(window);
    smm::FitWindowToDisplay(window, 920, 640, 720, 560);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        const std::string error = SDL_GetError();
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ShowError(std::string(smm::Text(smm::T_ErrorRenderer)) + error);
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
        return ShowError(smm::Text(smm::T_ErrorBackend));
    }

    // Data lives in the SimpleMath folder; a database left by the previous
    // project name is moved there on first launch.
    char* preferencePath = SDL_GetPrefPath("SimpleMath", "SimpleMath");
    const std::string directory = preferencePath ? preferencePath : "";
    SDL_free(preferencePath);
    const std::string databasePath = smm::ResolveDatabasePath(directory);

    smm::App app;
    if (!app.Initialize(window, databasePath, displayScale)) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return ShowError(smm::Text(smm::T_ErrorAppInit));
    }

    int savedWidth = 0;
    int savedHeight = 0;
    if (app.LoadWindowSize(savedWidth, savedHeight)) {
        smm::FitWindowToDisplay(window, static_cast<int>(savedWidth / displayScale),
            static_cast<int>(savedHeight / displayScale), 720, 560);
    }
    SDL_ShowWindow(window);

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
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
            if (!app.HandleEvent(event)) ImGui_ImplSDL3_ProcessEvent(&event);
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
        SDL_SetRenderDrawColor(renderer, 248, 246, 241, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    int finalWidth = 0;
    int finalHeight = 0;
    SDL_GetWindowSize(window, &finalWidth, &finalHeight);
    app.SaveWindowSize(finalWidth, finalHeight);
    app.Shutdown();

    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
