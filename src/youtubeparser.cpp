/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "youtubeparser.h"
#include "youtubeurl.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

namespace {

struct TokenInfo {
	QString token;
	QString path;
	QString request;
};

struct RendererInfo {
	QString key;
	QJsonObject object;
};

QString cleanText(const QString & text) {
	QString s = text;
	s.replace(QChar(0x00a0), ' ');
	return s.simplified();
}

QString textOf(const QJsonValue & value, int depth = 0) {
	if (value.isString()) return cleanText(value.toString());

	if (value.isObject() && depth < 8) {
		QJsonObject obj = value.toObject();
		if (obj.contains("simpleText")) return cleanText(obj.value("simpleText").toString());
		if (obj.contains("content")) return cleanText(obj.value("content").toString());
		if (obj.contains("runs")) {
			QStringList parts;
			const QJsonArray runs = obj.value("runs").toArray();
			for (int i = 0; i < runs.count(); i++) {
				QString part = textOf(runs.at(i), depth + 1);
				if (!part.isEmpty()) parts << part;
			}
			if (!parts.isEmpty()) return cleanText(parts.join(" "));
		}
		if (obj.contains("text")) {
			QString text = textOf(obj.value("text"), depth + 1);
			if (!text.isEmpty()) return text;
		}
		if (obj.contains("accessibility")) {
			QJsonObject a = obj.value("accessibility").toObject();
			if (a.contains("accessibilityData")) {
				QString text = cleanText(a.value("accessibilityData").toObject().value("label").toString());
				if (!text.isEmpty()) return text;
			}
		}
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			QString text = textOf(it.value(), depth + 1);
			if (!text.isEmpty()) return text;
		}
	}
	return QString();
}

void collectTokens(const QJsonValue & value, const QString & path, QList<TokenInfo> & out) {
	if (value.isObject()) {
		const QJsonObject obj = value.toObject();
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			const QString key = it.key();
			const QJsonValue child = it.value();
			if (key == "continuationCommand") {
				const QJsonObject cmd = child.toObject();
				const QString token = cmd.value("token").toString();
				if (!token.isEmpty()) {
					TokenInfo info;
					info.token = token;
					info.path = path;
					info.request = cmd.value("request").toString();
					out << info;
				}
			}
			collectTokens(child, path + "/" + key, out);
		}
	} else if (value.isArray()) {
		const QJsonArray arr = value.toArray();
		for (int i = 0; i < arr.count(); i++) {
			collectTokens(arr.at(i), path + "/" + QString::number(i), out);
		}
	}
}

void collectRenderers(const QJsonValue & value, const QStringList & keys,
                      QList<RendererInfo> & out) {
	if (value.isObject()) {
		const QJsonObject obj = value.toObject();
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			const QString key = it.key();
			if (keys.contains(key)) {
				RendererInfo info;
				info.key = key;
				info.object = it.value().toObject();
				out << info;
			}
			collectRenderers(it.value(), keys, out);
		}
	} else if (value.isArray()) {
		const QJsonArray arr = value.toArray();
		for (int i = 0; i < arr.count(); i++) {
			collectRenderers(arr.at(i), keys, out);
		}
	}
}

QString pickToken(const QJsonObject & root, const QString & path_must_contain,
                  const QString & path_must_not_contain, const QString & request) {
	QList<TokenInfo> tokens;
	collectTokens(root, QString(), tokens);

	QSet<QString> seen;
	for (int i = 0; i < tokens.count(); i++) {
		const TokenInfo & info = tokens.at(i);
		if (seen.contains(info.token)) continue;
		seen.insert(info.token);
		if (!path_must_contain.isEmpty() && !info.path.contains(path_must_contain)) continue;
		if (!path_must_not_contain.isEmpty() && info.path.contains(path_must_not_contain)) continue;
		if (!request.isEmpty() && !info.request.isEmpty() && info.request != request) continue;
		return info.token;
	}
	return QString();
}

struct Thumbnail {
	QString url;
	int width;
	int height;
};

