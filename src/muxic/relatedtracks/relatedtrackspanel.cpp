#include "muxic/relatedtracks/relatedtrackspanel.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QSplitter>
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
#include "muxic/relatedtracks/trackrelationstorage.h"
#include "util/assert.h"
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
          m_modelIsLoaded(false),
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
    m_pSuggestionsButton->setChecked(
            m_pConfig->getValue(kSuggestionsConfigKey, false));
    m_pRelatedButton->setChecked(!m_pSuggestionsButton->isChecked());
    connect(m_pSuggestionsButton,
            &QRadioButton::toggled,
            this,
            &RelatedTracksPanel::slotModeChanged);

    pHeaderLayout->addWidget(m_pStatusLabel);
    pHeaderLayout->addStretch(1);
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
    m_pDeckWatcher = make_parented<RelatedDeckWatcher>(this, pStorage);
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

void RelatedTracksPanel::slotUpdateNeeded() {
    const DeckTrackList deckTracks = m_pDeckWatcher->deckTracks();
    if (m_pSuggestionsButton->isChecked()) {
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
    updateStatusLabel(deckTracks);
}

void RelatedTracksPanel::updateStatusLabel(const DeckTrackList& deckTracks) {
    if (deckTracks.isEmpty()) {
        m_pStatusLabel->setText(tr("No track on a deck"));
        return;
    }
    QStringList deckNumbers;
    deckNumbers.reserve(deckTracks.size());
    for (const DeckTrack& deckTrack : deckTracks) {
        deckNumbers.append(QString::number(deckTrack.deckNumber));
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
