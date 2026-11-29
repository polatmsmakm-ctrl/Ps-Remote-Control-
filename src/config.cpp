#include "config.h"
#include "brand.h"

#include <chiaki/base64.h>
#include <json-c/json.h>
#include <SDL.h>

#include <cstdio>
#include <cstring>

static std::string b64(const uint8_t *data, size_t n)
{
	char out[64] = {};
	if(chiaki_base64_encode(data, n, out, sizeof(out)) != CHIAKI_ERR_SUCCESS)
		return {};
	return out;
}

static bool unb64(const std::string &s, uint8_t *out, size_t want)
{
	uint8_t buf[64];
	size_t n = sizeof(buf);
	if(s.empty() || chiaki_base64_decode(s.c_str(), s.size(), buf, &n) != CHIAKI_ERR_SUCCESS || n != want)
		return false;
	memcpy(out, buf, want);
	return true;
}

std::string mac_to_hex(const uint8_t mac[6])
{
	char s[13];
	snprintf(s, sizeof(s), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	return s;
}

std::string default_config_path()
{
	char *dir = SDL_GetPrefPath(NL_APP_ORG, NL_APP_NAME);
	std::string p = dir ? std::string(dir) + "config.json" : "config.json";
	SDL_free(dir);
	return p;
}

static const char *jstr(json_object *o, const char *key, const char *def = "")
{
	json_object *v;
	if(o && json_object_object_get_ex(o, key, &v) && json_object_is_type(v, json_type_string))
		return json_object_get_string(v);
	return def;
}

static int64_t jint(json_object *o, const char *key, int64_t def)
{
	json_object *v;
	if(o && json_object_object_get_ex(o, key, &v) && (json_object_is_type(v, json_type_int) || json_object_is_type(v, json_type_boolean)))
		return json_object_get_int64(v);
	return def;
}

bool Config::load(const std::string &file)
{
	path = file;
	json_object *root = json_object_from_file(file.c_str());
	if(!root)
		return false;

	account_id_b64 = jstr(root, "account_id");
	online_id = jstr(root, "online_id");

	json_object *p;
	if(json_object_object_get_ex(root, "stream", &p))
	{
		prefs.resolution = (int)jint(p, "resolution", prefs.resolution);
		prefs.fps = (int)jint(p, "fps", prefs.fps);
		prefs.hevc = jint(p, "hevc", prefs.hevc) != 0;
		prefs.hw_decode = jint(p, "hw_decode", prefs.hw_decode) != 0;
		prefs.bitrate_kbps = (int)jint(p, "bitrate_kbps", prefs.bitrate_kbps);
		prefs.fullscreen = jint(p, "fullscreen", prefs.fullscreen) != 0;
		prefs.fill = jint(p, "fill", prefs.fill) != 0;
		prefs.sharp = jint(p, "sharp", prefs.sharp) != 0;
		prefs.vsync = jint(p, "vsync", prefs.vsync) != 0;
		prefs.volume = (int)jint(p, "volume", prefs.volume);
	}
	if(prefs.resolution != 3 && prefs.resolution != 4) prefs.resolution = 4; // 720p or 1080p
	prefs.fps = 60;
	if(prefs.volume < 0 || prefs.volume > 100) prefs.volume = 100;

	consoles.clear();
	json_object *arr;
	if(json_object_object_get_ex(root, "consoles", &arr) && json_object_is_type(arr, json_type_array))
	{
		for(size_t i = 0; i < json_object_array_length(arr); i++)
		{
			json_object *c = json_object_array_get_idx(arr, i);
			SavedConsole s;
			s.nickname = jstr(c, "nickname");
			s.host = jstr(c, "host");
			s.mac = jstr(c, "mac");
			s.ps5 = jint(c, "ps5", 1) != 0;
			s.target = (int)jint(c, "target", 0);
			s.rp_key_type = (uint32_t)jint(c, "rp_key_type", 0);
			s.console_pin = (uint32_t)jint(c, "console_pin", 0);
			if(!unb64(jstr(c, "regist_key"), s.regist_key, 16) || !unb64(jstr(c, "rp_key"), s.rp_key, 16))
				continue; // unusable entry
			consoles.push_back(s);
		}
	}
	manual_hosts.clear();
	if(json_object_object_get_ex(root, "manual_hosts", &arr) && json_object_is_type(arr, json_type_array))
		for(size_t i = 0; i < json_object_array_length(arr); i++)
			manual_hosts.push_back(json_object_get_string(json_object_array_get_idx(arr, i)));

	json_object_put(root);
	return true;
}

bool Config::save() const
{
	json_object *root = json_object_new_object();
	json_object_object_add(root, "account_id", json_object_new_string(account_id_b64.c_str()));
	json_object_object_add(root, "online_id", json_object_new_string(online_id.c_str()));

	json_object *p = json_object_new_object();
	json_object_object_add(p, "resolution", json_object_new_int(prefs.resolution));
	json_object_object_add(p, "fps", json_object_new_int(prefs.fps));
	json_object_object_add(p, "hevc", json_object_new_boolean(prefs.hevc));
	json_object_object_add(p, "hw_decode", json_object_new_boolean(prefs.hw_decode));
	json_object_object_add(p, "bitrate_kbps", json_object_new_int(prefs.bitrate_kbps));
	json_object_object_add(p, "fullscreen", json_object_new_boolean(prefs.fullscreen));
	json_object_object_add(p, "fill", json_object_new_boolean(prefs.fill));
	json_object_object_add(p, "sharp", json_object_new_boolean(prefs.sharp));
	json_object_object_add(p, "vsync", json_object_new_boolean(prefs.vsync));
	json_object_object_add(p, "volume", json_object_new_int(prefs.volume));
	json_object_object_add(root, "stream", p);

	json_object *arr = json_object_new_array();
	for(const SavedConsole &s : consoles)
	{
		json_object *c = json_object_new_object();
		json_object_object_add(c, "nickname", json_object_new_string(s.nickname.c_str()));
		json_object_object_add(c, "host", json_object_new_string(s.host.c_str()));
		json_object_object_add(c, "mac", json_object_new_string(s.mac.c_str()));
		json_object_object_add(c, "ps5", json_object_new_boolean(s.ps5));
		json_object_object_add(c, "target", json_object_new_int(s.target));
		json_object_object_add(c, "regist_key", json_object_new_string(b64(s.regist_key, 16).c_str()));
		json_object_object_add(c, "rp_key", json_object_new_string(b64(s.rp_key, 16).c_str()));
		json_object_object_add(c, "rp_key_type", json_object_new_int64(s.rp_key_type));
		json_object_object_add(c, "console_pin", json_object_new_int64(s.console_pin));
		json_object_array_add(arr, c);
	}
	json_object_object_add(root, "consoles", arr);

	json_object *hosts = json_object_new_array();
	for(const std::string &h : manual_hosts)
		json_object_array_add(hosts, json_object_new_string(h.c_str()));
	json_object_object_add(root, "manual_hosts", hosts);

	std::string tmp = path + ".tmp";
	bool ok = json_object_to_file_ext(tmp.c_str(), root, JSON_C_TO_STRING_PRETTY) == 0;
	json_object_put(root);
	if(!ok)
		return false;
#ifdef _WIN32
	remove(path.c_str());
#endif
	return rename(tmp.c_str(), path.c_str()) == 0;
}

bool Config::account_id(uint8_t out[8]) const
{
	return unb64(account_id_b64, out, 8);
}

SavedConsole *Config::find_by_mac(const std::string &mac)
{
	for(SavedConsole &s : consoles)
		if(!mac.empty() && s.mac == mac)
			return &s;
	return nullptr;
}

SavedConsole *Config::find_by_host(const std::string &host)
{
	for(SavedConsole &s : consoles)
		if(s.host == host)
			return &s;
	return nullptr;
}

void Config::remove_console(const std::string &mac)
{
	for(size_t i = 0; i < consoles.size(); i++)
		if(consoles[i].mac == mac)
		{
			consoles.erase(consoles.begin() + i);
			return;
		}
}
