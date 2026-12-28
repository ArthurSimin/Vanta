#include "BigPictureView.h"

#include "I18n.h"
#include "IconFactory.h"
#include "ThemeManager.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <QWheelEvent>

namespace {
constexpr int kMaxCachedCovers = 120;
constexpr int kWheelStep = 120;
}

BigPictureView::BigPictureView(ThemeManager *theme, QWidget *parent)
    : QWidget(parent)
    , m_theme(theme)
{
    setObjectName(QStringLiteral("bigPictureView"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(Vanta::tr("Big picture"));
    m_scrollAnimation = new QVariantAnimation(this);
    m_scrollAnimation->setDuration(180);
    m_scrollAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_scrollAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_scroll = value.toReal();
        update();
    });
    connect(m_theme, &ThemeManager::themeChanged, this, [this] { update(); });
    parent->installEventFilter(this);
    setGeometry(parent->rect());
    hide();
}

const QList<Game> &BigPictureView::games() const
{
    static const QList<Game> none;
    return m_tab >= 0 && m_tab < m_tabs.size() ? m_tabs.at(m_tab).games : none;
}

QString BigPictureView::currentGameId() const
{
    return m_index >= 0 && m_index < games().size() ? games().at(m_index).id : QString();
}

void BigPictureView::setTabs(const QList<Tab> &tabs)
{
    const QString gameId = currentGameId();
    const QString tabId = m_tab < m_tabs.size() ? m_tabs.at(m_tab).id : QString();
    m_tabs = tabs;
    m_tab = 0;
    for (int index = 0; index < m_tabs.size(); ++index) {
        if (m_tabs.at(index).id == tabId)
            m_tab = index;
    }
    int selected = -1;
    for (int index = 0; index < games().size(); ++index) {
        if (games().at(index).id == gameId)
            selected = index;
    }
    // A game that left the tab, such as a removed favorite, hands the
    // highlight to its neighbour rather than to the start of the list.
    m_index = selected >= 0 ? selected : qBound(0, m_index, qMax(0, int(games().size()) - 1));
    scrollToSelection(false);
    update();
}

void BigPictureView::setRunningGames(const QStringList &ids)
{
    m_running = QSet<QString>(ids.cbegin(), ids.cend());
    update();
}

void BigPictureView::setControllerConnected(bool connected)
{
    m_controller = connected;
    update();
}

void BigPictureView::setMessage(const QString &message)
{
    if (message == m_message)
        return;
    m_message = message;
    update();
}

BigPictureView::Metrics BigPictureView::metrics() const
{
    Metrics m;
    // Everything scales with the height: a television is read from a distance,
    // whatever its resolution is.
    const int unit = qBound(12, height() / 45, 48);
    m.margin = unit * 2;
    m.headerHeight = unit * 5;
    m.footerHeight = unit * 5;
    m.gap = unit;
    const int available = qMax(1, width() - 2 * m.margin);
    const int wanted = unit * 9;
    m.columns = qMax(2, (available + m.gap) / (wanted + m.gap));
    const int tileWidth = qMax(40, (available - (m.columns - 1) * m.gap) / m.columns);
    m.tile = QSize(tileWidth, tileWidth * 3 / 2);
    return m;
}

QRect BigPictureView::gridArea(const Metrics &m) const
{
    return QRect(0, m.headerHeight, width(), qMax(0, height() - m.headerHeight - m.footerHeight));
}

QRect BigPictureView::tileRect(const Metrics &m, int index) const
{
    const int column = index % m.columns;
    const int row = index / m.columns;
    const int x = m.margin + column * (m.tile.width() + m.gap);
    const int y = m.headerHeight + m.gap + row * (m.tile.height() + m.gap) - qRound(m_scroll);
    return QRect(QPoint(x, y), m.tile);
}

int BigPictureView::maximumScroll(const Metrics &m) const
{
    const int rows = (int(games().size()) + m.columns - 1) / m.columns;
    const int content = m.gap + rows * (m.tile.height() + m.gap);
    return qMax(0, content - gridArea(m).height());
}

