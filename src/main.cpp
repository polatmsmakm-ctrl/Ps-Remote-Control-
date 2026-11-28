// PS Remote Control: entry point and main loop.
//
//   PSRemoteControl                       normal start
//   PSRemoteControl --selftest            checks that need no console or network
//   PSRemoteControl --demo SCREEN --shot out.bmp
//                                         renders SCREEN (welcome, signin, home, link,
//                                         settings, menu) with made-up consoles and saves it
#include "app.h"
#include "brand.h"
#include "psn_login.h"
#include "theme.h"

#include <chiaki/common.h>
#include <curl/curl.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>
#include <SDL.h>

#include <cstdio>
#include <cstring>
#include <string>

static int selftest()
{
	int fails = 0;
	auto check = [&](bool ok, const char *what) {
		printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
		fails += !ok;
	};
	check(psn::extract_code("https://remoteplay.dl.playstation.net/remoteplay/redirect?code=AbC123&cid=x") == "AbC123",
		"code from redirect address");
	check(psn::extract_code("  remoteplay.dl.playstation.net/remoteplay/redirect?cid=1&code=Zz9  ") == "Zz9",
		"code after another parameter");
	check(psn::extract_code("Zz9Yy8") == "Zz9Yy8", "bare code");
	check(psn::extract_code("hello world").empty(), "no code in text");
	check(psn::looks_like_redirect("https://remoteplay.dl.playstation.net/remoteplay/redirect?code=1"), "redirect detected");
	check(!psn::looks_like_redirect("https://example.com/?code=1"), "other address ignored");
	// 1 -> 01 00 00 00 00 00 00 00 little-endian
	check(psn::account_id_from_user_id("1") == "AQAAAAAAAAA=", "account id 1");
	check(psn::account_id_from_user_id("1234567890123456789") == "FYHpffQQIhE=", "account id large");
	check(psn::account_id_from_user_id("12a").empty(), "account id rejects letters");
	check(psn::login_url().find("auth.api.sonyentertainmentnetwork.com") != std::string::npos, "login url is Sony's");

	Config c;
	c.path = std::string(SDL_GetBasePath() ? "" : "") + "selftest_config.json";
	c.account_id_b64 = "AQAAAAAAAAA=";
	c.prefs.resolution = 3;
	SavedConsole s;
	s.nickname = "Test PS5";
	s.host = "10.0.0.5";
	s.mac = "a1b2c3d4e5f6";
	for(int i = 0; i < 16; i++) { s.regist_key[i] = (uint8_t)('a' + i); s.rp_key[i] = (uint8_t)i; }
	c.consoles.push_back(s);
	c.manual_hosts.push_back("10.0.0.9");
	check(c.save(), "config saves");
	Config d;
	check(d.load(c.path), "config loads");
	uint8_t acct[8];
	check(d.account_id(acct) && acct[0] == 1, "account id round trip");
	check(d.prefs.resolution == 3 && d.prefs.fps == 60, "720p60 kept");
	check(d.consoles.size() == 1 && d.consoles[0].nickname == "Test PS5" && memcmp(d.consoles[0].rp_key, s.rp_key, 16) == 0,
		"console round trip");
	check(d.manual_hosts.size() == 1 && d.manual_hosts[0] == "10.0.0.9", "manual host round trip");
	remove(c.path.c_str());
	printf(fails ? "%d FAILED\n" : "all passed\n", fails);
	return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
	std::string demo, shot;
	for(int i = 1; i < argc; i++)
	{
		if(!strcmp(argv[i], "--selftest"))
		{
			SDL_Init(0);
			chiaki_lib_init();
			return selftest();
		}
		if(!strcmp(argv[i], "--demo") && i + 1 < argc)
			demo = argv[++i];
		else if(!strcmp(argv[i], "--shot") && i + 1 < argc)
			shot = argv[++i];
	}

#ifdef SDL_HINT_WINDOWS_DPI_AWARENESS
	SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
#ifdef _WIN32
	SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");
#endif
	SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "best"); // smooth scaling (D3D11: anisotropic)
	if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_SENSOR) != 0)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NL_APP_NAME, SDL_GetError(), nullptr);
		return 1;
	}
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if(chiaki_lib_init() != CHIAKI_ERR_SUCCESS)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NL_APP_NAME, "Could not start the network library.", nullptr);
		return 1;
	}

	char *pref = SDL_GetPrefPath(NL_APP_ORG, NL_APP_NAME);
	std::string dir = pref ? pref : "";
	SDL_free(pref);
	LogBook logbook;
	logbook.open(dir + "log.txt");
	chiaki_log(&logbook.log, CHIAKI_LOG_INFO, "%s %s starting", NL_APP_NAME, NL_VERSION);

	float dpi = 96.0f;
	if(SDL_GetDisplayDPI(0, nullptr, &dpi, nullptr) != 0 || dpi < 48.0f)
		dpi = 96.0f;
	float scale = shot.empty() ? std::max(1.0f, dpi / 96.0f) : 1.0f;
	int w = (int)(1280 * (shot.empty() ? scale : 1.0f)), h = (int)(800 * (shot.empty() ? scale : 1.0f));
	SDL_DisplayMode dm;
	if(shot.empty() && SDL_GetDesktopDisplayMode(0, &dm) == 0)
	{
		w = std::min(w, dm.w - 80);
		h = std::min(h, dm.h - 120);
	}
	SDL_Window *window = SDL_CreateWindow(NL_APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
		SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (shot.empty() ? 0 : SDL_WINDOW_HIDDEN));
	if(!window)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NL_APP_NAME, SDL_GetError(), nullptr);
		return 1;
	}
	SDL_SetWindowMinimumSize(window, 720, 520);

	std::string config_path = dir + "config.json";
	Config peek;
	peek.load(config_path);
	Uint32 rflags = SDL_RENDERER_ACCELERATED | (peek.prefs.vsync && shot.empty() ? SDL_RENDERER_PRESENTVSYNC : 0);
	SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, rflags);
	if(!renderer)
		renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
	if(!renderer)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NL_APP_NAME, SDL_GetError(), window);
		return 1;
	}
	SDL_SetYUVConversionMode(SDL_YUV_CONVERSION_BT709);
	SDL_RendererInfo ri;
	if(SDL_GetRendererInfo(renderer, &ri) == 0)
		chiaki_log(&logbook.log, CHIAKI_LOG_INFO, "Renderer: %s", ri.name);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
	theme::apply(scale);
	ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
	ImGui_ImplSDLRenderer2_Init(renderer);

	{
		App app(window, renderer, &logbook, shot.empty() ? config_path : dir + "demo_config.json");
		if(!demo.empty())
			app.demo(demo);

		int frames = 0;
		bool running = true;
		while(running)
		{
			SDL_Event e;
			while(SDL_PollEvent(&e))
			{
				ImGui_ImplSDL2_ProcessEvent(&e);
				app.handle_event(e);
				if(e.type == SDL_QUIT)
					running = false;
			}
			app.update();

			ImGui_ImplSDLRenderer2_NewFrame();
			ImGui_ImplSDL2_NewFrame();
			ImGui::NewFrame();
			app.draw_ui();
			ImGui::Render();

			SDL_RenderSetScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
			ImVec4 bg = theme::BG;
			SDL_SetRenderDrawColor(renderer, (Uint8)(bg.x * 255), (Uint8)(bg.y * 255), (Uint8)(bg.z * 255), 255);
			SDL_RenderClear(renderer);
			SDL_RenderSetScale(renderer, 1, 1);
			app.draw_video();
			SDL_RenderSetScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
			ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);

			if(!shot.empty() && ++frames == 12)
			{
				int ow, oh;
				SDL_GetRendererOutputSize(renderer, &ow, &oh);
				SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
				SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, surf->pixels, surf->pitch);
				SDL_SaveBMP(surf, shot.c_str());
				SDL_FreeSurface(surf);
				running = false;
			}
			SDL_RenderPresent(renderer);
			if(!app.vsync() || !shot.empty())
				SDL_Delay(1);
			if(app.quit_requested())
				running = false;
		}
	}

	ImGui_ImplSDLRenderer2_Shutdown();
	ImGui_ImplSDL2_Shutdown();
	ImGui::DestroyContext();
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	curl_global_cleanup();
	SDL_Quit();
	return 0;
}
