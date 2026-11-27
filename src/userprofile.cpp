/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "userprofile.h"

#include <QDateTime>
#include <QObject>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

namespace {
const int kMaxSearches = 20;
const int kMaxPlayed = 20;
const int kMaxSections = 12;
const int kMaxItemsPerSection = 20;
const int kHomePlayed = 5;
const int kHomeInterests = 3;

QString sectionKey(const QString & query) {
	return query.trimmed().toCaseFolded();
}

QJsonObject itemToJson(const YouTubeItem & item) {
	QJsonObject obj;
	obj.insert("kind", int(item.kind));
	obj.insert("videoId", item.videoId);
	obj.insert("playlistId", item.playlistId);
	obj.insert("title", item.title);
	obj.insert("channel", item.channel);
	obj.insert("duration", item.duration);
	obj.insert("views", item.views);
	obj.insert("published", item.published);
	obj.insert("extra", item.extra);
	obj.insert("thumbnail", item.thumbnailUrl);
	return obj;
}

YouTubeItem itemFromJson(const QJsonObject & obj) {
	YouTubeItem item;
	item.kind = YouTubeItem::Kind(obj.value("kind").toInt());
	item.videoId = obj.value("videoId").toString();
	item.playlistId = obj.value("playlistId").toString();
	item.title = obj.value("title").toString();
	item.channel = obj.value("channel").toString();
	item.duration = obj.value("duration").toString();
	item.views = obj.value("views").toString();
	item.published = obj.value("published").toString();
	item.extra = obj.value("extra").toString();
	item.thumbnailUrl = obj.value("thumbnail").toString();
	return item;
}

bool isUsable(const YouTubeItem & item) {
	if (item.title.isEmpty()) return false;
	if (item.kind == YouTubeItem::Playlist) return !item.playlistId.isEmpty();
	return !item.videoId.isEmpty();
}

QString dedupeKey(const YouTubeItem & item) {
	return QString::number(int(item.kind)) + ":" +
	       (item.kind == YouTubeItem::Playlist ? item.playlistId : item.videoId);
}
}

const qint64 UserProfile::kHomeTtlSeconds;
const qint64 UserProfile::kRefreshRetrySeconds;

UserProfile::UserProfile(const QString & path)
	: m_path(path)
	, m_last_attempt(0)
{
}

bool UserProfile::load() {
	if (m_path.isEmpty()) return false;

	QFile file(m_path);
	if (!file.open(QIODevice::ReadOnly)) return false;

	QJsonParseError error;
	QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject()) return false;

	QJsonObject root = doc.object();
	if (root.value("version").toInt() != 1) return false;

	m_last_attempt = qint64(root.value("last_attempt").toDouble());
	m_searches.clear();
	const QJsonArray searches = root.value("searches").toArray();
	for (int i = 0; i < searches.count() && m_searches.count() < kMaxSearches; i++) {
		QString query = searches.at(i).toString().trimmed();
		if (!query.isEmpty()) m_searches << query;
	}

	m_played.clear();
	const QJsonArray played = root.value("played").toArray();
	for (int i = 0; i < played.count() && m_played.count() < kMaxPlayed; i++) {
		YouTubeItem item = itemFromJson(played.at(i).toObject());
		if (isUsable(item)) m_played << item;
	}

	m_sections.clear();
	const QJsonArray sections = root.value("sections").toArray();
	for (int i = 0; i < sections.count(); i++) {
		QJsonObject obj = sections.at(i).toObject();
		Section section;
		section.query = obj.value("query").toString().trimmed();
		section.updated = qint64(obj.value("updated").toDouble());
		const QJsonArray items = obj.value("items").toArray();
		for (int j = 0; j < items.count() && section.items.count() < kMaxItemsPerSection; j++) {
			YouTubeItem item = itemFromJson(items.at(j).toObject());
			if (isUsable(item)) section.items << item;
		}
		if (!section.query.isEmpty()) m_sections.insert(sectionKey(section.query), section);
	}

	return true;
}

bool UserProfile::save() const {
	if (m_path.isEmpty()) return false;

	QJsonArray searches;
	for (int i = 0; i < m_searches.count(); i++) searches << m_searches.at(i);

	QJsonArray played;
	for (int i = 0; i < m_played.count(); i++) played << itemToJson(m_played.at(i));

	QJsonArray sections;
	for (int i = 0; i < m_searches.count() && i < kMaxSections; i++) {
		QString key = sectionKey(m_searches.at(i));
		if (!m_sections.contains(key)) continue;
		const Section & section = m_sections[key];
		QJsonArray items;
		for (int j = 0; j < section.items.count(); j++) items << itemToJson(section.items.at(j));

		QJsonObject obj;
		obj.insert("query", section.query);
		obj.insert("updated", double(section.updated));
		obj.insert("items", items);
		sections << obj;
	}

	QJsonObject root;
	root.insert("version", 1);
	root.insert("last_attempt", double(m_last_attempt));
	root.insert("searches", searches);
	root.insert("played", played);
	root.insert("sections", sections);

	QSaveFile file(m_path);
	if (!file.open(QIODevice::WriteOnly)) return false;
	file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	return file.commit();
}