void BigPictureView::scrollToSelection(bool animate)
{
    const Metrics m = metrics();
    const int row = m_index / m.columns;
    const int top = row * (m.tile.height() + m.gap);
    const int bottom = top + m.tile.height() + 2 * m.gap;
    const int area = gridArea(m).height();
    m_scrollAnimation->stop();
    qreal target = m_scroll;
    // A tile taller than the area is aligned to its top.
    if (bottom - target > area)
        target = bottom - area;
    if (top < target)
        target = top;
    target = qBound<qreal>(0, target, maximumScroll(m));
    if (!animate || !m_theme->animationsEnabled()) {
        m_scroll = target;
        update();
        return;
    }
    m_scrollAnimation->setStartValue(m_scroll);
    m_scrollAnimation->setEndValue(target);
    m_scrollAnimation->start();
}

void BigPictureView::select(int index)
{
    if (index < 0 || index >= games().size() || index == m_index)
        return;
    m_index = index;
    setAccessibleDescription(games().at(index).name);
    scrollToSelection(true);
    update();
}

void BigPictureView::selectTab(int index)
{
    if (m_tabs.isEmpty())
        return;
    m_tab = (index + int(m_tabs.size())) % int(m_tabs.size());
    m_index = 0;
    m_scroll = 0;
    scrollToSelection(false);
    update();
}

void BigPictureView::handleAction(GamepadAction action)
{
    const int columns = metrics().columns;
    const int last = int(games().size()) - 1;
    switch (action) {
    case GamepadAction::Left:
        select(m_index - 1);
        break;
    case GamepadAction::Right:
        select(m_index + 1);
        break;
    case GamepadAction::Up:
        select(m_index - columns);
        break;
    case GamepadAction::Down:
        // The last row may be shorter than the one above it.
        if (m_index / columns < last / columns)
            select(qMin(m_index + columns, last));
        break;
    case GamepadAction::PreviousTab:
        selectTab(m_tab - 1);
        break;
    case GamepadAction::NextTab:
        selectTab(m_tab + 1);
        break;
    case GamepadAction::Accept:
        if (!currentGameId().isEmpty())
            emit activated(currentGameId());
        break;
    case GamepadAction::Favorite:
        if (!currentGameId().isEmpty())
            emit favoriteRequested(currentGameId());
        break;
    case GamepadAction::Back:
        emit exitRequested();
        break;
    }
}

void BigPictureView::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Left: handleAction(GamepadAction::Left); break;
    case Qt::Key_Right: handleAction(GamepadAction::Right); break;
    case Qt::Key_Up: handleAction(GamepadAction::Up); break;
    case Qt::Key_Down: handleAction(GamepadAction::Down); break;
    case Qt::Key_PageUp:
    case Qt::Key_Backtab: handleAction(GamepadAction::PreviousTab); break;
    case Qt::Key_PageDown:
    case Qt::Key_Tab: handleAction(GamepadAction::NextTab); break;
    case Qt::Key_Home: select(0); break;
    case Qt::Key_End: select(int(games().size()) - 1); break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        // Holding the key must not start the game over and over.
        if (!event->isAutoRepeat())
            handleAction(GamepadAction::Accept);
        break;
    case Qt::Key_F:
        if (!event->isAutoRepeat())
            handleAction(GamepadAction::Favorite);
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace: handleAction(GamepadAction::Back); break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}

bool BigPictureView::focusNextPrevChild(bool next)
{
    Q_UNUSED(next);
    return false;
}

int BigPictureView::tileAt(const QPoint &position) const
{
    const Metrics m = metrics();
    if (!gridArea(m).contains(position))
        return -1;
    for (int index = 0; index < games().size(); ++index) {
        if (tileRect(m, index).contains(position))
            return index;
    }
    return -1;
}

