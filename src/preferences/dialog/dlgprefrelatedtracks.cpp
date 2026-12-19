#include "preferences/dialog/dlgprefrelatedtracks.h"

#include "moc_dlgprefrelatedtracks.cpp"
#include "preferences/dialog/ui_dlgprefrelatedtracksdlg.h"
#include "util/defs.h"

namespace {

using muxic::RelatedTracksSettings;

/// Selects the entry that holds the value. A value without an entry gives
/// the first entry.
void selectData(QComboBox* pComboBox, int value) {
    const int index = pComboBox->findData(value);
    pComboBox->setCurrentIndex(index >= 0 ? index : 0);
}

} // anonymous namespace

DlgPrefRelatedTracks::DlgPrefRelatedTracks(QWidget* pParent, UserSettingsPointer pConfig)
        : DlgPreferencePage(pParent),
          m_pUi(std::make_unique<Ui::DlgPrefRelatedTracksDlg>()),
          m_pConfig(std::move(pConfig)) {
    m_pUi->setupUi(this);

    m_pUi->menuDirectionComboBox->addItem(tr("Both ways"), 1);
    m_pUi->menuDirectionComboBox->addItem(tr("One way, from the deck track"), 0);
    m_pUi->controlDirectionComboBox->addItem(tr("Both ways"), 1);
    m_pUi->controlDirectionComboBox->addItem(tr("One way, from the first deck"), 0);
    m_pUi->defaultTypeComboBox->addItems(muxic::defaultTrackRelationTypes());
    m_pUi->defaultRatingSpinBox->setRange(0, RelatedTracksSettings::kMaxRating);

    m_pUi->startViewComboBox->addItem(tr("Last used"),
            static_cast<int>(RelatedTracksSettings::StartView::LastUsed));
    m_pUi->startViewComboBox->addItem(tr("Related"),
            static_cast<int>(RelatedTracksSettings::StartView::Related));
    m_pUi->startViewComboBox->addItem(tr("Suggestions"),
            static_cast<int>(RelatedTracksSettings::StartView::Suggestions));
    m_pUi->startDeckComboBox->addItem(tr("Last used"),
            RelatedTracksSettings::kStartDeckLastUsed);
    m_pUi->startDeckComboBox->addItem(tr("Live Deck"),
            RelatedTracksSettings::kStartDeckLive);
    m_pUi->startDeckComboBox->addItem(tr("All Decks"),
            RelatedTracksSettings::kStartDeckAll);
    for (int deck = 1; deck <= kMaxNumberOfDecks; ++deck) {
        m_pUi->startDeckComboBox->addItem(tr("Deck %1").arg(deck), deck);
    }
    m_pUi->liveGainSpinBox->setRange(RelatedTracksSettings::kMinLiveGain * 100.0,
            RelatedTracksSettings::kMaxLiveGain * 100.0);

    m_pUi->bpmRangeSpinBox->setRange(RelatedTracksSettings::kMinBpmRange,
            RelatedTracksSettings::kMaxBpmRange);
    m_pUi->keyFilterComboBox->addItem(tr("Compatible keys"),
            static_cast<int>(RelatedTracksSettings::KeyFilter::Compatible));
    m_pUi->keyFilterComboBox->addItem(tr("Same key"),
            static_cast<int>(RelatedTracksSettings::KeyFilter::Same));
    m_pUi->keyFilterComboBox->addItem(tr("Off"),
            static_cast<int>(RelatedTracksSettings::KeyFilter::Off));
    for (QDoubleSpinBox* pSpinBox : {m_pUi->ratingWeightSpinBox,
                 m_pUi->cueWeightSpinBox,
                 m_pUi->energyWeightSpinBox,
                 m_pUi->danceabilityWeightSpinBox}) {
        pSpinBox->setRange(0.0, RelatedTracksSettings::kMaxWeight);
    }
    connect(m_pUi->resetWeightsButton,
            &QPushButton::clicked,
            this,
            &DlgPrefRelatedTracks::slotResetWeights);

    setScrollSafeGuardForAllInputWidgets(this);
}

