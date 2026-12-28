#include "Sidebar.h"
#include "I18n.h"
#include "IconFactory.h"
#include "ThemeManager.h"

#include <QAbstractButton>
#include <QDateTime>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QKeyEvent>
#include <QMap>
#include <QPainter>
#include <QPair>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace {
constexpr int kRowHeight = 32;
}

class SidebarItem : public QAbstractButton
{
public:
    SidebarItem(const QString &id, const QString &label, const QIcon &icon,
                const QIcon &selectedIcon, int count, ThemeManager *theme, QWidget *parent)
        : QAbstractButton(parent)
        , m_id(id)
        , m_label(label)
        , m_icon(icon)
        , m_selectedIcon(selectedIcon)
        , m_count(count)
        , m_theme(theme)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setCheckable(false);
        setToolTip(label);
        setAccessibleName(label);
        setFixedHeight(kRowHeight);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QString id() const { return m_id; }
    void setCount(int count)
    {
        if (m_count == count)
            return;
        m_count = count;
        update();
    }
    void setSelectedState(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        update();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            click();
            event->accept();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    QSize sizeHint() const override { return QSize(210, kRowHeight); }

protected:
    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        animateHover(1.0);
    }

    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        animateHover(0.0);
    }

    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const ThemeColors &colors = m_theme ? m_theme->colors() : ThemeColors();
        QRectF background = QRectF(rect()).adjusted(2.0, 1.0, -2.0, -1.0);

        if (m_selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.accentSoft);
        } else if (m_hoverProgress > 0.001) {
            QColor fill = colors.hover;
            fill.setAlphaF(fill.alphaF() * m_hoverProgress);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
        } else {
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::NoBrush);
        }
        if (isDown())
            painter.setBrush(colors.selection);
        if (hasFocus())
            painter.setPen(QPen(colors.accent, 1));
        painter.drawRoundedRect(background, 8, 8);

        if (m_selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.accent);
            painter.drawRoundedRect(QRectF(3.0, 10.0, 3.0, height() - 20.0), 1.5, 1.5);
        }

        const QRect iconRect(15, (height() - 18) / 2, 18, 18);
        const QIcon &icon = m_selected ? m_selectedIcon : m_icon;
        icon.paint(&painter, iconRect, Qt::AlignCenter);

        QFont labelFont = font();
        labelFont.setPixelSize(13);
        labelFont.setWeight(m_selected ? QFont::DemiBold : QFont::Normal);
        painter.setFont(labelFont);
        painter.setPen(colors.text);

        const QFontMetrics metrics(labelFont);
        QFont countFont = font();
        countFont.setPixelSize(12);
        const QString count = m_count >= 0 ? QString::number(m_count) : QString();
        const int countWidth = count.isEmpty() ? 0 : QFontMetrics(countFont).horizontalAdvance(count) + 12;
        const QRect textRect(40, 0, qMax(0, width() - 52 - countWidth), height());
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                         metrics.elidedText(m_label, Qt::ElideRight, textRect.width()));

        painter.setFont(countFont);
        painter.setPen(colors.muted);
        painter.drawText(rect().adjusted(0, 0, -12, 0), Qt::AlignVCenter | Qt::AlignRight, count);
    }

private:
    void animateHover(qreal target)
    {
        if (!m_theme || !m_theme->animationsEnabled()) {
            m_hoverProgress = target;
            update();
            return;
        }
        if (m_hoverAnimation) {
            m_hoverAnimation->stop();
            m_hoverAnimation->deleteLater();
            m_hoverAnimation = nullptr;
        }
        m_hoverAnimation = new QVariantAnimation(this);
        m_hoverAnimation->setDuration(130);
        m_hoverAnimation->setStartValue(m_hoverProgress);
        m_hoverAnimation->setEndValue(target);
        m_hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_hoverAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_hoverProgress = value.toReal();
            update();
        });
        connect(m_hoverAnimation, &QVariantAnimation::finished, this, [this] {
            if (m_hoverAnimation) {
                m_hoverAnimation->deleteLater();
                m_hoverAnimation = nullptr;
            }
        });
        m_hoverAnimation->start();
    }

    QString m_id;
    QString m_label;
    QIcon m_icon;
    QIcon m_selectedIcon;
    int m_count = 0;
    ThemeManager *m_theme = nullptr;
    bool m_selected = false;
    qreal m_hoverProgress = 0.0;
    QVariantAnimation *m_hoverAnimation = nullptr;
};