void BigPictureView::mousePressEvent(QMouseEvent *event)
{
    event->accept();
    if (event->button() != Qt::LeftButton)
        return;
    const QPoint position = event->position().toPoint();
    const QList<QRect> tabs = tabRects(metrics());
    for (int index = 0; index < tabs.size(); ++index) {
        if (tabs.at(index).contains(position)) {
            selectTab(index);
            return;
        }
    }
    select(tileAt(position));
}

void BigPictureView::mouseDoubleClickEvent(QMouseEvent *event)
{
    event->accept();
    const int index = tileAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && index >= 0 && index == m_index)
        handleAction(GamepadAction::Accept);
}

void BigPictureView::wheelEvent(QWheelEvent *event)
{
    event->accept();
    // Touchpads send many small steps.
    m_wheelRemainder += event->angleDelta().y();
    while (qAbs(m_wheelRemainder) >= kWheelStep) {
        const bool up = m_wheelRemainder > 0;
        m_wheelRemainder += up ? -kWheelStep : kWheelStep;
        handleAction(up ? GamepadAction::Up : GamepadAction::Down);
    }
}

void BigPictureView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_artwork.clear();
    scrollToSelection(false);
}

bool BigPictureView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(watched, event);
}

QPixmap BigPictureView::artwork(const Game &game, const QSize &size)
{
    const QString key = game.id + QLatin1Char('|') + game.coverPath + QLatin1Char('|') + game.name;
    const auto cached = m_artwork.constFind(key);
    if (cached != m_artwork.constEnd())
        return *cached;
    const qreal ratio = devicePixelRatioF();
    const QSize pixels = size * ratio;
    QPixmap pixmap;
    if (!game.coverPath.isEmpty())
        pixmap = Icons::coverPixmap(game.coverPath, pixels);
    if (pixmap.isNull())
        pixmap = Icons::placeholderCover(pixels, initialsForGame(game.name),
                                         gameFallbackColor(game.fallbackColorIndex()));
    pixmap.setDevicePixelRatio(ratio);
    if (m_artwork.size() >= kMaxCachedCovers)
        m_artwork.clear();
    m_artwork.insert(key, pixmap);
    return pixmap;
}

QFont BigPictureView::scaledFont(int pixelSize, bool strong) const
{
    QFont scaled = font();
    scaled.setPixelSize(qMax(11, pixelSize));
    scaled.setWeight(strong ? QFont::DemiBold : QFont::Normal);
    return scaled;
}

QList<QRect> BigPictureView::tabRects(const Metrics &m) const
{
    const QFontMetrics text(scaledFont(m.gap * 6 / 5, true));
    const int height = m.gap * 5 / 2;
    QList<QRect> rects;
    int x = m.margin;
    int selectedLeft = 0;
    int selectedRight = 0;
    for (int index = 0; index < m_tabs.size(); ++index) {
        const int width = text.horizontalAdvance(m_tabs.at(index).title) + m.gap * 2;
        rects.append(QRect(x, (m.headerHeight - height) / 2, width, height));
        if (index == m_tab) {
            selectedLeft = x;
            selectedRight = x + width;
        }
        x += width + m.gap / 2;
    }
    // Many categories do not fit; the row slides so the current one does.
    const int overflow = selectedRight - (width() - m.margin);
    if (overflow > 0) {
        const int shift = qMin(overflow, selectedLeft - m.margin);
        for (QRect &rect : rects)
            rect.translate(-shift, 0);
    }
    return rects;
}

void BigPictureView::drawHeader(QPainter &painter, const Metrics &m)
{
    const ThemeColors &colors = m_theme->colors();
    painter.fillRect(QRect(0, 0, width(), m.headerHeight), colors.window);
    painter.setFont(scaledFont(m.gap * 6 / 5, true));
    const QList<QRect> rects = tabRects(m);
    for (int index = 0; index < rects.size(); ++index) {
        const QRect &rect = rects.at(index);
        if (index == m_tab) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.accentSoft);
            painter.drawRoundedRect(rect, 14, 14);
        }
        painter.setPen(index == m_tab ? colors.text : colors.muted);
        painter.drawText(rect, Qt::AlignCenter, m_tabs.at(index).title);
    }
}

