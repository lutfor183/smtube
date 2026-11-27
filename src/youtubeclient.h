/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef YOUTUBECLIENT_H
#define YOUTUBECLIENT_H

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include "youtubeitem.h"

class QJsonObject;
class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

class YouTubeClient : public QObject
{
	Q_OBJECT

public:
	enum RequestKind {
		SearchRequest,
		PlaylistRequest,
		MixRequest,
		RelatedRequest,
		HomeRequest
	};

	explicit YouTubeClient(QObject * parent = 0);

	void suggest(const QString & query);

	void search(const QString & query, const QString & continuation = QString(), bool append = false);
	void loadPlaylist(const QString & playlistId, const QString & continuation = QString(), bool append = false);
	void loadMix(const QString & playlistId, const QString & videoId, bool append = false);
	void loadRelated(const QString & videoId, const QString & continuation = QString(), bool append = false);
	void loadHome(const QString & query);

	void cancelContent();
	void cancelSuggest();
	void cancelAll();

	QString language() const { return m_hl; }
	QString region() const { return m_gl; }

signals:
	void suggestionsReady(const QString & query, const QStringList & suggestions);
	void pageReady(int kind, const YouTubePage & page, bool append);
	void requestFailed(int kind, const QString & error, bool append);

protected:
	void sendContent(int kind, const QString & endpoint, const QJsonObject & payload, bool append, const QString & playlistId = QString());
	void handleContentReply(QNetworkReply * reply, int kind, bool append);
	void handleSuggestReply(QNetworkReply * reply, const QString & query);
	void armTimeout(QNetworkReply * reply);

	QJsonObject context() const;
	QNetworkRequest makeRequest(const QString & endpoint) const;
	QString networkError(QNetworkReply * reply) const;

	QNetworkAccessManager * m_nam;
	QNetworkReply * m_suggestReply;
	QNetworkReply * m_contentReply;
	QString m_suggestQuery;
	QString m_visitorData;
	QString m_contentPlaylistId;
	QString m_hl;
	QString m_gl;

	QHash<QString, QStringList> m_suggestCache;
	QStringList m_suggestCacheOrder;
};

#endif
