#pragma once

#include "Game.h"
#include "Gamepad.h"

#include <QHash>
#include <QList>
#include <QPixmap>
#include <QSet>
#include <QWidget>

class QVariantAnimation;
class ThemeManager;

// Full-window library for a television or a handheld: large covers, one
// highlighted game, and everything reachable from a controller or the arrow
// keys. It covers the normal window and reports what the user wants; launching
// stays with MainWindow.
class BigPictureView : public QWidget
{
    Q_OBJECT

public:
    struct Tab
    {
        QString id;
        QString title;
        QList<Game> games;
    };

    explicit BigPictureView(ThemeManager *theme, QWidget *parent);

    // Keeps the current tab and game when they still exist.
    void setTabs(const QList<Tab> &tabs);
    void setRunningGames(const QStringList &ids);
    void setControllerConnected(bool connected);
    // The status line of the window underneath, which is covered here.
    void setMessage(const QString &message);
    void handleAction(GamepadAction action);
    QString currentGameId() const;

signals:
    void activated(const QString &gameId);
    void favoriteRequested(const QString &gameId);
    void exitRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    // Tab would move the focus to the covered window behind this one.
    bool focusNextPrevChild(bool next) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Metrics
    {
        int margin = 0;
        int headerHeight = 0;
        int footerHeight = 0;
        int columns = 1;
        int gap = 0;
        QSize tile;
    };

    Metrics metrics() const;
    const QList<Game> &games() const;
    QRect gridArea(const Metrics &m) const;
    QRect tileRect(const Metrics &m, int index) const;
    QList<QRect> tabRects(const Metrics &m) const;
    int tileAt(const QPoint &position) const;
    void select(int index);
    void selectTab(int index);
    void scrollToSelection(bool animate);
    int maximumScroll(const Metrics &m) const;
    QPixmap artwork(const Game &game, const QSize &size);
    QFont scaledFont(int pixelSize, bool strong = false) const;
    void drawHeader(QPainter &painter, const Metrics &m);
    void drawFooter(QPainter &painter, const Metrics &m);

    ThemeManager *m_theme = nullptr;
    QList<Tab> m_tabs;
    int m_tab = 0;
    int m_index = 0;
    qreal m_scroll = 0.0;
    QSet<QString> m_running;
    bool m_controller = false;
    QString m_message;
    int m_wheelRemainder = 0;
    QHash<QString, QPixmap> m_artwork;
    QVariantAnimation *m_scrollAnimation = nullptr;
};
