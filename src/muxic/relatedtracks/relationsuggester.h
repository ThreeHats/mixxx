#pragma once

#include <QList>
#include <QString>
#include <optional>

#include "proto/keys.pb.h"

namespace muxic {

/// The values of the rank of a suggestion that the user can set, with
/// their defaults. See RelationSuggester.
struct SuggestionWeights {
    /// A track that is further away than this distance is not a suggestion.
    double maxBpmDistance = 25.0;
    /// True if the half tempo and the double tempo of a track count as
    /// its tempo.
    bool halfDoubleTempo = true;
    double ratedBoost = 5.0;
    double cueBoost = 5.0;
    double energyStepCost = 1.0;
    double danceabilityCost = 5.0;

    friend bool operator==(const SuggestionWeights& lhs,
            const SuggestionWeights& rhs) = default;
};

/// Finds the tracks that can follow a reference track, from the tempo and
/// the key, and ranks them. The harmonic rule is
/// KeyUtils::getCompatibleKeys(), which walks the Circle of Fifths. Upstream
/// pull request 16554 by FaithfulSparrow tints the library rows with the
/// same rule.
///
/// The rank of a track:
/// - The tempo distance is the smallest gap, in BPM of the reference track,
///   between the reference tempo and the tempo, the double tempo or the
///   half tempo of the track. A smaller distance ranks higher.
/// - Each BPM of distance costs one point up to kSteepBpmDistance. After
///   that the cost grows with the square of the distance.
/// - A track with a rating of 1 to 5 gets Weights::ratedBoost points.
/// - A track with a hot cue or a saved loop gets Weights::cueBoost points.
/// - Each step of energy between the track and the reference track costs
///   Weights::energyStepCost points. A track without an energy value pays
///   for kMissingEnergySteps steps.
/// - The gap in danceability, from 0 to 1, costs Weights::danceabilityCost
///   points for the full range. A track without a value pays for a gap of
///   kMissingDanceabilityGap.
/// - A reference track without energy or danceability gives no cost for
///   that value.
///
/// The user sets the values of Weights in the preferences, see
/// RelatedTracksSettings.
class RelationSuggester {
  public:
    /// A track that is further away than this distance is not a suggestion.
    static constexpr double kMaxBpmDistance = SuggestionWeights().maxBpmDistance;
    /// Up to this distance each BPM costs one point.
    static constexpr double kSteepBpmDistance = 10.0;
    static constexpr double kRatedBoost = SuggestionWeights().ratedBoost;
    static constexpr double kCueBoost = SuggestionWeights().cueBoost;
    static constexpr double kEnergyStepCost = SuggestionWeights().energyStepCost;
    static constexpr double kMissingEnergySteps = 2.0;
    static constexpr double kDanceabilityCost = SuggestionWeights().danceabilityCost;
    static constexpr double kMissingDanceabilityGap = 0.2;

    using Weights = SuggestionWeights;

    /// The tempo distance of a track, see the class comment. Returns 0 for
    /// a reference tempo of zero, and the reference tempo for a track
    /// without a tempo.
    static double bpmDistance(double referenceBpm,
            double bpm,
            bool halfDoubleTempo = true);

    /// The cost in points of a tempo distance.
    static double bpmPenalty(double distance);

    /// The points of a track. A higher score ranks higher.
    static double score(double referenceBpm,
            double bpm,
            bool rated,
            bool hasCue,
            const Weights& weights = Weights());

    /// The SQL of bpmDistance() for a BPM column. Empty for a reference
    /// tempo of zero.
    static QString bpmDistanceSql(double referenceBpm,
            const QString& bpmColumn,
            bool halfDoubleTempo = true);

    /// The SQL of score() for the columns of a library row.
    static QString scoreSql(double referenceBpm,
            const QString& bpmColumn,
            const QString& ratingColumn,
            const QString& hasCueCondition,
            const Weights& weights = Weights());

    /// The cost in points of the energy and the danceability of a track.
    static double metaPenalty(std::optional<int> referenceEnergy,
            std::optional<int> energy,
            std::optional<double> referenceDanceability,
            std::optional<double> danceability,
            const Weights& weights = Weights());

    /// The SQL of metaPenalty() for two expressions that give the energy
    /// and the danceability of a library row, or NULL. Empty for a
    /// reference track without the two values.
    static QString metaPenaltySql(std::optional<int> referenceEnergy,
            std::optional<double> referenceDanceability,
            const QString& energyExpression,
            const QString& danceabilityExpression,
            const Weights& weights = Weights());

    /// The keys that mix with the reference key: the key itself, the
    /// relative major or minor, and one step each way on the wheel.
    static QList<mixxx::track::io::key::ChromaticKey> compatibleKeys(
            mixxx::track::io::key::ChromaticKey referenceKey);
};

} // namespace muxic
