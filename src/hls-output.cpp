/******************************************************************************
	Copyright (C) 2016-2024 DistroAV <contact@distroav.org>

	This program is free software; you can redistribute it and/or
	modify it under the terms of the GNU General Public License
	as published by the Free Software Foundation; either version 2
	of the License, or (at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program; if not, see <https://www.gnu.org/licenses/>.
******************************************************************************/

#include "hls-output.h"

#include "plugin-main.h"

#define HLS_VIDEO_ENCODER_ID "obs_x264"
#define HLS_AUDIO_ENCODER_ID "ffmpeg_aac"
#define HLS_KEYINT_SEC 2

struct hls_output {
	QString last_error;
	obs_output_t *output;
	obs_service_t *service;
	obs_encoder_t *video_encoder;
	obs_encoder_t *audio_encoder;
};

static struct hls_output context = {};

QString hls_output_last_error()
{
	return context.last_error;
}

bool hls_output_is_active()
{
	return context.output && obs_output_active(context.output);
}

static void on_hls_output_started(void *, calldata_t *)
{
	obs_log(LOG_DEBUG, "+on_hls_output_started()");
	auto config = Config::Current();
	config->HlsOutputEnabled = true;
	config->Save();
	obs_log(LOG_DEBUG, "-on_hls_output_started()");
	obs_log(LOG_INFO, "HLS Output started");
}

static void on_hls_output_stopped(void *, calldata_t *)
{
	obs_log(LOG_DEBUG, "+on_hls_output_stopped()");
	if (context.output) {
		// Keep the reason (ex: connection failure) so the settings dialog can show it.
		auto error = obs_output_get_last_error(context.output);
		context.last_error = error ? QString::fromUtf8(error) : QString();
	}
	auto config = Config::Current();
	config->HlsOutputEnabled = false;
	config->Save();
	obs_log(LOG_DEBUG, "-on_hls_output_stopped()");
	obs_log(LOG_INFO, "HLS Output stopped");
}

void hls_output_stop()
{
	obs_log(LOG_DEBUG, "+hls_output_stop()");
	if (context.output && obs_output_active(context.output)) {
		obs_output_stop(context.output);
	}
	obs_log(LOG_DEBUG, "-hls_output_stop()");
}

void hls_output_start()
{
	obs_log(LOG_DEBUG, "+hls_output_start()");
	if (!context.output) {
		obs_log(LOG_ERROR, "ERR-431 - Failed to initialize HLS Output");
		obs_log(LOG_DEBUG, "-hls_output_start()");
		return;
	}

	if (obs_output_active(context.output))
		hls_output_stop();

	context.last_error = QString();
	if (obs_output_start(context.output)) {
		obs_log(LOG_DEBUG, "hls_output_start: started");
	} else {
		auto error = obs_output_get_last_error(context.output);
		context.last_error = error ? QString::fromUtf8(error) : QString();
		obs_log(LOG_ERROR, "ERR-432 - Failed to start HLS Output; error='%s'", QT_TO_UTF8(context.last_error));
		// Could not start Output, still trigger it to stop.
		obs_output_stop(context.output);
	}
	obs_log(LOG_DEBUG, "-hls_output_start()");
}

void hls_output_close()
{
	obs_log(LOG_DEBUG, "+hls_output_close()");

	if (context.output) {
		// Stop handling "remote" start/stop events (ex: from obs-websocket)
		auto sh = obs_output_get_signal_handler(context.output);
		signal_handler_disconnect(sh, "start", on_hls_output_started, nullptr);
		signal_handler_disconnect(sh, "stop", on_hls_output_stopped, nullptr);

		if (obs_output_active(context.output))
			hls_output_stop();

		obs_output_release(context.output);
		context.output = nullptr;
	}
	if (context.service) {
		obs_service_release(context.service);
		context.service = nullptr;
	}
	if (context.video_encoder) {
		obs_encoder_release(context.video_encoder);
		context.video_encoder = nullptr;
	}
	if (context.audio_encoder) {
		obs_encoder_release(context.audio_encoder);
		context.audio_encoder = nullptr;
	}
	obs_log(LOG_DEBUG, "-hls_output_close()");
}

