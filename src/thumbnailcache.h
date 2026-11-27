/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef THUMBNAILCACHE_H
#define THUMBNAILCACHE_H

#include <QCache>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QQueue>
#include <QSet>

class QNetworkAccessManager;
class QNetworkReply;

class ThumbnailCache : public QObject
{
	Q_OBJECT

public:
	explicit ThumbnailCache(QObject * parent = 0);

	QPixmap pixmap(const QString & key) const;
	void request(const QString & key, const QString & url);

signals:
	void loaded(const QString & key);

protected:
	struct Job {
		QString key;
		QString url;
	};

	void pump();
	void handleReply(QNetworkReply * reply, const QString & key);

	QNetworkAccessManager * m_nam;
	QCache<QString, QPixmap> m_cache;
	QSet<QString> m_pending;
	QSet<QString> m_failed;
	QQueue<Job> m_queue;
	QHash<QNetworkReply *, QString> m_active;
};

#endif