void collectThumbnails(const QJsonValue & value, QList<Thumbnail> & out) {
	if (value.isObject()) {
		const QJsonObject obj = value.toObject();
		if (obj.contains("url") && (obj.contains("width") || obj.contains("height"))) {
			Thumbnail t;
			t.url = obj.value("url").toString();
			t.width = obj.value("width").toInt();
			t.height = obj.value("height").toInt();
			if (!t.url.isEmpty()) out << t;
		}
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			collectThumbnails(it.value(), out);
		}
	} else if (value.isArray()) {
		const QJsonArray arr = value.toArray();
		for (int i = 0; i < arr.count(); i++) {
			collectThumbnails(arr.at(i), out);
		}
	}
}

QString bestThumbnail(const QJsonValue & value) {
	QList<Thumbnail> list;
	collectThumbnails(value, list);
	if (list.isEmpty()) return QString();

	const Thumbnail * best = 0;
	for (int i = 0; i < list.count(); i++) {
		const Thumbnail & t = list.at(i);
		if (t.url.isEmpty()) continue;
		if (!best) {
			best = &t;
			continue;
		}
		int score = t.width > 0 ? t.width : t.height;
		int best_score = best->width > 0 ? best->width : best->height;
		if (score >= 200 && best_score < 200) {
			best = &t;
		} else if (score >= 200 && best_score >= 200 && score < best_score) {
			best = &t;
		} else if (score < 200 && best_score < 200 && score > best_score) {
			best = &t;
		}
	}
	return best ? best->url : list.first().url;
}

QString durationFrom(const QJsonValue & value) {
	static const QRegularExpression duration_re("^[0-9]{1,2}(:[0-9]{2}){1,2}$");

	if (value.isObject()) {
		const QJsonObject obj = value.toObject();
		if (obj.contains("simpleText")) {
			QString text = cleanText(obj.value("simpleText").toString());
			if (duration_re.match(text).hasMatch()) return text;
		}
		if (obj.contains("text")) {
			QString text = textOf(obj.value("text"));
			if (duration_re.match(text).hasMatch()) return text;
		}
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			QString text = durationFrom(it.value());
			if (!text.isEmpty()) return text;
		}
	} else if (value.isArray()) {
		const QJsonArray arr = value.toArray();
		for (int i = 0; i < arr.count(); i++) {
			QString text = durationFrom(arr.at(i));
			if (!text.isEmpty()) return text;
		}
	}
	return QString();
}

void parseVideoRenderer(const QJsonObject & obj, YouTubeItem & item) {
	item.kind = YouTubeItem::Video;
	item.videoId = obj.value("videoId").toString();
	item.title = textOf(obj.value("title"));
	item.channel = textOf(obj.value("ownerText"));
	if (item.channel.isEmpty()) item.channel = textOf(obj.value("longBylineText"));
	if (item.channel.isEmpty()) item.channel = textOf(obj.value("shortBylineText"));
	item.duration = textOf(obj.value("lengthText"));
	item.views = textOf(obj.value("viewCountText"));
	item.published = textOf(obj.value("publishedTimeText"));
	item.thumbnailUrl = bestThumbnail(obj.value("thumbnail"));

	QJsonObject nav = obj.value("navigationEndpoint").toObject();
	QJsonObject watch = nav.value("watchEndpoint").toObject();
	if (item.playlistId.isEmpty()) item.playlistId = watch.value("playlistId").toString();

	const QJsonArray badges = obj.value("badges").toArray();
	for (int i = 0; i < badges.count(); i++) {
		QString badge = textOf(badges.at(i));
		if (badge.contains("LIVE", Qt::CaseInsensitive)) {
			item.extra = "LIVE";
			break;
		}
	}
}

void parseCompactVideoRenderer(const QJsonObject & obj, YouTubeItem & item) {
	item.kind = YouTubeItem::Video;
	item.videoId = obj.value("videoId").toString();
	item.title = textOf(obj.value("title"));
	item.channel = textOf(obj.value("shortBylineText"));
	if (item.channel.isEmpty()) item.channel = textOf(obj.value("longBylineText"));
	item.duration = textOf(obj.value("lengthText"));
	item.views = textOf(obj.value("viewCountText"));
	item.published = textOf(obj.value("publishedTimeText"));
	item.thumbnailUrl = bestThumbnail(obj.value("thumbnail"));
}

