#include "muxic/relatedtracks/relatedtrackssettings.h"

#include <QSignalSpy>

#include "test/mixxxtest.h"

namespace {

using muxic::RelatedTracksSettings;
using muxic::RelatedTracksSettingsNotifier;

class RelatedTracksSettingsTest : public MixxxTest {
  protected:
    void setValue(const QString& item, const QString& value) {
        config()->setValue(
                ConfigKey(RelatedTracksSettings::kConfigGroup, item), value);
    }
};

TEST_F(RelatedTracksSettingsTest, anEmptyConfigGivesTheDefaults) {
    EXPECT_TRUE(RelatedTracksSettings() == RelatedTracksSettings::readFrom(config()));
    const RelatedTracksSettings settings;
    EXPECT_TRUE(settings.menuRelatesBothWays);
    EXPECT_EQ(QStringLiteral("mix"), settings.defaultType);
    EXPECT_DOUBLE_EQ(25.0, settings.weights.maxBpmDistance);
}

TEST_F(RelatedTracksSettingsTest, aWriteComesBackAndTellsTheListeners) {
    RelatedTracksSettings settings;
    settings.menuRelatesBothWays = false;
    settings.controlRelatesBothWays = false;
    settings.defaultType = QStringLiteral("mashup");
    settings.defaultRating = 4;
    settings.startView = RelatedTracksSettings::StartView::Suggestions;
    settings.startDeck = 2;
    settings.liveGain = 0.5;
    settings.keyFilter = RelatedTracksSettings::KeyFilter::Off;
    settings.hidePlayed = false;
    settings.relationsFirst = false;
    settings.weights.maxBpmDistance = 8.0;
    settings.weights.halfDoubleTempo = false;
    settings.weights.ratedBoost = 1.5;
    settings.weights.cueBoost = 0.0;
    settings.weights.energyStepCost = 2.5;
    settings.weights.danceabilityCost = 7.0;

    QSignalSpy spy(RelatedTracksSettingsNotifier::instance(),
            &RelatedTracksSettingsNotifier::settingsChanged);
    settings.writeTo(config());

    EXPECT_EQ(1, spy.count());
    EXPECT_TRUE(settings == RelatedTracksSettings::readFrom(config()));
}

TEST_F(RelatedTracksSettingsTest, aValueOutOfItsRangeGivesTheDefault) {
    setValue(QStringLiteral("LiveGain"), QStringLiteral("7"));
    setValue(QStringLiteral("BpmRange"), QStringLiteral("0"));
    setValue(QStringLiteral("RatingWeight"), QStringLiteral("-3"));
    setValue(QStringLiteral("KeyFilter"), QStringLiteral("9"));
    setValue(QStringLiteral("StartView"), QStringLiteral("9"));
    setValue(QStringLiteral("StartDeck"), QStringLiteral("-9"));
    setValue(QStringLiteral("DefaultType"), QStringLiteral("  "));
    setValue(QStringLiteral("DefaultRating"), QStringLiteral("9"));

    const auto settings = RelatedTracksSettings::readFrom(config());
    RelatedTracksSettings expected;
    expected.defaultRating = RelatedTracksSettings::kMaxRating;
    EXPECT_TRUE(expected == settings);
}

} // anonymous namespace
