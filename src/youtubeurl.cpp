/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "youtubeurl.h"
#include <QUrlQuery>
#include <QRegularExpression>

bool YouTubeUrl::isValidVideoId(const QString & id) {
	static const QRegularExpression re("^[A-Za-z0-9_-]{11}$");
	return re.match(id).hasMatch();
}

bool YouTubeUrl::isValidPlaylistId(const QString & id) {
	static const QRegularExpression re("^[A-Za-z0-9_-]{10,100}$");
	return re.match(id).hasMatch();
}

QString YouTubeUrl::mixSeed(const QString & playlistId) {
	if (!playlistId.startsWith("RD") || playlistId.size() < 13) return QString();
	QString seed = playlistId.right(11);
	if (isValidVideoId(seed)) return seed;
	return QString();
}

YouTubeUrl YouTubeUrl::parse(const QString & text) {
	QString t = text.trimmed();
	if (t.isEmpty()) return YouTubeUrl();

	if (t.startsWith("youtube.com", Qt::CaseInsensitive) ||
	    t.startsWith("www.youtube.com", Qt::CaseInsensitive) ||
	    t.startsWith("m.youtube.com", Qt::CaseInsensitive) ||
	    t.startsWith("music.youtube.com", Qt::CaseInsensitive) ||
	    t.startsWith("youtu.be", Qt::CaseInsensitive)) {
		t.prepend("https://");
	}

	return parse(QUrl(t));
}

YouTubeUrl YouTubeUrl::parse(const QUrl & url) {
	YouTubeUrl result;
	if (!url.isValid()) return result;

	QString scheme = url.scheme().toLower();
	if (scheme != "http" && scheme != "https") return result;

	QString host = url.host().toLower();
	if (host.startsWith("www.")) host = host.mid(4);
	if (host.startsWith("m.")) host = host.mid(2);
	if (host.startsWith("music.")) host = host.mid(6);
	if (host != "youtube.com" && host != "youtu.be" &&
	    host != "youtube-nocookie.com") {
		return result;
	}

	QUrlQuery query(url);
	QString v = query.queryItemValue("v");
	QString list = query.queryItemValue("list");
	QString path = url.path();

	QString videoId;
	if (host == "youtu.be") {
		videoId = path.mid(1).section('/', 0, 0);
	} else if (path.startsWith("/watch")) {
		videoId = v;
	} else if (path.startsWith("/shorts/")) {
		videoId = path.mid(8).section('/', 0, 0);
	} else if (path.startsWith("/embed/")) {
		videoId = path.mid(7).section('/', 0, 0);
	} else if (path.startsWith("/live/")) {
		videoId = path.mid(6).section('/', 0, 0);
	} else if (path.startsWith("/v/")) {
		videoId = path.mid(3).section('/', 0, 0);
	}

	if (!videoId.isEmpty() && !isValidVideoId(videoId)) videoId.clear();

	if (!list.isEmpty() && !isValidPlaylistId(list)) list.clear();

	if (!list.isEmpty()) {
		result.playlistId = list;
		result.videoId = videoId;
		if (list.startsWith("RD")) {
			result.type = Mix;
			if (result.videoId.isEmpty()) result.videoId = mixSeed(list);
		} else {
			result.type = videoId.isEmpty() ? Playlist : VideoInPlaylist;
		}
		return result;
	}

	if (path.startsWith("/playlist")) {
		// A playlist URL without a usable list parameter is not browsable.
		return result;
	}

	if (!videoId.isEmpty()) {
		result.videoId = videoId;
		result.type = Video;
	}

	return result;
}
