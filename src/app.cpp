#include "app.h"
#include "brand.h"
#include "theme.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstring>

using namespace theme;

static const char *REPO_URL = "https://github.com/polatmsmakm-ctrl/Ps-Remote-Control-";

// ---------------------------------------------------------------------------
// Log
// ---------------------------------------------------------------------------

void LogBook::open(const std::string &file)
{
	fp = fopen(file.c_str(), "w");
	chiaki_log_init(&log, CHIAKI_LOG_ALL & ~CHIAKI_LOG_VERBOSE, cb, this);
}

void LogBook::cb(ChiakiLogLevel level, const char *msg, void *user)
{
	static_cast<LogBook *>(user)->add(level, msg);
}

void LogBook::add(ChiakiLogLevel level, const char *msg)
{
	std::lock_guard<std::mutex> lock(mutex);
	std::string line = std::string("[") + chiaki_log_level_char(level) + "] " + msg;
	lines.push_back(line);
	while(lines.size() > 300)
		lines.pop_front();
	if(fp)
	{
		fprintf(fp, "%s\n", line.c_str());
		fflush(fp);
	}
}

std::string LogBook::tail(size_t n) const
{
	std::lock_guard<std::mutex> lock(mutex);
	std::string out;
	size_t from = lines.size() > n ? lines.size() - n : 0;
	for(size_t i = from; i < lines.size(); i++)
		out += lines[i] + "\n";
	return out;
}

// ---------------------------------------------------------------------------
// App
// ---------------------------------------------------------------------------

App::App(SDL_Window *w, SDL_Renderer *r, LogBook *log, const std::string &config_path)
	: window(w), renderer(r), logbook(log), discovery(&log->log), linker(&log->log)
{
	cfg.load(config_path);
	cfg.path = config_path;
	screen = cfg.signed_in() ? HOME : WELCOME;
	discovery.start();
	for(const std::string &h : cfg.manual_hosts)
		discovery.add_host(h);
	for(const SavedConsole &c : cfg.consoles)
		if(!c.host.empty())
			discovery.add_host(c.host); // finds it even where broadcast does not reach
	chiaki_controller_state_set_idle(&last_sent);
}

App::~App()
{
	if(stream)
	{
		stream->request_stop();
		stream->finish();
	}
	cfg.save();
}

void App::toast(const std::string &text, const ImVec4 &color, double secs)
{
	toasts.push_back({text, color, ImGui::GetTime() + secs});
}

void App::error(const std::string &title, const std::string &body, bool with_log)
{
	err_title = title;
	err_body = body;
	err_log = with_log ? logbook->tail(25) : "";
	open_error = true;
}

