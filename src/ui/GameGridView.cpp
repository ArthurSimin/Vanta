#include "GameGridView.h"
#include "GameCard.h"
#include "ThemeManager.h"

#include <QGridLayout>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTimer>

#include <utility>

namespace {
constexpr int kGutter = 24;
constexpr int kCardGap = 16;

int preferredCardWidth(CoverSize size)
{
    switch (size) {
    case CoverSize::Small: return 170;
    case CoverSize::Large: return 240;
    case CoverSize::Medium: return 200;
    }
    return 200;
}
}

GameGridView::GameGridView(ThemeManager *theme, QWidget *parent)
    : QScrollArea(parent)
    , m_theme(theme)
{
    setObjectName(QStringLiteral("gameGridScroll"));
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setFocusPolicy(Qt::NoFocus);

    m_content = new QWidget(this);
    m_content->setObjectName(QStringLiteral("gridContent"));
    m_grid = new QGridLayout(m_content);
    m_grid->setContentsMargins(kGutter, kGutter, kGutter, kGutter);
    m_grid->setHorizontalSpacing(kCardGap);
    m_grid->setVerticalSpacing(kCardGap);
    m_grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    setWidget(m_content);
    viewport()->setAutoFillBackground(false);
}

void GameGridView::setGames(const QList<Game> &games)
{
    // A refresh that leaves the library order unchanged — editing a game, a
    // scan updating its metadata, toggling a favourite — must not throw the
    // user back to the top. A genuinely different list (a filter, a search, an
    // add or a remove) still starts at the top.
    QStringList order;
    order.reserve(games.size());
    for (const Game &game : games)
        order.append(game.id);
    const bool sameOrder = order == m_order;
    // A queued restore may not have run yet: a filter change and the
    // settingsChanged it triggers both call back here in the same turn of the
    // event loop. Its offset is the baseline then, because the scrollbar still
    // holds the value that restore is about to replace.
    const int baseline = m_pendingScroll >= 0 ? m_pendingScroll : verticalScrollBar()->value();
    m_order = order;

    if (sameOrder) {
        for (qsizetype i = 0; i < games.size(); ++i)
            m_orderedCards.at(i)->setGame(games.at(i));
        return;
    }

    auto previousCards = std::move(m_cards);
    m_cards.clear();
    m_orderedCards.clear();
    m_orderedCards.reserve(games.size());
    for (const Game &game : games) {
        GameCard *card = previousCards.take(game.id);
        if (!card)
            card = createCard();
        card->setGame(game);
        card->setSelectedState(game.id == m_selectedId);
        card->setRunning(m_runningIds.contains(game.id));
        m_cards.insert(game.id, card);
        if (!m_orderedCards.isEmpty())
            QWidget::setTabOrder(m_orderedCards.last(), card);
        m_orderedCards.append(card);
    }
    for (GameCard *card : previousCards) {
        m_grid->removeWidget(card);
        card->hide();
        card->deleteLater();
    }
    relayout(true);
    // relayout() posts a layout request, so the scroll range is only final on
    // the next turn of the event loop; restoring the offset immediately could
    // clamp against a stale maximum. At most one restore is queued, and it
    // reads the stored target when it runs so a later refresh can still correct
    // it.
    m_pendingScroll = sameOrder ? baseline : 0;
    if (!m_restoreScheduled) {
        m_restoreScheduled = true;
        QTimer::singleShot(0, this, [this] {
            m_restoreScheduled = false;
            const int target = m_pendingScroll;
            m_pendingScroll = -1;
            if (target >= 0)
                verticalScrollBar()->setValue(target);
        });
    }
}

GameCard *GameGridView::createCard()
{
    auto *card = new GameCard(m_theme, m_content);
    card->setShowBadges(m_showBadges);
    card->setAnimationsEnabled(m_animations);
    connect(card, &GameCard::clicked, this, [this, card] {
        setSelectedGame(card->game().id);
        emit gameSelected(card->game().id);
    });
    connect(card, &GameCard::activated, this, &GameGridView::gameActivated);
    connect(card, &GameCard::keyboardActivated, this, &GameGridView::gameActivated);
    connect(card, &GameCard::focusMoveRequested, this, &GameGridView::moveFocus);
    connect(card, &GameCard::contextMenuRequested, this, &GameGridView::contextMenuRequested);
    return card;
}

