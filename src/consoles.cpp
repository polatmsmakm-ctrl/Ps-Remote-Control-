#include "consoles.h"

#include <chiaki/discovery.h>

#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif

#include <cstdlib>
#include <cstring>

// ---------------------------------------------------------------------------
// Discovery
// ---------------------------------------------------------------------------

static const uint64_t PING_MS = 500;
static const uint64_t DROP_PINGS = 3;

struct Discovery::Probe
{
	Discovery *owner = nullptr;
	std::string host;
	ChiakiDiscoveryService service = {};
};

// Every IPv4 network the PC is on: 255.255.255.255 alone often leaves the
// adapter Windows did not pick as the default (Wi-Fi next to Ethernet, a VPN).
static std::vector<uint32_t> local_broadcasts()
{
	std::vector<uint32_t> out; // network byte order
#ifdef _WIN32
	ULONG size = 16 * 1024;
	std::vector<unsigned char> buf(size);
	ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	ULONG r = GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES *)buf.data(), &size);
	if(r == ERROR_BUFFER_OVERFLOW)
	{
		buf.resize(size);
		r = GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES *)buf.data(), &size);
	}
	if(r != NO_ERROR)
		return out;
	for(IP_ADAPTER_ADDRESSES *a = (IP_ADAPTER_ADDRESSES *)buf.data(); a; a = a->Next)
	{
		if(a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
			continue;
		for(IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next)
		{
			if(u->Address.lpSockaddr->sa_family != AF_INET || u->OnLinkPrefixLength == 0 || u->OnLinkPrefixLength > 30)
				continue;
			uint32_t ip = ntohl(((sockaddr_in *)u->Address.lpSockaddr)->sin_addr.s_addr);
			uint32_t mask = 0xffffffffu << (32 - u->OnLinkPrefixLength);
			out.push_back(htonl(ip | ~mask));
		}
	}
#else
	ifaddrs *list = nullptr;
	if(getifaddrs(&list) != 0)
		return out;
	for(ifaddrs *i = list; i; i = i->ifa_next)
	{
		if(!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_BROADCAST) || !i->ifa_broadaddr)
			continue;
		if(i->ifa_flags & IFF_LOOPBACK)
			continue;
		out.push_back(((sockaddr_in *)i->ifa_broadaddr)->sin_addr.s_addr);
	}
	freeifaddrs(list);
#endif
	std::vector<uint32_t> uniq;
	for(uint32_t b : out)
	{
		bool seen = false;
		for(uint32_t u : uniq)
			seen |= u == b;
		if(!seen)
			uniq.push_back(b);
	}
	return uniq;
}

Discovery::Discovery(ChiakiLog *log) : log(log) {}

Discovery::~Discovery()
{
	// Stop every service before its Probe (the callback's user data) is freed.
	if(active)
		chiaki_discovery_service_fini(&service);
	for(auto &kv : probes)
		if(!kv.first.empty())
			chiaki_discovery_service_fini(&kv.second->service);
	probes.clear();
}

void Discovery::on_hosts(ChiakiDiscoveryHost *hosts, size_t count, void *user)
{
	auto *probe = static_cast<Probe *>(user);
	probe->owner->merge(probe->host, hosts, count, !probe->host.empty());
}

