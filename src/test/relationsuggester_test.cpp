#include "muxic/relatedtracks/relationsuggester.h"

#include <gtest/gtest.h>

#include <QSet>

#include "track/keyutils.h"

using mixxx::track::io::key::ChromaticKey;
using muxic::RelationSuggester;

namespace {

constexpr int kNumKeys = 24;

ChromaticKey keyAt(int index) {
    // The key values run from C_MAJOR (1) to B_MINOR (24).
    return static_cast<ChromaticKey>(index + 1);
}

} // anonymous namespace

TEST(RelationSuggesterTest, BpmDistanceHoldsHalfAndDoubleTime) {
    EXPECT_DOUBLE_EQ(2.0, RelationSuggester::bpmDistance(128.0, 130.0));
    EXPECT_DOUBLE_EQ(2.0, RelationSuggester::bpmDistance(128.0, 126.0));
    // 65 BPM plays as 130 BPM.
    EXPECT_DOUBLE_EQ(2.0, RelationSuggester::bpmDistance(128.0, 65.0));
    // 256 BPM plays as 128 BPM.
    EXPECT_DOUBLE_EQ(0.0, RelationSuggester::bpmDistance(128.0, 256.0));
}

TEST(RelationSuggesterTest, BpmDistanceOfAnUnknownTempo) {
    EXPECT_DOUBLE_EQ(0.0, RelationSuggester::bpmDistance(0.0, 128.0));
    EXPECT_DOUBLE_EQ(128.0, RelationSuggester::bpmDistance(128.0, 0.0));
}

TEST(RelationSuggesterTest, BpmPenaltyGrowsFasterAfterTenBpm) {
    EXPECT_DOUBLE_EQ(0.0, RelationSuggester::bpmPenalty(0.0));
    EXPECT_DOUBLE_EQ(5.0, RelationSuggester::bpmPenalty(5.0));
    EXPECT_DOUBLE_EQ(10.0, RelationSuggester::bpmPenalty(10.0));
    const double step10to12 =
            RelationSuggester::bpmPenalty(12.0) - RelationSuggester::bpmPenalty(10.0);
    const double step12to14 =
            RelationSuggester::bpmPenalty(14.0) - RelationSuggester::bpmPenalty(12.0);
    EXPECT_GT(step10to12, 2.0);
    EXPECT_GT(step12to14, step10to12);
}

TEST(RelationSuggesterTest, ARatingAndACueEachGiveTheSameBoost) {
    const double plain = RelationSuggester::score(128.0, 128.0, false, false);
    const double rated = RelationSuggester::score(128.0, 128.0, true, false);
    const double cued = RelationSuggester::score(128.0, 128.0, false, true);
    const double both = RelationSuggester::score(128.0, 128.0, true, true);
    EXPECT_DOUBLE_EQ(RelationSuggester::kRatedBoost, rated - plain);
    EXPECT_DOUBLE_EQ(RelationSuggester::kCueBoost, cued - plain);
    EXPECT_DOUBLE_EQ(rated - plain + cued - plain, both - plain);
}

TEST(RelationSuggesterTest, ACloserTempoRanksHigher) {
    EXPECT_GT(RelationSuggester::score(128.0, 129.0, false, false),
            RelationSuggester::score(128.0, 131.0, false, false));
    EXPECT_GT(RelationSuggester::score(128.0, 64.5, false, false),
            RelationSuggester::score(128.0, 131.0, false, false));
}

TEST(RelationSuggesterTest, CompatibleKeysOfAnUnknownKeyAreEmpty) {
    EXPECT_TRUE(RelationSuggester::compatibleKeys(
            mixxx::track::io::key::INVALID)
                        .isEmpty());
}

TEST(RelationSuggesterTest, EveryKeyHasSixCamelotNeighbours) {
    for (int i = 0; i < kNumKeys; ++i) {
        const ChromaticKey key = keyAt(i);
        const QList<ChromaticKey> keys = RelationSuggester::compatibleKeys(key);
        QSet<int> uniqueKeys;
        for (const auto compatibleKey : keys) {
            uniqueKeys.insert(static_cast<int>(compatibleKey));
        }
        EXPECT_EQ(6, static_cast<int>(uniqueKeys.size()))
                << "key " << static_cast<int>(key);
    }
}

namespace {

bool keyIsCompatible(ChromaticKey key, ChromaticKey referenceKey) {
    return RelationSuggester::compatibleKeys(referenceKey).contains(key);
}

} // anonymous namespace