void BigPictureView::drawFooter(QPainter &painter, const Metrics &m)
{
    const ThemeColors &colors = m_theme->colors();
    const QRect area(0, height() - m.footerHeight, width(), m.footerHeight);
    painter.fillRect(area, colors.window);
    painter.fillRect(QRect(0, area.top(), width(), 1), colors.border);
    const QRect content = area.adjusted(m.margin, m.gap / 2, -m.margin, -m.gap / 2);

    const bool running = m_running.contains(currentGameId());
    const QString hints = m_controller
        ? (running ? Vanta::tr("A Stop   B Leave   X or Y Favorite   LB/RB Switch list")
                   : Vanta::tr("A Play   B Leave   X or Y Favorite   LB/RB Switch list"))
        : (running ? Vanta::tr("Enter Stop   Esc Leave   F Favorite   Tab Switch list")
                   : Vanta::tr("Enter Play   Esc Leave   F Favorite   Tab Switch list"));
    painter.setFont(scaledFont(m.gap));
    const int hintWidth = painter.fontMetrics().horizontalAdvance(hints);
    painter.setPen(colors.muted);
    painter.drawText(content, Qt::AlignRight | Qt::AlignVCenter, hints);

    if (currentGameId().isEmpty())
        return;
    const Game &game = games().at(m_index);
    const QRect text = content.adjusted(0, 0, -hintWidth - m.gap, 0);
    painter.setFont(scaledFont(m.gap * 8 / 5, true));
    painter.setPen(colors.text);
    painter.drawText(text, Qt::AlignLeft | Qt::AlignTop,
                     painter.fontMetrics().elidedText(game.name, Qt::ElideRight, text.width()));
    QStringList details;
    if (running)
        details.append(Vanta::tr("Running"));
    details.append(formatPlaytime(game.playtimeSeconds));
    details.append(runnerDisplayName(game.runner));
    if (game.favorite)
        details.append(Vanta::tr("Favorite"));
    painter.setFont(scaledFont(m.gap));
    if (!m_message.isEmpty())
        details = QStringList{m_message.simplified()};
    painter.setPen(running && m_message.isEmpty() ? colors.success : colors.muted);
    painter.drawText(text, Qt::AlignLeft | Qt::AlignBottom,
                     painter.fontMetrics().elidedText(details.join(QStringLiteral("  ·  ")),
                                                      Qt::ElideRight, text.width()));
}

void BigPictureView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const ThemeColors &colors = m_theme->colors();
    const Metrics m = metrics();
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), colors.window);

    const QRect area = gridArea(m);
    if (games().isEmpty()) {
        painter.setPen(colors.muted);
        painter.setFont(scaledFont(m.gap * 6 / 5));
        painter.drawText(area, Qt::AlignCenter, Vanta::tr("No games in this list."));
    }
    painter.save();
    painter.setClipRect(area);
    for (int index = 0; index < games().size(); ++index) {
        const QRect tile = tileRect(m, index);
        if (!tile.adjusted(-m.gap, -m.gap, m.gap, m.gap).intersects(area))
            continue;
        const Game &game = games().at(index);
        QPainterPath shape;
        shape.addRoundedRect(tile, 12, 12);
        painter.save();
        painter.setClipPath(shape, Qt::IntersectClip);
        painter.drawPixmap(tile, artwork(game, m.tile));
        painter.restore();
        if (m_running.contains(game.id)) {
            const int dot = m.gap * 4 / 5;
            painter.setPen(QPen(colors.window, 3));
            painter.setBrush(colors.success);
            painter.drawEllipse(QRect(tile.right() - dot * 3 / 2, tile.top() + dot / 2, dot, dot));
        }
        if (index == m_index) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(colors.accent, qMax(4, m.gap / 4)));
            const int grow = qMax(3, m.gap / 5);
            painter.drawRoundedRect(tile.adjusted(-grow, -grow, grow, grow), 14, 14);
        }
    }
    painter.restore();
    drawHeader(painter, m);
    drawFooter(painter, m);
}
