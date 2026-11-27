/*  SMTube, a small YouTube browser for SMPlayer
    Copyright (C) 2015-2026 Ricardo Villalba <ricardo@smplayer.info>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "videolistdelegate.h"
#include "thumbnailcache.h"
#include "youtubeitem.h"

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QPolygon>
#include <QStyle>

VideoListDelegate::VideoListDelegate(ThumbnailCache * thumbnails, QObject * parent)
	: QStyledItemDelegate(parent)
	, m_thumbnails(thumbnails)
{
}

QSize VideoListDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const {
	return QSize(200, 102);
}

void VideoListDelegate::paint(QPainter * painter, const QStyleOptionViewItem & option,
                              const QModelIndex & index) const {
	painter->save();
	painter->setRenderHint(QPainter::Antialiasing, false);

	QStyleOptionViewItem opt = option;
	initStyleOption(&opt, index);
	opt.text.clear();
	opt.icon = QIcon();

	QStyle * style = opt.widget ? opt.widget->style() : QApplication::style();
	style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

	const QRect rect = option.rect;
	const int margin = 6;
	const QRect thumb_rect(rect.left() + margin + 2, rect.top() + margin,
	                       160, 90);

	QString key = index.data(ThumbKeyRole).toString();
	QPixmap pixmap = m_thumbnails ? m_thumbnails->pixmap(key) : QPixmap();
	if (!pixmap.isNull()) {
		painter->drawPixmap(thumb_rect, pixmap);
	} else {
		painter->fillRect(thumb_rect, QColor(40, 40, 40));
		painter->setPen(QPen(QColor(180, 180, 180), 2));
		QPolygon triangle;
		int cx = thumb_rect.center().x();
		int cy = thumb_rect.center().y();
		triangle << QPoint(cx - 10, cy - 14)
		         << QPoint(cx - 10, cy + 14)
		         << QPoint(cx + 14, cy);
		painter->drawPolygon(triangle);
	}

	QString duration = index.data(DurationRole).toString();
	if (!duration.isEmpty()) {
		QFont f = option.font;
		f.setPointSize(qMax(f.pointSize() - 1, 7));
		painter->setFont(f);
		QFontMetrics fm(f);
		int w = fm.boundingRect(duration).width() + 8;
		int h = fm.height() + 2;
		QRect badge(thumb_rect.right() - w - 3, thumb_rect.bottom() - h - 3, w, h);
		painter->fillRect(badge, QColor(0, 0, 0, 190));
		painter->setPen(Qt::white);
		painter->drawText(badge, Qt::AlignCenter, duration);
	}

	int kind = index.data(KindRole).toInt();
	QString playlist_id = index.data(PlaylistRole).toString();
	if (kind == YouTubeItem::Playlist) {
		QString badge_text = playlist_id.startsWith("RD") ? "MIX" : "PLAYLIST";
		QFont f = option.font;
		f.setPointSize(qMax(f.pointSize() - 2, 7));
		f.setBold(true);
		painter->setFont(f);
		QFontMetrics fm(f);
		int w = fm.boundingRect(badge_text).width() + 10;
		int h = fm.height() + 2;
		QRect badge(thumb_rect.left() + 4, thumb_rect.top() + 4, w, h);
		painter->fillRect(badge, QColor(190, 20, 20, 220));
		painter->setPen(Qt::white);
		painter->drawText(badge, Qt::AlignCenter, badge_text);
	}

	const bool selected = option.state & QStyle::State_Selected;
	QColor title_color = selected ? option.palette.color(QPalette::HighlightedText)
	                              : option.palette.color(QPalette::Text);
	QColor secondary_color = title_color;
	secondary_color.setAlpha(selected ? 220 : 165);

	const int text_left = thumb_rect.right() + 12;
	const int text_width = qMax(rect.right() - text_left - 8, 40);

	QFont title_font = option.font;
	title_font.setBold(true);
	painter->setFont(title_font);
	painter->setPen(title_color);
	QFontMetrics title_fm(title_font);
	QString title = index.data(TitleRole).toString();
	QRect title_rect(text_left, rect.top() + 8, text_width, title_fm.height());
	title = title_fm.elidedText(title, Qt::ElideRight, text_width);
	painter->drawText(title_rect, Qt::AlignLeft | Qt::AlignVCenter, title);

	QFont small_font = option.font;
	small_font.setPointSize(qMax(small_font.pointSize() - 1, 7));
	painter->setFont(small_font);
	painter->setPen(secondary_color);
	QFontMetrics small_fm(small_font);

	int y = title_rect.bottom() + 6;
	QString channel = index.data(ChannelRole).toString();
	if (!channel.isEmpty()) {
		QRect channel_rect(text_left, y, text_width, small_fm.height());
		channel = small_fm.elidedText(channel, Qt::ElideRight, text_width);
		painter->drawText(channel_rect, Qt::AlignLeft | Qt::AlignVCenter, channel);
		y += small_fm.height() + 2;
	}

	QString meta = index.data(MetaRole).toString();
	if (!meta.isEmpty()) {
		QRect meta_rect(text_left, y, text_width, small_fm.height());
		meta = small_fm.elidedText(meta, Qt::ElideRight, text_width);
		painter->drawText(meta_rect, Qt::AlignLeft | Qt::AlignVCenter, meta);
	}

	if (option.state & QStyle::State_HasFocus) {
		QStyleOptionFocusRect focus;
		focus.QStyleOption::operator=(option);
		focus.rect = option.rect.adjusted(1, 1, -2, -2);
		style->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, opt.widget);
	}

	painter->restore();
}
