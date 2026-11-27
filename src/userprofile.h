/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#ifndef USERPROFILE_H
#define USERPROFILE_H

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include "youtubeitem.h"

class UserProfile
{
public:
	explicit UserProfile(const QString & path);

	bool load();
	bool save() const;

	void recordSearch(const QString & query);
	void recordPlayed(const YouTubeItem & item);
	void recordResults(const QString & query, const QList<YouTubeItem> & items);
	void markRefreshAttempt(qint64 now);

	QStringList recentSearches(int max = 20) const;
	QStringList suggestQueries(const QString & prefix, int max = 5) const;
	QString topInterest() const;
	bool needsRefresh(qint64 now) const;
	QList<YouTubeItem> homeItems(int max = 60) const;

	static const qint64 kHomeTtlSeconds = 12 * 3600;
	static const qint64 kRefreshRetrySeconds = 30 * 60;

private:
	struct Section {
		Section() : updated(0) {}
		QString query;
		qint64 updated;
		QList<YouTubeItem> items;
	};

	QString m_path;
	QStringList m_searches;
	QList<YouTubeItem> m_played;
	QHash<QString, Section> m_sections;
	qint64 m_last_attempt;
};

#endif
