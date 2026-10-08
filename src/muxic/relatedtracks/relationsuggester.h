#pragma once

#include <QList>
#include <QString>

#include "proto/keys.pb.h"

namespace muxic {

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
/// - A track with a rating of 1 to 5 gets kRatedBoost points.
/// - A track with a hot cue or a saved loop gets kCueBoost points.
class RelationSuggester {
  public:
    /// A track that is further away than this distance is not a suggestion.
    static constexpr double kMaxBpmDistance = 25.0;
    /// Up to this distance each BPM costs one point.
    static constexpr double kSteepBpmDistance = 10.0;
    static constexpr double kRatedBoost = 5.0;
    static constexpr double kCueBoost = 5.0;

    /// The tempo distance of a track, see the class comment. Returns 0 for
    /// a reference tempo of zero, and the reference tempo for a track
    /// without a tempo.
    static double bpmDistance(double referenceBpm, double bpm);

    /// The cost in points of a tempo distance.
    static double bpmPenalty(double distance);

    /// The points of a track. A higher score ranks higher.
    static double score(double referenceBpm, double bpm, bool rated, bool hasCue);

    /// The SQL of bpmDistance() for a BPM column. Empty for a reference
    /// tempo of zero.
    static QString bpmDistanceSql(double referenceBpm, const QString& bpmColumn);

    /// The SQL of score() for the columns of a library row.
    static QString scoreSql(double referenceBpm,
            const QString& bpmColumn,
            const QString& ratingColumn,
            const QString& hasCueCondition);

    /// The keys that mix with the reference key: the key itself, the
    /// relative major or minor, and one step each way on the wheel.
    static QList<mixxx::track::io::key::ChromaticKey> compatibleKeys(
            mixxx::track::io::key::ChromaticKey referenceKey);
};

} // namespace muxic
