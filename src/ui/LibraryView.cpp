#include "LibraryView.h"
#include "Common.h"
#include "GameGridView.h"
#include "GameListView.h"
#include "I18n.h"
#include "IconFactory.h"
#include "ThemeManager.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

LibraryView::LibraryView(ThemeManager *theme, QWidget *parent)
    : QWidget(parent)
    , m_theme(theme)
{
    setObjectName(QStringLiteral("libraryView"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("libraryStack"));
    root->addWidget(m_stack, 1);

    m_grid = new GameGridView(theme, m_stack);
    m_list = new GameListView(theme, m_stack);
    m_stack->addWidget(m_grid);
    m_stack->addWidget(m_list);

    m_emptyPage = new QWidget(m_stack);
    m_emptyPage->setObjectName(QStringLiteral("libraryEmptyPage"));
    auto *emptyLayout = new QVBoxLayout(m_emptyPage);
    emptyLayout->setContentsMargins(24, 24, 24, 24);
    emptyLayout->setSpacing(12);
    emptyLayout->addStretch(1);

    m_emptyIcon = new QLabel(m_emptyPage);
    m_emptyIcon->setObjectName(QStringLiteral("libraryEmptyIcon"));
    m_emptyIcon->setAlignment(Qt::AlignCenter);
    m_emptyIcon->setFixedSize(44, 44);
    emptyLayout->addWidget(m_emptyIcon, 0, Qt::AlignHCenter);

    m_emptyTitle = new QLabel(m_emptyPage);
    QFont titleFont = m_emptyTitle->font();
    titleFont.setPixelSize(21);
    titleFont.setWeight(QFont::DemiBold);
    m_emptyTitle->setFont(titleFont);
    m_emptyTitle->setWordWrap(true);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    emptyLayout->addWidget(m_emptyTitle);

    m_emptyMessage = new QLabel(m_emptyPage);
    m_emptyMessage->setProperty("class", QStringLiteral("muted"));
    m_emptyMessage->setWordWrap(true);
    m_emptyMessage->setAlignment(Qt::AlignCenter);
    m_emptyMessage->setMaximumWidth(420);
    emptyLayout->addWidget(m_emptyMessage, 0, Qt::AlignHCenter);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);
    m_emptyButton = new QPushButton(m_emptyPage);
    m_emptyButton->setObjectName(QStringLiteral("libraryEmptyAction"));
    m_emptyButton->setCursor(Qt::PointingHandCursor);
    actions->addWidget(m_emptyButton);
    m_importButton = new QPushButton(m_emptyPage);
    m_importButton->setObjectName(QStringLiteral("libraryEmptyAction"));
    m_importButton->setProperty("flat", true);
    m_importButton->setCursor(Qt::PointingHandCursor);
    actions->addWidget(m_importButton);
    actions->addStretch(1);
    emptyLayout->addSpacing(4);
    emptyLayout->addLayout(actions);
    emptyLayout->addStretch(1);
    m_stack->addWidget(m_emptyPage);

    connect(m_grid, &GameGridView::gameSelected, this, [this](const QString &id) {
        m_selectedId = id;
        m_list->setSelectedGame(id);
        emit gameSelected(id);
    });
    connect(m_grid, &GameGridView::gameActivated, this, &LibraryView::gameActivated);
    connect(m_grid, &GameGridView::contextMenuRequested, this, &LibraryView::contextMenuRequested);
    connect(m_list, &GameListView::gameSelected, this, [this](const QString &id) {
        m_selectedId = id;
        m_grid->setSelectedGame(id);
        emit gameSelected(id);
    });
    connect(m_list, &GameListView::gameActivated, this, &LibraryView::gameActivated);
    connect(m_list, &GameListView::contextMenuRequested, this, &LibraryView::contextMenuRequested);
    connect(m_emptyButton, &QPushButton::clicked, this, [this] {
        if (m_emptyOffersAdd)
            emit addRequested();
        else
            emit clearFiltersRequested();
    });

    connect(m_importButton, &QPushButton::clicked, this, &LibraryView::importRequested);
    showEmptyState(Vanta::tr("No games yet"),
                   Vanta::tr("Add a game from a folder or executable on this computer."), true);
    refreshTheme();
}

void LibraryView::setGames(const QList<Game> &games)
{
    m_games = games;
    m_gridDirty = true;
    m_listDirty = true;
    updatePage();
}

void LibraryView::setViewMode(ViewMode mode)
{
    m_viewMode = mode;
    updatePage();
}

void LibraryView::setCoverSize(CoverSize size)
{
    m_grid->setCoverSize(size);
}

void LibraryView::setShowBadges(bool show)
{
    m_grid->setShowBadges(show);
}

void LibraryView::setAnimationsEnabled(bool enabled)
{
    m_grid->setAnimationsEnabled(enabled);
}

void LibraryView::setSelectedGame(const QString &gameId)
{
    m_selectedId = gameId;
    m_grid->setSelectedGame(gameId);
    m_list->setSelectedGame(gameId);
}

void LibraryView::setRunningGames(const QStringList &gameIds)
{
    m_grid->setRunningGames(gameIds);
    m_list->setRunningGames(gameIds);
}

void LibraryView::showEmptyState(const QString &title, const QString &message, bool offerAdd)
{
    m_emptyTitle->setText(title);
    m_emptyMessage->setText(message);
    m_emptyOffersAdd = offerAdd;
    m_importButton->setVisible(offerAdd);
    m_importButton->setText(Vanta::tr("Import library"));
    m_emptyButton->setText(offerAdd ? Vanta::tr("Add game") : Vanta::tr("Clear filters"));
    m_emptyButton->setProperty("primary", offerAdd);
    m_emptyButton->style()->unpolish(m_emptyButton);
    m_emptyButton->style()->polish(m_emptyButton);
    refreshEmptyIcons();
    updatePage();
}

void LibraryView::refreshTheme()
{
    m_grid->refreshTheme();
    if (!m_listDirty)
        m_list->refreshTheme();
    refreshEmptyIcons();
}

void LibraryView::refreshEmptyIcons()
{
    if (!m_theme)
        return;
    const ThemeColors &colors = m_theme->colors();
    const Glyph glyph = m_emptyOffersAdd ? Glyph::Grid : Glyph::Search;
    const QColor iconColor = m_emptyOffersAdd
        ? (colors.dark ? colors.accentHover : colors.accent) : colors.muted;
    m_emptyIcon->setPixmap(Icons::icon(glyph, iconColor, 24).pixmap(QSize(24, 24), devicePixelRatioF()));
    Icons::setButtonIcon(m_emptyButton, m_emptyOffersAdd ? Glyph::Plus : Glyph::Close,
                         m_emptyOffersAdd ? QColor(Qt::white) : colors.text, 16);
}

void LibraryView::retranslate()
{
    m_list->retranslate();
}

void LibraryView::updatePage()
{
    if (m_games.isEmpty()) {
        UiMotion::crossFade(m_stack, m_stack->indexOf(m_emptyPage), m_theme);
        return;
    }
    if (m_viewMode == ViewMode::List) {
        if (m_listDirty) {
            m_list->setGames(m_games);
            m_list->setSelectedGame(m_selectedId);
            m_listDirty = false;
        }
        UiMotion::crossFade(m_stack, m_stack->indexOf(m_list), m_theme);
    } else {
        if (m_gridDirty) {
            m_grid->setGames(m_games);
            m_grid->setSelectedGame(m_selectedId);
            m_gridDirty = false;
        }
        UiMotion::crossFade(m_stack, m_stack->indexOf(m_grid), m_theme);
    }
}
