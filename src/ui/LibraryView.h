#pragma once

#include "Game.h"

#include <QList>
#include <QStringList>
#include <QWidget>

class QLabel;
class QPushButton;
class QStackedWidget;
class ThemeManager;
class GameGridView;
class GameListView;

class LibraryView : public QWidget
{
    Q_OBJECT

public:
    explicit LibraryView(ThemeManager *theme, QWidget *parent = nullptr);

    void setGames(const QList<Game> &games);
    void setViewMode(ViewMode mode);
    void setCoverSize(CoverSize size);
    void setShowBadges(bool show);
    void setAnimationsEnabled(bool enabled);
    void setSelectedGame(const QString &gameId);
    void setRunningGames(const QStringList &gameIds);
    void showEmptyState(const QString &title, const QString &message, bool offerAdd);
    void refreshTheme();
    // Re-applies translated text owned by the view itself. The empty-state text
    // comes from the caller, which is expected to refresh it too.
    void retranslate();

    QString selectedGameId() const { return m_selectedId; }
    ViewMode viewMode() const { return m_viewMode; }

signals:
    void gameSelected(const QString &gameId);
    void gameActivated(const QString &gameId);
    void contextMenuRequested(const QString &gameId, const QPoint &globalPosition);
    void addRequested();
    void importRequested();
    void clearFiltersRequested();

private:
    void updatePage();
    void refreshEmptyIcons();

    ThemeManager *m_theme = nullptr;
    QStackedWidget *m_stack = nullptr;
    GameGridView *m_grid = nullptr;
    GameListView *m_list = nullptr;
    QWidget *m_emptyPage = nullptr;
    QLabel *m_emptyIcon = nullptr;
    QLabel *m_emptyTitle = nullptr;
    QLabel *m_emptyMessage = nullptr;
    QPushButton *m_emptyButton = nullptr;
    QPushButton *m_importButton = nullptr;
    QList<Game> m_games;
    bool m_gridDirty = true;
    bool m_listDirty = true;
    QString m_selectedId;
    ViewMode m_viewMode = ViewMode::Grid;
    bool m_emptyOffersAdd = true;
};