void UserProfile::recordSearch(const QString & query) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	QString key = sectionKey(q);
	for (int i = 0; i < m_searches.count(); i++) {
		if (sectionKey(m_searches.at(i)) == key) {
			m_searches.removeAt(i);
			break;
		}
	}
	m_searches.prepend(q);

	while (m_searches.count() > kMaxSearches) m_searches.removeLast();

	QSet<QString> keep;
	for (int i = 0; i < m_searches.count() && i < kMaxSections; i++) {
		keep.insert(sectionKey(m_searches.at(i)));
	}
	for (auto it = m_sections.begin(); it != m_sections.end(); ) {
		if (!keep.contains(it.key())) it = m_sections.erase(it);
		else ++it;
	}
}

void UserProfile::recordPlayed(const YouTubeItem & item) {
	if (!isUsable(item)) return;

	QString key = dedupeKey(item);
	for (int i = 0; i < m_played.count(); i++) {
		if (dedupeKey(m_played.at(i)) == key) {
			m_played.removeAt(i);
			break;
		}
	}

	YouTubeItem copy = item;
	copy.reason.clear();
	m_played.prepend(copy);
	while (m_played.count() > kMaxPlayed) m_played.removeLast();
}

void UserProfile::markRefreshAttempt(qint64 now) {
	m_last_attempt = now;
}

void UserProfile::recordResults(const QString & query, const QList<YouTubeItem> & items) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	Section section;
	section.query = q;
	section.updated = QDateTime::currentSecsSinceEpoch();

	for (int i = 0; i < items.count() && section.items.count() < kMaxItemsPerSection; i++) {
		const YouTubeItem & item = items.at(i);
		if (!isUsable(item)) continue;
		YouTubeItem copy = item;
		copy.reason.clear();
		section.items << copy;
	}

	if (section.items.isEmpty()) return;
	m_sections.insert(sectionKey(q), section);
}

QStringList UserProfile::recentSearches(int max) const {
	QStringList result;
	for (int i = 0; i < m_searches.count() && result.count() < max; i++) {
		result << m_searches.at(i);
	}
	return result;
}

QStringList UserProfile::suggestQueries(const QString & prefix, int max) const {
	QStringList result;
	QString p = prefix.trimmed();
	if (p.isEmpty()) return result;

	for (int i = 0; i < m_searches.count() && result.count() < max; i++) {
		if (m_searches.at(i).startsWith(p, Qt::CaseInsensitive)) result << m_searches.at(i);
	}
	return result;
}

QString UserProfile::topInterest() const {
	return m_searches.isEmpty() ? QString() : m_searches.first();
}

bool UserProfile::needsRefresh(qint64 now) const {
	QString interest = topInterest();
	if (interest.isEmpty()) return false;

	if (m_last_attempt > 0 && (now - m_last_attempt) < kRefreshRetrySeconds) return false;

	QString key = sectionKey(interest);
	if (!m_sections.contains(key)) return true;

	const Section & section = m_sections[key];
	if (section.updated <= 0) return true;
	return (now - section.updated) > kHomeTtlSeconds;
}

QList<YouTubeItem> UserProfile::homeItems(int max) const {
	QList<YouTubeItem> result;
	QSet<QString> seen;

	for (int i = 0; i < m_played.count() && i < kHomePlayed && result.count() < max; i++) {
		YouTubeItem item = m_played.at(i);
		QString key = dedupeKey(item);
		if (seen.contains(key)) continue;
		seen.insert(key);
		item.reason = QObject::tr("Recently played");
		result << item;
	}

	for (int s = 0; s < m_searches.count() && s < kHomeInterests && result.count() < max; s++) {
		QString query = m_searches.at(s);
		QString key = sectionKey(query);
		if (!m_sections.contains(key)) continue;

		const Section & section = m_sections[key];
		for (int i = 0; i < section.items.count() && result.count() < max; i++) {
			YouTubeItem item = section.items.at(i);
			QString item_key = dedupeKey(item);
			if (seen.contains(item_key)) continue;
			seen.insert(item_key);
			item.reason = QObject::tr("Because you searched \"%1\"").arg(query);
			result << item;
		}
	}

	return result;
}
