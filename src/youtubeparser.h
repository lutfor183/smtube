/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef YOUTUBEPARSER_H
#define YOUTUBEPARSER_H

#include <QByteArray>
#include <QJsonObject>
#include <QStringList>
#include "youtubeitem.h"

class YouTubeParser
{
public:
	static YouTubePage parseSearch(const QJsonObject & root);
	static YouTubePage parsePlaylist(const QJsonObject & root, const QString & playlistId);
	static YouTubePage parseMix(const QJsonObject & root, const QString & playlistId);
	static YouTubePage parseRelated(const QJsonObject & root);

	static QStringList parseSuggestions(const QByteArray & data);
	static QString errorText(const QJsonObject & root);
};

#endif