void parsePlaylistPanelVideoRenderer(const QJsonObject & obj, YouTubeItem & item) {
	item.kind = YouTubeItem::Video;
	item.videoId = obj.value("videoId").toString();
	item.title = textOf(obj.value("title"));
	item.channel = textOf(obj.value("longBylineText"));
	if (item.channel.isEmpty()) item.channel = textOf(obj.value("shortBylineText"));
	item.duration = textOf(obj.value("lengthText"));
	item.views = textOf(obj.value("viewCountText"));
	item.published = textOf(obj.value("publishedTimeText"));
	item.thumbnailUrl = bestThumbnail(obj.value("thumbnail"));

	QJsonObject watch = obj.value("navigationEndpoint").toObject().value("watchEndpoint").toObject();
	if (item.playlistId.isEmpty()) item.playlistId = watch.value("playlistId").toString();
}

void parsePlaylistRenderer(const QJsonObject & obj, YouTubeItem & item) {
	item.kind = YouTubeItem::Playlist;
	item.playlistId = obj.value("playlistId").toString();
	item.title = textOf(obj.value("title"));
	item.channel = textOf(obj.value("ownerText"));
	if (item.channel.isEmpty()) item.channel = textOf(obj.value("shortBylineText"));
	item.extra = textOf(obj.value("videoCountText"));
	item.thumbnailUrl = bestThumbnail(obj.value("thumbnail"));
}

void parseLockupViewModel(const QJsonObject & obj, YouTubeItem & item) {
	const QString content_id = obj.value("contentId").toString();
	const QString content_type = obj.value("contentType").toString();

	if (content_type.contains("PLAYLIST") || content_id.startsWith("PL") || content_id.startsWith("RD")) {
		item.kind = YouTubeItem::Playlist;
		item.playlistId = content_id;
	} else {
		item.kind = YouTubeItem::Video;
		item.videoId = content_id;
	}

	const QJsonObject metadata = obj.value("metadata").toObject().value("lockupMetadataViewModel").toObject();
	item.title = textOf(metadata.value("title"));

	const QJsonValue content_image = obj.value("contentImage");
	item.thumbnailUrl = bestThumbnail(content_image);

	QJsonArray rows = metadata.value("metadata").toObject()
	                .value("contentMetadataViewModel").toObject()
	                .value("metadataRows").toArray();

	for (int r = 0; r < rows.count(); r++) {
		QJsonArray parts = rows.at(r).toObject().value("metadataParts").toArray();
		for (int p = 0; p < parts.count(); p++) {
			QString text = textOf(parts.at(p).toObject().value("text"));
			if (text.isEmpty()) continue;
			if (item.channel.isEmpty() && r == 0 && p == 0) {
				item.channel = text;
			} else if (item.views.isEmpty() &&
			           (text.contains("view", Qt::CaseInsensitive) ||
			            text.contains("watching", Qt::CaseInsensitive))) {
				item.views = text;
			} else if (item.published.isEmpty() &&
			           (text.contains("ago", Qt::CaseInsensitive) ||
			            QRegularExpression("[0-9]{4}-[0-9]{2}-[0-9]{2}").match(text).hasMatch())) {
				item.published = text;
			} else if (item.extra.isEmpty() &&
			           text.contains("video", Qt::CaseInsensitive)) {
				item.extra = text;
			}
		}
	}

	item.duration = durationFrom(obj.value("contentImage"));
	if (item.duration.isEmpty()) item.duration = durationFrom(metadata);

	// Prefer an explicit watch/playlist endpoint when available.
	const QJsonObject renderer_context = obj.value("rendererContext").toObject();
	if (renderer_context.contains("commandContext")) {
		QJsonObject cmd = renderer_context.value("commandContext").toObject()
		                  .value("onTap").toObject()
		                  .value("innertubeCommand").toObject();
		QJsonObject watch = cmd.value("watchEndpoint").toObject();
		QString playlist_id = watch.value("playlistId").toString();
		if (playlist_id.isEmpty()) {
			playlist_id = cmd.value("commandMetadata").toObject()
			              .value("webCommandMetadata").toObject()
			              .value("url").toString().section("list=", 1).section('&', 0, 0);
		}
		if (!playlist_id.isEmpty()) item.playlistId = playlist_id;
		if (item.videoId.isEmpty()) item.videoId = watch.value("videoId").toString();
	}

	if (item.kind == YouTubeItem::Playlist && item.videoId.isEmpty()) {
		item.playlistId = content_id;
	}
}

