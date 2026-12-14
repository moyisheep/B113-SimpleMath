#include "App.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif
#if defined(_MSC_VER)
#include <crtdbg.h>
#endif


namespace {

int failures = 0;

void Check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "[UI failed] " << message << '\n';
    }
}

int DigitCount(long long value) {
    int digits = 1;
    while (value >= 10) {
        value /= 10;
        ++digits;
    }
    return digits;
}

// A wrong answer that the automatic judge will reject.
std::string WrongTwin(const smm::Question& question) {
    if (question.exact) {
        const long long answer = std::llround(question.answer);
        const long long up = answer + 1;
        return std::to_string(DigitCount(up) == DigitCount(answer) ? up : (answer > 0 ? answer - 1 : 1));
    }
    char text[64];
    std::snprintf(text, sizeof(text), "%.2f", question.answer + 1.0);
    return text;
}

// Decodes UTF-8 text into code points.
std::vector<unsigned int> CodePoints(const std::string& text) {
    std::vector<unsigned int> result;
    for (std::size_t index = 0; index < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[index]);
        unsigned int value = lead;
        std::size_t length = 1;
        if ((lead & 0xF8) == 0xF0) {
            value = lead & 0x07u;
            length = 4;
        } else if ((lead & 0xF0) == 0xE0) {
            value = lead & 0x0Fu;
            length = 3;
        } else if ((lead & 0xE0) == 0xC0) {
            value = lead & 0x1Fu;
            length = 2;
        }
        length = std::min(length, text.size() - index);
        for (std::size_t offset = 1; offset < length; ++offset) {
            value = (value << 6) | (static_cast<unsigned char>(text[index + offset]) & 0x3Fu);
        }
        result.push_back(value);
        index += length;
    }
    return result;
}

bool HasWindow(const char* prefix) {
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows) {
        if (std::string(window->Name).rfind(prefix, 0) == 0) return true;
    }
    return false;
}

// An environment variable, empty when it is not set.
std::string Environment(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) return std::string();
    std::string text = value;
    free(value);
    return text;
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

// Progress trace. Set SMM_TRACE to a file name to see where a run stopped.
// Every line is flushed at once, so the last line is the last thing that ran.
std::ofstream* TraceFile() {
    static std::ofstream* file = nullptr;
    if (!file) {
        file = new std::ofstream();
#if defined(_MSC_VER)
        char* path = nullptr;
        size_t size = 0;
        if (_dupenv_s(&path, &size, "SMM_TRACE") == 0 && path != nullptr) {
            file->open(path, std::ios::app);
            free(path);
        }
#else
        const char* path = std::getenv("SMM_TRACE");
        if (path) file->open(path, std::ios::app);
#endif
    }
    return file;
}

void Trace(const std::string& step) {
    std::ofstream* file = TraceFile();
    if (!file->is_open()) return;
    *file << step << std::endl;
}

SDL_AssertState TraceSdlAssert(const SDL_AssertData* data, void*) {
    Trace(std::string("sdl assert: ") + (data->filename ? data->filename : "") + ":"
        + std::to_string(data->linenum) + " " + (data->function ? data->function : "")
        + " [" + (data->condition ? data->condition : "") + "]");
    return SDL_ASSERTION_ABORT;
}

#if defined(_MSC_VER)
int TraceCrtReport(int reportType, char* message, int* returnValue) {
    Trace("crt report " + std::to_string(reportType) + ": " + (message ? message : ""));
    if (returnValue) *returnValue = 0;
    return 0;
}
#endif

