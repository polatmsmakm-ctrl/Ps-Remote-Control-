// One Remote Play session: connect, decode video and audio, send input.
#pragma once

#include "config.h"

#include <chiaki/ffmpegdecoder.h>
#include <chiaki/opusdecoder.h>
#include <chiaki/session.h>
#include <SDL.h>

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

#include <atomic>
#include <deque>
#include <mutex>
#include <string>

struct StreamEvent
{
	enum Type { CONNECTED, QUIT, RUMBLE, TRIGGERS, LED, LOGIN_PIN } type;
	std::string text;          // QUIT: why
	bool error = false;        // QUIT: was it a failure
	bool pin_incorrect = false;
	uint8_t a = 0, b = 0, c = 0;               // RUMBLE left/right, LED rgb
	uint8_t type_left = 0, type_right = 0;     // TRIGGERS
	uint8_t left[10] = {}, right[10] = {};
};

struct StreamStats
{
	int width = 0, height = 0;
	float fps = 0, mbps = 0;
	bool hw = false;
	const char *codec = "";
	int frames_lost = 0;
	bool sharp = false;        // Lanczos upscaling on the CPU is on
	int shown_w = 0, shown_h = 0; // size it is drawn at
};

class Stream
{
public:
	explicit Stream(ChiakiLog *log) : log(log) {}
	~Stream();

	bool start(const SavedConsole &console, const std::string &host, const uint8_t account_id[8],
		const StreamPrefs &prefs, std::string *err);
	void request_stop();          // the session thread ends, then a QUIT event arrives
	void finish();                // join and free (main thread, after QUIT)
	bool active() const { return started; }

	// Main thread, every frame.
	void update(SDL_Renderer *r);
	void draw(SDL_Renderer *r, int w, int h, bool fill);
	bool has_picture() const { return texture != nullptr; }
	bool take_event(StreamEvent &out);
	StreamStats stats() const { return st; }

	void send_input(const ChiakiControllerState &s);
	void send_login_pin(const std::string &pin);
	void sleep_console();
	void set_volume(int percent) { volume = percent; }
	// Where the picture goes, so it can be enlarged sharply on the CPU before the GPU draws it.
	void set_view(int w, int h, bool fill, bool sharp_upscale)
	{
		view_w = w; view_h = h; view_fill = fill; sharp = sharp_upscale && !up_too_slow;
	}
	const std::string &console_name() const { return name; }

private:
	static void on_event(ChiakiEvent *e, void *user);
	static bool on_video(uint8_t *buf, size_t size, int32_t lost, bool recovered, void *user);
	static void on_frame(ChiakiFfmpegDecoder *d, void *user);
	static void on_audio_settings(uint32_t channels, uint32_t rate, void *user);
	static void on_audio(int16_t *buf, size_t samples, void *user);
	void push(const StreamEvent &e);
	bool upload(SDL_Renderer *r, AVFrame *f);

	ChiakiLog *log;
	ChiakiSession session = {};
	ChiakiFfmpegDecoder decoder = {};
	ChiakiOpusDecoder opus = {};
	bool started = false, decoder_ok = false, opus_ok = false;
	std::string host_copy, name;

	std::atomic<bool> frame_ready{false};
	std::atomic<uint64_t> bytes_in{0};
	std::atomic<int> volume{100};

	SDL_AudioDeviceID audio_dev = 0;
	int audio_channels = 2, audio_rate = 48000;
	std::mutex audio_mutex;

	SDL_Texture *texture = nullptr;
	Uint32 tex_format = 0;
	int tex_w = 0, tex_h = 0;
	bool nv12_ok = true;
	AVFrame *sw_frame = nullptr, *conv_frame = nullptr;
	SwsContext *sws = nullptr;

	// Sharp upscaling
	bool upscale(AVFrame *&src);
	int view_w = 0, view_h = 0;
	bool view_fill = false, sharp = true, up_too_slow = false;
	SwsContext *up_sws = nullptr;
	AVFrame *up_frame = nullptr;
	int up_key[5] = {};
	double up_ms = 0;

	std::mutex events_mutex;
	std::deque<StreamEvent> events;

	StreamStats st;
	Uint32 stat_since = 0;
	int stat_frames = 0;
	uint64_t stat_bytes = 0;
};
