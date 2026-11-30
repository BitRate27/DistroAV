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

#pragma once
#include <QString>

/**
 * HLS push output: encodes the OBS program mix (H.264 + AAC) and pushes it to
 * an HLS ingest URL using OBS's built-in `ffmpeg_hls_muxer`. All encoding and
 * muxing is done by libobs/obs-ffmpeg on their own threads; this module only
 * wires the pieces together at start/stop time (no per-frame callbacks).
 */
void hls_output_init();
void hls_output_start();
void hls_output_stop();
void hls_output_close();
bool hls_output_is_active();
QString hls_output_last_error();
