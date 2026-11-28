#include "psn_login.h"

#include <chiaki/base64.h>
#include <curl/curl.h>
#include <json-c/json.h>

#include <cstdlib>
#include <cstring>

namespace psn
{

// Sony only hands out PSN sign-in codes to the OAuth clients it knows, and
// the console only links an account id it can check. These are the public
// identifiers of Sony's Remote Play client for Windows, the same ones every
// open-source Remote Play client uses. The scope asks for the basic account
// identity and nothing else.
static const char *CLIENT_ID = "ba495a24-818c-472b-b12d-ff231c1b5745";
static const char *CLIENT_SECRET = "mvaiZkRsAsI1IBkY";
static const char *AUTH_URL = "https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/authorize";
static const char *TOKEN_URL = "https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/token";
static const char *REDIRECT = "https://remoteplay.dl.playstation.net/remoteplay/redirect";

std::string login_url()
{
	std::string u = AUTH_URL;
	u += "?service_entity=urn:service-entity:psn&response_type=code";
	u += "&client_id=";
	u += CLIENT_ID;
	u += "&redirect_uri=";
	u += REDIRECT;
	u += "&scope=psn:clientapp&request_locale=en_US&ui=pr&service_logo=ps&layout_type=popup&smcid=remoteplay&prompt=always&PlatformPrivacyWs1=minimal&";
	return u;
}

static std::string trim(const std::string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n\"'<>");
	if(a == std::string::npos)
		return {};
	size_t b = s.find_last_not_of(" \t\r\n\"'<>");
	return s.substr(a, b - a + 1);
}

bool looks_like_redirect(const std::string &text)
{
	return text.find("remoteplay/redirect") != std::string::npos && text.find("code=") != std::string::npos;
}

std::string extract_code(const std::string &pasted)
{
	std::string s = trim(pasted);
	size_t at = std::string::npos;
	for(size_t pos = s.find("code="); pos != std::string::npos; pos = s.find("code=", pos + 1))
		if(pos == 0 || s[pos - 1] == '?' || s[pos - 1] == '&')
		{
			at = pos + 5;
			break;
		}
	if(at == std::string::npos)
	{
		// Not an address: accept a bare code (letters and digits only).
		if(s.empty() || s.size() > 64)
			return {};
		for(char c : s)
			if(!isalnum((unsigned char)c) && c != '-' && c != '_')
				return {};
		return s;
	}
	size_t end = s.find_first_of("&# \t\r\n", at);
	return s.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

std::string account_id_from_user_id(const std::string &user_id)
{
	if(user_id.empty())
		return {};
	for(char c : user_id)
		if(c < '0' || c > '9')
			return {};
	unsigned long long id = strtoull(user_id.c_str(), nullptr, 10);
	uint8_t bytes[8];
	for(int i = 0; i < 8; i++)
		bytes[i] = (uint8_t)((id >> (8 * i)) & 0xff);
	char out[16] = {};
	if(chiaki_base64_encode(bytes, 8, out, sizeof(out)) != CHIAKI_ERR_SUCCESS)
		return {};
	return out;
}

static size_t collect(char *ptr, size_t size, size_t n, void *user)
{
	static_cast<std::string *>(user)->append(ptr, size * n);
	return size * n;
}

// One HTTPS request with the client's basic auth. Returns the HTTP status (0 on a network error).
static long request(const std::string &url, const std::string *post_body, std::string &body, std::string &err)
{
	CURL *curl = curl_easy_init();
	if(!curl)
	{
		err = "could not start the network library";
		return 0;
	}
	std::string userpwd = std::string(CLIENT_ID) + ":" + CLIENT_SECRET;
	struct curl_slist *headers = nullptr;
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_HTTPAUTH, (long)CURLAUTH_BASIC);
	curl_easy_setopt(curl, CURLOPT_USERPWD, userpwd.c_str());
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "NightLink");
#ifdef _WIN32
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#endif
	if(post_body)
	{
		headers = curl_slist_append(headers, "Content-Type: application/x-www-form-urlencoded");
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body->c_str());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)post_body->size());
	}
	headers = curl_slist_append(headers, "Accept: application/json");
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

	long status = 0;
	CURLcode r = curl_easy_perform(curl);
	if(r != CURLE_OK)
		err = curl_easy_strerror(r);
	else
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);
	return status;
}

static std::string field(json_object *o, const char *key)
{
	json_object *v;
	if(!o || !json_object_object_get_ex(o, key, &v))
		return {};
	return json_object_get_string(v) ? json_object_get_string(v) : "";
}

Result exchange_code(const std::string &code)
{
	Result res;
	if(code.empty())
	{
		res.error = "That address has no sign-in code in it.";
		return res;
	}

	// 1. code -> access token
	char *esc = curl_easy_escape(nullptr, code.c_str(), (int)code.size());
	std::string form = std::string("grant_type=authorization_code&code=") + (esc ? esc : "") + "&redirect_uri=" + REDIRECT + "&";
	curl_free(esc);
	std::string body, err;
	long st = request(TOKEN_URL, &form, body, err);
	if(st == 0)
	{
		res.error = "Could not reach Sony's sign-in service: " + err;
		return res;
	}
	json_object *tok = json_tokener_parse(body.c_str());
	std::string access = field(tok, "access_token");
	if(st != 200 || access.empty())
	{
		std::string why = field(tok, "error_description");
		res.error = "Sony refused the sign-in code (" + std::to_string(st) + (why.empty() ? "" : ": " + why) +
			"). Codes work once and expire quickly; sign in again.";
		if(tok) json_object_put(tok);
		return res;
	}
	if(tok) json_object_put(tok);

	// 2. token -> account
	body.clear();
	st = request(std::string(TOKEN_URL) + "/" + access, nullptr, body, err);
	json_object *info = json_tokener_parse(body.c_str());
	std::string user_id = field(info, "user_id");
	res.online_id = field(info, "online_id");
	if(info) json_object_put(info);
	if(st != 200 || user_id.empty())
	{
		res.error = st == 0 ? "Could not reach Sony's sign-in service: " + err
			: "Signed in, but Sony did not say which account it was (" + std::to_string(st) + ").";
		return res;
	}
	res.account_id_b64 = account_id_from_user_id(user_id);
	if(res.account_id_b64.empty())
	{
		res.error = "Sony returned an account id this app does not understand.";
		return res;
	}
	res.ok = true;
	return res;
}

Login::~Login()
{
	if(worker.joinable())
		worker.join();
}

void Login::start(const std::string &code)
{
	if(running)
		return;
	if(worker.joinable())
		worker.join();
	running = true;
	done = false;
	worker = std::thread([this, code]() {
		Result r = exchange_code(code);
		{
			std::lock_guard<std::mutex> lock(mutex);
			result = r;
		}
		done = true;
		running = false;
	});
}

bool Login::take(Result &out)
{
	if(!done)
		return false;
	std::lock_guard<std::mutex> lock(mutex);
	out = result;
	done = false;
	return true;
}

} // namespace psn