void addItem(QList<YouTubeItem> & items, const YouTubeItem & item) {
	if (!item.title.isEmpty() &&
	    (!item.videoId.isEmpty() || !item.playlistId.isEmpty())) {
		items << item;
	}
}

QString playlistTitle(const QJsonObject & root) {
	QList<RendererInfo> list;
	collectRenderers(root, QStringList() << "playlistMetadataRenderer", list);
	if (!list.isEmpty()) {
		QString title = textOf(list.first().object.value("title"));
		if (!title.isEmpty()) return title;
	}

	QList<RendererInfo> headers;
	collectRenderers(root, QStringList() << "pageHeaderViewModel", headers);
	for (int i = 0; i < headers.count(); i++) {
		QString title = textOf(headers.at(i).object.value("title"));
		if (!title.isEmpty()) return title;
	}

	QList<RendererInfo> micro;
	collectRenderers(root, QStringList() << "microformatDataRenderer", micro);
	if (!micro.isEmpty()) return textOf(micro.first().object.value("title"));

	return QString();
}

} // namespace

YouTubePage YouTubeParser::parseSearch(const QJsonObject & root) {
	YouTubePage page;

	QList<RendererInfo> renderers;
	QStringList keys;
	keys << "videoRenderer" << "playlistRenderer" << "lockupViewModel" << "compactVideoRenderer";
	collectRenderers(root, keys, renderers);

	for (int i = 0; i < renderers.count(); i++) {
		const RendererInfo & info = renderers.at(i);
		YouTubeItem item;
		if (info.key == "videoRenderer") parseVideoRenderer(info.object, item);
		else if (info.key == "playlistRenderer") parsePlaylistRenderer(info.object, item);
		else if (info.key == "lockupViewModel") parseLockupViewModel(info.object, item);
		else if (info.key == "compactVideoRenderer") parseCompactVideoRenderer(info.object, item);

		if (item.kind == YouTubeItem::Video && !YouTubeUrl::isValidVideoId(item.videoId)) continue;
		if (item.kind == YouTubeItem::Playlist && !YouTubeUrl::isValidPlaylistId(item.playlistId)) continue;
		addItem(page.items, item);
	}

	page.continuation = pickToken(root, "continuationItem", "searchHeaderRenderer",
	                              "CONTINUATION_REQUEST_TYPE_SEARCH");
	return page;
}

YouTubePage YouTubeParser::parsePlaylist(const QJsonObject & root, const QString & playlist_id) {
	YouTubePage page;
	page.isPlaylist = true;
	page.playlistId = playlist_id;
	page.title = playlistTitle(root);
	page.mix = playlist_id.startsWith("RD");

	QList<RendererInfo> renderers;
	QStringList keys;
	keys << "lockupViewModel" << "playlistVideoRenderer" << "playlistPanelVideoRenderer";
	collectRenderers(root, keys, renderers);

	for (int i = 0; i < renderers.count(); i++) {
		const RendererInfo & info = renderers.at(i);
		YouTubeItem item;
		if (info.key == "lockupViewModel") {
			parseLockupViewModel(info.object, item);
			if (item.kind == YouTubeItem::Playlist) continue;
		} else if (info.key == "playlistVideoRenderer") {
			parsePlaylistPanelVideoRenderer(info.object, item);
		} else {
			parsePlaylistPanelVideoRenderer(info.object, item);
		}

		if (!YouTubeUrl::isValidVideoId(item.videoId)) continue;
		item.playlistId = playlist_id;
		addItem(page.items, item);
	}

	page.continuation = pickToken(root, "continuationItem", "engagementPanels",
	                              "CONTINUATION_REQUEST_TYPE_BROWSE");
	return page;
}

