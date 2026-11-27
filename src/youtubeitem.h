/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef YOUTUBEITEM_H
#define YOUTUBEITEM_H

#include <QString>
#include <QList>

class YouTubeItem
{
public:
	enum Kind { Video, Playlist, Channel };

	YouTubeItem() : kind(Video) {}

	Kind kind;
	QString videoId;
	QString playlistId;
	QString title;
	QString channel;
	QString duration;
	QString views;
	QString published;
	QString extra;
	QString reason;
	QString thumbnailUrl;

	bool isValid() const { return !title.isEmpty() && (!videoId.isEmpty() || kind == Playlist); }
	bool isMix() const { return playlistId.startsWith("RD"); }

	QString thumbnailKey() const { return kind == Playlist ? playlistId : videoId; }

	QString videoUrl(bool withList = false) const {
		if (videoId.isEmpty()) return QString();
		QString u = "https://www.youtube.com/watch?v=" + videoId;
		if (withList && !playlistId.isEmpty()) {
			u += "&list=" + playlistId;
			if (playlistId.startsWith("RD")) u += "&start_radio=1";
		}
		return u;
	}

	QString playlistUrl() const {
		if (playlistId.isEmpty()) return QString();
		if (playlistId.startsWith("RD") && !videoId.isEmpty()) {
			return "https://www.youtube.com/watch?v=" + videoId + "&list=" + playlistId + "&start_radio=1";
		}
		return "https://www.youtube.com/playlist?list=" + playlistId;
	}
};

class YouTubePage
{
public:
	YouTubePage() : mix(false), isPlaylist(false) {}

	QList<YouTubeItem> items;
	QString continuation;
	QString title;
	QString playlistId;
	QString error;
	bool mix;
	bool isPlaylist;
};

#endif