DlgPrefRelatedTracks::~DlgPrefRelatedTracks() = default;

void DlgPrefRelatedTracks::showWeights(
        const muxic::RelationSuggester::Weights& weights) {
    m_pUi->ratingWeightSpinBox->setValue(weights.ratedBoost);
    m_pUi->cueWeightSpinBox->setValue(weights.cueBoost);
    m_pUi->energyWeightSpinBox->setValue(weights.energyStepCost);
    m_pUi->danceabilityWeightSpinBox->setValue(weights.danceabilityCost);
}

void DlgPrefRelatedTracks::showSettings(const RelatedTracksSettings& settings) {
    selectData(m_pUi->menuDirectionComboBox, settings.menuRelatesBothWays ? 1 : 0);
    selectData(m_pUi->controlDirectionComboBox, settings.controlRelatesBothWays ? 1 : 0);
    m_pUi->defaultTypeComboBox->setCurrentText(settings.defaultType);
    m_pUi->defaultRatingSpinBox->setValue(settings.defaultRating);

    selectData(m_pUi->startViewComboBox, static_cast<int>(settings.startView));
    selectData(m_pUi->startDeckComboBox, settings.startDeck);
    m_pUi->liveGainSpinBox->setValue(settings.liveGain * 100.0);

    m_pUi->bpmRangeSpinBox->setValue(settings.weights.maxBpmDistance);
    m_pUi->halfDoubleTempoCheckBox->setChecked(settings.weights.halfDoubleTempo);
    selectData(m_pUi->keyFilterComboBox, static_cast<int>(settings.keyFilter));
    m_pUi->hidePlayedCheckBox->setChecked(settings.hidePlayed);
    m_pUi->relationsFirstCheckBox->setChecked(settings.relationsFirst);
    showWeights(settings.weights);
}

void DlgPrefRelatedTracks::slotUpdate() {
    showSettings(RelatedTracksSettings::readFrom(m_pConfig));
}

void DlgPrefRelatedTracks::slotApply() {
    RelatedTracksSettings settings;
    settings.menuRelatesBothWays = m_pUi->menuDirectionComboBox->currentData().toInt() != 0;
    settings.controlRelatesBothWays =
            m_pUi->controlDirectionComboBox->currentData().toInt() != 0;
    const QString type = m_pUi->defaultTypeComboBox->currentText().trimmed();
    if (!type.isEmpty()) {
        settings.defaultType = type;
    }
    settings.defaultRating = m_pUi->defaultRatingSpinBox->value();

    settings.startView = static_cast<RelatedTracksSettings::StartView>(
            m_pUi->startViewComboBox->currentData().toInt());
    settings.startDeck = m_pUi->startDeckComboBox->currentData().toInt();
    settings.liveGain = m_pUi->liveGainSpinBox->value() / 100.0;

    settings.weights.maxBpmDistance = m_pUi->bpmRangeSpinBox->value();
    settings.weights.halfDoubleTempo = m_pUi->halfDoubleTempoCheckBox->isChecked();
    settings.keyFilter = static_cast<RelatedTracksSettings::KeyFilter>(
            m_pUi->keyFilterComboBox->currentData().toInt());
    settings.hidePlayed = m_pUi->hidePlayedCheckBox->isChecked();
    settings.relationsFirst = m_pUi->relationsFirstCheckBox->isChecked();
    settings.weights.ratedBoost = m_pUi->ratingWeightSpinBox->value();
    settings.weights.cueBoost = m_pUi->cueWeightSpinBox->value();
    settings.weights.energyStepCost = m_pUi->energyWeightSpinBox->value();
    settings.weights.danceabilityCost = m_pUi->danceabilityWeightSpinBox->value();

    if (settings == RelatedTracksSettings::readFrom(m_pConfig)) {
        return;
    }
    settings.writeTo(m_pConfig);
}

void DlgPrefRelatedTracks::slotResetToDefaults() {
    showSettings(RelatedTracksSettings());
}

void DlgPrefRelatedTracks::slotResetWeights() {
    showWeights(muxic::RelationSuggester::Weights());
}
