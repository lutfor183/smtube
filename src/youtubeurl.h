/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef YOUTUBEURL_H
#define YOUTUBEURL_H

#include <QString>
#include <QUrl>

class YouTubeUrl
{
public:
	enum Type {
		Unknown,
		Video,
		Playlist,
		Mix,
		VideoInPlaylist
	};

	YouTubeUrl() : type(Unknown) {}

	Type type;
	QString videoId;
	QString playlistId;

	bool isValid() const { return type != Unknown; }
	bool isMix() const { return type == Mix; }

	static YouTubeUrl parse(const QString & text);
	static YouTubeUrl parse(const QUrl & url);

	static bool isValidVideoId(const QString & id);
	static bool isValidPlaylistId(const QString & id);
	static QString mixSeed(const QString & playlistId);
};

#endif
