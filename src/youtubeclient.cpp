/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "youtubeclient.h"
#include "youtubeparser.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {
const char * kInnerTubeBase = "https://www.youtube.com/youtubei/v1/";
const char * kSuggestBase = "https://suggestqueries.google.com/complete/search";
const char * kClientName = "WEB";
const char * kClientVersion = "2.20240101.00.00";
const char * kUserAgent = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
                          "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
const int kTimeoutMs = 15000;
}

YouTubeClient::YouTubeClient(QObject * parent)
	: QObject(parent)
	, m_nam(new QNetworkAccessManager(this))
	, m_suggestReply(0)
	, m_contentReply(0)
{
	QString locale = QLocale::system().name();
	QStringList parts = locale.split('_');
	m_hl = parts.value(0);
	if (m_hl.isEmpty() || m_hl == "C") m_hl = "en";
	m_gl = parts.value(1);
	if (m_gl.size() != 2) m_gl = "US";
}

QJsonObject YouTubeClient::context() const {
	QJsonObject client;
	client.insert("clientName", kClientName);
	client.insert("clientVersion", kClientVersion);
	client.insert("hl", m_hl);
	client.insert("gl", m_gl);
	if (!m_visitorData.isEmpty()) {
		client.insert("visitorData", m_visitorData);
	}

	QJsonObject context;
	context.insert("client", client);
	return context;
}

QNetworkRequest YouTubeClient::makeRequest(const QString & endpoint) const {
	QNetworkRequest request(QUrl(QString(kInnerTubeBase) + endpoint));
	request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
	request.setRawHeader("User-Agent", kUserAgent);
	request.setRawHeader("Accept", "*/*");
	request.setRawHeader("Accept-Language", (m_hl + ",en;q=0.8").toUtf8());
	request.setRawHeader("X-YouTube-Client-Name", "1");
	request.setRawHeader("X-YouTube-Client-Version", kClientVersion);
	request.setRawHeader("Origin", "https://www.youtube.com");
	request.setRawHeader("Referer", "https://www.youtube.com/");
	if (!m_visitorData.isEmpty()) {
		request.setRawHeader("X-Goog-Visitor-Id", m_visitorData.toUtf8());
	}
	return request;
}

void YouTubeClient::armTimeout(QNetworkReply * reply) {
	QTimer * timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(kTimeoutMs);
	connect(timer, SIGNAL(timeout()), reply, SLOT(abort()));
	connect(reply, SIGNAL(finished()), timer, SLOT(stop()));
	timer->start();

	reply->setProperty("smtubeTimedOut", false);
	connect(reply, &QNetworkReply::finished, reply, [reply]() {
		// A reply aborted by its timeout has an error but no HTTP status.
		if (reply->error() == QNetworkReply::OperationCanceledError &&
		    !reply->property("smtubeSuperseded").toBool()) {
			reply->setProperty("smtubeTimedOut", true);
		}
	});
}

QString YouTubeClient::networkError(QNetworkReply * reply) const {
	if (reply->property("smtubeTimedOut").toBool()) {
		return tr("The request timed out. Check your network connection.");
	}

	int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (status == 429) {
		return tr("YouTube is temporarily rate limiting requests (HTTP 429). Try again later.");
	}
	if (status >= 400) {
		return tr("YouTube returned HTTP %1.").arg(status);
	}

	if (reply->error() != QNetworkReply::NoError) {
		return tr("Network error: %1").arg(reply->errorString());
	}
	return QString();
}

void YouTubeClient::suggest(const QString & query) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	QString key = q.toCaseFolded();
	if (m_suggestCache.contains(key)) {
		emit suggestionsReady(q, m_suggestCache.value(key));
		return;
	}

	if (m_suggestReply && m_suggestQuery == q) return;

	if (m_suggestReply) {
		m_suggestReply->setProperty("smtubeSuperseded", true);
		m_suggestReply->disconnect(this);
		m_suggestReply->abort();
		m_suggestReply->deleteLater();
		m_suggestReply = 0;
	}

	QUrl url = QUrl(QString::fromLatin1(kSuggestBase));
	QUrlQuery uq;
	uq.addQueryItem("client", "firefox");
	uq.addQueryItem("ds", "yt");
	uq.addQueryItem("hl", m_hl);
	uq.addQueryItem("q", q);
	url.setQuery(uq);

	QNetworkRequest request(url);
	request.setRawHeader("User-Agent", kUserAgent);
	request.setRawHeader("Accept", "application/json, text/javascript, */*; q=0.01");
	request.setRawHeader("Accept-Language", (m_hl + ",en;q=0.8").toUtf8());

	m_suggestQuery = q;
	m_suggestReply = m_nam->get(request);
	armTimeout(m_suggestReply);

	QNetworkReply * reply = m_suggestReply;
	connect(reply, &QNetworkReply::finished, this, [this, reply, q]() {
		handleSuggestReply(reply, q);
	});
}

void YouTubeClient::handleSuggestReply(QNetworkReply * reply, const QString & query) {
	if (reply != m_suggestReply) {
		reply->deleteLater();
		return;
	}
	m_suggestReply = 0;

	QString error = networkError(reply);
	QByteArray data;
	if (error.isEmpty()) data = reply->readAll();
	reply->deleteLater();

	if (!error.isEmpty()) {
		// Autocomplete failures are silent: typing should never be interrupted.
		return;
	}

	QStringList suggestions = YouTubeParser::parseSuggestions(data);
	QString key = query.toCaseFolded();
	m_suggestCache.insert(key, suggestions);
	m_suggestCacheOrder << key;
	while (m_suggestCacheOrder.count() > 200) {
		m_suggestCache.remove(m_suggestCacheOrder.takeFirst());
	}

	emit suggestionsReady(query, suggestions);
}