void App::set_fullscreen(bool on)
{
	SDL_SetWindowFullscreen(window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void App::demo(const std::string &which)
{
	demo_mode = true;
	FoundConsole a;
	a.host = "192.168.1.24"; a.name = "Living Room PS5"; a.host_id = "a1b2c3d4e5f6"; a.ps5 = true; a.ready = true;
	a.app_name = "Astro Bot"; a.system_version = "25.02";
	FoundConsole b;
	b.host = "192.168.1.31"; b.name = "Bedroom PS5"; b.host_id = "0a0b0c0d0e0f"; b.ps5 = true; b.ready = false;
	FoundConsole c;
	c.host = "192.168.1.40"; c.name = "PS5-Rashid"; c.host_id = "112233445566"; c.ps5 = true; c.ready = true;
	demo_found = {a, b, c};
	if(which != "welcome")
	{
		cfg.account_id_b64 = "AAAAAAAAAAA=";
		cfg.online_id = "Player_One";
		if(cfg.consoles.empty())
		{
			SavedConsole s1; s1.nickname = a.name; s1.host = a.host; s1.mac = a.host_id; s1.ps5 = true;
			memcpy(s1.regist_key, "1a2b3c4d", 8);
			SavedConsole s2; s2.nickname = b.name; s2.host = b.host; s2.mac = b.host_id; s2.ps5 = true;
			memcpy(s2.regist_key, "5e6f7a8b", 8);
			cfg.consoles = {s1, s2};
		}
		screen = HOME;
	}
	else
		screen = WELCOME;
	if(which == "link")
	{
		link_card.found = c;
		link_card.on_network = true;
		link_pin = "1234";
		open_link = true;
	}
	if(which == "settings")
		open_settings = true;
	if(which == "signin")
	{
		screen = WELCOME;
		waiting_for_browser = true;
	}
	if(which == "menu")
	{
		screen = STREAM;
		menu_open = true;
		stream_connected = true;
	}
}

// ---------------------------------------------------------------------------
// Events and per-frame work
// ---------------------------------------------------------------------------

void App::handle_event(const SDL_Event &e)
{
	input.handle_event(e);
	if(e.type == SDL_KEYDOWN && !e.key.repeat)
	{
		if(e.key.keysym.scancode == SDL_SCANCODE_F11)
		{
			bool fs = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
			set_fullscreen(!fs);
		}
		if(screen == STREAM && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE)
			menu_open = !menu_open;
	}
	if(e.type == SDL_MOUSEMOTION)
		mouse_moved = ImGui::GetTime();
}

std::vector<App::Card> App::cards()
{
	std::vector<FoundConsole> found = demo_mode ? demo_found : discovery.snapshot();
	std::vector<Card> out;
	std::vector<bool> used(cfg.consoles.size(), false);
	// Linked consoles first, in the order they were linked.
	for(size_t i = 0; i < cfg.consoles.size(); i++)
	{
		SavedConsole &s = cfg.consoles[i];
		Card c;
		c.saved = &s;
		for(const FoundConsole &f : found)
			if((!s.mac.empty() && f.host_id == s.mac) || (s.mac.empty() && f.host == s.host))
			{
				c.found = f;
				c.on_network = true;
				if(f.host != s.host && !demo_mode)
				{
					s.host = f.host; // the router gave it a new address
					cfg.save();
				}
			}
		if(!c.on_network)
		{
			c.found.host = s.host;
			c.found.name = s.nickname;
			c.found.ps5 = s.ps5;
		}
		out.push_back(c);
		used[i] = true;
	}
	for(const FoundConsole &f : found)
	{
		bool linked = false;
		for(const Card &c : out)
			linked |= c.on_network && c.found.host_id == f.host_id;
		if(!linked)
		{
			Card c;
			c.found = f;
			c.on_network = true;
			out.push_back(c);
		}
	}
	return out;
}

void App::update()
{
	input.refresh();
	double now = ImGui::GetTime();

	// Sign-in: pick the redirect address up from the clipboard by itself.
	if(screen == WELCOME && waiting_for_browser && !login.busy() && now - clip_checked > 0.6)
	{
		clip_checked = now;
		if(SDL_HasClipboardText())
		{
			char *t = SDL_GetClipboardText();
			std::string clip = t ? t : "";
			SDL_free(t);
			if(clip != last_clip && psn::looks_like_redirect(clip))
			{
				last_clip = clip;
				paste = clip;
				sign_in_with(clip);
			}
		}
	}
	psn::Result lr;
	if(login.take(lr))
	{
		if(lr.ok)
		{
			cfg.account_id_b64 = lr.account_id_b64;
			cfg.online_id = lr.online_id;
			cfg.save();
			waiting_for_browser = false;
			login_error.clear();
			paste.clear();
			screen = HOME;
			toast(lr.online_id.empty() ? "Signed in" : "Signed in as " + lr.online_id, OK);
		}
		else
			login_error = lr.error;
	}

	// Linking
	Linker::State ls = linker.poll();
	if(ls == Linker::OK)
	{
		SavedConsole c = linker.result_console();
		if(c.nickname.empty() || c.nickname == "PS5" || c.nickname == "PS4")
			if(!link_card.found.name.empty())
				c.nickname = link_card.found.name;
		if(c.mac == "000000000000" && !link_card.found.host_id.empty())
			c.mac = link_card.found.host_id;
		cfg.remove_console(c.mac);
		cfg.consoles.push_back(c);
		cfg.save();
		discovery.add_host(c.host);
		linker.cancel();
		open_link = false;
		close_link = true; // the dialog closes itself on its next frame
		toast("Linked " + c.nickname + ". Press Play to start.", OK, 6);
	}
	else if(ls == Linker::FAILED)
	{
		linker.cancel();
		link_error = "The console did not accept the link. Check that the PIN is the one on screen now (it changes "
			"every few minutes), that Remote Play is on, and that the console's user is the same PSN account you "
			"signed in with.";
	}

	// Waking up, then playing once it answers.
	if(!pending_play_mac.empty())
	{
		for(Card &c : cards())
			if(c.saved && c.saved->mac == pending_play_mac && c.on_network && c.found.ready)
			{
				SavedConsole s = *c.saved;
				pending_play_mac.clear();
				play(s, c.found.host);
				break;
			}
		if(!pending_play_mac.empty() && now - pending_since > 60)
		{
			pending_play_mac.clear();
			error("The console did not wake up", "It did not answer within a minute. Check that it is in rest mode "
				"(not fully off) and that \"Stay connected to the internet\" and \"Enable turning on PS5 from network\" "
				"are on under Settings > System > Power Saving > Features Available in Rest Mode.", false);
		}
	}

	// Streaming
	if(stream && stream->active())
	{
		int vw, vh;
		SDL_GetRendererOutputSize(renderer, &vw, &vh);
		stream->set_view(vw, vh, cfg.prefs.fill, cfg.prefs.sharp);
		stream->update(renderer);
		StreamEvent ev;
		while(stream->take_event(ev))
		{
			switch(ev.type)
			{
				case StreamEvent::CONNECTED:
					stream_connected = true;
					toast("Press Esc, or hold Create + Options, for the menu", MUTED, 5);
					break;
				case StreamEvent::QUIT:
				{
					std::string why = ev.text;
					bool err = ev.error && !stopping;
					end_stream();
					if(err)
						error("The stream ended", why);
					else
						toast("Disconnected", MUTED);
					break;
				}
				case StreamEvent::RUMBLE:
					input.rumble(ev.a, ev.b);
					break;
				case StreamEvent::TRIGGERS:
					input.trigger_effects(ev.type_left, ev.left, ev.type_right, ev.right);
					break;
				case StreamEvent::LED:
					input.set_led(ev.a, ev.b, ev.c);
					break;
				case StreamEvent::LOGIN_PIN:
					pin_requested = true;
					pin_incorrect = ev.pin_incorrect;
					login_pin.clear();
					break;
			}
			if(!stream)
				break;
		}
	}
	if(screen == STREAM && stream)
	{
		if(input.menu_combo())
			menu_open = !menu_open;
		bool live = !menu_open && !pin_requested;
		input.keyboard_enabled = live;
		ChiakiControllerState s;
		if(live)
			s = input.state();
		else
			chiaki_controller_state_set_idle(&s);
		if(!chiaki_controller_state_equals(&s, &last_sent) || s.gyro_x != 0 || s.gyro_y != 0 || s.gyro_z != 0)
		{
			stream->send_input(s);
			last_sent = s;
		}
		bool show_cursor = menu_open || pin_requested || now - mouse_moved < 2.0;
		SDL_ShowCursor(show_cursor ? SDL_ENABLE : SDL_DISABLE);
	}
	else
		SDL_ShowCursor(SDL_ENABLE);
}

void App::draw_video()
{
	if(screen != STREAM || !stream)
		return;
	int w, h;
	SDL_GetRendererOutputSize(renderer, &w, &h);
	stream->draw(renderer, w, h, cfg.prefs.fill);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void App::sign_in_with(const std::string &pasted)
{
	std::string code = psn::extract_code(pasted);
	if(code.empty())
	{
		login_error = "That does not look like the address Sony sends you to after signing in. It contains "
			"\"remoteplay/redirect?code=\".";
		return;
	}
	login_error.clear();
	login.start(code);
}

void App::start_link(const Card &c)
{
	link_card = c;
	link_pin.clear();
	link_error.clear();
	open_link = true;
}

void App::play(const SavedConsole &c, const std::string &host)
{
	if(demo_mode)
		return;
	uint8_t account[8];
	if(!cfg.account_id(account))
	{
		error("Sign in first", "Your PSN account is needed to connect.", false);
		return;
	}
	stream = std::make_unique<Stream>(&logbook->log);
	std::string err;
	if(!stream->start(c, host, account, cfg.prefs, &err))
	{
		stream.reset();
		error("Could not connect to " + c.nickname, err);
		return;
	}
	screen = STREAM;
	menu_open = false;
	stream_connected = false;
	stopping = false;
	pin_requested = false;
	stream_started = ImGui::GetTime();
	mouse_moved = 0;
	chiaki_controller_state_set_idle(&last_sent);
	went_fullscreen = false;
	if(cfg.prefs.fullscreen && !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP))
	{
		set_fullscreen(true);
		went_fullscreen = true;
	}
}

void App::wake_and_play(const SavedConsole &c, const std::string &host)
{
	std::string err;
	if(demo_mode)
		return;
	if(!wake_console(&logbook->log, c, host, &err))
	{
		error("Could not wake " + c.nickname, err);
		return;
	}
	pending_play_mac = c.mac;
	pending_play_host = host;
	pending_since = ImGui::GetTime();
	toast("Waking " + c.nickname + "... this takes about 20 seconds", WARN, 8);
}

void App::end_stream()
{
	input.clear_triggers();
	input.rumble(0, 0);
	input.keyboard_enabled = false;
	if(stream)
	{
		stream->finish();
		stream.reset();
	}
	if(went_fullscreen)
		set_fullscreen(false);
	went_fullscreen = false;
	menu_open = false;
	pin_requested = false;
	screen = cfg.signed_in() ? HOME : WELCOME;
}

// ---------------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------------

void App::draw_ui()
{
	ImGuiViewport *vp = ImGui::GetMainViewport();
	if(screen != STREAM)
	{
		ImGui::SetNextWindowPos(vp->Pos);
		ImGui::SetNextWindowSize(vp->Size);
		ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
		if(screen == WELCOME)
			ui_welcome();
		else
			ui_home();
		ui_link_dialog();
		ui_settings_dialog();
		ui_error_dialog();
		ImGui::End();
	}
	else
		ui_stream();
	ui_toasts();
}

static void center_next(float width)
{
	float avail = ImGui::GetContentRegionAvail().x;
	if(avail > width)
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
}

static void center_text(ImFont *f, const char *text, const ImVec4 &color)
{
	ImGui::PushFont(f);
	center_next(ImGui::CalcTextSize(text).x);
	ImGui::TextColored(color, "%s", text);
	ImGui::PopFont();
}

void App::ui_welcome()
{
	float s = scale();
	float col_w = std::min(560.0f * s, ImGui::GetContentRegionAvail().x);
	ImGui::Dummy(ImVec2(0, std::max(10.0f, (ImGui::GetContentRegionAvail().y - 640 * s) * 0.35f)));

	float logo = 120 * s;
	center_next(logo);
	ImVec2 p = ImGui::GetCursorScreenPos();
	theme::logo(ImGui::GetWindowDrawList(), ImVec2(p.x + logo * 0.5f, p.y + logo * 0.5f), logo);
	ImGui::Dummy(ImVec2(logo, logo));
	ImGui::Dummy(ImVec2(0, 6 * s));
	center_text(fonts.huge, NL_APP_NAME, TEXT);
	center_text(fonts.body, NL_TAGLINE, MUTED);
	ImGui::Dummy(ImVec2(0, 18 * s));

	center_next(col_w);
	ImGui::BeginChild("##signin", ImVec2(col_w, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted("Sign in");
	ImGui::PopFont();
	text_muted("Use the PlayStation Network account that is signed in on your console. "
		"Sony's own sign-in page opens in your browser; your password goes only to Sony.");
	ImGui::Dummy(ImVec2(0, 4 * s));

	float bw = ImGui::GetContentRegionAvail().x;
	if(big_button("Sign in with PlayStation Network", ImVec2(bw, 0), !login.busy()))
	{
		SDL_OpenURL(psn::login_url().c_str());
		waiting_for_browser = true;
		login_error.clear();
		// Do not pick up whatever was already on the clipboard.
		char *t = SDL_GetClipboardText();
		last_clip = t ? t : "";
		SDL_free(t);
	}

	if(waiting_for_browser || !paste.empty() || login.busy())
	{
		ImGui::Dummy(ImVec2(0, 4 * s));
		ImGui::Separator();
		ImGui::Dummy(ImVec2(0, 2 * s));
		ImGui::TextColored(TEXT, "After you sign in");
		text_muted("The browser ends on a blank page whose address starts with "
			"remoteplay.dl.playstation.net/remoteplay/redirect. Copy that whole address (Ctrl+L, Ctrl+C). "
			"This window notices it on the clipboard by itself, or paste it below.");
		ImGui::SetNextItemWidth(-1);
		bool enter = ImGui::InputTextWithHint("##paste", "Paste the address here", &paste, ImGuiInputTextFlags_EnterReturnsTrue);
		if(login.busy())
		{
			spinner(10 * s, ACCENT_HI);
			ImGui::SameLine();
			ImGui::TextColored(MUTED, "Asking Sony which account that is...");
		}
		else if(big_button("Continue", ImVec2(bw, 0), !paste.empty()) || (enter && !paste.empty()))
			sign_in_with(paste);
	}
	if(!login_error.empty())
		text_colored_wrapped(BAD, "%s", login_error.c_str());

	ImGui::Dummy(ImVec2(0, 4 * s));
	ImGui::PushFont(fonts.small);
	if(ImGui::Selectable(show_manual_account ? "Hide account ID entry" : "I already know my account ID", false))
		show_manual_account = !show_manual_account;
	if(show_manual_account)
	{
		text_muted("The 8-byte PSN account ID in base64, for example from another Remote Play app.");
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##acct", "e.g. AbCdEfGhIjk=", &manual_account);
		uint8_t tmp[8];
		Config probe;
		probe.account_id_b64 = manual_account;
		bool valid = probe.account_id(tmp);
		if(ghost_button("Use this account ID") && valid)
		{
			cfg.account_id_b64 = manual_account;
			cfg.online_id.clear();
			cfg.save();
			screen = HOME;
		}
		if(!manual_account.empty() && !valid)
			text_colored_wrapped(BAD, "That is not an 8-byte base64 account ID.");
	}
	ImGui::PopFont();
	ImGui::EndChild();

	ImGui::Dummy(ImVec2(0, 10 * s));
	ImGui::PushFont(fonts.small);
	std::string foot = std::string(NL_APP_NAME " " NL_VERSION " - not made by or affiliated with Sony Interactive Entertainment.");
	center_next(ImGui::CalcTextSize(foot.c_str()).x);
	ImGui::TextColored(MUTED, "%s", foot.c_str());
	ImGui::PopFont();
}

void App::top_bar()
{
	float s = scale();
	float h = 44 * s;
	ImVec2 p = ImGui::GetCursorScreenPos();
	theme::logo(ImGui::GetWindowDrawList(), ImVec2(p.x + h * 0.5f, p.y + h * 0.5f), h);
	ImGui::Dummy(ImVec2(h, h));
	ImGui::SameLine(0, 14 * s);
	ImGui::BeginGroup();
	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted(NL_APP_NAME);
	ImGui::PopFont();
	ImGui::PushFont(fonts.small);
	if(cfg.online_id.empty())
		ImGui::TextColored(MUTED, "Signed in");
	else
		ImGui::TextColored(MUTED, "Signed in as %s", cfg.online_id.c_str());
	ImGui::PopFont();
	ImGui::EndGroup();

	const char *label = "Settings";
	float bw = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.6f + 4 * s;
	ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4 * s);
	if(ghost_button(label))
		open_settings = true;
	ImGui::Dummy(ImVec2(0, 10 * s));
}

void App::ui_home()
{
	float s = scale();
	top_bar();

	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted("Your consoles");
	ImGui::PopFont();
	ImGui::SameLine();
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6 * s);
	std::string pad = input.any_pad() ? input.pad_name() + " connected" : "No controller - the keyboard works too";
	ImGui::PushFont(fonts.small);
	ImGui::TextColored(input.any_pad() ? OK : MUTED, "   %s", pad.c_str());
	ImGui::PopFont();
	ImGui::Dummy(ImVec2(0, 2 * s));

	std::vector<Card> list = cards();
	float avail = ImGui::GetContentRegionAvail().x;
	float gap = ImGui::GetStyle().ItemSpacing.x;
	float card_w = 330 * s;
	int cols = std::max(1, (int)((avail + gap) / (card_w + gap)));
	card_w = (avail - gap * (cols - 1)) / cols;
	float card_h = 210 * s;

	ImGui::BeginChild("##grid", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
	int i = 0;
	for(Card &c : list)
	{
		if(i % cols)
			ImGui::SameLine();
		ImGui::PushID(i);
		ui_console_card(c, card_w, card_h);
		ImGui::PopID();
		i++;
	}
	if(i % cols)
		ImGui::SameLine();
	ui_add_card(card_w, card_h);

	if(list.empty())
	{
		ImGui::Dummy(ImVec2(0, 10 * s));
		spinner(9 * s, ACCENT_HI);
		ImGui::SameLine();
		ImGui::TextColored(TEXT, "Looking for consoles on your network...");
		text_muted("On the console: Settings > System > Remote Play > turn on Enable Remote Play. "
			"The console and this PC must be on the same network (Wi-Fi or cable to the same router).");
	}
	ImGui::EndChild();
}

void App::ui_console_card(Card &c, float w, float h)
{
	float s = scale();
	ImGui::BeginChild("##card", ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImVec2 p0 = ImGui::GetWindowPos();
	// a thin accent stripe for linked consoles
	if(c.saved)
		dl->AddRectFilled(p0, ImVec2(p0.x + 4 * s, p0.y + h), ImGui::GetColorU32(ACCENT), 14 * s, ImDrawFlags_RoundCornersLeft);

	const char *name = c.saved ? c.saved->nickname.c_str() : c.found.name.c_str();
	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted(*name ? name : "Console");
	ImGui::PopFont();

	if(!c.on_network)
		chip("Not found", MUTED);
	else if(c.found.ready)
		chip("Ready", OK);
	else
		chip("Rest mode", WARN);
	ImGui::SameLine();
	ImGui::PushFont(fonts.small);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3 * s);
	ImGui::TextColored(MUTED, "%s  -  %s", c.found.ps5 ? "PS5" : "PS4", c.found.host.c_str());
	if(c.on_network && !c.found.app_name.empty())
		ImGui::TextColored(TEXT, "Playing: %s", c.found.app_name.c_str());
	else if(!c.saved)
		ImGui::TextColored(MUTED, "Not linked to this PC yet");
	else if(!c.on_network)
		ImGui::TextColored(MUTED, "Off, or on another network");
	else
		ImGui::TextColored(MUTED, c.found.ready ? "On the home screen" : "Sleeping - it can be woken from here");
	ImGui::PopFont();

	float bh = ImGui::GetFrameHeight() * 1.15f;
	ImGui::SetCursorPosY(h - bh - ImGui::GetStyle().WindowPadding.y);
	float bw = ImGui::GetContentRegionAvail().x;
	bool busy = !pending_play_mac.empty() && c.saved && c.saved->mac == pending_play_mac;
	if(!c.saved)
	{
		if(big_button("Link with PIN", ImVec2(bw, 0), c.on_network))
			start_link(c);
	}
	else if(busy)
	{
		spinner(9 * s, WARN);
		ImGui::SameLine();
		ImGui::TextColored(WARN, "Waking up...");
	}
	else
	{
		float more = bh * 1.3f;
		float main_w = bw - more - ImGui::GetStyle().ItemSpacing.x;
		if(!c.on_network)
		{
			if(ghost_button("Try to connect", ImVec2(main_w, 0)))
				play(*c.saved, c.saved->host);
		}
		else if(c.found.ready)
		{
			if(big_button("Play", ImVec2(main_w, 0)))
				play(*c.saved, c.found.host);
		}
		else if(big_button("Wake up and play", ImVec2(main_w, 0)))
			wake_and_play(*c.saved, c.found.host);
		ImGui::SameLine();
		if(ghost_button("...", ImVec2(more, 0)))
			ImGui::OpenPopup("##more");
		if(ImGui::BeginPopup("##more"))
		{
			if(c.on_network && ImGui::MenuItem("Link again"))
				start_link(c);
			if(c.on_network && !c.found.ready && ImGui::MenuItem("Only wake it up"))
			{
				std::string err;
				if(!wake_console(&logbook->log, *c.saved, c.found.host, &err))
					error("Could not wake it", err);
				else
					toast("Wake-up sent", OK);
			}
			if(ImGui::MenuItem("Forget this console"))
			{
				std::string mac = c.saved->mac;
				ImGui::EndPopup();
				ImGui::EndChild();
				cfg.remove_console(mac);
				cfg.save();
				return;
			}
			ImGui::EndPopup();
		}
	}
	ImGui::EndChild();
}

void App::ui_add_card(float w, float h)
{
	float s = scale();
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1, 1, 1, 0.025f));
	ImGui::BeginChild("##add", ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
	ImGui::PopStyleColor();
	ImGui::PushFont(fonts.title);
	ImGui::TextColored(MUTED, "Add by address");
	ImGui::PopFont();
	ImGui::PushFont(fonts.small);
	text_muted("If your console does not show up, type its IP address (Settings > Network > Connection Status on the console).");
	ImGui::PopFont();
	float bh = ImGui::GetFrameHeight() * 1.15f;
	ImGui::SetCursorPosY(h - bh - ImGui::GetStyle().WindowPadding.y);
	float bw = 80 * s;
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x);
	bool enter = ImGui::InputTextWithHint("##ip", "192.168.1.20", &add_host_text, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if((ghost_button("Add", ImVec2(bw, 0)) || enter) && !add_host_text.empty())
	{
		std::string h = add_host_text;
		h.erase(std::remove_if(h.begin(), h.end(), [](char ch) { return ch == ' '; }), h.end());
		if(std::find(cfg.manual_hosts.begin(), cfg.manual_hosts.end(), h) == cfg.manual_hosts.end())
			cfg.manual_hosts.push_back(h);
		cfg.save();
		discovery.add_host(h);
		add_host_text.clear();
		toast("Looking for a console at " + h, MUTED);
	}
	ImGui::EndChild();
}

static bool digits_only(const std::string &s)
{
	for(char c : s)
		if(c < '0' || c > '9')
			return false;
	return !s.empty();
}

void App::ui_link_dialog()
{
	float s = scale();
	if(open_link)
	{
		ImGui::OpenPopup("Link a console");
		open_link = false;
	}
	ImGui::SetNextWindowSize(ImVec2(520 * s, 0));
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if(!ImGui::BeginPopupModal("Link a console", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		return;
	if(close_link)
	{
		close_link = false;
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}
	bool working = (Linker::State)linker.poll() == Linker::WORKING;
	ImGui::PushFont(fonts.title);
	ImGui::Text("Link %s", link_card.found.name.empty() ? "your console" : link_card.found.name.c_str());
	ImGui::PopFont();
	text_muted("This is needed once per console.");
	ImGui::Dummy(ImVec2(0, 2 * s));
	ImGui::TextColored(TEXT, "1.  On the console, open");
	ImGui::TextColored(ACCENT_HI, "     Settings > System > Remote Play > Link Device");
	ImGui::TextColored(TEXT, "2.  Type the 8-digit number it shows:");
	ImGui::Dummy(ImVec2(0, 2 * s));

	ImGui::PushFont(fonts.huge);
	ImGui::SetNextItemWidth(-1);
	if(ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	bool enter = ImGui::InputTextWithHint("##pin", "00000000", &link_pin,
		ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::PopFont();
	if(link_pin.size() > 8)
		link_pin.resize(8);
	bool pin_ok = link_pin.size() == 8 && digits_only(link_pin);

	if(!link_error.empty())
		text_colored_wrapped(BAD, "%s", link_error.c_str());
	ImGui::Dummy(ImVec2(0, 4 * s));

	float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	if(working)
	{
		spinner(10 * s, ACCENT_HI);
		ImGui::SameLine();
		ImGui::TextColored(MUTED, "Linking...");
		ImGui::SameLine(ImGui::GetContentRegionMax().x - bw);
		if(ghost_button("Cancel", ImVec2(bw, 0)))
			linker.cancel();
	}
	else
	{
		if(ghost_button("Cancel", ImVec2(bw, 0)))
		{
			ImGui::CloseCurrentPopup();
			link_error.clear();
		}
		ImGui::SameLine();
		if((big_button("Link", ImVec2(bw, 0), pin_ok) || (enter && pin_ok)) && !demo_mode)
		{
			uint8_t account[8];
			if(!cfg.account_id(account))
				link_error = "Sign in first.";
			else
			{
				link_error.clear();
				std::string err;
				if(!linker.start(link_card.found.host, link_card.found.ps5, link_card.found.target, account,
					(uint32_t)strtoul(link_pin.c_str(), nullptr, 10), &err))
					link_error = err;
			}
		}
	}
	ImGui::EndPopup();
}

void App::ui_settings_dialog()
{
	float s = scale();
	if(open_settings)
	{
		ImGui::OpenPopup("Settings");
		open_settings = false;
	}
	ImGui::SetNextWindowSizeConstraints(ImVec2(600 * s, 0), ImVec2(600 * s, ImGui::GetMainViewport()->Size.y * 0.92f));
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if(!ImGui::BeginPopupModal("Settings", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		return;
	StreamPrefs before = cfg.prefs;
	StreamPrefs &p = cfg.prefs;

	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted("Settings");
	ImGui::PopFont();

	ImGui::TextColored(MUTED, "STREAM QUALITY");
	float gap = ImGui::GetStyle().ItemSpacing.x;
	float tw = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
	struct Q { int res; const char *name; const char *note; } qs[] = {
		{4, "1080p  -  60 fps", "Sharpest picture. Best on a cable or fast Wi-Fi."},
		{3, "720p  -  60 fps", "Smoother on weaker Wi-Fi or older PCs."},
	};
	for(int i = 0; i < 2; i++)
	{
		if(i)
			ImGui::SameLine();
		bool on = p.resolution == qs[i].res;
		ImGui::PushID(i);
		ImGui::PushStyleColor(ImGuiCol_ChildBg, on ? ImVec4(ACCENT.x, ACCENT.y, ACCENT.z, 0.18f) : ImVec4(1, 1, 1, 0.04f));
		ImGui::BeginChild("##q", ImVec2(tw, 92 * s), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		ImGui::PushFont(fonts.title);
		ImGui::TextColored(on ? ACCENT_HI : TEXT, "%s", qs[i].name);
		ImGui::PopFont();
		ImGui::PushFont(fonts.small);
		text_muted("%s", qs[i].note);
		ImGui::PopFont();
		ImGui::EndChild();
		if(ImGui::IsItemClicked())
			p.resolution = qs[i].res;
		ImGui::PopStyleColor();
		ImGui::PopID();
	}
	ImGui::Checkbox("H.265 video (PS5) - better picture for the same data", &p.hevc);
	ImGui::Checkbox("Use the graphics card to decode", &p.hw_decode);
	int mbps = p.bitrate_kbps / 1000;
	ImGui::SetNextItemWidth(260 * s);
	if(ImGui::SliderInt("Bitrate", &mbps, 0, 50, mbps == 0 ? "Automatic (30 at 1080p)" : "%d Mbit/s"))
		p.bitrate_kbps = mbps * 1000;

	ImGui::Dummy(ImVec2(0, 4 * s));
	ImGui::TextColored(MUTED, "SCREEN AND SOUND");
	ImGui::Checkbox("Go fullscreen when a stream starts (F11 toggles)", &p.fullscreen);
	ImGui::Checkbox("Fill the screen (crops the edges) instead of black bars", &p.fill);
	ImGui::Checkbox("Sharp upscaling on 1440p / 4K screens (uses the processor)", &p.sharp);
	ImGui::Checkbox("VSync (smoother, a little more delay) - applies on restart", &p.vsync);
	ImGui::SetNextItemWidth(260 * s);
	ImGui::SliderInt("Volume", &p.volume, 0, 100, "%d%%");

	ImGui::Dummy(ImVec2(0, 4 * s));
	ImGui::TextColored(MUTED, "ACCOUNT");
	if(cfg.online_id.empty())
		ImGui::TextUnformatted("Signed in with an account ID");
	else
		ImGui::Text("Signed in as %s", cfg.online_id.c_str());
	ImGui::SameLine();
	if(ghost_button("Sign out"))
	{
		cfg.account_id_b64.clear();
		cfg.online_id.clear();
		cfg.save();
		screen = WELCOME;
		ImGui::CloseCurrentPopup();
	}

	ImGui::Dummy(ImVec2(0, 4 * s));
	ImGui::TextColored(MUTED, "ABOUT");
	ImGui::PushFont(fonts.small);
	text_muted(NL_APP_NAME " " NL_VERSION ". Not made by, affiliated with or endorsed by Sony Interactive Entertainment. "
		"PlayStation, PS4 and PS5 are trademarks of their owner.");
	text_muted("The Remote Play protocol comes from chiaki-ng (AGPL-3.0). This app is free software under the same "
		"licence; its source is at %s", REPO_URL);
	if(ImGui::Selectable("Open the source code page", false))
		SDL_OpenURL(REPO_URL);
	char *pref = SDL_GetPrefPath(NL_APP_ORG, NL_APP_NAME);
	if(pref && ImGui::Selectable("Open the folder with settings and log.txt", false))
		SDL_OpenURL((std::string("file:///") + pref).c_str());
	SDL_free(pref);
	ImGui::PopFont();

	ImGui::Dummy(ImVec2(0, 4 * s));
	if(big_button("Done", ImVec2(-1, 0)))
		ImGui::CloseCurrentPopup();
	if(memcmp(&before, &p, sizeof(StreamPrefs)) != 0)
	{
		cfg.save();
		if(stream)
			stream->set_volume(p.volume);
	}
	ImGui::EndPopup();
}

void App::ui_error_dialog()
{
	float s = scale();
	if(open_error)
	{
		ImGui::OpenPopup("##error");
		open_error = false;
	}
	ImGui::SetNextWindowSize(ImVec2(560 * s, 0));
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if(!ImGui::BeginPopupModal("##error", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		return;
	ImGui::PushFont(fonts.title);
	ImGui::TextColored(BAD, "%s", err_title.c_str());
	ImGui::PopFont();
	ImGui::PushTextWrapPos(0);
	ImGui::TextUnformatted(err_body.c_str());
	ImGui::PopTextWrapPos();
	if(!err_log.empty() && ImGui::CollapsingHeader("Details"))
	{
		ImGui::PushFont(fonts.small);
		ImGui::InputTextMultiline("##log", &err_log, ImVec2(-1, 180 * s), ImGuiInputTextFlags_ReadOnly);
		if(ImGui::Selectable("Copy details", false))
			SDL_SetClipboardText(err_log.c_str());
		ImGui::PopFont();
	}
	if(big_button("OK", ImVec2(-1, 0)))
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}

void App::ui_stream()
{
	float s = scale();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	bool picture = stream && stream->has_picture();
	if(!picture && !menu_open)
	{
		// Connecting
		ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowBgAlpha(0.0f);
		ImGui::Begin("##connecting", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
		float logo = 90 * s;
		center_next(logo);
		ImVec2 p = ImGui::GetCursorScreenPos();
		float pulse = 0.6f + 0.4f * sinf((float)ImGui::GetTime() * 3.0f);
		theme::logo(ImGui::GetWindowDrawList(), ImVec2(p.x + logo * 0.5f, p.y + logo * 0.5f), logo, pulse * 2.0f);
		ImGui::Dummy(ImVec2(logo, logo));
		std::string t = "Connecting to " + (stream ? stream->console_name() : std::string("console")) + "...";
		center_text(fonts.title, t.c_str(), TEXT);
		center_text(fonts.small, stream_connected ? "Waiting for the picture" : "This takes a few seconds", MUTED);
		ImGui::Dummy(ImVec2(0, 8 * s));
		center_next(160 * s);
		if(ghost_button("Cancel", ImVec2(160 * s, 0)))
		{
			stopping = true;
			if(stream)
				stream->request_stop();
			else
				end_stream();
		}
		ImGui::End();
	}
	if(menu_open)
		ui_stream_menu();
	if(pin_requested)
		ui_login_pin();
}

void App::ui_stream_menu()
{
	float s = scale();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y),
		IM_COL32(0, 0, 0, 0)); // the picture stays visible under the menu
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(440 * s, 0));
	ImGui::SetNextWindowBgAlpha(0.94f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * s);
	ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();
	if(ImGui::IsWindowAppearing())
		ImGui::SetWindowFocus();

	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted(stream ? stream->console_name().c_str() : "Console");
	ImGui::PopFont();
	if(stream)
	{
		StreamStats st = stream->stats();
		ImGui::PushFont(fonts.small);
		ImGui::TextColored(MUTED, "%dx%d  -  %.0f fps  -  %.1f Mbit/s  -  %s %s", st.width, st.height, st.fps, st.mbps,
			st.codec, st.hw ? "(GPU)" : "(CPU)");
		ImGui::TextColored(st.frames_lost ? WARN : MUTED, "Shown at %dx%d%s  -  %d frames lost on the network",
			st.shown_w, st.shown_h, st.sharp ? " (sharp upscaling)" : "", st.frames_lost);
		ImGui::PopFont();
	}
	ImGui::Dummy(ImVec2(0, 2 * s));
	float bw = ImGui::GetContentRegionAvail().x;
	if(big_button("Resume", ImVec2(bw, 0)))
		menu_open = false;

	ImGui::TextColored(MUTED, "QUALITY (next connection)");
	float half = (bw - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	bool hd = cfg.prefs.resolution == 4;
	if((hd ? big_button("1080p 60", ImVec2(half, 0)) : ghost_button("1080p 60", ImVec2(half, 0))) && !hd)
	{
		cfg.prefs.resolution = 4;
		cfg.save();
	}
	ImGui::SameLine();
	if((!hd ? big_button("720p 60", ImVec2(half, 0)) : ghost_button("720p 60", ImVec2(half, 0))) && hd)
	{
		cfg.prefs.resolution = 3;
		cfg.save();
	}
	bool fs = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
	if(ghost_button(fs ? "Leave fullscreen" : "Fullscreen", ImVec2(half, 0)))
	{
		set_fullscreen(!fs);
		went_fullscreen = false;
	}
	ImGui::SameLine();
	if(ghost_button(cfg.prefs.fill ? "Show whole picture" : "Fill screen", ImVec2(half, 0)))
	{
		cfg.prefs.fill = !cfg.prefs.fill;
		cfg.save();
	}
	ImGui::SetNextItemWidth(bw);
	if(ImGui::SliderInt("##vol", &cfg.prefs.volume, 0, 100, "Volume %d%%"))
	{
		if(stream)
			stream->set_volume(cfg.prefs.volume);
	}
	if(ImGui::IsItemDeactivatedAfterEdit())
		cfg.save();

	if(ImGui::CollapsingHeader("Keyboard controls"))
	{
		ImGui::PushFont(fonts.small);
		text_muted("Left stick W A S D  -  Right stick arrow keys  -  D-pad T F G H\n"
			"Cross K / Space  -  Circle L  -  Square J  -  Triangle I\n"
			"L1 Q  -  R1 E  -  L2 1  -  R2 3  -  L3 X  -  R3 C\n"
			"Options Enter  -  Create Backspace  -  Touchpad Tab  -  PS Home / P\n"
			"Esc menu  -  F11 fullscreen");
		ImGui::PopFont();
	}
	ImGui::Dummy(ImVec2(0, 2 * s));
	if(ghost_button("Put the console in rest mode", ImVec2(bw, 0)) && stream)
	{
		stopping = true;
		stream->sleep_console();
		stream->request_stop();
	}
	if(ghost_button("Disconnect", ImVec2(bw, 0), &BAD))
	{
		stopping = true;
		if(stream)
			stream->request_stop();
		else
			end_stream();
	}
	ImGui::End();
}

void App::ui_login_pin()
{
	float s = scale();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(400 * s, 0));
	ImGui::Begin("##loginpin", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoSavedSettings);
	ImGui::PushFont(fonts.title);
	ImGui::TextUnformatted("Console passcode");
	ImGui::PopFont();
	if(pin_incorrect)
		text_colored_wrapped(BAD, "That passcode was wrong. Try again.");
	else
		text_muted("The console's user has a Remote Play passcode. Type it to continue.");
	ImGui::PushFont(fonts.huge);
	ImGui::SetNextItemWidth(-1);
	if(ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	bool enter = ImGui::InputTextWithHint("##lp", "0000", &login_pin,
		ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_Password);
	ImGui::PopFont();
	if(login_pin.size() > 4)
		login_pin.resize(4);
	bool ok = login_pin.size() == 4 && digits_only(login_pin);
	if((big_button("Continue", ImVec2(-1, 0), ok) || (enter && ok)) && stream)
	{
		stream->send_login_pin(login_pin);
		login_pin.clear();
		pin_requested = false;
	}
	ImGui::End();
}

void App::ui_toasts()
{
	double now = ImGui::GetTime();
	toasts.erase(std::remove_if(toasts.begin(), toasts.end(), [now](const Toast &t) { return t.until < now; }), toasts.end());
	if(toasts.empty())
		return;
	float s = scale();
	ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->GetCenter().x, vp->Pos.y + vp->Size.y - 30 * s), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowBgAlpha(0.92f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12 * s);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * s, 12 * s));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, PANEL);
	ImGui::Begin("##toasts", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
		ImGuiWindowFlags_NoInputs);
	for(const Toast &t : toasts)
	{
		float a = (float)std::min(1.0, (t.until - now) / 0.4);
		ImGui::TextColored(ImVec4(t.color.x, t.color.y, t.color.z, a), "%s", t.text.c_str());
	}
	ImGui::End();
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);
}
