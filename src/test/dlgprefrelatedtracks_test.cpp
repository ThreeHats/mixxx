#include "preferences/dialog/dlgprefrelatedtracks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPushButton>

#include "test/mixxxtest.h"

namespace {

using muxic::RelatedTracksSettings;

class DlgPrefRelatedTracksTest : public MixxxTest {};

TEST_F(DlgPrefRelatedTracksTest, thePageShowsAndWritesTheSettings) {
    RelatedTracksSettings settings;
    settings.menuRelatesBothWays = false;
    settings.defaultType = QStringLiteral("my_type");
    settings.startDeck = 3;
    settings.liveGain = 0.25;
    settings.keyFilter = RelatedTracksSettings::KeyFilter::Same;
    settings.weights.energyStepCost = 2.5;
    settings.writeTo(config());

    DlgPrefRelatedTracks page(nullptr, config());
    page.slotUpdate();
    EXPECT_EQ(0, page.findChild<QComboBox*>(QStringLiteral("menuDirectionComboBox"))->currentData().toInt());
    EXPECT_EQ(QStringLiteral("my_type"), page.findChild<QComboBox*>(QStringLiteral("defaultTypeComboBox"))->currentText());
    EXPECT_EQ(3, page.findChild<QComboBox*>(QStringLiteral("startDeckComboBox"))->currentData().toInt());
    EXPECT_DOUBLE_EQ(25.0, page.findChild<QDoubleSpinBox*>(QStringLiteral("liveGainSpinBox"))->value());
    EXPECT_DOUBLE_EQ(2.5, page.findChild<QDoubleSpinBox*>(QStringLiteral("energyWeightSpinBox"))->value());

    // An apply without a change writes the same values.
    page.slotApply();
    EXPECT_TRUE(settings == RelatedTracksSettings::readFrom(config()));

    page.findChild<QCheckBox*>(QStringLiteral("hidePlayedCheckBox"))->setChecked(false);
    page.findChild<QDoubleSpinBox*>(QStringLiteral("bpmRangeSpinBox"))->setValue(12.0);
    page.slotApply();
    settings.hidePlayed = false;
    settings.weights.maxBpmDistance = 12.0;
    EXPECT_TRUE(settings == RelatedTracksSettings::readFrom(config()));

    page.findChild<QPushButton*>(QStringLiteral("resetWeightsButton"))->click();
    page.slotApply();
    settings.weights.energyStepCost = RelatedTracksSettings().weights.energyStepCost;
    EXPECT_TRUE(settings == RelatedTracksSettings::readFrom(config()));

    page.slotResetToDefaults();
    page.slotApply();
    EXPECT_TRUE(RelatedTracksSettings() == RelatedTracksSettings::readFrom(config()));
}

} // anonymous namespace
