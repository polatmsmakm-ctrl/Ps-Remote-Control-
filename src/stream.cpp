#include "stream.h"

extern "C" {
#include <libavutil/opt.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

#include <algorithm>
#include <cstring>
#include <vector>

#if defined(_WIN32)
static const char *HW_DECODER = "d3d11va";
#elif defined(__APPLE__)
static const char *HW_DECODER = "videotoolbox";
#else
static const char *HW_DECODER = "vaapi";
#endif

Stream::~Stream()
{
	if(started)
	{
		request_stop();
		finish();
	}
}

bool Stream::start(const SavedConsole &c, const std::string &host, const uint8_t account_id[8],
	const StreamPrefs &prefs, std::string *err)
{
	if(started)
		return false;
	host_copy = host;
	name = c.nickname;
	volume = prefs.volume;
	st = StreamStats();
	stat_since = SDL_GetTicks();
	stat_frames = 0;
	stat_bytes = 0;
	bytes_in = 0;
	frame_ready = false;
	nv12_ok = true;

	ChiakiConnectVideoProfile profile;
	// Two qualities: 1080p or 720p, always 60 frames a second.
	ChiakiVideoResolutionPreset res = prefs.resolution == 3 ? CHIAKI_VIDEO_RESOLUTION_PRESET_720p
		: CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;
	chiaki_connect_video_profile_preset(&profile, res, CHIAKI_VIDEO_FPS_PRESET_60);
	profile.codec = (c.ps5 && prefs.hevc) ? CHIAKI_CODEC_H265 : CHIAKI_CODEC_H264;
	// The console's own presets (15 Mbit/s at 1080p) smear detail in motion. A PS5 takes much more
	// on a home network, so "Automatic" asks for it; the slider in Settings can still set any value.
	if(prefs.bitrate_kbps > 0)
		profile.bitrate = (unsigned int)prefs.bitrate_kbps;
	else if(c.ps5)
		profile.bitrate = res == CHIAKI_VIDEO_RESOLUTION_PRESET_1080p ? 30000 : 18000;
	else
		profile.bitrate = res == CHIAKI_VIDEO_RESOLUTION_PRESET_1080p ? 15000 : 10000;
	chiaki_log(log, CHIAKI_LOG_INFO, "Asking for %ux%u at %u fps, %u kbit/s, %s", profile.width, profile.height,
		profile.max_fps, profile.bitrate, chiaki_codec_is_h265(profile.codec) ? "H.265" : "H.264");
	st.codec = chiaki_codec_is_h265(profile.codec) ? "H.265" : "H.264";

	// Video: hardware first, software if the GPU path is not there.
	ChiakiErrorCode r = CHIAKI_ERR_UNKNOWN;
	if(prefs.hw_decode)
	{
		r = chiaki_ffmpeg_decoder_init(&decoder, log, profile.codec, profile.max_fps, HW_DECODER, nullptr, on_frame, this);
		st.hw = r == CHIAKI_ERR_SUCCESS;
	}
	if(r != CHIAKI_ERR_SUCCESS)
		r = chiaki_ffmpeg_decoder_init(&decoder, log, profile.codec, profile.max_fps, nullptr, nullptr, on_frame, this);
	if(r != CHIAKI_ERR_SUCCESS)
	{
		if(err) *err = std::string("Could not start the video decoder: ") + chiaki_error_string(r);
		return false;
	}
	decoder_ok = true;

	chiaki_opus_decoder_init(&opus, log);
	chiaki_opus_decoder_set_cb(&opus, on_audio_settings, on_audio, this);
	opus_ok = true;

	ChiakiConnectInfo ci = {};
	ci.ps5 = c.ps5;
	ci.host = host_copy.c_str();
	memcpy(ci.regist_key, c.regist_key, sizeof(ci.regist_key));
	memcpy(ci.morning, c.rp_key, sizeof(ci.morning));
	ci.video_profile = profile;
	ci.video_profile_auto_downgrade = true;
	ci.enable_keyboard = false;
	ci.enable_dualsense = c.ps5;
	ci.audio_video_disabled = (ChiakiDisableAudioVideo)0;
	ci.auto_regist = false;
	ci.holepunch_session = nullptr;
	ci.rudp_sock = nullptr;
	memcpy(ci.psn_account_id, account_id, CHIAKI_PSN_ACCOUNT_ID_SIZE);
	ci.packet_loss_max = 0.05;
	ci.enable_idr_on_fec_failure = true;

	r = chiaki_session_init(&session, &ci, log);
	if(r != CHIAKI_ERR_SUCCESS)
	{
		if(err) *err = std::string("Could not reach the console: ") + chiaki_error_string(r);
		chiaki_opus_decoder_fini(&opus);
		chiaki_ffmpeg_decoder_fini(&decoder);
		opus_ok = decoder_ok = false;
		return false;
	}
	chiaki_session_set_event_cb(&session, on_event, this);
	chiaki_session_set_video_sample_cb(&session, on_video, this);
	ChiakiAudioSink sink;
	chiaki_opus_decoder_get_sink(&opus, &sink);
	chiaki_session_set_audio_sink(&session, &sink);

	r = chiaki_session_start(&session);
	if(r != CHIAKI_ERR_SUCCESS)
	{
		if(err) *err = std::string("Could not start the session: ") + chiaki_error_string(r);
		chiaki_session_fini(&session);
		chiaki_opus_decoder_fini(&opus);
		chiaki_ffmpeg_decoder_fini(&decoder);
		opus_ok = decoder_ok = false;
		return false;
	}
	started = true;
	return true;
}

void Stream::request_stop()
{
	if(started)
		chiaki_session_stop(&session);
}

void Stream::finish()
{
	if(!started)
		return;
	chiaki_session_join(&session);
	chiaki_session_fini(&session);
	started = false;
	{
		std::lock_guard<std::mutex> lock(audio_mutex);
		if(audio_dev)
		{
			SDL_CloseAudioDevice(audio_dev);
			audio_dev = 0;
		}
	}
	if(opus_ok)
		chiaki_opus_decoder_fini(&opus);
	if(decoder_ok)
		chiaki_ffmpeg_decoder_fini(&decoder);
	opus_ok = decoder_ok = false;
	if(texture)
		SDL_DestroyTexture(texture);
	texture = nullptr;
	tex_w = tex_h = 0;
	tex_format = 0;
	av_frame_free(&sw_frame);
	av_frame_free(&conv_frame);
	sws_freeContext(sws);
	sws = nullptr;
	av_frame_free(&up_frame);
	sws_freeContext(up_sws);
	up_sws = nullptr;
	up_too_slow = false;
	up_ms = 0;
}

// ---------------------------------------------------------------------------
// Callbacks (session threads)
// ---------------------------------------------------------------------------

void Stream::push(const StreamEvent &e)
{
	std::lock_guard<std::mutex> lock(events_mutex);
	events.push_back(e);
}

bool Stream::take_event(StreamEvent &out)
{
	std::lock_guard<std::mutex> lock(events_mutex);
	if(events.empty())
		return false;
	out = events.front();
	events.pop_front();
	return true;
}

void Stream::on_event(ChiakiEvent *e, void *user)
{
	Stream *s = static_cast<Stream *>(user);
	StreamEvent ev;
	switch(e->type)
	{
		case CHIAKI_EVENT_CONNECTED:
			ev.type = StreamEvent::CONNECTED;
			s->push(ev);
			break;
		case CHIAKI_EVENT_QUIT:
			ev.type = StreamEvent::QUIT;
			ev.error = chiaki_quit_reason_is_error(e->quit.reason);
			ev.text = chiaki_quit_reason_string(e->quit.reason);
			if(e->quit.reason_str && *e->quit.reason_str)
				ev.text += std::string(" (") + e->quit.reason_str + ")";
			s->push(ev);
			break;
		case CHIAKI_EVENT_RUMBLE:
			ev.type = StreamEvent::RUMBLE;
			ev.a = e->rumble.left;
			ev.b = e->rumble.right;
			s->push(ev);
			break;
		case CHIAKI_EVENT_TRIGGER_EFFECTS:
			ev.type = StreamEvent::TRIGGERS;
			ev.type_left = e->trigger_effects.type_left;
			ev.type_right = e->trigger_effects.type_right;
			memcpy(ev.left, e->trigger_effects.left, 10);
			memcpy(ev.right, e->trigger_effects.right, 10);
			s->push(ev);
			break;
		case CHIAKI_EVENT_LED_COLOR:
			ev.type = StreamEvent::LED;
			ev.a = e->led_state[0];
			ev.b = e->led_state[1];
			ev.c = e->led_state[2];
			s->push(ev);
			break;
		case CHIAKI_EVENT_LOGIN_PIN_REQUEST:
			ev.type = StreamEvent::LOGIN_PIN;
			ev.pin_incorrect = e->login_pin_request.pin_incorrect;
			s->push(ev);
			break;
		default:
			break;
	}
}

bool Stream::on_video(uint8_t *buf, size_t size, int32_t lost, bool recovered, void *user)
{
	Stream *s = static_cast<Stream *>(user);
	s->bytes_in += size;
	return chiaki_ffmpeg_decoder_video_sample_cb(buf, size, lost, recovered, &s->decoder);
}

void Stream::on_frame(ChiakiFfmpegDecoder *, void *user)
{
	static_cast<Stream *>(user)->frame_ready = true;
}

void Stream::on_audio_settings(uint32_t channels, uint32_t rate, void *user)
{
	Stream *s = static_cast<Stream *>(user);
	std::lock_guard<std::mutex> lock(s->audio_mutex);
	if(s->audio_dev)
		SDL_CloseAudioDevice(s->audio_dev);
	SDL_AudioSpec want = {}, have = {};
	want.freq = (int)rate;
	want.format = AUDIO_S16SYS;
	want.channels = (Uint8)channels;
	want.samples = 512;
	s->audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
	s->audio_channels = (int)channels;
	s->audio_rate = (int)rate;
	if(s->audio_dev)
		SDL_PauseAudioDevice(s->audio_dev, 0);
}

void Stream::on_audio(int16_t *buf, size_t samples, void *user)
{
	Stream *s = static_cast<Stream *>(user);
	std::lock_guard<std::mutex> lock(s->audio_mutex);
	if(!s->audio_dev)
		return;
	size_t count = samples * (size_t)s->audio_channels;
	Uint32 bytes = (Uint32)(count * sizeof(int16_t));
	// Keep the delay short: if more than ~100 ms is waiting, drop it and catch up.
	Uint32 limit = (Uint32)(s->audio_rate * s->audio_channels * sizeof(int16_t) / 10);
	if(SDL_GetQueuedAudioSize(s->audio_dev) > limit)
		SDL_ClearQueuedAudio(s->audio_dev);
	int vol = s->volume;
	if(vol >= 100)
	{
		SDL_QueueAudio(s->audio_dev, buf, bytes);
		return;
	}
	static thread_local std::vector<int16_t> scaled;
	scaled.resize(count);
	for(size_t i = 0; i < count; i++)
		scaled[i] = (int16_t)((int)buf[i] * vol / 100);
	SDL_QueueAudio(s->audio_dev, scaled.data(), bytes);
}

// ---------------------------------------------------------------------------
// Main thread
// ---------------------------------------------------------------------------

void Stream::send_input(const ChiakiControllerState &s)
{
	if(!started)
		return;
	ChiakiControllerState copy = s;
	chiaki_session_set_controller_state(&session, &copy);
}

void Stream::send_login_pin(const std::string &pin)
{
	if(started)
		chiaki_session_set_login_pin(&session, (const uint8_t *)pin.data(), pin.size());
}

void Stream::sleep_console()
{
	if(started)
		chiaki_session_goto_bed(&session);
}

bool Stream::upload(SDL_Renderer *r, AVFrame *f)
{
	AVFrame *src = f;
	if(f->hw_frames_ctx)
	{
		if(!sw_frame)
			sw_frame = av_frame_alloc();
		av_frame_unref(sw_frame);
		if(av_hwframe_transfer_data(sw_frame, f, 0) < 0)
			return false;
		src = sw_frame;
	}

	// Full-range video read as limited range looks washed out (and the other way round, crushed).
	SDL_YUV_CONVERSION_MODE mode = src->color_range == AVCOL_RANGE_JPEG ? SDL_YUV_CONVERSION_JPEG : SDL_YUV_CONVERSION_BT709;
	if(SDL_GetYUVConversionMode() != mode)
		SDL_SetYUVConversionMode(mode);

	upscale(src);

	int fmt = src->format;
	Uint32 want;
	if(fmt == AV_PIX_FMT_NV12 && nv12_ok)
		want = SDL_PIXELFORMAT_NV12;
	else
		want = SDL_PIXELFORMAT_IYUV;

	// Anything that is not plain 8-bit 4:2:0 (10-bit, odd hardware formats) is converted.
	if(want == SDL_PIXELFORMAT_IYUV && fmt != AV_PIX_FMT_YUV420P && fmt != AV_PIX_FMT_YUVJ420P)
	{
		if(!conv_frame)
			conv_frame = av_frame_alloc();
		if(conv_frame->width != src->width || conv_frame->height != src->height)
		{
			av_frame_unref(conv_frame);
			conv_frame->format = AV_PIX_FMT_YUV420P;
			conv_frame->width = src->width;
			conv_frame->height = src->height;
			if(av_frame_get_buffer(conv_frame, 32) < 0)
				return false;
		}
		sws = sws_getCachedContext(sws, src->width, src->height, (AVPixelFormat)fmt,
			src->width, src->height, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
		if(!sws)
			return false;
		sws_scale(sws, src->data, src->linesize, 0, src->height, conv_frame->data, conv_frame->linesize);
		src = conv_frame;
	}

	if(!texture || tex_w != src->width || tex_h != src->height || tex_format != want)
	{
		if(texture)
			SDL_DestroyTexture(texture);
		texture = SDL_CreateTexture(r, want, SDL_TEXTUREACCESS_STREAMING, src->width, src->height);
		if(!texture && want == SDL_PIXELFORMAT_NV12)
		{
			nv12_ok = false; // this renderer cannot do NV12; convert from now on
			return upload(r, f);
		}
		if(!texture)
			return false;
		// Smooth scaling to the window: nearest-pixel scaling (SDL's default) looks blocky.
		SDL_SetTextureScaleMode(texture, SDL_ScaleModeBest);
		chiaki_log(log, CHIAKI_LOG_INFO, "Video %dx%d (%s)", src->width, src->height, av_get_pix_fmt_name((AVPixelFormat)f->format));
		tex_w = src->width;
		tex_h = src->height;
		tex_format = want;
	}
	if(want == SDL_PIXELFORMAT_NV12)
		SDL_UpdateNVTexture(texture, nullptr, src->data[0], src->linesize[0], src->data[1], src->linesize[1]);
	else
		SDL_UpdateYUVTexture(texture, nullptr, src->data[0], src->linesize[0], src->data[1], src->linesize[1],
			src->data[2], src->linesize[2]);
	return true;
}

// The console sends at most 1080p. On a bigger screen (1440p, 4K) the GPU's bilinear filter makes
// it soft, so the frame is enlarged here with Lanczos on several CPU threads and drawn 1:1.
// If that ever takes too long for 60 fps on this PC, it turns itself off for the session.
bool Stream::upscale(AVFrame *&src)
{
	st.sharp = false;
	if(!sharp || view_w <= 0 || view_h <= 0)
		return false;
	float sx = (float)view_w / src->width, sy = (float)view_h / src->height;
	float sc = view_fill ? std::max(sx, sy) : std::min(sx, sy);
	int tw = ((int)(src->width * sc)) & ~1, th = ((int)(src->height * sc)) & ~1;
	if(sc < 1.05f || tw > 3840 || th > 2160)
		return false; // not enlarging (or too big to do every frame): the GPU path is as good

	int key[5] = {src->width, src->height, src->format, tw, th};
	if(!up_sws || memcmp(key, up_key, sizeof(key)) != 0)
	{
		sws_freeContext(up_sws);
		up_sws = sws_alloc_context();
		if(!up_sws)
			return false;
		av_opt_set_int(up_sws, "srcw", src->width, 0);
		av_opt_set_int(up_sws, "srch", src->height, 0);
		av_opt_set_int(up_sws, "src_format", src->format, 0);
		av_opt_set_int(up_sws, "dstw", tw, 0);
		av_opt_set_int(up_sws, "dsth", th, 0);
		av_opt_set_int(up_sws, "dst_format", AV_PIX_FMT_YUV420P, 0);
		av_opt_set_int(up_sws, "sws_flags", SWS_LANCZOS | SWS_ACCURATE_RND, 0);
		av_opt_set_int(up_sws, "threads", 0, 0); // one per core
		if(sws_init_context(up_sws, nullptr, nullptr) < 0)
		{
			sws_freeContext(up_sws);
			up_sws = nullptr;
			up_too_slow = true; // cannot do it here: stay on the GPU path
			return false;
		}
		memcpy(up_key, key, sizeof(key));
		if(!up_frame)
			up_frame = av_frame_alloc();
		av_frame_unref(up_frame);
		up_frame->format = AV_PIX_FMT_YUV420P;
		up_frame->width = tw;
		up_frame->height = th;
		if(av_frame_get_buffer(up_frame, 64) < 0)
			return false;
		chiaki_log(log, CHIAKI_LOG_INFO, "Sharp upscaling %dx%d -> %dx%d", src->width, src->height, tw, th);
	}
	Uint64 t0 = SDL_GetPerformanceCounter();
	if(sws_scale_frame(up_sws, up_frame, src) < 0)
		return false;
	double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
	up_ms = up_ms == 0 ? ms : up_ms * 0.95 + ms * 0.05;
	if(up_ms > 9.0)
	{
		chiaki_log(log, CHIAKI_LOG_WARNING, "Sharp upscaling takes %.1f ms a frame here; using the GPU instead", up_ms);
		up_too_slow = true;
		sharp = false;
	}
	up_frame->color_range = src->color_range;
	src = up_frame;
	st.sharp = true;
	return true;
}

void Stream::update(SDL_Renderer *r)
{
	if(!started)
		return;
	if(frame_ready.exchange(false))
	{
		int32_t lost = 0;
		ChiakiFfmpegFrame f = chiaki_ffmpeg_decoder_pull_frame(&decoder, &lost);
		st.frames_lost += lost;
		if(f.frame)
		{
			if(upload(r, f.frame))
			{
				st.width = tex_w;
				st.height = tex_h;
				stat_frames++;
			}
			av_frame_free(&f.frame);
		}
	}
	Uint32 now = SDL_GetTicks();
	if(now - stat_since >= 1000)
	{
		float secs = (now - stat_since) / 1000.0f;
		uint64_t b = bytes_in.load();
		st.fps = stat_frames / secs;
		st.mbps = (float)((b - stat_bytes) * 8.0 / 1e6 / secs);
		stat_bytes = b;
		stat_frames = 0;
		stat_since = now;
	}
}

void Stream::draw(SDL_Renderer *r, int w, int h, bool fill)
{
	if(!texture || tex_w <= 0 || tex_h <= 0)
		return;
	float sx = (float)w / tex_w, sy = (float)h / tex_h;
	float s = fill ? std::max(sx, sy) : std::min(sx, sy);
	SDL_Rect dst;
	dst.w = (int)(tex_w * s);
	dst.h = (int)(tex_h * s);
	dst.x = (w - dst.w) / 2;
	dst.y = (h - dst.h) / 2;
	st.shown_w = dst.w;
	st.shown_h = dst.h;
	SDL_RenderCopy(r, texture, nullptr, &dst);
}