Sidebar::Sidebar(ThemeManager *theme, QWidget *parent)
    : QWidget(parent)
    , m_theme(theme)
{
    setObjectName(QStringLiteral("sidebarSurface"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("sidebarScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_content = new QWidget(m_scroll);
    m_content->setObjectName(QStringLiteral("sidebarContent"));
    m_groupsLayout = new QVBoxLayout(m_content);
    m_groupsLayout->setContentsMargins(10, 4, 10, 4);
    m_groupsLayout->setSpacing(1);
    m_scroll->setWidget(m_content);
    root->addWidget(m_scroll, 1);

    auto *footer = new QWidget(this);
    footer->setObjectName(QStringLiteral("sidebarFooter"));
    auto *footerLayout = new QVBoxLayout(footer);
    footerLayout->setContentsMargins(12, 8, 12, 14);
    footerLayout->setSpacing(2);

    auto *line = new QFrame(footer);
    line->setObjectName(QStringLiteral("separator"));
    line->setFixedHeight(1);
    footerLayout->addWidget(line);
    footerLayout->addSpacing(6);

    auto makeFooterButton = [footer, footerLayout](const QString &text) {
        auto *button = new QPushButton(text, footer);
        button->setProperty("sidebarFooter", true);
        button->setCursor(Qt::PointingHandCursor);
        button->setIconSize(QSize(16, 16));
        button->setFixedHeight(34);
        footerLayout->addWidget(button);
        return button;
    };
    m_settingsButton = makeFooterButton(Vanta::tr("Settings"));
    m_tutorialButton = makeFooterButton(Vanta::tr("Tutorial"));
    m_aboutButton = makeFooterButton(Vanta::tr("About"));
    m_targets.insert(QStringLiteral("footer.settings"), m_settingsButton);
    m_targets.insert(QStringLiteral("footer.tutorial"), m_tutorialButton);
    m_targets.insert(QStringLiteral("footer.about"), m_aboutButton);
    m_labels.insert(QStringLiteral("footer.settings"), Vanta::tr("Settings"));
    m_labels.insert(QStringLiteral("footer.tutorial"), Vanta::tr("Tutorial"));
    m_labels.insert(QStringLiteral("footer.about"), Vanta::tr("About"));

    root->addWidget(footer);

    connect(m_settingsButton, &QPushButton::clicked, this, &Sidebar::settingsRequested);
    connect(m_tutorialButton, &QPushButton::clicked, this, &Sidebar::tutorialRequested);
    connect(m_aboutButton, &QPushButton::clicked, this, &Sidebar::aboutRequested);

    refreshTheme();
    rebuild();
}

void Sidebar::setGames(const QList<Game> &games)
{
    m_games = games;
    rebuild();
}

void Sidebar::setCurrentItem(const QString &id)
{
    QString effective = id;
    if (effective.isEmpty() || !m_targets.contains(effective)
        || (effective.startsWith(QStringLiteral("footer.")))) {
        effective = QStringLiteral("library.games");
    }
    m_currentId = effective;
    for (SidebarItem *item : m_items)
        item->setSelectedState(item->id() == effective);
}

void Sidebar::setCollapsedGroups(const QJsonObject &collapsed)
{
    m_collapsed.clear();
    for (auto it = collapsed.constBegin(); it != collapsed.constEnd(); ++it)
        m_collapsed.insert(it.key(), it.value().toBool(false));
    for (auto it = m_groupRows.constBegin(); it != m_groupRows.constEnd(); ++it) {
        const bool hide = m_collapsed.value(it.key(), false);
        for (QWidget *row : it.value())
            row->setVisible(!hide);
    }
    updateGroupHeaders();
}

void Sidebar::refreshTheme()
{
    if (!m_theme)
        return;
    const ThemeColors &colors = m_theme->colors();
    Icons::setButtonIcon(m_settingsButton, Glyph::Settings, colors.muted, 16);
    Icons::setButtonIcon(m_tutorialButton, Glyph::Play, colors.muted, 16);
    Icons::setButtonIcon(m_aboutButton, Glyph::Info, colors.muted, 16);
    rebuild();
}

void Sidebar::retranslate()
{
    m_settingsButton->setText(Vanta::tr("Settings"));
    m_tutorialButton->setText(Vanta::tr("Tutorial"));
    m_aboutButton->setText(Vanta::tr("About"));
    m_labels.insert(QStringLiteral("footer.settings"), Vanta::tr("Settings"));
    m_labels.insert(QStringLiteral("footer.tutorial"), Vanta::tr("Tutorial"));
    m_labels.insert(QStringLiteral("footer.about"), Vanta::tr("About"));
    rebuild();
}

QString Sidebar::labelFor(const QString &id) const
{
    return m_labels.value(id, Vanta::tr("Library"));
}

QWidget *Sidebar::targetFor(const QString &id) const
{
    return m_targets.value(id, nullptr);
}

QJsonObject Sidebar::collapsedObject() const
{
    QJsonObject object;
    for (auto it = m_collapsed.constBegin(); it != m_collapsed.constEnd(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

void Sidebar::setGroupCollapsed(const QString &groupId, bool collapsed)
{
    if (m_collapsed.value(groupId, false) == collapsed)
        return;
    m_collapsed.insert(groupId, collapsed);
    for (QWidget *row : m_groupRows.value(groupId))
        row->setVisible(!collapsed);
    updateGroupHeaders();
    emit collapsedGroupsChanged(collapsedObject());
}

void Sidebar::updateGroupHeaders()
{
    if (!m_theme)
        return;
    const QColor color = m_theme->colors().muted;
    for (auto it = m_groupHeaders.constBegin(); it != m_groupHeaders.constEnd(); ++it) {
        const bool collapsed = m_collapsed.value(it.key(), false);
        it.value()->setIcon(Icons::icon(collapsed ? Glyph::ChevronRight : Glyph::ChevronDown, color, 14));
    }
}

void Sidebar::addGroup(const QString &id, const QString &title)
{
    auto *header = new QToolButton(m_content);
    header->setObjectName(QStringLiteral("sidebarGroupHeader"));
    header->setText(title);
    header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    header->setIconSize(QSize(14, 14));
    header->setCursor(Qt::PointingHandCursor);
    header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header->setFixedHeight(28);
    m_groupsLayout->addWidget(header);
    m_groupHeaders.insert(id, header);
    m_groupOrder.append(id);
    m_groupRows.insert(id, {});
    connect(header, &QToolButton::clicked, this, [this, id] {
        setGroupCollapsed(id, !m_collapsed.value(id, false));
    });
    m_targets.insert(QStringLiteral("group.") + id, header);
}

void Sidebar::addItem(const QString &groupId, const QString &id, const QString &label,
                      const QIcon &icon, const QIcon &selectedIcon, int count)
{
    auto *item = new SidebarItem(id, label, icon, selectedIcon, count, m_theme, m_content);
    item->setSelectedState(id == m_currentId);
    m_groupsLayout->addWidget(item);
    m_groupRows[groupId].append(item);
    m_items.append(item);
    m_targets.insert(id, item);
    m_labels.insert(id, label);
    connect(item, &QAbstractButton::clicked, this, [this, id] {
        setCurrentItem(id);
        emit filterSelected(id);
    });
    item->setVisible(!m_collapsed.value(groupId, false));
}

void Sidebar::rebuild()
{
    if (m_rebuilding)
        return;
    m_rebuilding = true;
    const int scrollValue = m_scroll->verticalScrollBar()->value();

    m_targets.clear();
    m_targets.insert(QStringLiteral("footer.settings"), m_settingsButton);
    m_targets.insert(QStringLiteral("footer.tutorial"), m_tutorialButton);
    m_targets.insert(QStringLiteral("footer.about"), m_aboutButton);
    m_items.clear();
    m_groupHeaders.clear();
    m_groupRows.clear();
    m_groupOrder.clear();
    while (QLayoutItem *item = m_groupsLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            delete widget;
        }
        delete item;
    }

    const ThemeColors &colors = m_theme ? m_theme->colors() : ThemeColors();
    const QColor muted = colors.muted;
    const QColor selected = colors.dark ? colors.accentHover : colors.accent;
    auto glyphIcons = [&](Glyph glyph) {
        return qMakePair(Icons::icon(glyph, muted, 18), Icons::icon(glyph, selected, 18));
    };
    const int recentlyThreshold = 30;

    struct RowSpec {
        QString id;
        QString label;
        QIcon icon;
        QIcon selectedIcon;
        int count = 0;
    };

    QMap<QString, QList<RowSpec>> sections;
    RowSpec allGames;
    allGames.id = QStringLiteral("library.games");
    allGames.label = Vanta::tr("All games");
    allGames.icon = glyphIcons(Glyph::Grid).first;
    allGames.selectedIcon = glyphIcons(Glyph::Grid).second;
    allGames.count = m_games.size();
    sections[QStringLiteral("library")].append(allGames);

    RowSpec favorites = allGames;
    favorites.id = QStringLiteral("library.favorites");
    favorites.label = Vanta::tr("Favorites");
    favorites.icon = glyphIcons(Glyph::Star).first;
    favorites.selectedIcon = glyphIcons(Glyph::Star).second;
    favorites.count = 0;
    for (const Game &game : m_games) {
        if (game.favorite)
            ++favorites.count;
    }
    sections[QStringLiteral("library")].append(favorites);

    RowSpec recent = favorites;
    recent.id = QStringLiteral("library.recent");
    recent.label = Vanta::tr("Recently played");
    recent.icon = glyphIcons(Glyph::Clock).first;
    recent.selectedIcon = glyphIcons(Glyph::Clock).second;
    recent.count = 0;
    const QDateTime threshold = QDateTime::currentDateTime().addDays(-recentlyThreshold);
    for (const Game &game : m_games) {
        if (game.lastPlayed.isValid() && game.lastPlayed >= threshold)
            ++recent.count;
    }
    sections[QStringLiteral("library")].append(recent);

    for (const QString &category : categoriesInUse(m_games)) {
        RowSpec row;
        row.id = QStringLiteral("category.") + category;
        row.label = category;
        row.icon = glyphIcons(Glyph::Folder).first;
        row.selectedIcon = glyphIcons(Glyph::Folder).second;
        for (const Game &game : m_games) {
            if (game.categories.contains(category, Qt::CaseInsensitive))
                ++row.count;
        }
        sections[QStringLiteral("categories")].append(row);
    }

    QMap<QString, int> sourceCounts;
    QMap<RunnerType, int> runnerCounts;
    QMap<Platform, int> platformCounts;
    int detected = 0;
    int attention = 0;
    int notDetected = 0;
    for (const Game &game : m_games) {
        sourceCounts[game.source.isEmpty() ? QStringLiteral("Manual") : game.source]++;
        runnerCounts[game.runner]++;
        platformCounts[game.platform]++;
        if (scanNeedsAttention(game.compatibility))
            ++attention;
        if (scanIsDetected(game.compatibility))
            ++detected;
        if (game.compatibility == ScanState::NotScanned
            || game.compatibility == ScanState::NoKnownComponents) {
            ++notDetected;
        }
    }

    for (auto it = sourceCounts.constBegin(); it != sourceCounts.constEnd(); ++it) {
        const QString source = it.key();
        RowSpec row;
        row.id = QStringLiteral("source.") + source;
        row.label = sourceDisplayName(source);
        row.icon = Icons::sourceIcon(source, muted, 18);
        row.selectedIcon = Icons::sourceIcon(source, selected, 18);
        row.count = it.value();
        sections[QStringLiteral("sources")].append(row);
    }

    const QList<RunnerType> runnerOrder = {
        RunnerType::Native, RunnerType::Wine, RunnerType::Proton,
        RunnerType::Flatpak, RunnerType::Custom
    };
    for (RunnerType runner : runnerOrder) {
        const int count = runnerCounts.value(runner, 0);
        if (count <= 0)
            continue;
        Glyph glyph = Glyph::Gamepad;
        switch (runner) {
        case RunnerType::Wine: glyph = Glyph::Wine; break;
        case RunnerType::Proton: glyph = Glyph::Proton; break;
        case RunnerType::Flatpak: glyph = Glyph::Flatpak; break;
        case RunnerType::Custom: glyph = Glyph::Terminal; break;
        case RunnerType::Native: glyph = Glyph::Linux; break;
        }
        RowSpec row;
        row.id = QStringLiteral("runner.") + runnerName(runner);
        row.label = runnerDisplayName(runner);
        if (runner == RunnerType::Proton) {
            // Proton has an official mark, so the runner row uses it rather
            // than the generic rounded-box glyph.
            row.icon = Icons::sourceIcon(QStringLiteral("Proton"), muted, 18);
            row.selectedIcon = Icons::sourceIcon(QStringLiteral("Proton"), selected, 18);
        } else {
            row.icon = glyphIcons(glyph).first;
            row.selectedIcon = glyphIcons(glyph).second;
        }
        row.count = count;
        sections[QStringLiteral("runners")].append(row);
    }

    const QList<Platform> platformOrder = {Platform::Linux, Platform::Windows};
    for (Platform platform : platformOrder) {
        const int count = platformCounts.value(platform, 0);
        if (count <= 0)
            continue;
        RowSpec row;
        row.id = QStringLiteral("platform.") + platformName(platform);
        row.label = platformDisplayName(platform);
        row.icon = glyphIcons(platform == Platform::Windows ? Glyph::Windows : Glyph::Linux).first;
        row.selectedIcon = glyphIcons(platform == Platform::Windows ? Glyph::Windows : Glyph::Linux).second;
        row.count = count;
        sections[QStringLiteral("platforms")].append(row);
    }

    if (detected > 0) {
        RowSpec row;
        row.id = QStringLiteral("compat.detected");
        row.label = Vanta::tr("Detected");
        row.icon = glyphIcons(Glyph::Shield).first;
        row.selectedIcon = glyphIcons(Glyph::Shield).second;
        row.count = detected;
        sections[QStringLiteral("compatibility")].append(row);
    }
    if (attention > 0) {
        RowSpec row;
        row.id = QStringLiteral("compat.attention");
        row.label = Vanta::tr("Needs attention");
        row.icon = glyphIcons(Glyph::Warning).first;
        row.selectedIcon = glyphIcons(Glyph::Warning).second;
        row.count = attention;
        sections[QStringLiteral("compatibility")].append(row);
    }
    if (notDetected > 0) {
        RowSpec row;
        row.id = QStringLiteral("compat.notdetected");
        row.label = Vanta::tr("Not detected");
        row.icon = glyphIcons(Glyph::Info).first;
        row.selectedIcon = glyphIcons(Glyph::Info).second;
        row.count = notDetected;
        sections[QStringLiteral("compatibility")].append(row);
    }

    const QList<QPair<QString, QString>> groupOrder = {
        {QStringLiteral("library"), Vanta::tr("Library")},
        {QStringLiteral("categories"), Vanta::tr("Categories")},
        {QStringLiteral("sources"), Vanta::tr("Sources")},
        {QStringLiteral("runners"), Vanta::tr("Runners")},
        {QStringLiteral("platforms"), Vanta::tr("Platforms")},
        {QStringLiteral("compatibility"), Vanta::tr("Compatibility")}
    };
    for (const auto &group : groupOrder) {
        const QList<RowSpec> rows = sections.value(group.first);
        if (rows.isEmpty() && group.first != QStringLiteral("library"))
            continue;
        addGroup(group.first, group.second);
        for (const RowSpec &row : rows)
            addItem(group.first, row.id, row.label, row.icon, row.selectedIcon, row.count);
    }
    m_groupsLayout->addStretch(1);
    updateGroupHeaders();

    if (!m_targets.contains(m_currentId))
        m_currentId = QStringLiteral("library.games");
    setCurrentItem(m_currentId);
    m_rebuilding = false;
    m_scroll->verticalScrollBar()->setValue(scrollValue);
}
