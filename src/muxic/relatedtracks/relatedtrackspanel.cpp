#include "muxic/relatedtracks/relatedtrackspanel.h"

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include "control/controlpushbutton.h"
#include "controllers/keyboard/keyboardeventfilter.h"
#include "library/library.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "moc_relatedtrackspanel.cpp"
#include "muxic/relatedtracks/panelplacement.h"
#include "muxic/relatedtracks/relateddeckwatcher.h"
#include "muxic/relatedtracks/relatedtrackssettings.h"
#include "muxic/relatedtracks/trackrelationstorage.h"
#include "util/assert.h"
#include "util/defs.h"
#include "widget/wlibrary.h"
#include "widget/wtracktableview.h"

namespace muxic {

namespace {

const ConfigKey kShowConfigKey(
        QStringLiteral("[Skin]"), QStringLiteral("show_related_tracks_panel"));

const ConfigKey kPanelHeightConfigKey(
        QStringLiteral("[Library]"), QStringLiteral("related_panel_height"));

const ConfigKey kSuggestionsConfigKey(
        QStringLiteral("[Library]"), QStringLiteral("related_panel_suggestions"));

// The deck that the table shows, zero for each deck, or -1 for the live
// deck.
const ConfigKey kShownDeckConfigKey(
        QStringLiteral("[Library]"), QStringLiteral("related_panel_deck"));
constexpr int kLiveDeckConfigValue = -1;

// The id of the button "Live Deck". The ids of the other buttons are zero
// and the deck numbers.
constexpr int kLiveDeckButtonId = kMaxNumberOfDecks + 1;

const ConfigKey kActiveConfigKey(
        QStringLiteral("[Library]"), QStringLiteral("related_panel_active"));

// The height of the panel before the user moves the splitter, in pixels.
constexpr int kDefaultPanelHeight = 160;

// The skins hold a rule for this name. The panel takes the style of the
// controls row of the Auto DJ view and of the Recording view.
const QString kFeatureControlsObjectName = QStringLiteral("LibraryFeatureControls");

// The skins hold a rule for the handle of this name.
const QString kSplitterObjectName = QStringLiteral("LibrarySplitter");

} // anonymous namespace

RelatedTracksPanel::RelatedTracksPanel(QWidget* pParent,
        UserSettingsPointer pConfig,
        Library* pLibrary,
        KeyboardEventFilter* pKeyboard,
        double backgroundColorOpacity)
        : QWidget(pParent),
          m_pConfig(pConfig),
          m_pLibrary(pLibrary),
          m_pDeckButtonLayout(nullptr),
          m_modelIsLoaded(false),
          m_readSuggestions(false),
          m_readShownDeck(0),
          m_relationsChanged(true),
          m_shown(false),
          m_active(false),
          m_activatePending(false) {
    setObjectName(QStringLiteral("RelatedTracksPanel"));

    auto* pPanelLayout = new QVBoxLayout(this);
    pPanelLayout->setContentsMargins(0, 0, 0, 0);
    pPanelLayout->setSpacing(0);

    auto* pHeader = new QWidget(this);
    pHeader->setObjectName(kFeatureControlsObjectName);
    auto* pHeaderLayout = new QHBoxLayout(pHeader);
    pHeaderLayout->setContentsMargins(4, 0, 4, 0);

    m_pStatusLabel = make_parented<QLabel>(QString(), pHeader);
    m_pRelatedButton = make_parented<QRadioButton>(tr("Related"), pHeader);
    m_pSuggestionsButton = make_parented<QRadioButton>(tr("Suggestions"), pHeader);
    // The settings can give the view and the deck button of each start.
    // If not, the panel starts with the values of the last session.
    const auto settings = RelatedTracksSettings::readFrom(m_pConfig);
    if (settings.startView != RelatedTracksSettings::StartView::LastUsed) {
        m_pConfig->setValue(kSuggestionsConfigKey,
                settings.startView == RelatedTracksSettings::StartView::Suggestions);
    }
    if (settings.startDeck != RelatedTracksSettings::kStartDeckLastUsed) {
        m_pConfig->setValue(kShownDeckConfigKey, settings.startDeck);
    }
    m_pSuggestionsButton->setChecked(
            m_pConfig->getValue(kSuggestionsConfigKey, false));
    m_pRelatedButton->setChecked(!m_pSuggestionsButton->isChecked());
    connect(m_pSuggestionsButton,
            &QRadioButton::toggled,
            this,
            &RelatedTracksPanel::slotModeChanged);

    // The mode buttons and the deck buttons are two groups. Without a
    // group each radio button of the header would switch the others off.
    auto* pModeButtons = new QButtonGroup(this);
    pModeButtons->addButton(m_pRelatedButton);
    pModeButtons->addButton(m_pSuggestionsButton);
    m_pDeckButtons = make_parented<QButtonGroup>(this);
    auto* pDeckButtonHolder = new QWidget(pHeader);
    m_pDeckButtonLayout = new QHBoxLayout(pDeckButtonHolder);
    m_pDeckButtonLayout->setContentsMargins(0, 0, 0, 0);
    connect(m_pDeckButtons,
            &QButtonGroup::idClicked,
            this,
            &RelatedTracksPanel::slotShownDeckChanged);

    // The header must not make the library wider than the skin wants.
    // The label gives its room away first, and the deck buttons have
    // short names.
    m_pStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_pStatusLabel->setMinimumWidth(0);
    pHeaderLayout->addWidget(m_pStatusLabel, 1);
    pHeaderLayout->addWidget(new QLabel(tr("Deck:"), pHeader));
    pHeaderLayout->addWidget(pDeckButtonHolder);
    pHeaderLayout->addSpacing(12);
    pHeaderLayout->addWidget(m_pRelatedButton);
    pHeaderLayout->addWidget(m_pSuggestionsButton);
    pPanelLayout->addWidget(pHeader);

    m_pTrackTable = make_parented<WTrackTableView>(
            this, pConfig, pLibrary, backgroundColorOpacity);
    // The panel is short, thus the table must be able to shrink.
    m_pTrackTable->setMinimumHeight(0);
    if (pKeyboard != nullptr) {
        m_pTrackTable->installEventFilter(pKeyboard);
    }
    pPanelLayout->addWidget(m_pTrackTable);

    m_pModel = make_parented<RelatedTracksTableModel>(m_pTrackTable,
            pLibrary->trackCollectionManager(),
            RelatedTracksTableModel::kPanelSettingsNamespace);

    // A row of the panel behaves like a row of the library table. The panel
    // never takes the model of the library table: it has a view of its own.
    connect(m_pTrackTable,
            &WTrackTableView::loadTrack,
            m_pLibrary,
            &Library::slotLoadTrack);
    connect(m_pTrackTable,
            &WTrackTableView::loadTrackToPlayer,
            m_pLibrary,
            &Library::slotLoadTrackToPlayer);
    connect(m_pLibrary,
            &Library::setTrackTableFont,
            m_pTrackTable,
            &WTrackTableView::setTrackTableFont);
    connect(m_pLibrary,
            &Library::setTrackTableRowHeight,
            m_pTrackTable,
            &WTrackTableView::setTrackTableRowHeight);
    connect(m_pLibrary,
            &Library::setSelectedClick,
            m_pTrackTable,
            &WTrackTableView::setSelectedClick);
    // The library sent its font before this panel existed.
    m_pTrackTable->setTrackTableFont(m_pLibrary->getTrackTableFont());
    m_pTrackTable->setTrackTableRowHeight(m_pLibrary->getTrackTableRowHeight());
    m_pTrackTable->setSelectedClick(m_pLibrary->selectedClickEnabled());

    TrackRelationStorage* pStorage = nullptr;
    TrackCollectionManager* pTrackCollectionManager = m_pLibrary->trackCollectionManager();
    if (pTrackCollectionManager != nullptr &&
            pTrackCollectionManager->internalCollection() != nullptr) {
        pStorage = &pTrackCollectionManager->internalCollection()->trackRelations();
    }
    if (pStorage != nullptr) {
        connect(pStorage,
                &TrackRelationStorage::relationsChanged,
                this,
                &RelatedTracksPanel::slotRelationsChanged);
    }
    m_pDeckWatcher = make_parented<RelatedDeckWatcher>(this, pStorage);
    m_pDeckWatcher->setLiveGain(settings.liveGain);
    connect(RelatedTracksSettingsNotifier::instance(),
            &RelatedTracksSettingsNotifier::settingsChanged,
            this,
            &RelatedTracksPanel::slotSettingsChanged);
    updateDeckButtons();
    connect(m_pDeckWatcher,
            &RelatedDeckWatcher::updateNeeded,
            this,
            &RelatedTracksPanel::slotUpdateNeeded);

    // A controller can move between the two tables with this control. A
    // click in a table does the same.
    m_pActiveControl = std::make_unique<ControlPushButton>(kActiveConfigKey);
    m_pActiveControl->setButtonMode(mixxx::control::ButtonMode::Toggle);
    connect(m_pActiveControl.get(),
            &ControlObject::valueChanged,
            this,
            &RelatedTracksPanel::slotActiveControlChanged);
    connect(qApp,
            &QApplication::focusChanged,
            this,
            &RelatedTracksPanel::slotFocusChanged);

    updateStatusLabel(DeckTrackList());
}

RelatedTracksPanel::~RelatedTracksPanel() = default;

// static
QWidget* RelatedTracksPanel::wrapLibraryWidget(WLibrary* pLibraryWidget,
        Library* pLibrary,
        UserSettingsPointer pConfig,
        KeyboardEventFilter* pKeyboard) {
    VERIFY_OR_DEBUG_ASSERT(pLibraryWidget != nullptr && pLibrary != nullptr) {
        return pLibraryWidget;
    }
    auto* pSplitter = new QSplitter(Qt::Vertical, pLibraryWidget->parentWidget());
    pSplitter->setObjectName(kSplitterObjectName);
    pSplitter->setChildrenCollapsible(false);
    // The splitter takes the size policy of the library widget. The other
    // values of the Library node stay, and no skin of Mixxx sets them.
    pSplitter->setSizePolicy(pLibraryWidget->sizePolicy());

    auto* pPanel = new RelatedTracksPanel(pSplitter,
            pConfig,
            pLibrary,
            pKeyboard,
            pLibraryWidget->getTrackTableBackgroundColorOpacity());
    pPanel->m_pLibraryWidget = pLibraryWidget;

    pSplitter->addWidget(pLibraryWidget);
    pSplitter->addWidget(pPanel);
    // The library table takes the space that a resize of the window gives.
    pSplitter->setStretchFactor(0, 1);
    pSplitter->setStretchFactor(1, 0);
    pPanel->setSplitter(pSplitter);
    return pSplitter;
}

void RelatedTracksPanel::setSplitter(QSplitter* pSplitter) {
    m_pPlacement = make_parented<PanelPlacement>(this,
            pSplitter,
            m_pConfig,
            kShowConfigKey,
            kPanelHeightConfigKey,
            kDefaultPanelHeight);
    connect(m_pPlacement,
            &PanelPlacement::shownChanged,
            m_pDeckWatcher,
            &RelatedDeckWatcher::setActive);
    connect(m_pPlacement,
            &PanelPlacement::shownChanged,
            this,
            &RelatedTracksPanel::slotShownChanged);
}

WTrackTableView* RelatedTracksPanel::libraryTrackTable() const {
    if (m_pLibraryWidget.isNull()) {
        return nullptr;
    }
    return m_pLibraryWidget->getCurrentTrackTableView();
}

void RelatedTracksPanel::slotActiveControlChanged(double value) {
    setActive(value > 0.0);
}

void RelatedTracksPanel::slotShownChanged(bool shown) {
    m_shown = shown;
    if (shown && m_activatePending) {
        setActive(true);
        return;
    }
    if (!shown && m_active) {
        // A hidden table cannot keep the track controls.
        setActive(false);
    }
}

void RelatedTracksPanel::slotFocusChanged(QWidget* pOld, QWidget* pNew) {
    Q_UNUSED(pOld);
    if (pNew == nullptr) {
        return;
    }
    // A click or a key in a table makes that table the active one.
    if (pNew == m_pTrackTable || m_pTrackTable->isAncestorOf(pNew)) {
        if (!m_active) {
            setActive(true);
        }
        return;
    }
    WTrackTableView* pLibraryTable = libraryTrackTable();
    if (pLibraryTable != nullptr &&
            (pNew == pLibraryTable || pLibraryTable->isAncestorOf(pNew))) {
        if (m_active) {
            setActive(false);
        }
    }
}

void RelatedTracksPanel::setActive(bool active) {
    if (active && !m_shown) {
        // A controller can jump to a hidden panel. Show it first.
        // The panel comes on screen with a Show event, and
        // slotShownChanged() makes it active then.
        m_activatePending = true;
        ControlObject::set(kShowConfigKey, 1.0);
        return;
    }
    m_activatePending = false;
    m_active = active;
    m_pActiveControl->set(active ? 1.0 : 0.0);

    WTrackTableView* pPanelTable = m_pTrackTable;
    WTrackTableView* pLibraryTable = libraryTrackTable();
    WTrackTableView* pTo = active ? pPanelTable : pLibraryTable;
    WTrackTableView* pFrom = active ? pLibraryTable : pPanelTable;

    m_pLibrary->setTrackTableOverride(active ? pPanelTable : nullptr);

    // One table at a time has a selection. The other table keeps its
    // current row, thus a move back selects the row it had.
    if (pFrom != nullptr && pFrom->selectionModel() != nullptr) {
        pFrom->selectionModel()->clearSelection();
    }
    if (pTo == nullptr || pTo->model() == nullptr || pTo->selectionModel() == nullptr) {
        return;
    }
    if (!pTo->selectionModel()->hasSelection() && pTo->model()->rowCount() > 0) {
        const QModelIndex current = pTo->currentIndex();
        pTo->selectRow(current.isValid() ? current.row() : 0);
    }
    if (!pTo->hasFocus()) {
        // LibraryView::setFocus() hides the QWidget overload with a reason.
        static_cast<QWidget*>(pTo)->setFocus(Qt::OtherFocusReason);
    }
}

void RelatedTracksPanel::slotModeChanged() {
    m_pConfig->setValue(kSuggestionsConfigKey, m_pSuggestionsButton->isChecked());
    m_pDeckWatcher->requestUpdate();
}

void RelatedTracksPanel::slotShownDeckChanged(int deckNumber) {
    m_pConfig->setValue(kShownDeckConfigKey,
            deckNumber == kLiveDeckButtonId ? kLiveDeckConfigValue : deckNumber);
    m_pDeckWatcher->requestUpdate();
}

void RelatedTracksPanel::slotRelationsChanged() {
    m_relationsChanged = true;
}

void RelatedTracksPanel::slotSettingsChanged() {
    m_pDeckWatcher->setLiveGain(
            RelatedTracksSettings::readFrom(m_pConfig).liveGain);
    // The table must read its rows again with the new settings.
    m_relationsChanged = true;
    m_pDeckWatcher->requestUpdate();
}

int RelatedTracksPanel::shownDeck() const {
    const int buttonId = m_pDeckButtons->checkedId();
    if (buttonId == kLiveDeckButtonId) {
        // Before a deck is live, the table shows each deck.
        return m_pDeckWatcher->liveDeck();
    }
    return std::max(0, buttonId);
}

void RelatedTracksPanel::updateDeckButtons() {
    const int numDecks = m_pDeckWatcher->numDecks();
    // The buttons are "Live Deck", "All Decks", then one per deck.
    const auto addButton = [this](int buttonId,
                                   const QString& text,
                                   const QString& toolTip) {
        if (m_pDeckButtons->button(buttonId) != nullptr) {
            return;
        }
        auto* pButton = new QRadioButton(text, m_pDeckButtonLayout->parentWidget());
        pButton->setToolTip(toolTip);
        m_pDeckButtons->addButton(pButton, buttonId);
        m_pDeckButtonLayout->addWidget(pButton);
    };
    addButton(kLiveDeckButtonId,
            tr("Live"),
            tr("The deck that started to play to the main output last"));
    addButton(0, tr("All"), tr("Each deck"));
    for (int deckNumber = 1; deckNumber <= numDecks; ++deckNumber) {
        addButton(deckNumber,
                QString::number(deckNumber),
                tr("Deck %1").arg(deckNumber));
    }
    const auto buttons = m_pDeckButtons->buttons();
    for (QAbstractButton* pButton : buttons) {
        const int buttonId = m_pDeckButtons->id(pButton);
        pButton->setVisible(buttonId == kLiveDeckButtonId || buttonId <= numDecks);
    }
    // The settings hold the button. A deck that the mixer does not have
    // gives the live deck, and the settings keep their value.
    int buttonId = m_pConfig->getValue(kShownDeckConfigKey, kLiveDeckConfigValue);
    if (buttonId < 0 || buttonId > numDecks) {
        buttonId = kLiveDeckButtonId;
    }
    if (m_pDeckButtons->checkedId() != buttonId) {
        m_pDeckButtons->button(buttonId)->setChecked(true);
    }
}

void RelatedTracksPanel::restoreView(int scrollValue, int deckNumber, TrackId trackId) {
    // The view sets the range of its scroll bar when it lays out its rows,
    // thus the value goes in again after the events of the read.
    m_pTrackTable->verticalScrollBar()->setValue(scrollValue);
    QTimer::singleShot(0, m_pTrackTable, [this, scrollValue]() {
        m_pTrackTable->verticalScrollBar()->setValue(scrollValue);
    });
    if (!trackId.isValid()) {
        return;
    }
    const int deckColumn = m_pModel->fieldIndex(QStringLiteral("deck_number"));
    const QVector<int> rows = m_pModel->getTrackRows(trackId);
    for (const int row : rows) {
        if (deckColumn >= 0 &&
                m_pModel->data(m_pModel->index(row, deckColumn)).toInt() != deckNumber) {
            continue;
        }
        // The current row moves, and the scroll bar stays.
        const bool hadSelection = m_pTrackTable->selectionModel()->hasSelection();
        m_pTrackTable->selectionModel()->setCurrentIndex(
                m_pModel->index(row, std::max(0, m_pTrackTable->currentIndex().column())),
                m_active || hadSelection
                        ? QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows
                        : QItemSelectionModel::NoUpdate);
        m_pTrackTable->verticalScrollBar()->setValue(scrollValue);
        return;
    }
}

void RelatedTracksPanel::slotUpdateNeeded() {
    updateDeckButtons();
    const DeckTrackList deckTracks = m_pDeckWatcher->deckTracks();
    const bool suggestions = m_pSuggestionsButton->isChecked();
    const int deckNumber = shownDeck();
    const bool trackValuesChanged = m_pDeckWatcher->takeTrackValuesChanged();
    if (m_modelIsLoaded && !m_relationsChanged && !trackValuesChanged &&
            deckTracks == m_readDeckTracks &&
            suggestions == m_readSuggestions &&
            deckNumber == m_readShownDeck) {
        // Nothing that the table reads changed.
        return;
    }
    // The table keeps its place when it shows the same list again. A new
    // mode or a new deck button starts at the top.
    const bool sameList = m_modelIsLoaded &&
            suggestions == m_readSuggestions &&
            deckNumber == m_readShownDeck;
    int scrollValue = 0;
    int currentDeck = 0;
    TrackId currentTrackId;
    if (sameList) {
        scrollValue = m_pTrackTable->verticalScrollBar()->value();
        const QModelIndex current = m_pTrackTable->currentIndex();
        if (current.isValid()) {
            currentTrackId = m_pModel->getTrackId(current);
            const int deckColumn = m_pModel->fieldIndex(QStringLiteral("deck_number"));
            if (deckColumn >= 0) {
                currentDeck = m_pModel->data(
                                              m_pModel->index(current.row(), deckColumn))
                                      .toInt();
            }
        }
    }

    m_readDeckTracks = deckTracks;
    m_readSuggestions = suggestions;
    m_readShownDeck = deckNumber;
    m_relationsChanged = false;

    m_pModel->setShownDeck(deckNumber);
    m_pModel->setSettings(RelatedTracksSettings::readFrom(m_pConfig));
    if (suggestions) {
        m_pModel->selectSuggestedForDecks(deckTracks);
    } else {
        m_pModel->selectRelatedToDecks(deckTracks);
    }
    if (!m_modelIsLoaded) {
        // The columns of the two modes are the same, thus the view takes
        // the model one time only.
        m_pTrackTable->loadTrackModel(m_pModel);
        m_modelIsLoaded = true;
    }
    if (sameList) {
        restoreView(scrollValue, currentDeck, currentTrackId);
    }
    updateStatusLabel(deckTracks);
}

void RelatedTracksPanel::updateStatusLabel(const DeckTrackList& deckTracks) {
    if (deckTracks.isEmpty()) {
        m_pStatusLabel->setText(tr("No track on a deck"));
        return;
    }
    const int deckNumber = shownDeck();
    QStringList deckNumbers;
    deckNumbers.reserve(deckTracks.size());
    for (const DeckTrack& deckTrack : deckTracks) {
        if (deckNumber == 0 || deckTrack.deckNumber == deckNumber) {
            deckNumbers.append(QString::number(deckTrack.deckNumber));
        }
    }
    if (deckNumbers.isEmpty()) {
        m_pStatusLabel->setText(tr("No track on deck %1").arg(deckNumber));
        return;
    }
    const QString decks = deckNumbers.join(QStringLiteral(", "));
    if (m_pSuggestionsButton->isChecked()) {
        m_pStatusLabel->setText(deckNumbers.size() == 1
                        ? tr("Suggestions for deck %1").arg(decks)
                        : tr("Suggestions for decks %1").arg(decks));
        return;
    }
    m_pStatusLabel->setText(deckNumbers.size() == 1
                    ? tr("Tracks that go with deck %1").arg(decks)
                    : tr("Tracks that go with decks %1").arg(decks));
}

} // namespace muxic
