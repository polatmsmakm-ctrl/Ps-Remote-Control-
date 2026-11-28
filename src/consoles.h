// Finding consoles on the network, linking one with its PIN, waking one up.
#pragma once

#include "config.h"

#include <chiaki/discoveryservice.h>
#include <chiaki/log.h>
#include <chiaki/regist.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct FoundConsole
{
	std::string host;            // IP address
	std::string name;            // the console's own name
	std::string host_id;         // 12 hex digits (its MAC)
	std::string system_version;
	std::string app_name;        // game running now, if any
	bool ps5 = true;
	bool ready = false;          // false = rest mode
	int target = 0;              // ChiakiTarget
	bool manual = false;         // typed in by hand
};

class Discovery
{
public:
	explicit Discovery(ChiakiLog *log);
	~Discovery();
	bool start();                         // LAN broadcast
	void add_host(const std::string &host); // also ask this address directly
	void remove_host(const std::string &host);
	std::vector<FoundConsole> snapshot();
	bool running() const { return active; }

private:
	struct Probe;
	static void on_hosts(ChiakiDiscoveryHost *hosts, size_t count, void *user);
	void merge(const std::string &source, ChiakiDiscoveryHost *hosts, size_t count, bool manual);

	ChiakiLog *log;
	ChiakiDiscoveryService service = {};
	bool active = false;
	std::map<std::string, std::unique_ptr<Probe>> probes;
	std::mutex mutex;
	std::map<std::string, std::vector<FoundConsole>> found; // by source ("" = broadcast)
};

// Linking: the console shows an 8-digit PIN under
// Settings > System > Remote Play > Link Device.
class Linker
{
public:
	enum State { IDLE, WORKING, OK, FAILED };
	explicit Linker(ChiakiLog *log) : log(log) {}
	~Linker();
	bool start(const std::string &host, bool ps5, int target, const uint8_t account_id[8], uint32_t pin, std::string *err);
	void cancel();
	State poll();
	SavedConsole result_console() const; // valid after OK
	const std::string &host() const { return host_str; }

private:
	static void on_done(ChiakiRegistEvent *event, void *user);
	void finish();
	ChiakiLog *log;
	ChiakiRegist regist = {};
	bool started = false;
	std::atomic<int> state{IDLE};
	std::string host_str;
	bool is_ps5 = true;
	ChiakiRegisteredHost registered = {};
};

// Sends the wake packet to a console in rest mode.
bool wake_console(ChiakiLog *log, const SavedConsole &c, const std::string &host, std::string *err);