bool Discovery::start()
{
	if(active)
		return true;
	// The broadcast service reports through a Probe with an empty host.
	auto self = std::make_unique<Probe>();
	self->owner = this;
	Probe *user = self.get();
	probes[""] = std::move(self);

	ChiakiDiscoveryServiceOptions opt = {};
	opt.ping_ms = PING_MS;
	opt.ping_initial_ms = 100;
	opt.hosts_max = 16;
	opt.host_drop_pings = DROP_PINGS;
	opt.cb = on_hosts;
	opt.cb_user = user;

	sockaddr_in all = {};
	all.sin_family = AF_INET;
	all.sin_addr.s_addr = 0xffffffff;
	sockaddr_storage send = {};
	memcpy(&send, &all, sizeof(all));
	opt.send_addr = &send;
	opt.send_addr_size = sizeof(all);

	std::vector<uint32_t> bc = local_broadcasts();
	std::vector<sockaddr_storage> bcs(bc.size());
	for(size_t i = 0; i < bc.size(); i++)
	{
		sockaddr_in a = {};
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = bc[i];
		memset(&bcs[i], 0, sizeof(sockaddr_storage));
		memcpy(&bcs[i], &a, sizeof(a));
	}
	opt.broadcast_addrs = bcs.empty() ? nullptr : bcs.data();
	opt.broadcast_num = bcs.size();

	if(chiaki_discovery_service_init(&service, &opt, log) != CHIAKI_ERR_SUCCESS)
	{
		probes.erase("");
		return false;
	}
	active = true;
	return true;
}

void Discovery::add_host(const std::string &host)
{
	if(host.empty() || probes.count(host))
		return;
	auto p = std::make_unique<Probe>();
	p->owner = this;
	p->host = host;

	ChiakiDiscoveryServiceOptions opt = {};
	opt.ping_ms = PING_MS;
	opt.ping_initial_ms = PING_MS;
	opt.hosts_max = 1;
	opt.host_drop_pings = DROP_PINGS;
	opt.cb = on_hosts;
	opt.cb_user = p.get();
	opt.send_host = const_cast<char *>(p->host.c_str()); // the service copies it

	sockaddr_storage send = {};
	bool v6 = host.find(':') != std::string::npos;
	if(v6)
	{
		send.ss_family = AF_INET6;
		opt.send_addr_size = sizeof(sockaddr_in6);
	}
	else
	{
		send.ss_family = AF_INET;
		opt.send_addr_size = sizeof(sockaddr_in);
	}
	opt.send_addr = &send;

	if(chiaki_discovery_service_init(&p->service, &opt, log) != CHIAKI_ERR_SUCCESS)
		return;
	probes[host] = std::move(p);
}

void Discovery::remove_host(const std::string &host)
{
	auto it = probes.find(host);
	if(host.empty() || it == probes.end())
		return;
	chiaki_discovery_service_fini(&it->second->service);
	probes.erase(it);
	std::lock_guard<std::mutex> lock(mutex);
	found.erase(host);
}

void Discovery::merge(const std::string &source, ChiakiDiscoveryHost *hosts, size_t count, bool manual)
{
	std::vector<FoundConsole> list;
	for(size_t i = 0; i < count; i++)
	{
		ChiakiDiscoveryHost *h = &hosts[i];
		FoundConsole f;
		f.host = h->host_addr ? h->host_addr : "";
		f.name = h->host_name ? h->host_name : "";
		f.host_id = h->host_id ? h->host_id : "";
		for(char &c : f.host_id)
			c = (char)tolower((unsigned char)c);
		f.system_version = h->system_version ? h->system_version : "";
		f.app_name = h->running_app_name ? h->running_app_name : "";
		f.ps5 = chiaki_discovery_host_is_ps5(h);
		f.ready = h->state == CHIAKI_DISCOVERY_HOST_STATE_READY;
		f.target = (int)chiaki_discovery_host_system_version_target(h);
		f.manual = manual;
		if(!f.host.empty())
			list.push_back(f);
	}
	std::lock_guard<std::mutex> lock(mutex);
	found[source] = list;
}

std::vector<FoundConsole> Discovery::snapshot()
{
	std::lock_guard<std::mutex> lock(mutex);
	std::vector<FoundConsole> all;
	for(auto &kv : found)
		for(const FoundConsole &f : kv.second)
		{
			bool dup = false;
			for(FoundConsole &a : all)
				if((!f.host_id.empty() && a.host_id == f.host_id) || a.host == f.host)
				{
					dup = true;
					break;
				}
			if(!dup)
				all.push_back(f);
		}
	return all;
}

// ---------------------------------------------------------------------------
// Linking
// ---------------------------------------------------------------------------

