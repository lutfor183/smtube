/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "thumbnailcache.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {
const int kMaxParallel = 4;
const int kMaxCost = 12 * 1024 * 1024;
const char * kUserAgent = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
                          "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
}

ThumbnailCache::ThumbnailCache(QObject * parent)
	: QObject(parent)
	, m_nam(new QNetworkAccessManager(this))
	, m_cache(kMaxCost)
{
}

QPixmap ThumbnailCache::pixmap(const QString & key) const {
	QPixmap * cached = m_cache.object(key);
	return cached ? *cached : QPixmap();
}

void ThumbnailCache::request(const QString & key, const QString & url) {
	if (key.isEmpty() || url.isEmpty()) return;
	QUrl parsed(url);
	if (parsed.scheme() != "http" && parsed.scheme() != "https") return;
	if (m_cache.contains(key) || m_pending.contains(key) || m_failed.contains(key)) return;

	Job job;
	job.key = key;
	job.url = url;
	m_queue.enqueue(job);
	m_pending.insert(key);
	pump();
}

void ThumbnailCache::pump() {
	while (m_active.count() < kMaxParallel && !m_queue.isEmpty()) {
		Job job = m_queue.dequeue();
		QNetworkRequest request((QUrl(job.url)));
		request.setRawHeader("User-Agent", kUserAgent);
		request.setRawHeader("Accept", "image/avif,image/webp,image/*,*/*;q=0.8");
		request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);

		QNetworkReply * reply = m_nam->get(request);
		m_active.insert(reply, job.key);

		connect(reply, &QNetworkReply::finished, this, [this, reply, job]() {
			handleReply(reply, job.key);
		});
	}
}

void ThumbnailCache::handleReply(QNetworkReply * reply, const QString & key) {
	m_active.remove(reply);
	m_pending.remove(key);

	if (reply->error() == QNetworkReply::NoError) {
		QByteArray data = reply->readAll();
		QPixmap pixmap;
		if (pixmap.loadFromData(data)) {
			pixmap = pixmap.scaled(320, 180, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
			int cost = pixmap.width() * pixmap.height() * 4;
			m_cache.insert(key, new QPixmap(pixmap), qMax(cost, 1));
			emit loaded(key);
		} else {
			m_failed.insert(key);
		}
	} else {
		m_failed.insert(key);
	}

	reply->deleteLater();
	pump();
}
