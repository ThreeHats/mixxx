#include "muxic/relatedtracks/relatedtrackssettings.h"

#include <algorithm>

#include "moc_relatedtrackssettings.cpp"
#include "util/assert.h"

namespace muxic {

namespace {

ConfigKey keyOf(const QString& item) {
    return ConfigKey(RelatedTracksSettings::kConfigGroup, item);
}

const QString kMenuBothWaysItem = QStringLiteral("MenuRelatesBothWays");
const QString kControlBothWaysItem = QStringLiteral("ControlRelatesBothWays");
const QString kDefaultTypeItem = QStringLiteral("DefaultType");
const QString kDefaultRatingItem = QStringLiteral("DefaultRating");
const QString kStartViewItem = QStringLiteral("StartView");
const QString kStartDeckItem = QStringLiteral("StartDeck");
const QString kLiveGainItem = QStringLiteral("LiveGain");
const QString kBpmRangeItem = QStringLiteral("BpmRange");
const QString kHalfDoubleTempoItem = QStringLiteral("HalfDoubleTempo");
const QString kKeyFilterItem = QStringLiteral("KeyFilter");
const QString kHidePlayedItem = QStringLiteral("HidePlayed");
const QString kRelationsFirstItem = QStringLiteral("RelationsFirst");
const QString kRatingWeightItem = QStringLiteral("RatingWeight");
const QString kCueWeightItem = QStringLiteral("CueWeight");
const QString kEnergyWeightItem = QStringLiteral("EnergyWeight");
const QString kDanceabilityWeightItem = QStringLiteral("DanceabilityWeight");

/// The value, or the default for a value out of the range.
double inRange(double value, double min, double max, double defaultValue) {
    return value >= min && value <= max ? value : defaultValue;
}

double readWeight(const UserSettingsPointer& pConfig,
        const QString& item,
        double defaultValue) {
    return inRange(pConfig->getValue(keyOf(item), defaultValue),
            0.0,
            RelatedTracksSettings::kMaxWeight,
            defaultValue);
}

} // anonymous namespace

const QString RelatedTracksSettings::kConfigGroup = QStringLiteral("[RelatedTracks]");

// static
RelatedTracksSettings RelatedTracksSettings::readFrom(
        const UserSettingsPointer& pConfig) {
    RelatedTracksSettings settings;
    if (!pConfig) {
        return settings;
    }
    const RelatedTracksSettings defaults;
    settings.menuRelatesBothWays = pConfig->getValue(
            keyOf(kMenuBothWaysItem), defaults.menuRelatesBothWays);
    settings.controlRelatesBothWays = pConfig->getValue(
            keyOf(kControlBothWaysItem), defaults.controlRelatesBothWays);
    settings.defaultType = pConfig->getValue(
                                          keyOf(kDefaultTypeItem), defaults.defaultType)
                                   .trimmed();
    if (settings.defaultType.isEmpty()) {
        settings.defaultType = defaults.defaultType;
    }
    settings.defaultRating = std::clamp(
            pConfig->getValue(keyOf(kDefaultRatingItem), defaults.defaultRating),
            0,
            kMaxRating);

    const int startView = pConfig->getValue(keyOf(kStartViewItem), 0);
    if (startView == static_cast<int>(StartView::Related) ||
            startView == static_cast<int>(StartView::Suggestions)) {
        settings.startView = static_cast<StartView>(startView);
    }
    const int startDeck = pConfig->getValue(keyOf(kStartDeckItem), kStartDeckLastUsed);
    if (startDeck >= kStartDeckLastUsed) {
        settings.startDeck = startDeck;
    }
    settings.liveGain = inRange(
            pConfig->getValue(keyOf(kLiveGainItem), defaults.liveGain),
            kMinLiveGain,
            kMaxLiveGain,
            defaults.liveGain);

    const int keyFilter = pConfig->getValue(keyOf(kKeyFilterItem), 0);
    if (keyFilter == static_cast<int>(KeyFilter::Same) ||
            keyFilter == static_cast<int>(KeyFilter::Off)) {
        settings.keyFilter = static_cast<KeyFilter>(keyFilter);
    }
    settings.hidePlayed = pConfig->getValue(
            keyOf(kHidePlayedItem), defaults.hidePlayed);
    settings.relationsFirst = pConfig->getValue(
            keyOf(kRelationsFirstItem), defaults.relationsFirst);

    const RelationSuggester::Weights& weights = defaults.weights;
    settings.weights.maxBpmDistance = inRange(
            pConfig->getValue(keyOf(kBpmRangeItem), weights.maxBpmDistance),
            kMinBpmRange,
            kMaxBpmRange,
            weights.maxBpmDistance);
    settings.weights.halfDoubleTempo = pConfig->getValue(
            keyOf(kHalfDoubleTempoItem), weights.halfDoubleTempo);
    settings.weights.ratedBoost = readWeight(
            pConfig, kRatingWeightItem, weights.ratedBoost);
    settings.weights.cueBoost = readWeight(
            pConfig, kCueWeightItem, weights.cueBoost);
    settings.weights.energyStepCost = readWeight(
            pConfig, kEnergyWeightItem, weights.energyStepCost);
    settings.weights.danceabilityCost = readWeight(
            pConfig, kDanceabilityWeightItem, weights.danceabilityCost);
    return settings;
}

void RelatedTracksSettings::writeTo(const UserSettingsPointer& pConfig) const {
    VERIFY_OR_DEBUG_ASSERT(pConfig) {
        return;
    }
    pConfig->setValue(keyOf(kMenuBothWaysItem), menuRelatesBothWays);
    pConfig->setValue(keyOf(kControlBothWaysItem), controlRelatesBothWays);
    pConfig->setValue(keyOf(kDefaultTypeItem), defaultType);
    pConfig->setValue(keyOf(kDefaultRatingItem), defaultRating);
    pConfig->setValue(keyOf(kStartViewItem), static_cast<int>(startView));
    pConfig->setValue(keyOf(kStartDeckItem), startDeck);
    pConfig->setValue(keyOf(kLiveGainItem), liveGain);
    pConfig->setValue(keyOf(kBpmRangeItem), weights.maxBpmDistance);
    pConfig->setValue(keyOf(kHalfDoubleTempoItem), weights.halfDoubleTempo);
    pConfig->setValue(keyOf(kKeyFilterItem), static_cast<int>(keyFilter));
    pConfig->setValue(keyOf(kHidePlayedItem), hidePlayed);
    pConfig->setValue(keyOf(kRelationsFirstItem), relationsFirst);
    pConfig->setValue(keyOf(kRatingWeightItem), weights.ratedBoost);
    pConfig->setValue(keyOf(kCueWeightItem), weights.cueBoost);
    pConfig->setValue(keyOf(kEnergyWeightItem), weights.energyStepCost);
    pConfig->setValue(keyOf(kDanceabilityWeightItem), weights.danceabilityCost);
    emit RelatedTracksSettingsNotifier::instance()->settingsChanged();
}

// static
RelatedTracksSettingsNotifier* RelatedTracksSettingsNotifier::instance() {
    static RelatedTracksSettingsNotifier s_notifier;
    return &s_notifier;
}

} // namespace muxic
