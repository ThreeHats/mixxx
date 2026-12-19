#include "muxic/relatedtracks/relationsuggester.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

#include "track/keyutils.h"

namespace muxic {

namespace {

QString sqlNumber(double value) {
    return QString::number(value, 'f', 4);
}

} // anonymous namespace

// static
double RelationSuggester::bpmDistance(
        double referenceBpm, double bpm, bool halfDoubleTempo) {
    if (referenceBpm <= 0.0) {
        return 0.0;
    }
    if (bpm <= 0.0) {
        return referenceBpm;
    }
    if (!halfDoubleTempo) {
        return std::fabs(bpm - referenceBpm);
    }
    // A track at the half or the double tempo mixes as well as one at the
    // same tempo.
    return std::min({std::fabs(bpm - referenceBpm),
            std::fabs(bpm * 2.0 - referenceBpm),
            std::fabs(bpm * 0.5 - referenceBpm)});
}

// static
double RelationSuggester::bpmPenalty(double distance) {
    const double steep = std::max(0.0, distance - kSteepBpmDistance);
    return distance + steep * steep / 2.0;
}

// static
double RelationSuggester::score(double referenceBpm,
        double bpm,
        bool rated,
        bool hasCue,
        const Weights& weights) {
    double points = -bpmPenalty(
            bpmDistance(referenceBpm, bpm, weights.halfDoubleTempo));
    if (rated) {
        points += weights.ratedBoost;
    }
    if (hasCue) {
        points += weights.cueBoost;
    }
    return points;
}

// static
QString RelationSuggester::bpmDistanceSql(
        double referenceBpm, const QString& bpmColumn, bool halfDoubleTempo) {
    if (referenceBpm <= 0.0) {
        return QString();
    }
    // A NULL tempo counts as zero, as in bpmDistance(). The SQLite min()
    // with more than one argument returns the smallest argument.
    const QString bpm = QStringLiteral("IFNULL(%1,0)").arg(bpmColumn);
    const QString reference = sqlNumber(referenceBpm);
    if (!halfDoubleTempo) {
        return QStringLiteral("(CASE WHEN %1<=0 THEN %2 ELSE abs(%1-%2) END)")
                .arg(bpm, reference);
    }
    return QStringLiteral("(CASE WHEN %1<=0 THEN %2 ELSE min(abs(%1-%2),abs(%1*2-%2),abs(%1*0.5-%2)) END)")
            .arg(bpm, reference);
}

// static
QString RelationSuggester::scoreSql(double referenceBpm,
        const QString& bpmColumn,
        const QString& ratingColumn,
        const QString& hasCueCondition,
        const Weights& weights) {
    QStringList terms;
    const QString distance = bpmDistanceSql(
            referenceBpm, bpmColumn, weights.halfDoubleTempo);
    if (!distance.isEmpty()) {
        const QString steep = QStringLiteral("max(0,%1-%2)")
                                      .arg(distance, sqlNumber(kSteepBpmDistance));
        terms.append(QStringLiteral("-(%1+%2*%2/2.0)").arg(distance, steep));
    }
    terms.append(QStringLiteral("(CASE WHEN IFNULL(%1,0)>0 THEN %2 ELSE 0 END)")
                         .arg(ratingColumn, sqlNumber(weights.ratedBoost)));
    terms.append(QStringLiteral("(CASE WHEN %1 THEN %2 ELSE 0 END)")
                         .arg(hasCueCondition, sqlNumber(weights.cueBoost)));
    return QChar('(') + terms.join(QChar('+')) + QChar(')');
}

// static
double RelationSuggester::metaPenalty(std::optional<int> referenceEnergy,
        std::optional<int> energy,
        std::optional<double> referenceDanceability,
        std::optional<double> danceability,
        const Weights& weights) {
    double points = 0.0;
    if (referenceEnergy) {
        const double steps = energy
                ? std::abs(*energy - *referenceEnergy)
                : kMissingEnergySteps;
        points += steps * weights.energyStepCost;
    }
    if (referenceDanceability) {
        const double gap = danceability
                ? std::fabs(*danceability - *referenceDanceability)
                : kMissingDanceabilityGap;
        points += gap * weights.danceabilityCost;
    }
    return points;
}

// static
QString RelationSuggester::metaPenaltySql(std::optional<int> referenceEnergy,
        std::optional<double> referenceDanceability,
        const QString& energyExpression,
        const QString& danceabilityExpression,
        const Weights& weights) {
    // abs() of NULL is NULL, thus IFNULL gives the cost of a missing value.
    QStringList terms;
    if (referenceEnergy) {
        terms.append(QStringLiteral("IFNULL(abs(%1-%2)*%3,%4)")
                             .arg(energyExpression,
                                     QString::number(*referenceEnergy),
                                     sqlNumber(weights.energyStepCost),
                                     sqlNumber(kMissingEnergySteps * weights.energyStepCost)));
    }
    if (referenceDanceability) {
        terms.append(QStringLiteral("IFNULL(abs(%1-%2)*%3,%4)")
                             .arg(danceabilityExpression,
                                     sqlNumber(*referenceDanceability),
                                     sqlNumber(weights.danceabilityCost),
                                     sqlNumber(kMissingDanceabilityGap *
                                             weights.danceabilityCost)));
    }
    if (terms.isEmpty()) {
        return QString();
    }
    return QChar('(') + terms.join(QChar('+')) + QChar(')');
}

// static
QList<mixxx::track::io::key::ChromaticKey> RelationSuggester::compatibleKeys(
        mixxx::track::io::key::ChromaticKey referenceKey) {
    return KeyUtils::getCompatibleKeys(referenceKey);
}

} // namespace muxic