void GameGridView::setSelectedGame(const QString &gameId)
{
    if (m_selectedId == gameId)
        return;
    if (auto *previous = m_cards.value(m_selectedId))
        previous->setSelectedState(false);
    m_selectedId = gameId;
    if (auto *current = m_cards.value(gameId))
        current->setSelectedState(true);
}

// Moves keyboard focus between cards and keeps the selection in step, so the
// detail strip follows the highlight instead of pointing at another game.
void GameGridView::moveFocus(const QString &gameId, int key)
{
    if (m_orderedCards.isEmpty())
        return;
    int index = -1;
    for (int i = 0; i < m_orderedCards.size(); ++i) {
        if (m_orderedCards.at(i)->game().id == gameId) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return;

    const int columns = qMax(1, m_columns);
    int target = index;
    switch (key) {
    case Qt::Key_Left:
        target = index - 1;
        break;
    case Qt::Key_Right:
        target = index + 1;
        break;
    case Qt::Key_Up:
        target = index - columns;
        break;
    case Qt::Key_Down:
        target = index + columns;
        break;
    case Qt::Key_Home:
        target = 0;
        break;
    case Qt::Key_End:
        target = m_orderedCards.size() - 1;
        break;
    default:
        return;
    }
    target = qBound(0, target, m_orderedCards.size() - 1);
    GameCard *card = m_orderedCards.at(target);
    if (!card)
        return;
    setSelectedGame(card->game().id);
    ensureWidgetVisible(card, 20, 20);
    card->setFocus(Qt::ShortcutFocusReason);
    emit gameSelected(m_selectedId);
}

void GameGridView::setRunningGames(const QStringList &gameIds)
{
    m_runningIds = gameIds;
    for (auto it = m_cards.begin(); it != m_cards.end(); ++it)
        it.value()->setRunning(gameIds.contains(it.key()));
}

void GameGridView::setCoverSize(CoverSize size)
{
    if (m_coverSize == size)
        return;
    m_coverSize = size;
    relayout();
}

void GameGridView::setShowBadges(bool show)
{
    m_showBadges = show;
    for (GameCard *card : m_cards)
        card->setShowBadges(show);
}

void GameGridView::setAnimationsEnabled(bool enabled)
{
    m_animations = enabled;
    for (GameCard *card : m_cards)
        card->setAnimationsEnabled(enabled);
}

void GameGridView::refreshTheme()
{
    for (GameCard *card : m_cards)
        card->refreshTheme();
}

void GameGridView::relayout(bool force)
{
    if (!m_grid || m_cards.isEmpty()) {
        if (m_grid)
            m_content->setMinimumHeight(0);
        return;
    }
    // Budget for the scrollbar even when hidden so its appearance cannot
    // change the cover size and force it to hide again.
    const int usableWidth = maximumViewportSize().width() - verticalScrollBar()->sizeHint().width();
    const int available = qMax(8, usableWidth - 2 * kGutter);
    const int columns = qMax(1, (available + kCardGap) / (preferredCardWidth(m_coverSize) + kCardGap));
    const int cardWidth = (available + kCardGap) / columns - kCardGap;
    const bool placeCards = force || m_columns != columns;
    if (!placeCards && m_cardWidth == cardWidth)
        return;

    m_columns = columns;
    m_cardWidth = cardWidth;
    const QSize cardSize = GameCard::sizeForWidth(cardWidth);
    for (qsizetype index = 0; index < m_orderedCards.size(); ++index) {
        GameCard *card = m_orderedCards.at(index);
        card->setFixedSize(cardSize);
        if (placeCards)
            m_grid->addWidget(card, index / columns, index % columns);
    }
    const int rows = (m_orderedCards.size() + columns - 1) / columns;
    const int height = 2 * kGutter + rows * cardSize.height() + qMax(0, rows - 1) * kCardGap;
    m_content->setMinimumHeight(height);
    m_content->updateGeometry();
}

void GameGridView::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    relayout();
}
