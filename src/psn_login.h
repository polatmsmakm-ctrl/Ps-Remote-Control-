// Signing in with PlayStation Network.
//
// The user signs in on Sony's own page in their own browser; this app never
// sees their e-mail or password. After sign-in Sony sends the browser to a
// redirect address that carries a one-time code. The app exchanges that code
// for a short-lived token, asks Sony which account it belongs to, keeps only
// the account id (the console checks it when linking) and throws the token away.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace psn
{

// Sony's sign-in page (opened in the default browser).
std::string login_url();

// Pulls the one-time code out of whatever the user pasted: the whole redirect
// address, or just the code. Empty if there is none.
std::string extract_code(const std::string &pasted);

// True when the text looks like the redirect address after a sign-in.
bool looks_like_redirect(const std::string &text);

// Decimal PSN user id -> the 8-byte little-endian account id, base64.
std::string account_id_from_user_id(const std::string &user_id);

struct Result
{
	bool ok = false;
	std::string account_id_b64;
	std::string online_id;
	std::string error;
};

// Blocking: two HTTPS requests to Sony's auth service.
Result exchange_code(const std::string &code);

// Runs exchange_code on a worker thread.
class Login
{
public:
	~Login();
	void start(const std::string &code);
	bool busy() const { return running; }
	// Returns true once with the result when the worker has finished.
	bool take(Result &out);

private:
	std::thread worker;
	std::atomic<bool> running{false};
	std::atomic<bool> done{false};
	std::mutex mutex;
	Result result;
};

} // namespace psn
