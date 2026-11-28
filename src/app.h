// The app: screens, flow between them, and the glue to the session code.
#pragma once

#include "config.h"
#include "consoles.h"
#include "input.h"
#include "psn_login.h"
#include "stream.h"

#include <SDL.h>
#include <chiaki/log.h>
#include <imgui.h>

#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// The library's log, kept in memory for the "Details" boxes and written to log.txt.
class LogBook
{
public:
	void open(const std::string &file);
	void add(ChiakiLogLevel level, const char *msg);
	std::string tail(size_t lines) const;
	ChiakiLog log;
	static void cb(ChiakiLogLevel level, const char *msg, void *user);

private:
	mutable std::mutex mutex;
	std::deque<std::string> lines;
	FILE *fp = nullptr;
};

class App
{
public:
	enum Screen { WELCOME, HOME, STREAM };

	App(SDL_Window *window, SDL_Renderer *renderer, LogBook *log, const std::string &config_path);
	~App();

	void handle_event(const SDL_Event &e);
	void update();         // per frame, before the UI
	void draw_video();     // the stream picture, under the UI
	void draw_ui();        // ImGui
	bool quit_requested() const { return want_quit; }
	bool vsync() const { return cfg.prefs.vsync; }

	// For screenshots and tests: fake consoles, a forced screen or dialog.
	void demo(const std::string &screen);

private:
	struct Toast { std::string text; ImVec4 color; double until; };
	struct Card
	{
		FoundConsole found;     // what the network says (may be empty)
		bool on_network = false;
		SavedConsole *saved = nullptr;
	};

	void ui_welcome();
	void ui_home();
	void ui_console_card(Card &c, float w, float h);
	void ui_add_card(float w, float h);
	void ui_link_dialog();
	void ui_settings_dialog();
	void ui_error_dialog();
	void ui_stream();
	void ui_stream_menu();
	void ui_login_pin();
	void ui_toasts();
	void top_bar();

	std::vector<Card> cards();
	void toast(const std::string &text, const ImVec4 &color, double secs = 4.0);
	void error(const std::string &title, const std::string &body, bool with_log = true);

	void sign_in_with(const std::string &pasted);
	void start_link(const Card &c);
	void play(const SavedConsole &c, const std::string &host);
	void wake_and_play(const SavedConsole &c, const std::string &host);
	void end_stream();
	void set_fullscreen(bool on);

	SDL_Window *window;
	SDL_Renderer *renderer;
	LogBook *logbook;
	Config cfg;
	Discovery discovery;
	Linker linker;
	Input input;
	psn::Login login;
	std::unique_ptr<Stream> stream;

	Screen screen = WELCOME;
	bool want_quit = false;

	// welcome
	std::string paste;
	std::string manual_account;
	bool show_manual_account = false;
	bool waiting_for_browser = false;
	std::string last_clip;
	double clip_checked = 0;
	std::string login_error;

	// home
	std::string add_host_text;
	bool open_link = false, open_settings = false, open_error = false, close_link = false;
	Card link_card;
	std::string link_pin;
	std::string link_error;
	std::string err_title, err_body, err_log;
	std::string pending_play_mac;   // waking this one, play when it is ready
	std::string pending_play_host;
	double pending_since = 0;

	// stream
	bool menu_open = false;
	bool stream_connected = false;
	bool went_fullscreen = false;
	bool stopping = false;
	bool pin_requested = false, pin_incorrect = false;
	std::string login_pin;
	double stream_started = 0;
	double mouse_moved = 0;
	ChiakiControllerState last_sent;

	std::vector<Toast> toasts;
	bool demo_mode = false;
	std::vector<FoundConsole> demo_found;
};