void hls_output_init()
{
	obs_log(LOG_DEBUG, "+hls_output_init()");

	auto config = Config::Current();
	auto is_enabled = config->HlsOutputEnabled;
	auto url = config->HlsOutputUrl.trimmed();
	auto key = config->HlsOutputKey;
	auto video_bitrate = config->HlsVideoBitrate;
	auto audio_bitrate = config->HlsAudioBitrate;
	auto max_height = config->HlsMaxHeight;
	auto fps_divisor = config->HlsFpsDivisor;

	if (context.output)
		hls_output_close();

	context.last_error = QString();

	if (url.isEmpty()) {
		// Nothing to push to yet; not an error unless the user tried to enable it.
		if (is_enabled) {
			context.last_error = QString::fromUtf8("HLS URL is empty");
			obs_log(LOG_WARNING, "WARN-427 - HLS Output disabled, URL is empty");
		}
		obs_log(LOG_DEBUG, "-hls_output_init()");
		return;
	}
	if (!url.startsWith("http://", Qt::CaseInsensitive) && !url.startsWith("https://", Qt::CaseInsensitive)) {
		context.last_error = QString::fromUtf8("HLS URL must start with http:// or https://");
		obs_log(LOG_WARNING, "WARN-427 - HLS Output disabled, URL must start with http:// or https://");
		obs_log(LOG_DEBUG, "-hls_output_init()");
		return;
	}

	// The HLS muxer reads its connect info (server URL + stream key) from a service.
	// "rtmp_custom" is the generic server/key service that ships with OBS.
	obs_data_t *service_settings = obs_data_create();
	obs_data_set_string(service_settings, "server", QT_TO_UTF8(url));
	obs_data_set_string(service_settings, "key", QT_TO_UTF8(key));
	context.service = obs_service_create("rtmp_custom", "DistroAV HLS Service", service_settings, nullptr);
	obs_data_release(service_settings);

	obs_data_t *video_settings = obs_data_create();
	obs_data_set_string(video_settings, "rate_control", "CBR");
	obs_data_set_int(video_settings, "bitrate", video_bitrate);
	obs_data_set_int(video_settings, "keyint_sec", HLS_KEYINT_SEC);
	obs_data_set_string(video_settings, "preset", "veryfast");
	obs_data_set_string(video_settings, "profile", "high");
	// Every HLS segment must be independently decodable.
	obs_data_set_bool(video_settings, "repeat_headers", true);
	context.video_encoder =
		obs_video_encoder_create(HLS_VIDEO_ENCODER_ID, "DistroAV HLS Video", video_settings, nullptr);
	obs_data_release(video_settings);

	obs_data_t *audio_settings = obs_data_create();
	obs_data_set_int(audio_settings, "bitrate", audio_bitrate);
	context.audio_encoder =
		obs_audio_encoder_create(HLS_AUDIO_ENCODER_ID, "DistroAV HLS Audio", audio_settings, 0, nullptr);
	obs_data_release(audio_settings);

	context.output = obs_output_create("ffmpeg_hls_muxer", "DistroAV HLS Output", nullptr, nullptr);

	if (!context.service || !context.video_encoder || !context.audio_encoder || !context.output) {
		context.last_error =
			QString::fromUtf8("Could not create HLS output (encoder or HLS muxer unavailable)");
		obs_log(LOG_ERROR, "ERR-433 - Failed to create HLS Output");
		obs_log(LOG_DEBUG,
			"hls_output_init: service=%p video_encoder=%p audio_encoder=%p output=%p", //
			(void *)context.service, (void *)context.video_encoder, (void *)context.audio_encoder,
			(void *)context.output);
		hls_output_close();
		obs_log(LOG_DEBUG, "-hls_output_init()");
		return;
	}

	obs_encoder_set_video(context.video_encoder, obs_get_video());

	// Encoding the full OBS canvas at full frame rate can be too much for x264 on modest CPUs
	// (OBS then skips most frames and the stream plays back in slow motion), so allow scaling
	// the picture down and encoding fewer frames. Both happen in libobs' video pipeline.
	obs_video_info ovi;
	if (max_height > 0 && obs_get_video_info(&ovi) && ovi.output_height > (uint32_t)max_height) {
		uint32_t h = (uint32_t)max_height & ~1u;
		uint32_t w = (uint32_t)((uint64_t)ovi.output_width * h / ovi.output_height) & ~1u;
		obs_encoder_set_scaled_size(context.video_encoder, w, h);
		obs_log(LOG_INFO, "HLS Output scaling %ux%u -> %ux%u", ovi.output_width, ovi.output_height, w, h);
	}
	if (fps_divisor > 1 && !obs_encoder_set_frame_rate_divisor(context.video_encoder, (uint32_t)fps_divisor)) {
		obs_log(LOG_WARNING, "WARN-428 - HLS Output could not apply frame rate divisor %d", fps_divisor);
	}
	obs_encoder_set_audio(context.audio_encoder, obs_get_audio());
	obs_output_set_video_encoder(context.output, context.video_encoder);
	obs_output_set_audio_encoder(context.output, context.audio_encoder, 0);
	obs_output_set_service(context.output, context.service);

	// Start handling "remote" start/stop events (ex: from obs-websocket)
	auto sh = obs_output_get_signal_handler(context.output);
	signal_handler_connect(sh, "start", on_hls_output_started, nullptr);
	signal_handler_connect(sh, "stop", on_hls_output_stopped, nullptr);

	if (is_enabled)
		hls_output_start();

	obs_log(LOG_DEBUG, "-hls_output_init()");
}
