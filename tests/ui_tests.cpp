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

    RealInput::MoveTo(h.window, app.TestNavCenter(2));
    h.Wait(0.2);
    RealInput::Button(MOUSEEVENTF_LEFTDOWN);
    h.Wait(0.12); // a human press lasts several frames
    RealInput::Button(MOUSEEVENTF_LEFTUP);
    h.Wait(0.3);
    Check(app.TestPage() == 2, "real click: the statistics page must open");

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
        Check(missingBody.empty(), "the text font lacks characters: " + missingBody);
        std::mt19937 random(99);
        std::string missingHero;
        for (int index = 0; index < smm::TopicCount(); ++index) {
            smm::Question question;
            smm::GenerateTopic(smm::Topic(index).subject, smm::Topic(index).id, 9, random, question);
            for (unsigned int code : CodePoints(question.Expression())) {
                if (!app.TestHeroHasGlyph(code) && missingHero.size() < 60) {
                    missingHero += "U+";
                    missingHero += std::to_string(code);
                    missingHero += " ";
                }
            }
        }
        for (unsigned int code : CodePoints("\xC3\x97\xC3\xB7\xE2\x88\x9A\xC2\xB2=\xE2\x88\x92\xCF\x80")) {
            if (!app.TestHeroHasGlyph(code) && missingHero.size() < 60) {
                missingHero += "math U+" + std::to_string(code) + " ";
            }
        }
        Check(missingHero.empty(), "the question font lacks characters: " + missingHero);
    }
    ImGuiWindow* root = ImGui::FindWindowByName("SimpleMathRoot");
    Check(root != nullptr, "the main window must exist");
    if (root) {
        Check(root->ScrollMax.y <= 0.0f && root->ScrollMax.x <= 0.0f, "the first screen must not scroll");
    }
    Trace("start");
    h.Shot("01-start");

    Trace("wrong");
    // A wrong answer: judged as soon as typing more cannot make it right,
    // shown shaking, then cleared.
    const smm::Question first = app.TestQuestion();
    const std::string firstExpression = first.Expression();
    const std::string typed = h.TypeUntilJudged(WrongTwin(first));
    Check(app.TestWrongHeld(), "a wrong answer must be judged at once");
    Check(!typed.empty() && app.TestAnswerBuffer() == typed, "the wrong answer must stay visible while it shakes");
    Check(app.TestQuestion().Expression() == firstExpression, "a wrong answer must keep the question");
    Check(app.TestAnswered() == 1 && app.TestPending() == 0, "the wrong attempt must be saved at once");
    Check(app.TestXp() == 0, "a wrong answer must not change experience");
    h.Shot("02-wrong");
    h.Wait(0.5);
    Check(!app.TestWrongHeld() && app.TestAnswerBuffer().empty(), "the wrong answer must clear itself");
    Check(app.TestQuestion().Expression() == firstExpression, "the question must still be the same");
    Check(h.AnswerActive(), "the field must be ready for the retry");

    Trace("correct");
    // Correct answer: the next question is ready immediately.
    h.Type(first.AnswerText());
    Check(app.TestXp() > 0, "a correct answer must raise experience");
    Check(!app.TestWrongHeld() && app.TestAnswerBuffer().empty(),
        "the field must be empty for the next question");
    Check(app.TestFeedbackVisible(), "a correct answer must show feedback");
    Check(app.TestCorrect() == 1, "the correct retry must be counted");
    Check(h.AnswerActive(), "the field must stay active after an answer");
    h.Wait(0.12);
    h.Shot("03-correct");
    // Random questions can repeat; keep answering until a different one shows up.
    bool advanced = false;
    for (int index = 0; index < 5 && !advanced; ++index) {
        const std::string expression = app.TestQuestion().Expression();
        advanced = expression != firstExpression || app.TestQuestion().answer != first.answer;
        if (!advanced) {
            h.Wait(0.25);
            h.Type(app.TestQuestion().AnswerText());
        }
    }
    Check(advanced, "correct answers must lead to new questions");

    Trace("stray");
    // A digit typed right after the answer belongs to the previous question.
    h.Wait(0.3);
    const int answeredBefore = app.TestAnswered();
    h.Type(app.TestQuestion().AnswerText() + "7");
    Check(app.TestAnswered() == answeredBefore + 1, "only the answer itself may be submitted");
    Check(app.TestAnswerBuffer().empty(), "the stray digit must be dropped");

    Trace("streak");
    // Streak milestone.
    for (int index = 0; index < 8 && app.TestStreak() < 5; ++index) {
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
    }
    Check(app.TestStreak() == 5, "five correct answers in a row must count as a streak of five");
    Check(app.TestPraiseVisible(), "a streak milestone must be praised");
    h.Wait(0.15);
    h.Shot("04-streak");

    Trace("level");
    // Level up. A banner may also announce an honor, so the loop runs until
    // the level itself has risen.
    for (int index = 0; index < 40 && app.TestLevel() < 2; ++index) {
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
    }
    Check(app.TestBannerVisible(), "reaching the next level must be announced");
    Check(app.TestBurstVisible(), "reaching the next level must be celebrated");
    Check(app.TestLevel() == 2, "the level must have risen");
    h.Wait(0.2);
    h.Shot("05a-level-up-pulse");
    h.Wait(0.3);
    h.Shot("05-level-up");
    h.Wait(0.6);
    h.Shot("06-unlock");
    h.Wait(2.2);
    Check(!app.TestBurstVisible(), "the celebration must end by itself");

    Trace("enter");
    // Enter mode: nothing is judged before Enter, and Enter keeps the field active.
    app.TestSetAutoJudge(false);
    h.Wait(0.3);
    const int answered = app.TestAnswered();
    h.Type(app.TestQuestion().AnswerText());
    Check(app.TestAnswered() == answered, "Enter mode must wait for Enter");
    Check(app.TestCaretX() > app.TestSlotMin().x + 20.0f * h.scale,
        "the caret must follow the typed digits");
    h.Shot("03b-typed");
    h.Press(SDLK_RETURN);
    Check(app.TestAnswered() == answered + 1, "Enter must submit the answer");
    Check(h.AnswerActive(), "Enter must not take focus away from the field");
    const std::string kept = app.TestQuestion().Expression();
    h.Wait(0.3);
    h.Type(WrongTwin(app.TestQuestion()));
    Check(!app.TestWrongHeld() && app.TestAnswered() == answered + 1,
        "Enter mode must not judge before Enter");
    h.Press(SDLK_RETURN);
    Check(app.TestWrongHeld(), "Enter must judge the wrong answer");
    h.Wait(0.5);
    Check(!app.TestWrongHeld() && app.TestQuestion().Expression() == kept,
        "the wrong answer must be cleared and the question kept");
    app.TestSetAutoJudge(true);

    Trace("training");
    // The training settings open as a card over the stage: no page change, and
    // the question stays exactly where it is.
    const ImVec2 heroBefore = app.TestHeroCenter();
    h.Click(app.TestTrainingToggleCenter());
    h.Frames(3);
    Check(app.TestTrainingPanelOpen() && app.TestPage() == 0, "the training settings must open over the stage");
    Check(std::fabs(app.TestHeroCenter().x - heroBefore.x) < 0.5f
        && std::fabs(app.TestHeroCenter().y - heroBefore.y) < 0.5f,
        "the question must not move when the settings open");
    {
        ImGuiWindow* card = nullptr;
        for (ImGuiWindow* candidate : ImGui::GetCurrentContext()->Windows) {
            if (std::string(candidate->Name).rfind("SimpleMathRoot/TrainingCard", 0) == 0) card = candidate;
        }
        Check(card != nullptr, "the training settings must exist");
        int conflicts = 0;
        if (card != nullptr) {
            for (float y = card->Pos.y + 20; y < card->Pos.y + card->Size.y - 10; y += 34) {
                Trace("sweep row " + std::to_string(static_cast<int>(y)));
                for (float x = card->Pos.x + 20; x < card->Pos.x + card->Size.x - 10; x += 35) {
                    h.Hover(ImVec2(x, y));
                    if (ImGui::GetCurrentContext()->DebugDrawIdConflictsCount != 0) ++conflicts;
                }
            }
        }
        Check(conflicts == 0, "the training settings must not contain controls with duplicate identifiers");
    }
    h.Wait(0.3); // the card fades in over 0.16 s
    h.Shot("07a-training-panel");
    // A click behind the card only closes it: nothing under it answers.
    h.Click(app.TestNavCenter(1));
    h.Frames(3);
    Check(!app.TestTrainingPanelOpen() && app.TestPage() == 0,
        "a click outside must close the settings and do nothing else");
    Check(h.AnswerActive(), "closing the training settings must leave the field focused");
    h.Click(app.TestTrainingToggleCenter());
    h.Frames(3);
    Check(app.TestTrainingPanelOpen(), "the training settings must open again");
    h.Press(SDLK_ESCAPE);
    h.Frames(2);
    Check(!app.TestTrainingPanelOpen(), "Escape must close the training settings");
    // Typing the next answer closes the card, and the digits are not lost.
    h.Click(app.TestTrainingToggleCenter());
    h.Frames(3);
    const int answeredWithPanel = app.TestAnswered();
    h.Wait(0.3);
    h.Type(app.TestQuestion().AnswerText());
    Check(app.TestAnswered() == answeredWithPanel + 1 && !app.TestTrainingPanelOpen(),
        "typing an answer must close the settings and answer the question");
    Check(h.AnswerActive(), "typing must leave the field focused");

    Trace("skip");
    // A question that is not known can be passed over: by the button, by Tab.
    {
        const int answeredBeforeSkip = app.TestAnswered();
        const int xpBeforeSkip = app.TestXp();
        const int streakBeforeSkip = app.TestStreak();
        // The question just answered is still sliding into place: let the
        // button it carries come to rest before aiming at it.
        h.Wait(0.3);
        h.Click(app.TestSkipCenter());
        h.Frames(3);
        Check(app.TestSkipped() == 1, "the skip button must pass over the question");
        Check(app.TestAnswered() == answeredBeforeSkip && app.TestXp() == xpBeforeSkip
            && app.TestStreak() == streakBeforeSkip,
            "skipping must not count as an answer or change experience");
        h.Wait(0.3);
        h.Press(SDLK_TAB);
        h.Frames(3);
        Check(app.TestSkipped() == 2 && app.TestAnswerBuffer().empty(), "Tab must pass over the question");
        Check(app.TestAnswered() == answeredBeforeSkip && app.TestXp() == xpBeforeSkip,
            "a skipped question must not be submitted");
    }

    Trace("settings");
    // Settings: a page of its own, reached from the header; Escape goes back.
    h.Click(app.TestNavCenter(4));
    h.Frames(2);
    Check(app.TestPage() == 4, "the settings button must open the settings page");
    // ImGui reports duplicate identifiers when the mouse hovers the offending
    // control, so sweep the pointer across every tab of the page.
    {
        // Child windows are not in the name table: look through the list.
        ImGuiWindow* page = nullptr;
        for (ImGuiWindow* candidate : ImGui::GetCurrentContext()->Windows) {
            if (std::string(candidate->Name).rfind("SimpleMathRoot/MainContent", 0) == 0) page = candidate;
        }
        Check(page != nullptr, "the settings page must exist");
        int conflicts = 0;
        for (int tab = 0; tab < 2 && page != nullptr; ++tab) {
            app.TestSetSettingsTab(tab);
            h.Frames(2);
            for (float y = page->Pos.y + 20; y < page->Pos.y + page->Size.y - 10; y += 34) {
                Trace("sweep row " + std::to_string(static_cast<int>(y)));
                for (float x = page->Pos.x + 20; x < page->Pos.x + page->Size.x - 10; x += 35) {
                    h.Hover(ImVec2(x, y));
                    if (ImGui::GetCurrentContext()->DebugDrawIdConflictsCount != 0) ++conflicts;
                }
            }
        }
        Check(conflicts == 0, "the settings must not contain controls with duplicate identifiers");
    }
    app.TestSetSettingsTab(1);
    h.Frames(3);
    h.Shot("07c-settings-display");
    app.TestSetLanguage(smm::Language::English);
    h.Frames(3);
    h.Shot("07d-settings-english");
    app.TestSetLanguage(smm::Language::Chinese);
    h.Frames(2);
    app.TestSetSettingsTab(0);
    h.Frames(3);
    h.Shot("07b-settings-account");
    h.Press(SDLK_ESCAPE);
    h.Frames(2);
    Check(app.TestPage() == 0, "Escape must return to practice");
    Check(h.AnswerActive(), "leaving the settings must return focus to the answer field");
    h.Click(app.TestNavCenter(4));
    h.Frames(2);
    Check(app.TestPage() == 4, "the settings button must open the settings page again");
    h.Click(app.TestNavCenter(0));
    h.Frames(2);
    Check(app.TestPage() == 0, "clicking Practice must leave the settings");
    Check(h.AnswerActive(), "leaving the settings must return focus to the answer field");
    h.Click(app.TestAccountCenter());
    h.Frames(2);
    Check(app.TestPage() == 4, "clicking the account name must open the accounts");
    h.Click(app.TestNavCenter(0));
    h.Frames(2);
    Check(app.TestPage() == 0 && h.AnswerActive(), "Practice must come back with the field focused");

    Trace("digits");
    // A fixed digit count: the next question must have that many digits.
    app.TestSetSubject(smm::Subject::Arithmetic, 0);
    app.TestSetDigits(3);
    h.Wait(0.3);
    h.Type(app.TestQuestion().AnswerText());
    h.Wait(0.3);
    Check(app.TestDigits() == 3, "the chosen digit count must be kept");
    // A question that comes back from earlier keeps the shape it had.
    bool shaped = false;
    for (int index = 0; index < 12 && !shaped; ++index) {
        h.Wait(0.3);
        shaped = !app.TestReplay()
            && app.TestQuestion().digits == std::min(3, smm::MaxDigits(app.TestQuestion().operation));
        if (!shaped) h.Type(app.TestQuestion().AnswerText());
    }
    Check(shaped, "a fixed digit count must shape the next question");
    app.TestSetDigits(0);
    h.Wait(0.3);
    h.Type(app.TestQuestion().AnswerText());
    h.Wait(0.3);
    Check(app.TestDigits() == 0, "the digit count must return to automatic");

    Trace("stats");
    // Statistics and history. Seven right in a row earn the lucky star, which
    // can be worn from the statistics page.
    for (int index = 0; index < 7; ++index) {
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
    }
    Check((app.TestHonorsEarned() & (1 << 5)) != 0, "seven right in a row must earn the lucky star");
    h.Click(app.TestNavCenter(2));
    h.Frames(3);
    Check(HasWindow("SimpleMathRoot/MainContent"), "the statistics page must be reachable");
    Check(app.TestBestStreak() >= 5, "the statistics must show the best streak, not zero");
    h.Shot("08-statistics");
    h.Click(app.TestHonorCenter(5));
    h.Frames(3);
    Check(app.TestWorn() == 5, "an earned honor must be wearable");
    h.Click(app.TestHonorCenter(5));
    h.Frames(3);
    Check(app.TestWorn() == -1, "wearing it again must take it off");
    h.Click(app.TestNavCenter(3));
    h.Frames(3);
    Check(app.TestHistoryCount() == app.TestAnswered() + app.TestSkipped(),
        "history must list every submitted answer and every question passed over");
    h.Shot("09-history");
    h.Click(app.TestNavCenter(0));
    h.Frames(3);
    Check(h.AnswerActive(), "returning to practice must focus the answer field");

    Trace("decimals");
    // A higher fixed difficulty brings decimals, irrational answers and
    // multi-term questions.
    app.TestSetSubject(smm::Subject::Arithmetic, 0);
    app.TestSetDifficulty(4);
    bool sawDecimal = false;
    for (int index = 0; index < 60 && !sawDecimal; ++index) {
        h.Wait(0.25);
        const smm::Question question = app.TestQuestion();
        if (question.exact) {
            h.Type(question.AnswerText());
            continue;
        }
        sawDecimal = true;
        h.Wait(0.35);
        Trace("decimal " + std::to_string(index));
        h.Shot("03d-decimal");
        const int correctBefore = app.TestCorrect();
        h.Type(question.AnswerText());
        Check(app.TestCorrect() == correctBefore + 1, "an answer within tolerance must be accepted");
        Check(question.AnswerText().find('.') != std::string::npos,
            "a decimal answer must be shown with a decimal point");
    }
    Check(sawDecimal, "a higher difficulty must produce answers with decimals");
    app.TestSetOperation(smm::Operation::Sequence);
    h.Wait(0.25);
    h.Type(app.TestQuestion().AnswerText());
    h.Wait(0.25);
    {
        const smm::Question sequence = app.TestQuestion();
        Check(sequence.operation == smm::Operation::Sequence && sequence.terms.size() >= 3,
            "multi-term questions must have at least three terms");
        h.Shot("03c-sequence");
        const int correctBefore = app.TestCorrect();
        h.Type(sequence.AnswerText());
        Check(app.TestCorrect() == correctBefore + 1, "a multi-term answer must be accepted");
    }
    app.TestSetOperation(smm::Operation::Circle);
    h.Wait(0.25);
    h.Type(app.TestQuestion().AnswerText());
    h.Wait(0.35);
    Check(app.TestQuestion().operation == smm::Operation::Circle, "circle questions must be selectable");
    h.Shot("03e-circle");
    app.TestSetOperation(smm::Operation::Mixed);

    Trace("topics");
    // Subject topics: numbers and operators only, labelled with their subject.
    for (smm::Subject subject : { smm::Subject::Physics, smm::Subject::Chemistry, smm::Subject::Circuits,
        smm::Subject::Biology, smm::Subject::Computing }) {
        Trace("topic subject " + std::to_string(static_cast<int>(subject)));
        app.TestSetSubject(subject, 0);
        h.Frames(3);
        Check(app.TestQuestion().subject == subject, "the chosen subject must be asked at once");
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
        h.Wait(0.3);
        const smm::Question topic = app.TestQuestion();
        Check(topic.subject == subject && topic.topic >= 100, "the chosen subject must be asked");
        Check(topic.Expression().find('=') == std::string::npos && topic.Expression() == topic.prompt,
            "topic questions must show a numeric expression and no formula");
        if (subject == smm::Subject::Physics) h.Shot("03f-physics");
        if (subject == smm::Subject::Computing) h.Shot("03g-computing");
    }
    app.TestSetSubject(smm::Subject::Mixed, 0);

    Trace("quick row");
    // The quick row over the question picks the four rules; the library has the rest.
    h.Wait(0.3);
    h.Click(app.TestQuickCenter(1));
    h.Frames(3);
    Check(app.TestTopics().size() == 1 && app.TestPicked(1), "the quick row must pick addition out of everything");
    h.Click(app.TestQuickCenter(2));
    h.Frames(3);
    Check(app.TestTopics().size() == 2 && app.TestPicked(2), "the quick row must add a second rule");
    h.Click(app.TestQuickCenter(1));
    h.Frames(3);
    Check(app.TestTopics().size() == 1 && !app.TestPicked(1), "the quick row must take a rule off again");
    h.Click(app.TestQuickCenter(0));
    h.Frames(3);
    Check(app.TestTopics().empty(), "the quick row must go back to everything");
    Check(h.AnswerActive(), "the quick row must leave the answer field focused");

    Trace("library");
    // The library page: a tile is picked and unpicked, a whole subject is
    // picked, and the search narrows what is shown.
    app.TestOpenLibrary(static_cast<int>(smm::Subject::Units));
    h.Frames(3);
    Check(app.TestPage() == 1, "the library page must open");
    Check(app.TestLibraryShown() >= 6, "the library must list the topics of a subject");
    h.Click(app.TestLibraryTileCenter(smm::FindTopic(100)->id));
    h.Frames(3);
    Check(app.TestTopics().size() == 1 && app.TestPicked(smm::FindTopic(100)->id),
        "a tile of the library must be picked");
    h.Click(app.TestLibraryTileCenter(smm::FindTopic(101)->id));
    h.Frames(3);
    Check(app.TestTopics().size() == 2, "a second tile must join the pick");
    h.Click(app.TestLibrarySelectAllCenter());
    h.Frames(3);
    Check(static_cast<int>(app.TestTopics().size()) == smm::TopicsInSubject(smm::Subject::Units),
        "select all must pick every topic of the subject");
    h.Click(app.TestLibraryClearCenter());
    h.Frames(3);
    Check(app.TestTopics().empty(), "clearing the last subject must go back to everything");
    app.TestSetLibrarySearch(u8"圆");
    h.Frames(3);
    Check(app.TestLibraryShown() == 0, "the search must narrow the tiles to the matches");
    app.TestSetLibrarySearch("");
    h.Frames(3);
    h.Shot("07-library");
    h.Click(app.TestNavCenter(0));
    h.Frames(3);
    Check(app.TestPage() == 0 && h.AnswerActive(), "practice must come back from the library");

    Trace("multi");
    // Several operations at once: only the chosen ones come up, and all of them do.
    app.TestSetTopics(smm::Subject::Arithmetic, { 1, 2, 3 });
    h.Frames(3);
    Check(app.TestTopics().size() == 3, "the chosen operations must be kept");
    std::set<int> operations;
    // A keystroke lost on its way to the field leaves the same question on
    // screen, so the loop runs until every operation has had its turn.
    for (int index = 0; index < 40 && operations.size() < 3; ++index) {
        const smm::Question question = app.TestQuestion();
        Check(question.subject == smm::Subject::Arithmetic && question.topic >= 1 && question.topic <= 3,
            "only the chosen operations may come up");
        operations.insert(question.topic);
        h.Wait(0.2);
        h.Type(app.TestQuestion().AnswerText());
    }
    Check(operations.size() == 3, "every chosen operation must come up");
    h.Wait(0.3);
    h.Shot("03h-multi");
    app.TestSetTopics(smm::Subject::Arithmetic, {});
    h.Frames(2);
    Check(static_cast<int>(app.TestTopics().size()) == smm::kOperationCount - 1,
        "an empty selection means all operations");
    // The number of operands can be chosen.
    app.TestSetTopics(smm::Subject::Arithmetic, { 1 });
    app.TestSetTerms(3);
    h.Frames(3);
    Check(app.TestTerms() == 3, "the chosen number of terms must be kept");
    bool chained = false;
    for (int index = 0; index < 12 && !chained; ++index) {
        h.Wait(0.3);
        chained = !app.TestReplay() && app.TestQuestion().terms.size() == 3;
        if (!chained) h.Type(app.TestQuestion().AnswerText());
    }
    Check(chained, "three terms must be asked for");
    h.Shot("03i-terms");
    app.TestSetTerms(0);
    app.TestSetTopics(smm::Subject::Arithmetic, {});
    h.Frames(2);
    Check(app.TestTerms() == 0, "the number of terms must return to automatic");

    Trace("dark");
    // Dark theme with both kinds of feedback.
    app.TestSetDark(true);
    h.Frames(3);
    h.Shot("10-dark");
    h.Wait(0.3);
    h.Type(WrongTwin(app.TestQuestion()));
    h.Shot("11-dark-wrong");
    h.Wait(0.5);
    h.Type(app.TestQuestion().AnswerText());
    h.Shot("12-dark-correct");
    app.TestSetDark(false);

    Trace("language");
    // The interface follows the language setting at once.
    app.TestSetLanguage(smm::Language::English);
    h.Frames(3);
    Check(app.TestLanguage() == smm::Language::English, "the language must switch to English");
    h.Shot("14-english");
    app.TestSetLanguage(smm::Language::Chinese);
    h.Frames(3);
    Check(app.TestLanguage() == smm::Language::Chinese, "the language must switch back to Chinese");

    // Smallest supported window.
    Trace("accounts");
    // Accounts: a name is all it takes, and experience stays with its account.
    const std::string firstAccount = app.TestAccountName();
    Check(!firstAccount.empty(), "an account must have a name");
    const int xpBefore = app.TestXp();
    Trace("switch to new account");
    app.TestSwitchAccount(u8"测试账号");
    h.Frames(3);
    Check(app.TestAccountName() == u8"测试账号", "a new name must create a new account");
    Check(app.TestXp() == 0 && app.TestAccountCount() == 2, "a new account starts without experience");
    h.Wait(0.4);
    h.Shot("15-account");
    Trace("rename");
    // On the page itself: click 改名, clear the field, type a name, Enter.
    h.Click(app.TestNavCenter(4));
    h.Frames(2);
    app.TestSetSettingsTab(0);
    h.Frames(3);
    h.Click(app.TestRenameCenter());
    h.Frames(3);
    for (std::size_t index = 0; index < app.TestAccountName().size() + 1; ++index) h.Press(SDLK_BACKSPACE);
    h.Type(u8"小明");
    h.Press(SDLK_RETURN);
    h.Frames(2);
    Check(app.TestAccountName() == u8"小明" && app.TestAccountCount() == 2, "an account must be renamable on the page");
    app.TestRenameAccount(firstAccount);
    h.Frames(2);
    Check(app.TestAccountName() == u8"小明", "a name that is taken must be refused");
    Trace("create and delete");
    // A name that is taken is refused; a new one creates an account and switches to it.
    h.Click(app.TestNewAccountCenter());
    h.Frames(3);
    h.Type(firstAccount);
    h.Press(SDLK_RETURN);
    h.Frames(2);
    Check(app.TestAccountCount() == 2 && app.TestAccountName() == u8"小明", "a name that is taken must be refused on the page");
    for (std::size_t index = 0; index < firstAccount.size() + 1; ++index) h.Press(SDLK_BACKSPACE);
    h.Type(u8"临时");
    h.Press(SDLK_RETURN);
    h.Frames(3);
    Check(app.TestAccountCount() == 3 && app.TestAccountName() == u8"临时", "an account must be creatable on the page");
    app.TestSwitchAccount(u8"小明");
    h.Frames(3);
    // Removing takes two clicks on the same button.
    h.Click(app.TestDeleteCenter(u8"临时"));
    h.Frames(3);
    Check(app.TestAccountCount() == 3, "the first click must only ask for confirmation");
    h.Click(app.TestDeleteCenter(u8"临时"));
    h.Frames(3);
    Check(app.TestAccountCount() == 2 && app.TestAccountName() == u8"小明", "an account must be removable");
    h.Shot("16-accounts");
    // The whole record can be written out as a table.
    app.TestExportActive();
    h.Frames(2);
    {
        const std::string path = app.TestExportPath();
        Check(!path.empty() && std::filesystem::exists(path), "the records must be exported to a file");
        std::string head;
        {
            std::ifstream file(path, std::ios::binary);
            std::getline(file, head);
        }
        Check(head.find("time,question,topic") != std::string::npos, "the export must start with a header");
        std::filesystem::remove(path);
    }
    app.TestSetLanguage(smm::Language::English);
    h.Frames(3);
    h.Shot("16b-accounts-english");
    app.TestSetLanguage(smm::Language::Chinese);
    h.Frames(2);
    h.Click(app.TestNavCenter(0));
    h.Frames(3);
    Trace("switch back");
    app.TestSwitchAccount(firstAccount);
    h.Frames(3);
    Check(app.TestAccountName() == firstAccount && app.TestXp() == xpBefore,
        "switching back must restore the account and its experience");

    Trace("small");
    // Smallest supported window.
    h.Wait(0.4);
    SDL_SetWindowSize(h.window, static_cast<int>(720 * h.scale), static_cast<int>(560 * h.scale));
    h.Wait(0.3);
    SDL_GetWindowSize(h.window, &width, &height);
    Check(std::fabs(app.TestHeroCenter().x - width * 0.5f) < 1.5f, "small window: the question must be centred");
    Check(app.TestSlotMax().x <= width && app.TestSlotMax().y <= height - 76.0f * h.scale,
        "small window: the answer field must stay visible");
    root = ImGui::FindWindowByName("SimpleMathRoot");
    if (root) {
        Check(root->ScrollMax.y <= 0.0f && root->ScrollMax.x <= 0.0f, "small window: no scrolling");
    }
    Check(h.AnswerActive(), "small window: the field must stay active");
    h.Shot("13-small");
    app.TestTrainingPanel(true);
    h.Wait(0.3); // the card fades in over 0.16 s
    Check(app.TestTrainingCardMin().x >= 0.0f && app.TestTrainingCardMin().y >= 0.0f
        && app.TestTrainingCardMax().x <= width && app.TestTrainingCardMax().y <= height,
        "small window: the training settings must fit inside the window");
    h.Shot("13d-small-training");
    app.TestTrainingPanel(false);
    h.Frames(3);
    // The level-up lines must fit between the header and the question even
    // here, where the stage is at its shortest. A banner may also announce an
    // honor, so the loop runs until the level itself has risen.
    const int levelBeforeSmall = app.TestLevel();
    for (int index = 0; index < 60 && app.TestLevel() == levelBeforeSmall; ++index) {
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
    }
    Check(app.TestBannerVisible(), "small window: a level up must be announced");
    h.Wait(0.5);
    h.Shot("13b-small-level-up");
    h.Wait(2.6);
    h.Click(app.TestNavCenter(4));
    h.Frames(3);
    h.Shot("13c-small-settings");
    h.Click(app.TestNavCenter(0));
    h.Frames(3);
    Check(h.AnswerActive(), "small window: the field must stay active after the settings");
}

