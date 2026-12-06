#include "stems/stemswap.h"

#include <QCoreApplication>
#include <QSqlQuery>

#include "library/queryutil.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "stems/stemtrackcopy.h"
#include "track/track.h"
#include "util/assert.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("StemSwap");

QString tr(const char* text) {
    return QCoreApplication::translate("mixxx::StemConversionManager", text);
}

mixxx::StemSwapResult failure(const QString& message) {
    kLogger.warning() << message;
    return mixxx::StemSwapResult{false, message};
}

/// The play counter and the date of one track for another track. A save of
/// the track does not write the date, thus a statement writes it.
void copyTrackHistory(const QSqlDatabase& database, const Track& from, Track* pTo) {
    pTo->setPlayCounter(from.getPlayCounter());
    const QDateTime dateAdded = from.getDateAdded();
    if (!dateAdded.isValid()) {
        return;
    }
    pTo->setDateAdded(dateAdded);
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
            "UPDATE library SET datetime_added="
            "(SELECT datetime_added FROM library WHERE id=:fromId) "
            "WHERE id=:toId"));
    query.bindValue(QStringLiteral(":fromId"), from.getId().toVariant());
    query.bindValue(QStringLiteral(":toId"), pTo->getId().toVariant());
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
    }
}

/// The fork values of one track for another track. A value that the other
/// track has already stays, because the hub computes the values per file.
void fillTrackMeta(muxic::TrackMetaDao* pDao, TrackId fromId, TrackId toId) {
    const muxic::TrackMeta from = pDao->read(fromId);
    const muxic::TrackMeta to = pDao->read(toId);
    if (from.energy && !to.energy) {
        pDao->setEnergy(toId, from.energy);
    }
    if (from.danceability && !to.danceability) {
        pDao->setDanceability(toId, from.danceability);
    }
    if (!from.tags.isEmpty() && to.tags.isEmpty()) {
        pDao->setTags(toId, from.tags);
    }
}

void moveCrates(TrackCollection* pCollection, TrackId fromId, TrackId toId) {
    const QSet<CrateId> crateIds =
            pCollection->crates().collectCrateIdsOfTracks(QList<TrackId>{fromId});
    for (const CrateId& crateId : crateIds) {
        pCollection->addCrateTracks(crateId, QList<TrackId>{toId});
        pCollection->removeCrateTracks(crateId, QList<TrackId>{fromId});
    }
}

} // anonymous namespace