TEST(RelationSuggesterTest, CamelotNeighboursOfEveryKey) {
    for (int i = 0; i < kNumKeys; ++i) {
        const ChromaticKey key = keyAt(i);
        const int wheelNumber = KeyUtils::keyToOpenKeyNumber(key);
        const bool major = KeyUtils::keyIsMajor(key);
        const int stepUp = wheelNumber == 12 ? 1 : wheelNumber + 1;
        const int stepDown = wheelNumber == 1 ? 12 : wheelNumber - 1;

        // The key itself, the relative major or minor, and one step in each
        // direction on both rings of the wheel.
        EXPECT_TRUE(keyIsCompatible(key, key));
        EXPECT_TRUE(keyIsCompatible(
                KeyUtils::openKeyNumberToKey(wheelNumber, !major), key));
        EXPECT_TRUE(keyIsCompatible(
                KeyUtils::openKeyNumberToKey(stepUp, major), key));
        EXPECT_TRUE(keyIsCompatible(
                KeyUtils::openKeyNumberToKey(stepDown, major), key));

        // Two steps away on the wheel does not mix.
        const int twoStepsUp = stepUp == 12 ? 1 : stepUp + 1;
        EXPECT_FALSE(keyIsCompatible(
                KeyUtils::openKeyNumberToKey(twoStepsUp, major), key));
    }
}

TEST(RelationSuggesterTest, MatchesKeyIsSymmetric) {
    for (int i = 0; i < kNumKeys; ++i) {
        const ChromaticKey key1 = keyAt(i);
        for (int j = 0; j < kNumKeys; ++j) {
            const ChromaticKey key2 = keyAt(j);
            EXPECT_EQ(keyIsCompatible(key1, key2),
                    keyIsCompatible(key2, key1))
                    << "keys " << static_cast<int>(key1) << " and "
                    << static_cast<int>(key2);
        }
    }
}

TEST(RelationSuggesterTest, MetaPenaltyCountsTheEnergyAndTheDanceability) {
    // Two steps of energy, and a fifth of the danceability range.
    EXPECT_DOUBLE_EQ(3.0, RelationSuggester::metaPenalty(5, 7, 0.5, 0.7));
    EXPECT_DOUBLE_EQ(0.0, RelationSuggester::metaPenalty(5, 5, 0.5, 0.5));
}

TEST(RelationSuggesterTest, MetaPenaltyOfMissingValues) {
    // A track without the values pays the two fixed costs.
    EXPECT_DOUBLE_EQ(3.0,
            RelationSuggester::metaPenalty(5, std::nullopt, 0.5, std::nullopt));
    // A reference track without the values gives no cost.
    EXPECT_DOUBLE_EQ(0.0,
            RelationSuggester::metaPenalty(std::nullopt, 7, std::nullopt, 0.7));
    EXPECT_TRUE(RelationSuggester::metaPenaltySql(
            std::nullopt, std::nullopt, QStringLiteral("e"), QStringLiteral("d"))
                        .isEmpty());
}

TEST(RelationSuggesterTest, TheWeightsSetThePointsOfTheScore) {
    RelationSuggester::Weights weights;
    weights.ratedBoost = 2.0;
    weights.cueBoost = 0.0;
    weights.energyStepCost = 3.0;
    weights.danceabilityCost = 10.0;
    EXPECT_DOUBLE_EQ(2.0,
            RelationSuggester::score(128.0, 128.0, true, true, weights));
    // Two steps of energy, and a fifth of the danceability range.
    EXPECT_DOUBLE_EQ(8.0,
            RelationSuggester::metaPenalty(5, 7, 0.5, 0.7, weights));
    // A track without the values pays for two steps and for a fifth.
    EXPECT_DOUBLE_EQ(8.0,
            RelationSuggester::metaPenalty(
                    5, std::nullopt, 0.5, std::nullopt, weights));
}

TEST(RelationSuggesterTest, TheHalfAndTheDoubleTempoCanCountAsFar) {
    EXPECT_DOUBLE_EQ(0.0, RelationSuggester::bpmDistance(128.0, 64.0, true));
    EXPECT_DOUBLE_EQ(64.0, RelationSuggester::bpmDistance(128.0, 64.0, false));
    EXPECT_DOUBLE_EQ(2.0, RelationSuggester::bpmDistance(128.0, 130.0, false));
}
