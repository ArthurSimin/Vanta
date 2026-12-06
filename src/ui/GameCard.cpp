#include "GameCard.h"
#include "Common.h"
#include "I18n.h"
#include "IconFactory.h"
#include "ThemeManager.h"

#include <QContextMenuEvent>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QtMath>

namespace {
constexpr int kCoverSideInsets = 4;
constexpr int kCardChromeHeight = 52;
constexpr int kArtworkSizeStep = 32;

int artworkHeight(int width)
{
    return qRound(width * 4.0 / 3.0);
}
}

GameCard::GameCard(ThemeManager *theme, QWidget *parent)
    : QAbstractButton(parent)
    , m_theme(theme)
{
    setCursor(Qt::PointingHandCursor);
    // The grid is the default view, so a card that cannot take focus leaves the
    // whole library unreachable from the keyboard.
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    m_hoverAnimation = new QPropertyAnimation(this, "hoverProgress", this);
    m_hoverAnimation->setDuration(150);
    m_hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
}

QSize GameCard::sizeForWidth(int width)
{
    return QSize(width, artworkHeight(width - kCoverSideInsets) + kCardChromeHeight);
}

void GameCard::setGame(const Game &game)
{
    if (m_game.id != game.id || m_game.name != game.name || m_game.coverPath != game.coverPath
        || m_game.modifiedAt != game.modifiedAt) {
        QPixmapCache::remove(m_artworkKey);
        m_artworkKey = {};
    }
    m_game = game;
    m_executableMissing = (!game.executable.trimmed().isEmpty() || game.runner != RunnerType::Custom)
        && !game.executableExists();
    setToolTip(game.name);
    setAccessibleName(game.name);
    update();
}

void GameCard::setRunning(bool running)
{
    if (m_running == running)
        return;
    m_running = running;
    update();
}

void GameCard::setSelectedState(bool selected)
{
    if (m_selected == selected)
        return;
    m_selected = selected;
    update();
}

void GameCard::setShowBadges(bool show)
{
    m_showBadges = show;
    update();
}

void GameCard::setAnimationsEnabled(bool enabled)
{
    m_animations = enabled;
    if (!enabled) {
        m_hoverAnimation->stop();
        m_hoverProgress = underMouse() ? 1.0 : 0.0;
        update();
    }
}

void GameCard::refreshTheme()
{
    update();
}

void GameCard::setHoverProgress(qreal value)
{
    m_hoverProgress = value;
    update();
}

void GameCard::animateHover(qreal target)
{
    if (!m_animations) {
        setHoverProgress(target);
        return;
    }
    m_hoverAnimation->stop();
    m_hoverAnimation->setStartValue(m_hoverProgress);
    m_hoverAnimation->setEndValue(target);
    m_hoverAnimation->start();
}

void GameCard::enterEvent(QEnterEvent *event)
{
    QAbstractButton::enterEvent(event);
    animateHover(1.0);
}

void GameCard::leaveEvent(QEvent *event)
{
    QAbstractButton::leaveEvent(event);
    animateHover(0.0);
}

void GameCard::keyPressEvent(QKeyEvent *event)
{
    m_mouseFocus = false;
    update();
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        emit keyboardActivated(m_game.id);
        event->accept();
        return;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Home:
    case Qt::Key_End:
        emit focusMoveRequested(m_game.id, event->key());
        event->accept();
        return;
    default:
        break;
    }
    QAbstractButton::keyPressEvent(event);
}

void GameCard::focusInEvent(QFocusEvent *event)
{
    QAbstractButton::focusInEvent(event);
    m_mouseFocus = event->reason() == Qt::MouseFocusReason;
    update();
}

void GameCard::focusOutEvent(QFocusEvent *event)
{
    QAbstractButton::focusOutEvent(event);
    update();
}

void GameCard::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit activated(m_game.id);
        event->accept();
        return;
    }
    QAbstractButton::mouseDoubleClickEvent(event);
}

void GameCard::contextMenuEvent(QContextMenuEvent *event)
{
    emit contextMenuRequested(m_game.id, event->globalPos());
    event->accept();
}

QPixmap GameCard::artwork(const QSize &size)
{
    const qreal dpr = devicePixelRatioF();
    // Reuse a cover across nearby window sizes so a live resize does not
    // decode artwork for every pixel of movement.
    const int width = kArtworkSizeStep * qCeil(size.width() * dpr / kArtworkSizeStep);
    const QSize pixels(width, artworkHeight(width));
    QPixmap cached;
    if (QPixmapCache::find(m_artworkKey, &cached)
        && cached.size() == pixels && cached.devicePixelRatio() == dpr) {
        return cached;
    }

    QPixmapCache::remove(m_artworkKey);
    QPixmap pixmap;
    if (!m_game.coverPath.isEmpty())
        pixmap = Icons::coverPixmap(m_game.coverPath, pixels);
    if (pixmap.isNull()) {
        pixmap = Icons::placeholderCover(pixels, initialsForGame(m_game.name),
                                         gameFallbackColor(m_game.fallbackColorIndex()));
    }
    pixmap.setDevicePixelRatio(dpr);
    m_artworkKey = QPixmapCache::insert(pixmap);
    return pixmap;
}

