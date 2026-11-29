// Settings and linked consoles, saved as JSON in the user's app-data folder
// (Windows: %APPDATA%\NightLink\NightLink\config.json).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct StreamPrefs
{
	int resolution = 4;      // the two qualities offered: 4 = 1080p, 3 = 720p (both at 60 fps)
	int fps = 60;            // always 60
	bool hevc = true;        // H.265 on PS5 (PS4 always H.264)
	bool hw_decode = true;   // D3D11VA on Windows, VAAPI on Linux; falls back to software
	int bitrate_kbps = 0;    // 0 = the preset's default
	bool fullscreen = true;  // go fullscreen when a stream starts
	bool fill = false;       // fill the window (crop) instead of letterboxing
	bool sharp = true;       // enlarge with Lanczos on the CPU on screens above 1080p
	bool vsync = true;
	int volume = 100;        // 0..100
};

struct SavedConsole
{
	std::string nickname;
	std::string host;        // last address it answered on
	std::string mac;         // 12 hex digits, identifies the console across IP changes
	bool ps5 = true;
	int target = 0;          // ChiakiTarget
	uint8_t regist_key[16] = {};
	uint8_t rp_key[16] = {};
	uint32_t rp_key_type = 0;
	uint32_t console_pin = 0;
};

struct Config
{
	std::string account_id_b64;  // 8-byte PSN account id, base64 (what the console checks)
	std::string online_id;       // the PSN name, for display only
	StreamPrefs prefs;
	std::vector<SavedConsole> consoles;
	std::vector<std::string> manual_hosts;  // addresses typed in by hand

	std::string path;

	bool load(const std::string &file);
	bool save() const;
	bool signed_in() const { return !account_id_b64.empty(); }
	// 8 raw bytes of the account id; false if missing or malformed
	bool account_id(uint8_t out[8]) const;

	SavedConsole *find_by_mac(const std::string &mac);
	SavedConsole *find_by_host(const std::string &host);
	void remove_console(const std::string &mac);
};

std::string mac_to_hex(const uint8_t mac[6]);
std::string default_config_path();