namespace mixxx {

StemSwapResult useStemInPlace(TrackCollectionManager* pTrackCollectionManager,
        const TrackPointer& pSourceTrack,
        const TrackPointer& pStemTrack,
        bool copyTrackData) {
    VERIFY_OR_DEBUG_ASSERT(pTrackCollectionManager && pSourceTrack && pStemTrack) {
        return failure(tr("The track is not in the library."));
    }
    TrackCollection* const pCollection = pTrackCollectionManager->internalCollection();
    const TrackId sourceId = pSourceTrack->getId();
    const TrackId stemId = pStemTrack->getId();
    if (!sourceId.isValid() || !stemId.isValid() || sourceId == stemId) {
        return failure(tr("The track is not in the library."));
    }

    StemLinkDao& links = pCollection->stemLinks();
    if (links.sourceOfStem(stemId) == sourceId) {
        // The stem track stands in place already.
        return StemSwapResult{true, QString()};
    }
    if (links.sourceOfStem(stemId).isValid() || links.stemOfSource(stemId).isValid() ||
            links.sourceOfStem(sourceId).isValid() || links.stemOfSource(sourceId).isValid()) {
        return failure(tr(
                "One of the two tracks is in use with another stem file. "
                "Use \"Use Original\" on that track first."));
    }

    // The link goes first. The hub reads a stem track with a link as its
    // source file. A stem track in a playlist with no link looks to the hub
    // like a track that left the playlist, and it would remove the track on
    // Plex.
    if (!links.link(stemId, sourceId)) {
        return failure(tr("The link of the stem track cannot be written."));
    }

    if (copyTrackData) {
        copyTrackToStem(*pSourceTrack, pStemTrack.get());
    }
    copyTrackHistory(pCollection->database(), *pSourceTrack, pStemTrack.get());
    pTrackCollectionManager->saveTrack(pStemTrack);

    fillTrackMeta(&pCollection->getMuxicTrackMetaDAO(), sourceId, stemId);
    if (!pCollection->getPlaylistDAO().replaceTrackInPlaylists(sourceId, stemId)) {
        // No playlist changed, thus the link must not stay.
        links.unlink(stemId);
        return failure(tr("The playlists cannot be changed."));
    }
    pCollection->trackRelations().moveRelationsOfTrack(sourceId, stemId);
    moveCrates(pCollection, sourceId, stemId);

    // No playlist holds the source track now, thus the hide asks nothing.
    if (!pTrackCollectionManager->hideTracks(QList<TrackId>{sourceId})) {
        return failure(tr("The stem track is in place, but the source track cannot be hidden."));
    }
    kLogger.info() << "Stem track" << stemId << "stands in place of track" << sourceId;
    return StemSwapResult{true, QString()};
}

StemSwapResult useOriginal(TrackCollectionManager* pTrackCollectionManager,
        const TrackPointer& pTrack,
        TrackPointer* ppSourceTrack,
        TrackPointer* ppStemTrack) {
    VERIFY_OR_DEBUG_ASSERT(pTrackCollectionManager && pTrack) {
        return failure(tr("The track is not in the library."));
    }
    TrackCollection* const pCollection = pTrackCollectionManager->internalCollection();
    StemLinkDao& links = pCollection->stemLinks();

    TrackId stemId = pTrack->getId();
    TrackId sourceId = links.sourceOfStem(stemId);
    if (!sourceId.isValid()) {
        // The caller gave the source track.
        sourceId = stemId;
        stemId = links.stemOfSource(sourceId);
    }
    if (!sourceId.isValid() || !stemId.isValid()) {
        return failure(tr("The track does not stand in place of another track."));
    }
    const TrackPointer pSourceTrack = pTrackCollectionManager->getTrackById(sourceId);
    const TrackPointer pStemTrack = pTrackCollectionManager->getTrackById(stemId);
    if (!pSourceTrack || !pStemTrack) {
        return failure(tr("The source track is not in the library."));
    }
    if (ppSourceTrack) {
        *ppSourceTrack = pSourceTrack;
    }
    if (ppStemTrack) {
        *ppStemTrack = pStemTrack;
    }

    if (!pTrackCollectionManager->unhideTracks(QList<TrackId>{sourceId})) {
        return failure(tr("The source track cannot be shown again."));
    }

    // The stem track was the track in use, thus its cues and its grid win.
    copyTrackToStem(*pStemTrack, pSourceTrack.get());
    copyTrackHistory(pCollection->database(), *pStemTrack, pSourceTrack.get());
    pTrackCollectionManager->saveTrack(pSourceTrack);

    fillTrackMeta(&pCollection->getMuxicTrackMetaDAO(), stemId, sourceId);
    if (!pCollection->getPlaylistDAO().replaceTrackInPlaylists(stemId, sourceId)) {
        // The link stays, because the playlists hold the stem track.
        return failure(tr("The playlists cannot be changed."));
    }
    pCollection->trackRelations().moveRelationsOfTrack(stemId, sourceId);
    moveCrates(pCollection, stemId, sourceId);

    // The link goes last, for the reason that it goes first in the other
    // direction.
    if (!links.unlink(stemId)) {
        return failure(tr("The link of the stem track cannot be removed."));
    }
    kLogger.info() << "Track" << sourceId << "is back in place of stem track" << stemId;
    return StemSwapResult{true, QString()};
}

} // namespace mixxx