void GameCard::drawBadge(QPainter &painter, const QRect &rect, const QString &text,
                         const QColor &background, const QColor &foreground) const
{
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawRoundedRect(rect, 6, 6);
    QFont font = painter.font();
    font.setPixelSize(10);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(foreground);
    painter.drawText(rect.adjusted(6, 0, -6, 0), Qt::AlignCenter, text);
    painter.restore();
}

void GameCard::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    const ThemeColors &colors = m_theme ? m_theme->colors() : ThemeColors();
    const QRectF backgroundRect = rect().adjusted(1, 1, -1, -1);
    const QRect cover(2, 2, width() - kCoverSideInsets, height() - kCardChromeHeight);
    const bool keyboardFocus = hasFocus() && !m_mouseFocus;

    QPainterPath outline;
    outline.addRoundedRect(backgroundRect, 10, 10);
    painter.save();
    painter.setClipPath(outline);
    painter.fillRect(rect(), m_selected || isDown() ? colors.surfaceRaised : colors.surface);
    if (m_hoverProgress > 0) {
        QColor hover = colors.hover;
        hover.setAlphaF(m_hoverProgress);
        painter.fillRect(rect(), hover);
    }
    painter.drawPixmap(cover, artwork(cover.size()));
    painter.restore();

    if (m_showBadges) {
        QFont badgeFont = painter.font();
        badgeFont.setPixelSize(10);
        badgeFont.setBold(true);
        const QFontMetrics badgeMetrics(badgeFont);
        int leftX = cover.left() + 7;
        const int bottomY = cover.bottom() - 31;
        if (m_executableMissing) {
            const QString text = Vanta::tr("Missing");
            const QRect missingRect(leftX, bottomY, badgeMetrics.horizontalAdvance(text) + 14, 24);
            drawBadge(painter, missingRect, text, colors.danger, colors.dark ? colors.window : QColor(Qt::white));
            leftX = missingRect.right() + 4;
        }
        if (m_game.showsOnlineFix()) {
            // Icon-only, sharing the scan shield's contrast so the mark stays
            // readable over any cover art.
            const QRect fixRect(leftX, bottomY, 24, 24);
            painter.save();
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.terminal);
            painter.drawRoundedRect(fixRect, 7, 7);
            Icons::onlineFixIcon(Qt::white, 18).paint(&painter, fixRect.adjusted(3, 3, -3, -3));
            painter.restore();
        }
    }

    if (scanIsDetected(m_game.compatibility) || scanNeedsAttention(m_game.compatibility)) {
        const QColor indicator = scanNeedsAttention(m_game.compatibility) ? colors.warning : colors.success;
        const QRect indicatorRect(cover.right() - 31, cover.top() + 7, 24, 24);
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.terminal);
        painter.drawRoundedRect(indicatorRect, 7, 7);
        Icons::icon(scanNeedsAttention(m_game.compatibility) ? Glyph::Warning : Glyph::Shield,
                    indicator, 14).paint(&painter, indicatorRect.adjusted(5, 5, -5, -5));
        painter.restore();
    }

    if (m_running) {
        QFont font = painter.font();
        font.setPixelSize(10);
        font.setBold(true);
        const QFontMetrics runMetrics(font);
        const QString runText = Vanta::tr("Running");
        const int runWidth = qMin(cover.width() - 42, 20 + runMetrics.horizontalAdvance(runText) + 12);
        const QRect runRect(cover.left() + 7, cover.top() + 7, runWidth, 24);
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.terminal);
        painter.drawRoundedRect(runRect, 7, 7);
        painter.setBrush(colors.success);
        painter.drawEllipse(QPointF(runRect.left() + 12, runRect.center().y() + 1), 3.5, 3.5);
        painter.setFont(font);
        painter.setPen(Qt::white);
        const QRect textRect = runRect.adjusted(20, 0, -6, 0);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                         runMetrics.elidedText(runText, Qt::ElideRight, textRect.width()));
        painter.restore();
    }

    const QRect titleRect(12, cover.bottom() + 6, width() - 24, 20);
    QFont titleFont = font();
    titleFont.setWeight(QFont::DemiBold);
    titleFont.setPixelSize(13);
    painter.setFont(titleFont);
    painter.setPen(colors.text);
    const QString title = QFontMetrics(titleFont).elidedText(m_game.name, Qt::ElideRight, titleRect.width());
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, title);

    QFont metaFont = font();
    metaFont.setPixelSize(12);
    painter.setFont(metaFont);
    painter.setPen(colors.muted);
    const QRect metaRect = titleRect.translated(0, 18);
    const QString runner = runnerDisplayName(m_game.runner);
    painter.drawText(metaRect, Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(metaFont).elidedText(runner, Qt::ElideRight, metaRect.width()));

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(m_selected || keyboardFocus ? colors.accent :
                       (m_hoverProgress > 0 ? colors.borderStrong : colors.border),
                       m_selected || keyboardFocus ? 2 : 1));
    painter.drawPath(outline);
    if (keyboardFocus) {
        painter.setPen(QPen(colors.text, 1, Qt::DashLine));
        painter.drawRoundedRect(backgroundRect.adjusted(3, 3, -3, -3), 7, 7);
    }
}