YouTubePage YouTubeParser::parseMix(const QJsonObject & root, const QString & playlist_id) {
	YouTubePage page;
	page.mix = true;
	page.isPlaylist = true;
	page.playlistId = playlist_id;
	page.title = playlistTitle(root);

	QList<RendererInfo> renderers;
	collectRenderers(root, QStringList() << "playlistPanelVideoRenderer", renderers);

	for (int i = 0; i < renderers.count(); i++) {
		YouTubeItem item;
		parsePlaylistPanelVideoRenderer(renderers.at(i).object, item);
		if (!YouTubeUrl::isValidVideoId(item.videoId)) continue;
		item.playlistId = playlist_id;
		addItem(page.items, item);
	}

	return page;
}

YouTubePage YouTubeParser::parseRelated(const QJsonObject & root) {
	YouTubePage page;

	QList<RendererInfo> renderers;
	QStringList keys;
	keys << "lockupViewModel" << "compactVideoRenderer";
	collectRenderers(root, keys, renderers);

	QSet<QString> seen;
	for (int i = 0; i < renderers.count(); i++) {
		const RendererInfo & info = renderers.at(i);
		YouTubeItem item;
		if (info.key == "lockupViewModel") parseLockupViewModel(info.object, item);
		else parseCompactVideoRenderer(info.object, item);

		if (item.kind != YouTubeItem::Video) continue;
		if (!YouTubeUrl::isValidVideoId(item.videoId)) continue;
		if (seen.contains(item.videoId)) continue;
		seen.insert(item.videoId);
		addItem(page.items, item);
	}

	page.continuation = pickToken(root, "secondaryResults", "comments-section",
	                              "CONTINUATION_REQUEST_TYPE_WATCH_NEXT");
	return page;
}

QStringList YouTubeParser::parseSuggestions(const QByteArray & data) {
	QStringList suggestions;
	QByteArray json = data.trimmed();
	int start = json.indexOf('[');
	int end = json.lastIndexOf(']');
	if (start < 0 || end <= start) return suggestions;
	json = json.mid(start, end - start + 1);

	QJsonParseError err;
	QJsonDocument doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isArray()) return suggestions;

	QJsonArray root = doc.array();
	if (root.count() < 2 || !root.at(1).isArray()) return suggestions;

	QJsonArray list = root.at(1).toArray();
	QSet<QString> seen;
	for (int i = 0; i < list.count(); i++) {
		QString text;
		QJsonValue value = list.at(i);
		if (value.isString()) text = value.toString();
		else if (value.isArray() && !value.toArray().isEmpty()) text = value.toArray().at(0).toString();
		text = cleanText(text);
		if (text.isEmpty() || seen.contains(text)) continue;
		seen.insert(text);
		suggestions << text;
		if (suggestions.count() >= 15) break;
	}
	return suggestions;
}

QString YouTubeParser::errorText(const QJsonObject & root) {
	QList<RendererInfo> alerts;
	collectRenderers(root, QStringList() << "alertRenderer" << "alertWithButtonRenderer", alerts);
	for (int i = 0; i < alerts.count(); i++) {
		QString text = textOf(alerts.at(i).object.value("text"));
		if (text.isEmpty()) text = textOf(alerts.at(i).object.value("title"));
		if (!text.isEmpty()) return text;
	}

	QList<RendererInfo> status;
	collectRenderers(root, QStringList() << "playabilityStatus", status);
	if (!status.isEmpty()) {
		QString reason = status.first().object.value("reason").toString();
		if (!reason.isEmpty()) return cleanText(reason);
	}

	QString message = root.value("error").toObject().value("message").toString();
	return cleanText(message);
}