// A quick look at every page at any scale and window size, without the full
// run: SMM_LAYOUT_SHOTS=1 SMM_SCALE=1.5 SMM_WINDOW=920x640. No checks are
// made, so a run takes a few seconds. The shots are saved next to the
// others, with an "L" in front of the name.
void RunLayoutShots(Harness& h) {
    smm::App& app = h.app;
    h.WaitForFocus();
    h.Frames(6);
    h.Wait(0.4);
    h.Shot("L01-start");

    // A little history, so the statistics and the record have something to show.
    for (int index = 0; index < 24; ++index) {
        h.Wait(0.2);
        if (index % 7 == 5) {
            h.TypeUntilJudged(WrongTwin(app.TestQuestion()));
            h.Wait(0.45);
        } else if (index % 11 == 9) {
            h.Wait(0.2);
            h.Click(app.TestSkipCenter());
            h.Frames(2);
            h.Leave();
        } else {
            h.Type(app.TestQuestion().AnswerText());
        }
    }
    h.Wait(0.3);
    h.Shot("L02-answered");

    // A level up, for the banner and its celebration.
    const int levelBeforeShot = app.TestLevel();
    for (int index = 0; index < 60 && app.TestLevel() == levelBeforeShot; ++index) {
        h.Wait(0.25);
        h.Type(app.TestQuestion().AnswerText());
    }
    h.Wait(0.5);
    h.Shot("L03-level-up");
    h.Wait(3.0);

    auto page = [&](int index) {
        h.Click(app.TestNavCenter(index));
        h.Frames(3);
        h.Leave();
        h.Frames(2);
    };
    auto training = [&](bool open) {
        app.TestTrainingPanel(open);
        h.Frames(3);
    };
    auto language = [&](smm::Language value) {
        app.TestSetLanguage(value);
        h.Frames(3);
    };

    // Navigation, in the order the header shows it.
    enum { kPractice = 0, kLibrary = 1, kStatistics = 2, kHistory = 3, kSettings = 4 };
    auto library = [&](int subject) {
        app.TestOpenLibrary(subject);
        h.Frames(3);
        h.Leave();
        h.Frames(2);
    };
    // The foot of a page, which is below the fold on a first look.
    auto bottom = [&]() {
        const ImGuiViewport* view = ImGui::GetMainViewport();
        h.MoveTo(ImVec2(view->WorkPos.x + view->WorkSize.x * 0.5f, view->WorkPos.y + view->WorkSize.y * 0.6f));
        h.Frames(2);
        for (int index = 0; index < 8; ++index) {
            ImGui::GetIO().AddMouseWheelEvent(0.0f, -10.0f);
            h.Frames(1);
        }
        h.Frames(3);
        h.Leave();
        h.Frames(2);
    };

    // Default window, Chinese, then English.
    page(kPractice);
    training(true);
    h.Wait(0.3);
    h.Shot("L04-training");
    language(smm::Language::English);
    h.Shot("L05-training-en");
    language(smm::Language::Chinese);
    training(false);
    h.Frames(3);
    page(kLibrary);
    h.Shot("L06-library");
    library(0);
    h.Shot("L07-library-all");
    language(smm::Language::English);
    h.Shot("L08-library-en");
    language(smm::Language::Chinese);
    library(1);
    page(kSettings);
    h.Shot("L09-settings-account");
    app.TestSetSettingsTab(1);
    h.Frames(3);
    h.Shot("L10-settings-display");
    app.TestSetSettingsTab(0);
    h.Frames(2);
    language(smm::Language::English);
    h.Shot("L11-settings-account-en");
    app.TestSetSettingsTab(1);
    h.Frames(3);
    h.Shot("L12-settings-display-en");
    app.TestSetSettingsTab(0);
    h.Frames(2);
    language(smm::Language::Chinese);
    page(kStatistics);
    h.Shot("L13-statistics");
    bottom();
    h.Shot("L13b-statistics-skills");
    language(smm::Language::English);
    h.Shot("L14-statistics-en");
    bottom();
    h.Shot("L14b-statistics-skills-en");
    language(smm::Language::Chinese);
    page(kHistory);
    h.Shot("L15-history");
    bottom();
    h.Shot("L15b-history-sessions");
    language(smm::Language::English);
    h.Shot("L16-history-en");
    language(smm::Language::Chinese);

    // Long questions.
    page(kPractice);
    app.TestSetTopics(smm::Subject::Arithmetic, { static_cast<int>(smm::Operation::Addition) });
    app.TestSetTerms(6);
    app.TestSetDifficulty(6);
    h.Wait(0.5);
    h.Shot("L17-terms");
    app.TestSetTerms(0);
    app.TestSetOperation(smm::Operation::Sequence);
    app.TestSetDifficulty(10);
    h.Wait(0.5);
    h.Shot("L18-long");
    app.TestSetOperation(smm::Operation::Mixed);
    app.TestSetDifficulty(3);
    h.Wait(0.5);

    // Smallest window.
    SDL_SetWindowSize(h.window, static_cast<int>(720 * h.scale), static_cast<int>(560 * h.scale));
    h.Wait(0.5);
    h.Shot("L19-small-practice");
    training(true);
    h.Wait(0.3);
    h.Shot("L20-small-training");
    training(false);
    h.Frames(3);
    page(kLibrary);
    h.Shot("L21-small-library");
    page(kSettings);
    h.Shot("L22-small-settings");
    app.TestSetSettingsTab(1);
    h.Frames(3);
    h.Shot("L23-small-settings-display");
    app.TestSetSettingsTab(0);
    h.Frames(2);
    page(kStatistics);
    h.Shot("L24-small-statistics");
    page(kHistory);
    h.Shot("L25-small-history");
    page(kPractice);
    SDL_SetWindowSize(h.window, static_cast<int>(920 * h.scale), static_cast<int>(640 * h.scale));
    h.Wait(0.5);

    // Dark theme.
    app.TestSetDark(true);
    h.Frames(3);
    h.Shot("L26-dark-practice");
    training(true);
    h.Wait(0.3);
    h.Shot("L27-dark-training");
    training(false);
    h.Frames(3);
    page(kLibrary);
    h.Shot("L28-dark-library");
    page(kSettings);
    h.Shot("L29-dark-settings");
    page(kStatistics);
    h.Shot("L30-dark-statistics");
    page(kHistory);
    h.Shot("L31-dark-history");
    page(kPractice);
    app.TestSetDark(false);
    h.Frames(3);

    // An empty account with a long name: what the pages show with no data.
    app.TestSwitchAccount(u8"这是一个很长的账号名字");
    h.Wait(0.5);
    h.Shot("L32-long-name");
    page(kStatistics);
    h.Shot("L33-empty-statistics");
    page(kHistory);
    h.Shot("L34-empty-history");
    page(kPractice);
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