void YouTubeClient::search(const QString & query, const QString & continuation, bool append) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	QJsonObject payload;
	payload.insert("context", context());
	if (append && !continuation.isEmpty()) {
		payload.insert("continuation", continuation);
	} else {
		payload.insert("query", q);
	}

	sendContent(SearchRequest, "search", payload, append);
}

void YouTubeClient::loadPlaylist(const QString & playlistId, const QString & continuation, bool append) {
	QString id = playlistId;
	if (id.startsWith("VL")) id = id.mid(2);
	if (id.isEmpty()) return;

	QJsonObject payload;
	payload.insert("context", context());
	if (append && !continuation.isEmpty()) {
		payload.insert("continuation", continuation);
	} else {
		payload.insert("browseId", "VL" + id);
	}

	sendContent(PlaylistRequest, "browse", payload, append, id);
}

void YouTubeClient::loadMix(const QString & playlistId, const QString & videoId, bool append) {
	QString id = playlistId;
	if (id.startsWith("VL")) id = id.mid(2);
	if (id.isEmpty() || videoId.isEmpty()) {
		emit requestFailed(MixRequest, tr("This Mix does not include a seed video, so it cannot be loaded."), append);
		return;
	}

	QJsonObject payload;
	payload.insert("context", context());
	payload.insert("videoId", videoId);
	payload.insert("playlistId", id);
	payload.insert("isAudioOnly", false);

	sendContent(MixRequest, "next", payload, append, id);
}

void YouTubeClient::loadRelated(const QString & videoId, const QString & continuation, bool append) {
	if (append && !continuation.isEmpty()) {
		QJsonObject payload;
		payload.insert("context", context());
		payload.insert("continuation", continuation);
		sendContent(RelatedRequest, "next", payload, append);
		return;
	}

	if (videoId.isEmpty()) return;

	QJsonObject payload;
	payload.insert("context", context());
	payload.insert("videoId", videoId);
	sendContent(RelatedRequest, "next", payload, append);
}

void YouTubeClient::loadHome(const QString & query) {
	QString q = query.trimmed();
	if (q.isEmpty()) return;

	QJsonObject payload;
	payload.insert("context", context());
	payload.insert("query", q);
	sendContent(HomeRequest, "search", payload, false);
}

void YouTubeClient::sendContent(int kind, const QString & endpoint, const QJsonObject & payload, bool append, const QString & playlistId) {
	cancelContent();
	m_contentPlaylistId = playlistId;

	QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	QNetworkReply * reply = m_nam->post(makeRequest(endpoint), body);
	m_contentReply = reply;
	armTimeout(reply);

	connect(reply, &QNetworkReply::finished, this, [this, reply, kind, append]() {
		handleContentReply(reply, kind, append);
	});
}

void YouTubeClient::handleContentReply(QNetworkReply * reply, int kind, bool append) {
	if (reply != m_contentReply) {
		reply->deleteLater();
		return;
	}
	m_contentReply = 0;

	QString error = networkError(reply);
	QByteArray data;
	if (error.isEmpty()) data = reply->readAll();
	reply->deleteLater();

	if (!error.isEmpty()) {
		emit requestFailed(kind, error, append);
		return;
	}

	QJsonParseError parse_error;
	QJsonDocument doc = QJsonDocument::fromJson(data, &parse_error);
	if (parse_error.error != QJsonParseError::NoError || !doc.isObject()) {
		emit requestFailed(kind, tr("YouTube returned a response that could not be understood."), append);
		return;
	}

	QJsonObject root = doc.object();

	QString visitor = root.value("responseContext").toObject().value("visitorData").toString();
	if (!visitor.isEmpty()) m_visitorData = visitor;

	YouTubePage page;
	switch (kind) {
	case SearchRequest:
	case HomeRequest:
		page = YouTubeParser::parseSearch(root);
		break;
	case PlaylistRequest:
		page = YouTubeParser::parsePlaylist(root, m_contentPlaylistId);
		break;
	case MixRequest:
		page = YouTubeParser::parseMix(root, m_contentPlaylistId);
		break;
	case RelatedRequest:
		page = YouTubeParser::parseRelated(root);
		break;
	default:
		break;
	}

	if (page.items.isEmpty()) {
		QString message = YouTubeParser::errorText(root);
		if (message.isEmpty()) {
			message = append ? tr("No more results are available.")
			                 : tr("No results were found.");
		}
		emit requestFailed(kind, message, append);
		return;
	}

	emit pageReady(kind, page, append);
}

void YouTubeClient::cancelContent() {
	if (!m_contentReply) return;
	m_contentReply->setProperty("smtubeSuperseded", true);
	m_contentReply->disconnect(this);
	m_contentReply->abort();
	m_contentReply->deleteLater();
	m_contentReply = 0;
}

void YouTubeClient::cancelSuggest() {
	if (!m_suggestReply) return;
	m_suggestReply->setProperty("smtubeSuperseded", true);
	m_suggestReply->disconnect(this);
	m_suggestReply->abort();
	m_suggestReply->deleteLater();
	m_suggestReply = 0;
}

void YouTubeClient::cancelAll() {
	cancelSuggest();
	cancelContent();
}