#if defined(_WIN32)
LONG WINAPI TraceCrash(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    Trace("seh code " + std::to_string(static_cast<unsigned long>(record->ExceptionCode))
        + " at " + std::to_string(reinterpret_cast<unsigned long long>(record->ExceptionAddress)));
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

// Every way a process can end without a message leaves a line in the trace.
void InstallExitHooks() {
    std::atexit([] { Trace("atexit"); });
    std::set_terminate([] {
        Trace("std::terminate");
        try {
            if (std::current_exception()) std::rethrow_exception(std::current_exception());
            Trace("terminate: no exception");
        } catch (const std::exception& error) {
            Trace(std::string("terminate: ") + error.what());
        } catch (...) {
            Trace("terminate: unknown exception");
        }
        std::abort();
    });
    std::signal(SIGABRT, [](int) {
        Trace("SIGABRT");
        std::signal(SIGABRT, SIG_DFL);
        std::raise(SIGABRT);
    });
    SDL_SetAssertionHandler(TraceSdlAssert, nullptr);
#if defined(_MSC_VER)
    _CrtSetReportHook(TraceCrtReport);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
#if defined(_WIN32)
    SetUnhandledExceptionFilter(TraceCrash);
#endif
}

struct Harness {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    smm::App app;
    float scale = 1.0f;
    std::filesystem::path shots;
    std::string pendingShot;
    long long frames = 0;
    // The pointer the test draws with. The real cursor is never moved: the
    // position is put into ImGui after the backend has read the system one,
    // so it always wins, wherever the user's mouse happens to be.
    bool pointerInside = false;
    ImVec2 pointer = ImVec2(0.0f, 0.0f);

    void Frame() {
        Trace("f" + std::to_string(++frames) + " begin");
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (!app.HandleEvent(event)) ImGui_ImplSDL3_ProcessEvent(&event);
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::GetIO().AddMousePosEvent(pointerInside ? pointer.x : -FLT_MAX,
            pointerInside ? pointer.y : -FLT_MAX);
        ImGui::NewFrame();
        app.Render();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 248, 246, 241, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        if (!pendingShot.empty()) {
            // Read the frame before it is presented: after presenting, the
            // back buffer may hold an older frame.
            SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
            if (surface) {
                if (!SDL_SaveBMP(surface, (shots / (pendingShot + ".bmp")).string().c_str())) {
                    Check(false, "screenshot could not be saved: " + pendingShot);
                }
                SDL_DestroySurface(surface);
            } else {
                Check(false, "screenshot failed: " + pendingShot);
            }
            pendingShot.clear();
        }
        SDL_RenderPresent(renderer);
        Trace("f" + std::to_string(frames) + " end");
    }

    void Frames(int count) {
        for (int index = 0; index < count; ++index) Frame();
    }

    // Typing can only be tested once the window owns the keyboard, which a
    // freshly created window does not always get at once.
    void WaitForFocus() {
        for (int attempt = 0; attempt < 40; ++attempt) {
            if ((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0) return;
            SDL_RaiseWindow(window);
            Frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    // Keeps rendering while time passes so effects animate as they do for a user.
    void Wait(double seconds) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            Frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
    }

    // The wheel over a page: the long ones scroll.
    void Wheel(ImVec2 position, float delta) {
        MoveTo(position);
        Frame();
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.windowID = SDL_GetWindowID(window);
        event.wheel.x = 0.0f;
        event.wheel.y = delta;
        event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        event.wheel.mouse_x = position.x;
        event.wheel.mouse_y = position.y;
        ImGui_ImplSDL3_ProcessEvent(&event);
        Frame();
    }

    // One character per frame through the platform text input path.
    void Type(const std::string& text) {
        std::size_t index = 0;
        while (index < text.size()) {
            const unsigned char lead = static_cast<unsigned char>(text[index]);
            std::size_t length = 1;
            if ((lead & 0xF8) == 0xF0) length = 4;
            else if ((lead & 0xF0) == 0xE0) length = 3;
            else if ((lead & 0xE0) == 0xC0) length = 2;
            length = std::min(length, text.size() - index);
            static char storage[8];
            std::memcpy(storage, text.data() + index, length);
            storage[length] = '\0';
            SDL_Event event{};
            event.type = SDL_EVENT_TEXT_INPUT;
            event.text.windowID = SDL_GetWindowID(window);
            event.text.text = storage;
            ImGui_ImplSDL3_ProcessEvent(&event);
            Frame();
            index += length;
        }
    }

    void Press(SDL_Keycode key) {
        SDL_Keymod modifiers = SDL_KMOD_NONE;
        SDL_Event down{};
        down.type = SDL_EVENT_KEY_DOWN;
        down.key.windowID = SDL_GetWindowID(window);
        down.key.key = key;
        down.key.scancode = SDL_GetScancodeFromKey(key, &modifiers);
        down.key.mod = modifiers;
        down.key.down = true;
        const bool consumed = app.HandleEvent(down);
        if (!consumed) ImGui_ImplSDL3_ProcessEvent(&down);
        Frame();
        SDL_Event up = down;
        up.type = SDL_EVENT_KEY_UP;
        up.key.down = false;
        if (!app.HandleEvent(up)) ImGui_ImplSDL3_ProcessEvent(&up);
        Frame();
    }

    void MoveTo(ImVec2 position) {
        pointer = position;
        pointerInside = true;
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(window);
        motion.motion.x = position.x;
        motion.motion.y = position.y;
        ImGui_ImplSDL3_ProcessEvent(&motion);
    }

    // Takes the pointer out of the window, as if it had left it.
    void Leave() {
        pointerInside = false;
        Frame();
    }

    void Click(ImVec2 position) {
        MoveTo(position);
        Frame();
        SDL_Event down{};
        down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        down.button.windowID = SDL_GetWindowID(window);
        down.button.button = SDL_BUTTON_LEFT;
        down.button.down = true;
        down.button.clicks = 1;
        down.button.x = position.x;
        down.button.y = position.y;
        ImGui_ImplSDL3_ProcessEvent(&down);
        Frame();
        Frames(6); // a human press lasts several frames
        SDL_Event up = down;
        up.type = SDL_EVENT_MOUSE_BUTTON_UP;
        up.button.down = false;
        ImGui_ImplSDL3_ProcessEvent(&up);
        Frame();
    }

    void Hover(ImVec2 position) {
        MoveTo(position);
        Frame();
        Frame();
    }

    // Types `wrong` until the automatic judge has taken it, and returns the
    // part that was typed: a wrong answer is judged as soon as typing more
    // digits can no longer make it right, which for a decimal answer can be
    // before its last digit.
    std::string TypeUntilJudged(const std::string& wrong) {
        std::size_t index = 0;
        while (index < wrong.size() && !app.TestWrongHeld()) {
            Type(wrong.substr(index, 1));
            ++index;
        }
        return wrong.substr(0, index);
    }

    void Shot(const std::string& name) {
        pendingShot = name;
        Frame();
    }

    bool AnswerActive() const {
        return app.TestAnswerId() != 0 && ImGui::GetActiveID() == app.TestAnswerId();
    }
};

#if defined(_WIN32)
// Input at the operating-system level: the same path a user's mouse and
// keyboard take. It moves the real cursor, so it only runs when the
// environment variable SMM_REAL_INPUT is set.
struct RealInput {
    static void Raise(SDL_Window* window) {
        const HWND handle = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        SetWindowPos(handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }

    static void MoveTo(SDL_Window* window, ImVec2 position) {
        int x = 0;
        int y = 0;
        SDL_GetWindowPosition(window, &x, &y);
        SetCursorPos(x + static_cast<int>(position.x), y + static_cast<int>(position.y));
    }

    static void Button(DWORD flag) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = flag;
        SendInput(1, &input, sizeof(input));
    }

    static void Type(const std::string& text) {
        for (unsigned char character : text) {
            INPUT down{};
            down.type = INPUT_KEYBOARD;
            down.ki.wScan = character;
            down.ki.dwFlags = KEYEVENTF_UNICODE;
            INPUT up = down;
            up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            SendInput(1, &down, sizeof(down));
            Sleep(40);
            SendInput(1, &up, sizeof(up));
            Sleep(40);
        }
    }
};

void RealInputChecks(Harness& h) {
    smm::App& app = h.app;
    RealInput::Raise(h.window);
    h.Wait(0.3);

    RealInput::MoveTo(h.window, app.TestNavCenter(1));
    h.Wait(0.2);
    RealInput::Button(MOUSEEVENTF_LEFTDOWN);
    h.Wait(0.12); // a human press lasts several frames
    RealInput::Button(MOUSEEVENTF_LEFTUP);
    h.Wait(0.3);
    Check(app.TestPage() == 1, "real click: the statistics page must open");

    RealInput::MoveTo(h.window, app.TestNavCenter(0));
    h.Wait(0.2);
    RealInput::Button(MOUSEEVENTF_LEFTDOWN);
    h.Wait(0.12);
    RealInput::Button(MOUSEEVENTF_LEFTUP);
    h.Wait(0.3);
    Check(app.TestPage() == 0, "real click: practice must come back");

    const std::string answer = std::to_string(app.TestQuestion().answer);
    if (answer.size() >= 2) {
        RealInput::Type(answer.substr(0, 1));
        h.Wait(0.3);
        Check(app.TestAnswerBuffer() == answer.substr(0, 1), "real typing must reach the answer field");
        Check(app.TestCaretX() > app.TestSlotMin().x + 20.0f * h.scale,
            "real typing: the caret must follow the digit");
        h.Press(SDLK_ESCAPE);
        h.Frames(2);
        Check(app.TestAnswerBuffer().empty(), "real typing: Escape must clear the field");
    }
}
#endif

// What the right answer looks like when it is typed.
std::string RightAnswer(const smm::Question& question) {
    if (question.answerBase != 0) return question.AnswerText();
    if (question.exact) return std::to_string(std::llround(question.answer));
    char text[64];
    std::snprintf(text, sizeof(text), "%.2f", question.answer);
    return text;
}

void RunChecks(Harness& h) {
    smm::App& app = h.app;
    h.WaitForFocus();
    h.Frames(4);
    Check(h.AnswerActive(), "the answer field must be active as soon as the window opens (window focus="
        + std::string((SDL_GetWindowFlags(h.window) & SDL_WINDOW_INPUT_FOCUS) != 0 ? "yes" : "no") + ")");
    Check(ImGui::GetIO().WantTextInput, "text input must be requested");
    Check(SDL_TextInputActive(h.window), "the platform text input must be started");

    int width = 0;
    int height = 0;
    SDL_GetWindowSize(h.window, &width, &height);
    Check(std::fabs(app.TestHeroCenter().x - width * 0.5f) < 1.5f, "the question must be centred");
    Check(app.TestSlotMin().x >= 0.0f && app.TestSlotMax().x <= width,
        "the answer field must fit horizontally");
    Check(app.TestSlotMin().y >= 64.0f * h.scale && app.TestSlotMax().y <= height - 76.0f * h.scale,
        "the answer field must sit between header and footer");
    Check(app.TestHeroSize() >= 34.0f * h.scale, "the question must stay readable");
    Check(app.TestSlotMin().y > app.TestHeroCenter().y, "the answer box must sit under the question");
    Check(std::fabs((app.TestSlotMin().x + app.TestSlotMax().x) * 0.5f - width * 0.5f) < 1.5f,
        "the answer box must be centred");

    // Every character the interface can print must really be in the fonts.
    {
        std::string missingBody;
        for (int id = 0; id < static_cast<int>(smm::T_Count); ++id) {
            for (smm::Language language : { smm::Language::English, smm::Language::Chinese }) {
                smm::SetLanguage(language);
                for (unsigned int code : CodePoints(smm::Text(static_cast<smm::TextId>(id)))) {
                    if (code > 0x7F && !app.TestBodyHasGlyph(code) && missingBody.size() < 60) {
                        missingBody += static_cast<char>(code < 0x80 ? code : '?');
                        missingBody += " ";
                    }
                }
            }
        }
        smm::SetLanguage(smm::Language::Chinese);
        Check(missingBody.empty(), "body font misses characters: " + missingBody);
        std::string missingHero;
        for (const char* symbol : { u8"×", u8"÷", u8"−", u8"√", u8"π", u8"φ", u8"²", u8"³", u8"⁵",
            u8"₂", u8"₈", u8"₁" }) {
            for (unsigned int code : CodePoints(symbol)) {
                if (!app.TestHeroHasGlyph(code)) missingHero += symbol;
            }
        }
        Check(missingHero.empty(), "question font misses symbols: " + missingHero);
    }

    // A right answer typed in full is judged at once, and the next question follows.
    {
        const int answered = app.TestAnswered();
        h.Type(RightAnswer(app.TestQuestion()));
        h.Frames(3);
        Check(app.TestAnswered() == answered + 1 && app.TestCorrect() == answered + 1,
            "a right answer typed in full must be judged at once");
        Check(app.TestAnswerBuffer().empty(), "the field must be empty for the next question");
        h.Wait(0.3);
        Check(app.TestFeedbackVisible() || app.TestPraiseVisible() || app.TestBurstVisible(),
            "a right answer must be acknowledged");
    }

    // A wrong answer is held while it shakes; the question stays, and the
    // right answer is then accepted as a retry.
    {
        const smm::Question question = app.TestQuestion();
        const int answered = app.TestAnswered();
        const int correct = app.TestCorrect();
        const std::string typed = h.TypeUntilJudged(WrongTwin(question));
        h.Frames(2);
        Check(app.TestWrongHeld(), "a wrong answer must be held: " + question.Expression() + " typed " + typed);
        Check(app.TestQuestion().Expression() == question.Expression(), "the question must stay after a wrong answer");
        h.Press(SDLK_ESCAPE);
        h.Frames(2);
        Check(!app.TestWrongHeld() && app.TestAnswerBuffer().empty(), "Escape must clear the held answer");
        h.Type(RightAnswer(question));
        h.Frames(3);
        Check(app.TestAnswered() == answered + 2 && app.TestCorrect() == correct + 1,
            "the right answer must be accepted as a retry");
        Check(app.TestXp() > 0, "experience must be earned");
    }

    // A minus sign opens an answer and is accepted nowhere else.
    {
        h.Wait(0.4); // digits typed right after an answer was accepted belong to the old question
        h.Type("-");
        h.Frames(2);
        Check(app.TestAnswerBuffer() == "-", "a minus sign must be accepted at the start");
        h.Type("5");
        h.Frames(2);
        Check(app.TestAnswerBuffer() == "-5", "digits must follow the sign");
        h.Press(SDLK_ESCAPE);
        h.Frames(2);
        h.Wait(0.4);
        h.Type("3");
        h.Type("-");
        h.Frames(2);
        Check(app.TestAnswerBuffer() == "3", "a minus sign must not be accepted in the middle");
        h.Press(SDLK_ESCAPE);
        h.Frames(2);
    }

    // The training card: seven operations and three knobs.
    app.TestOpenCard();
    h.Wait(0.5);
    Check(app.TestTrainingPanelOpen(), "the training card must open");
    Check(app.TestTrainingCardMin().x >= 0.0f && app.TestTrainingCardMax().x <= width,
        "the card must fit horizontally");
    Check(app.TestTrainingCardMax().y <= height, "the card must fit vertically");
    {
        // Clicking an operation picks it alone, and the question follows at once.
        h.Click(app.TestCardOperationCenter(smm::kOpLogarithm));
        h.Frames(3);
        Check(app.TestOperationMask() == (1 << 5) && app.TestPicked(smm::kOpLogarithm)
            && !app.TestPicked(smm::kOpAddition), "clicking an operation must pick it alone");
        Check(app.TestQuestion().topic == smm::kOpLogarithm, "the question must follow the pick");
        h.Click(app.TestCardOperationCenter(smm::kOpAddition));
        h.Frames(3);
        Check(app.TestOperationMask() == ((1 << 5) | (1 << 0)), "a second click must add an operation");
        h.Click(app.TestCardAllCenter());
        h.Frames(3);
        Check(app.TestOperationMask() == 0 && !app.TestPicked(smm::kOpAddition),
            "the all chip must take every operation back");
    }
    {
        // The three knobs, set by hand: the next question follows them. A
        // question that came back from the mistakes of earlier would not.
        app.TestSetReplay(false);
        app.TestSetDigits(4);
        app.TestSetTerms(3);
        app.TestSetDomain(2);
        app.TestSetOperationMask(0);
        h.Frames(3);
        const smm::Question& question = app.TestQuestion();
        Check(app.TestDigits() == 4 && app.TestTerms() == 3 && app.TestDomain() == 2, "the knobs must be stored");
        Check(question.digits == 4 && question.terms == 3 && question.domain == 2,
            "the question must follow the knobs: " + question.Expression() + " digits "
                + std::to_string(question.digits) + " terms " + std::to_string(question.terms) + " domain "
                + std::to_string(question.domain) + " replay " + (app.TestReplay() ? "yes" : "no"));
        app.TestSetDigits(0);
        app.TestSetTerms(0);
        app.TestSetDomain(0);
        app.TestSetOperationMask(0);
        h.Frames(3);
        Check(app.TestQuestion().digits >= 1 && app.TestQuestion().terms >= 2 && app.TestQuestion().domain >= 1,
            "automatic knobs must follow the course");
        app.TestSetDifficulty(7);
        Check(!app.TestAdaptive() && app.TestDifficulty() == 7, "a level set by hand turns smart difficulty off");
        app.TestSetDifficulty(1);
        app.TestSetReplay(true);
    }
    app.TestTrainingPanel(false);
    h.Frames(3);
    Check(!app.TestTrainingPanelOpen(), "the training card must close");

    // Passing over a question costs nothing.
    {
        const int skipped = app.TestSkipped();
        app.TestSkip();
        h.Frames(2);
        Check(app.TestSkipped() == skipped + 1, "skip must count");
    }

    // The pages.
    h.Click(app.TestNavCenter(1));
    h.Frames(3);
    Check(app.TestPage() == 1, "the statistics page must open");
    app.TestSetStatsOperation(3);
    h.Frames(3);
    Check(app.TestStatsOperation() == 3, "the statistics filter must be remembered");
    h.Click(app.TestNavCenter(2));
    h.Frames(3);
    Check(app.TestPage() == 2, "the history page must open");
    app.TestSetHistoryOperation(1);
    h.Frames(3);
    Check(app.TestHistoryOperation() == 1, "the history filter must be remembered");
    h.Click(app.TestNavCenter(3));
    h.Frames(3);
    Check(app.TestPage() == 3, "the settings page must open");
    h.Click(app.TestNavCenter(0));
    h.Frames(3);
    Check(app.TestPage() == 0, "practice must come back");
    h.Click(ImVec2((app.TestSlotMin().x + app.TestSlotMax().x) * 0.5f,
        (app.TestSlotMin().y + app.TestSlotMax().y) * 0.5f));
    h.Frames(3);
    Check(h.AnswerActive(), "the answer field must be active again on the practice page");
    {
        const int answered = app.TestAnswered();
        h.Type(RightAnswer(app.TestQuestion()));
        h.Frames(3);
        Check(app.TestAnswered() == answered + 1, "typing must work after changing pages");
    }
}

void RunLayoutShots(Harness& h) {
    smm::App& app = h.app;
    const auto page = [&](int index) {
        h.Click(app.TestNavCenter(index));
        h.Frames(3);
    };
    const auto training = [&](bool open) {
        app.TestTrainingPanel(open);
        h.Frames(3);
    };
    const auto answer = [&](bool wrong) {
        const smm::Question question = app.TestQuestion();
        if (wrong) {
            h.TypeUntilJudged(WrongTwin(question));
            h.Frames(2);
            h.Press(SDLK_ESCAPE);
            h.Frames(2);
        }
        h.Type(RightAnswer(question));
        h.Frames(3);
        h.Wait(0.3);
    };
    h.WaitForFocus();
    h.Frames(6);
    for (int round = 0; round < 14; ++round) answer(round % 5 == 4);
    h.Wait(0.8);
    h.Shot("L01-practice");

    training(true);
    h.Wait(0.4);
    h.Shot("L02-training");
    training(false);

    page(1);
    h.Shot("L03-statistics");
    // The seven abilities sit below the first screen of the page.
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(h.window, &width, &height);
    h.Wheel(ImVec2(width * 0.5f, height * 0.5f), -7.0f);
    h.Frames(6);
    h.Shot("L03b-statistics-abilities");
    h.Wheel(ImVec2(width * 0.5f, height * 0.5f), 12.0f);
    h.Frames(3);
    app.TestSetStatsOperation(4);
    h.Frames(3);
    h.Shot("L04-statistics-root");
    app.TestSetStatsOperation(0);
    page(2);
    h.Shot("L05-history");
    page(3);
    h.Shot("L06-settings");
    app.TestSetSettingsTab(1);
    h.Frames(3);
    h.Shot("L07-settings-display");
    app.TestSetSettingsTab(0);
    page(0);
    h.Click(ImVec2((app.TestSlotMin().x + app.TestSlotMax().x) * 0.5f,
        (app.TestSlotMin().y + app.TestSlotMax().y) * 0.5f));
    h.Frames(3);

    // Knobs set by hand, so the card shows fixed values.
    app.TestSetDigits(5);
    app.TestSetTerms(4);
    app.TestSetDomain(3);
    app.TestSetOperationMask(1 << 6);
    h.Frames(3);
    training(true);
    h.Wait(0.4);
    h.Shot("L08-training-manual");
    training(false);
    app.TestSetDigits(0);
    app.TestSetTerms(0);
    app.TestSetDomain(0);
    app.TestSetOperationMask(0);

    app.TestSetDark(true);
    h.Frames(3);
    h.Shot("L09-dark-practice");
    training(true);
    h.Wait(0.4);
    h.Shot("L10-dark-training");
    training(false);
    page(1);
    h.Shot("L11-dark-statistics");
    page(2);
    h.Shot("L12-dark-history");
    page(0);
    app.TestSetDark(false);
    h.Frames(3);

    // The smallest window the app allows.
    SDL_SetWindowSize(h.window, static_cast<int>(720 * h.scale), static_cast<int>(560 * h.scale));
    h.Wait(0.5);
    h.Shot("L13-small-practice");
    training(true);
    h.Wait(0.4);
    h.Shot("L14-small-training");
    training(false);
    page(1);
    h.Shot("L15-small-statistics");
    page(2);
    h.Shot("L16-small-history");
    page(0);
}

} // namespace

static int RunTests() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }

    // Everything the test writes stays next to the executable, inside the build tree.
    const char* basePath = SDL_GetBasePath();
    const std::filesystem::path root = basePath ? std::filesystem::path(basePath)
        : std::filesystem::current_path();
    const auto directory = root / "ui-test";
    std::filesystem::create_directories(directory);
    const auto path = directory / "simple_math_ui_tests.db";
    const auto wal = std::filesystem::path(path.string() + "-wal");
    const auto shm = std::filesystem::path(path.string() + "-shm");
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);
    const auto shots = root / "ui-shots";
    std::filesystem::create_directories(shots);

    SDL_Window* window = SDL_CreateWindow("SimpleMath UI tests", 920, 640,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!renderer) {
        std::cerr << (window ? SDL_GetError() : "window creation failed") << '\n';
        SDL_Quit();
        return 1;
    }
    // SMM_SCALE and SMM_WINDOW ("920x640", logical) pretend the screen has
    // another pixel density or the window another size, so the layout can be
    // checked on screens this machine does not have.
    float scale = smm::WindowDisplayScale(window);
    int logicalWidth = 920;
    int logicalHeight = 640;
    const std::string forcedScale = Environment("SMM_SCALE");
    const std::string forcedSize = Environment("SMM_WINDOW");
    if (!forcedScale.empty()) scale = std::clamp(static_cast<float>(std::atof(forcedScale.c_str())), 0.75f, 3.0f);
    const std::size_t cross = forcedSize.find('x');
    if (cross != std::string::npos) {
        logicalWidth = std::max(320, std::atoi(forcedSize.substr(0, cross).c_str()));
        logicalHeight = std::max(240, std::atoi(forcedSize.substr(cross + 1).c_str()));
    }
    if (!forcedScale.empty() || cross != std::string::npos) {
        SDL_SetWindowMinimumSize(window, static_cast<int>(720 * scale), static_cast<int>(560 * scale));
        SDL_SetWindowSize(window, static_cast<int>(logicalWidth * scale), static_cast<int>(logicalHeight * scale));
    } else {
        smm::FitWindowToDisplay(window, 920, 640, 720, 560);
    }
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_SetRenderVSync(renderer, 0);
    SDL_ShowWindow(window);
    const bool layoutShots = !Environment("SMM_LAYOUT_SHOTS").empty();

    Trace("run: window ready");
    int result = 0;
    int savedXp = 0;
    {
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        // Every event is taken in the frame it arrives in. With trickling (the
        // default) the mouse-position event the backend queues every frame
        // would hold a typed character back for one frame, and a check that
        // follows typing would see the box one character short.
        ImGui::GetIO().ConfigInputTrickleEventQueue = false;
        ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
        ImGui_ImplSDLRenderer3_Init(renderer);
        Harness h;
        h.window = window;
        h.renderer = renderer;
        h.scale = scale;
        h.shots = shots;
        if (!h.app.Initialize(window, path.string(), scale)) {
            std::cerr << "application initialization failed\n";
            result = 1;
        } else {
            Trace("run: checks");
            if (layoutShots) {
                RunLayoutShots(h);
            } else {
                RunChecks(h);
            }
#if defined(_WIN32)
            char* realInput = nullptr;
            size_t realInputSize = 0;
            if (!layoutShots && _dupenv_s(&realInput, &realInputSize, "SMM_REAL_INPUT") == 0 && realInput != nullptr) {
                RealInputChecks(h);
                free(realInput);
            }
#endif
            savedXp = h.app.TestXp();
        }
        Trace("run: shutdown first app");
        h.app.Shutdown();
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    {
        Trace("run: restart");
        // Restart on the same data: experience and settings must be intact.
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        // Every event is taken in the frame it arrives in. With trickling (the
        // default) the mouse-position event the backend queues every frame
        // would hold a typed character back for one frame, and a check that
        // follows typing would see the box one character short.
        ImGui::GetIO().ConfigInputTrickleEventQueue = false;
        ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
        ImGui_ImplSDLRenderer3_Init(renderer);
        Harness h;
        h.window = window;
        h.renderer = renderer;
        h.scale = scale;
        h.shots = shots;
        if (!h.app.Initialize(window, path.string(), scale)) {
            std::cerr << "restart failed\n";
            result = 1;
        } else if (!layoutShots) {
            h.Frames(4);
            Check(savedXp > 0 && h.app.TestXp() == savedXp, "experience must survive a restart");
            Check(h.AnswerActive(), "the field must be active after a restart");
            Check(h.app.TestAnswerBuffer().empty(), "the field must start empty");
        }
        Trace("run: shutdown first app");
        h.app.Shutdown();
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }

    Trace("run: cleanup");
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::filesystem::remove(path);
    std::filesystem::remove(wal);
    std::filesystem::remove(shm);

    if (layoutShots) {
        std::cout << "layout shots saved\n";
        return result;
    }
    if (failures != 0) {
        std::cerr << failures << " UI checks failed\n";
        return 1;
    }
    std::cout << "UI checks passed: open and type, automatic next question, retry, effects, "
        "pages, small window and restart.\n";
    Trace("run: end");
    return result;
}

// A failure that leaves no message is hard to place; this names an exception.
int main() {
    InstallExitHooks();
    Trace("main: start");
    try {
        return RunTests();
    } catch (const std::exception& error) {
        std::cerr << "uncaught exception: " << error.what() << std::endl;
        return 2;
    } catch (...) {
        std::cerr << "uncaught exception of unknown type" << std::endl;
        return 2;
    }
}