Linker::~Linker()
{
	finish();
}

void Linker::finish()
{
	if(started)
	{
		chiaki_regist_stop(&regist);
		chiaki_regist_fini(&regist);
		started = false;
	}
}

bool Linker::start(const std::string &host, bool ps5, int target, const uint8_t account_id[8], uint32_t pin, std::string *err)
{
	finish();
	host_str = host;
	is_ps5 = ps5;
	memset(&registered, 0, sizeof(registered));

	ChiakiRegistInfo info = {};
	if(target == 0 || chiaki_target_is_unknown((ChiakiTarget)target))
		target = ps5 ? CHIAKI_TARGET_PS5_1 : CHIAKI_TARGET_PS4_10;
	info.target = (ChiakiTarget)target;
	info.host = host_str.c_str();
	info.broadcast = false;
	info.psn_online_id = nullptr;
	memcpy(info.psn_account_id, account_id, CHIAKI_PSN_ACCOUNT_ID_SIZE);
	info.pin = pin;
	info.console_pin = 0;
	info.holepunch_info = nullptr;
	info.rudp = nullptr;

	state = WORKING;
	ChiakiErrorCode r = chiaki_regist_start(&regist, log, &info, on_done, this);
	if(r != CHIAKI_ERR_SUCCESS)
	{
		state = FAILED;
		if(err)
			*err = std::string("Could not start linking: ") + chiaki_error_string(r);
		return false;
	}
	started = true;
	return true;
}

void Linker::on_done(ChiakiRegistEvent *event, void *user)
{
	Linker *self = static_cast<Linker *>(user);
	switch(event->type)
	{
		case CHIAKI_REGIST_EVENT_TYPE_FINISHED_SUCCESS:
			if(event->registered_host)
				self->registered = *event->registered_host;
			self->state = OK;
			break;
		case CHIAKI_REGIST_EVENT_TYPE_FINISHED_CANCELED:
			self->state = IDLE;
			break;
		default:
			self->state = FAILED;
			break;
	}
}

void Linker::cancel()
{
	finish();
	state = IDLE;
}

Linker::State Linker::poll()
{
	State s = (State)state.load();
	if(s != WORKING && started)
		finish();
	return s;
}

SavedConsole Linker::result_console() const
{
	SavedConsole c;
	c.nickname = registered.server_nickname;
	c.host = host_str;
	c.mac = mac_to_hex(registered.server_mac);
	c.ps5 = chiaki_target_is_ps5(registered.target) || is_ps5;
	c.target = (int)registered.target;
	memcpy(c.regist_key, registered.rp_regist_key, 16);
	memcpy(c.rp_key, registered.rp_key, 16);
	c.rp_key_type = registered.rp_key_type;
	c.console_pin = registered.console_pin;
	if(c.nickname.empty())
		c.nickname = c.ps5 ? "PS5" : "PS4";
	return c;
}

// ---------------------------------------------------------------------------
// Wake-up
// ---------------------------------------------------------------------------

bool wake_console(ChiakiLog *log, const SavedConsole &c, const std::string &host, std::string *err)
{
	// The wake credential is the hex text at the start of the regist key.
	char key[17] = {};
	memcpy(key, c.regist_key, 16);
	size_t len = strnlen(key, 16);
	if(len == 0 || len > 8)
	{
		if(err) *err = "This console's saved key cannot wake it. Link it again.";
		return false;
	}
	char *end = nullptr;
	uint64_t credential = strtoull(key, &end, 16);
	if(!end || *end != '\0')
	{
		if(err) *err = "This console's saved key cannot wake it. Link it again.";
		return false;
	}
	ChiakiErrorCode r = chiaki_discovery_wakeup(log, nullptr, host.c_str(), credential, c.ps5);
	if(r != CHIAKI_ERR_SUCCESS)
	{
		if(err) *err = std::string("Wake-up failed: ") + chiaki_error_string(r);
		return false;
	}
	return true;
}
