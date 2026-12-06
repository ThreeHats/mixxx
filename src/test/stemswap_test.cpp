#include "stems/stemswap.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "library/dao/playlistdao.h"
#include "library/trackset/crate/crate.h"
#include "muxic/relatedtracks/trackrelation.h"
#include "stems/stemconversionmanager.h"
#include "stems/stemlinkdao.h"
#include "test/librarytest.h"
#include "track/cue.h"
#include "track/track.h"

namespace {

const int kTestSampleRate = 44100;

class StemSwapTest : public LibraryTest {
  protected:
    TrackPointer addTrack(const QString& suffix) {
        const TrackPointer pTrack = getOrAddTrackByLocation(getTestFile(suffix));
        if (pTrack) {
            // A cue position needs the sample rate of its track.
            pTrack->setAudioProperties(mixxx::audio::ChannelCount(2),
                    mixxx::audio::SampleRate(kTestSampleRate),
                    mixxx::audio::Bitrate(),
                    mixxx::Duration::fromSeconds(10));
        }
        return pTrack;
    }

    PlaylistDAO& playlists() {
        return internalCollection()->getPlaylistDAO();
    }

    mixxx::StemLinkDao& links() {
        return internalCollection()->stemLinks();
    }

    bool isHidden(TrackId trackId) {
        QSqlQuery query(dbConnection());
        query.prepare(QStringLiteral("SELECT mixxx_deleted FROM library WHERE id=:id"));
        query.bindValue(QStringLiteral(":id"), trackId.toVariant());
        EXPECT_TRUE(query.exec());
        EXPECT_TRUE(query.next());
        return query.value(0).toInt() != 0;
    }

    QString dateAdded(TrackId trackId) {
        QSqlQuery query(dbConnection());
        query.prepare(QStringLiteral("SELECT datetime_added FROM library WHERE id=:id"));
        query.bindValue(QStringLiteral(":id"), trackId.toVariant());
        EXPECT_TRUE(query.exec());
        EXPECT_TRUE(query.next());
        return query.value(0).toString();
    }
};

TEST_F(StemSwapTest, LinkDaoWritesReadsAndRemoves) {
    const TrackId sourceId = addTrack(QStringLiteral("-png.mp3"))->getId();
    const TrackId stemId = addTrack(QStringLiteral("-jpg.mp3"))->getId();
    const TrackId otherId = addTrack(QStringLiteral("-vbr.mp3"))->getId();

    EXPECT_FALSE(links().link(stemId, stemId));
    ASSERT_TRUE(links().link(stemId, sourceId));
    EXPECT_EQ(sourceId, links().sourceOfStem(stemId));
    EXPECT_EQ(stemId, links().stemOfSource(sourceId));
    EXPECT_FALSE(links().sourceOfStem(sourceId).isValid());

    // A second link of the source track replaces the first link.
    ASSERT_TRUE(links().link(otherId, sourceId));
    EXPECT_FALSE(links().sourceOfStem(stemId).isValid());
    EXPECT_EQ(otherId, links().stemOfSource(sourceId));

    ASSERT_TRUE(links().unlink(otherId));
    EXPECT_FALSE(links().stemOfSource(sourceId).isValid());

    // The table survives a second open of the database.
    ASSERT_TRUE(links().link(stemId, sourceId));
    links().initialize(dbConnection());
    EXPECT_EQ(sourceId, links().sourceOfStem(stemId));

    // A purge of one of the two tracks removes the link.
    ASSERT_TRUE(links().onPurgingTracks(QList<TrackId>{sourceId}));
    EXPECT_FALSE(links().sourceOfStem(stemId).isValid());
}

TEST_F(StemSwapTest, ReplaceTrackInPlaylistsKeepsThePositions) {
    const TrackId oldId = addTrack(QStringLiteral("-png.mp3"))->getId();
    const TrackId newId = addTrack(QStringLiteral("-jpg.mp3"))->getId();
    const TrackId otherId = addTrack(QStringLiteral("-vbr.mp3"))->getId();

    const int plain = playlists().createPlaylist(QStringLiteral("plain"));
    const int twice = playlists().createPlaylist(QStringLiteral("twice"));
    const int both = playlists().createPlaylist(QStringLiteral("both"));
    const int untouched = playlists().createPlaylist(QStringLiteral("untouched"));
    const int history = playlists().createPlaylist(
            QStringLiteral("history"), PlaylistDAO::PLHT_SET_LOG);
    const int autoDj = playlists().createPlaylist(
            QStringLiteral("queue"), PlaylistDAO::PLHT_AUTO_DJ);
    ASSERT_TRUE(playlists().appendTracksToPlaylist({otherId, oldId, otherId}, plain));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({oldId, otherId, oldId}, twice));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({newId, otherId, oldId}, both));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({otherId}, untouched));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({oldId}, history));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({oldId}, autoDj));

    QSet<int> changed;
    ASSERT_TRUE(playlists().replaceTrackInPlaylists(oldId, newId, &changed));
    EXPECT_EQ((QSet<int>{plain, twice, both, autoDj}), changed);

    EXPECT_EQ((QList<TrackId>{otherId, newId, otherId}),
            playlists().getTrackIdsInPlaylistOrder(plain));
    EXPECT_EQ((QList<TrackId>{newId, otherId, newId}),
            playlists().getTrackIdsInPlaylistOrder(twice));
    // The playlist had the new track, thus it gets no second copy.
    EXPECT_EQ((QList<TrackId>{newId, otherId}),
            playlists().getTrackIdsInPlaylistOrder(both));
    EXPECT_EQ((QList<TrackId>{otherId}),
            playlists().getTrackIdsInPlaylistOrder(untouched));
    // The history tells what was played.
    EXPECT_EQ((QList<TrackId>{oldId}),
            playlists().getTrackIdsInPlaylistOrder(history));
    EXPECT_EQ((QList<TrackId>{newId}),
            playlists().getTrackIdsInPlaylistOrder(autoDj));

    // The membership cache follows.
    EXPECT_TRUE(playlists().isTrackInPlaylist(newId, plain));
    EXPECT_FALSE(playlists().isTrackInPlaylist(oldId, plain));
    EXPECT_FALSE(playlists().isTrackInPlaylist(oldId, both));
    EXPECT_TRUE(playlists().isTrackInPlaylist(oldId, history));
}

TEST_F(StemSwapTest, MoveRelationsOfTrack) {
    const TrackId fromId = addTrack(QStringLiteral("-png.mp3"))->getId();
    const TrackId toId = addTrack(QStringLiteral("-jpg.mp3"))->getId();
    const TrackId otherId = addTrack(QStringLiteral("-vbr.mp3"))->getId();
    auto& relations = internalCollection()->trackRelations();

    ASSERT_TRUE(relations.saveRelation(muxic::TrackRelation(fromId, otherId)));
    ASSERT_TRUE(relations.saveRelation(muxic::TrackRelation(toId, fromId)));

    EXPECT_EQ(1, relations.moveRelationsOfTrack(fromId, toId));
    EXPECT_TRUE(relations.readRelation(toId, otherId));
    EXPECT_FALSE(relations.readRelation(fromId, otherId));
    // The relation of the two tracks stays.
    EXPECT_TRUE(relations.readRelation(toId, fromId));
}

TEST_F(StemSwapTest, StemTakesThePlaceAndTheOriginalComesBack) {
    const TrackPointer pSource = addTrack(QStringLiteral("-png.mp3"));
    const TrackPointer pStem = addTrack(QStringLiteral("-jpg.mp3"));
    const TrackPointer pOther = addTrack(QStringLiteral("-vbr.mp3"));
    ASSERT_TRUE(pSource && pStem && pOther);
    const TrackId sourceId = pSource->getId();
    const TrackId stemId = pStem->getId();
    const TrackId otherId = pOther->getId();

    pSource->setTitle(QStringLiteral("The Source"));
    pSource->setRating(4);
    pSource->setPlayCounter(PlayCounter(7));
    pSource->createAndAddCue(mixxx::CueType::HotCue,
            0,
            mixxx::audio::FramePos(11025),
            mixxx::audio::FramePos());
    trackCollectionManager()->saveTrack(pSource);
    {
        QSqlQuery query(dbConnection());
        ASSERT_TRUE(query.exec(QStringLiteral(
                "UPDATE library SET datetime_added='2020-01-02 03:04:05' WHERE id=%1")
                                       .arg(sourceId.toString())));
    }

    const int playlist = playlists().createPlaylist(QStringLiteral("set"));
    const int history = playlists().createPlaylist(
            QStringLiteral("history"), PlaylistDAO::PLHT_SET_LOG);
    ASSERT_TRUE(playlists().appendTracksToPlaylist({otherId, sourceId}, playlist));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({sourceId}, history));
    Crate crate;
    crate.setName(QStringLiteral("crate"));
    CrateId crateId;
    ASSERT_TRUE(internalCollection()->insertCrate(crate, &crateId));
    ASSERT_TRUE(internalCollection()->addCrateTracks(crateId, {sourceId}));
    auto& relations = internalCollection()->trackRelations();
    ASSERT_TRUE(relations.saveRelation(muxic::TrackRelation(sourceId, otherId)));
    auto& meta = internalCollection()->getMuxicTrackMetaDAO();
    ASSERT_TRUE(meta.setEnergy(sourceId, 8));

    // The stem track takes the place.
    const mixxx::StemSwapResult result = mixxx::useStemInPlace(
            trackCollectionManager(), pSource, pStem, true);
    ASSERT_TRUE(result.ok) << result.message.toStdString();

    EXPECT_EQ(sourceId, links().sourceOfStem(stemId));
    EXPECT_QSTRING_EQ(QStringLiteral("The Source"), pStem->getTitle());
    EXPECT_EQ(4, pStem->getRating());
    EXPECT_EQ(7, pStem->getTimesPlayed());
    ASSERT_NE(nullptr, pStem->findHotcueByIndex(0));
    EXPECT_NEAR(11025.0, pStem->findHotcueByIndex(0)->getPosition().value(), 1.0);
    EXPECT_QSTRING_EQ(dateAdded(sourceId), dateAdded(stemId));
    EXPECT_EQ((QList<TrackId>{otherId, stemId}),
            playlists().getTrackIdsInPlaylistOrder(playlist));
    EXPECT_EQ((QList<TrackId>{sourceId}),
            playlists().getTrackIdsInPlaylistOrder(history));
    EXPECT_EQ((QSet<CrateId>{crateId}),
            internalCollection()->crates().collectCrateIdsOfTracks({stemId}));
    EXPECT_TRUE(internalCollection()->crates().collectCrateIdsOfTracks({sourceId}).isEmpty());
    EXPECT_TRUE(relations.readRelation(stemId, otherId));
    EXPECT_EQ(8, meta.read(stemId).energy.value_or(0));
    EXPECT_TRUE(isHidden(sourceId));
    EXPECT_FALSE(isHidden(stemId));

    // A second call changes nothing.
    EXPECT_TRUE(mixxx::useStemInPlace(trackCollectionManager(), pSource, pStem, true).ok);
    // A track of a link cannot go into a second link.
    EXPECT_FALSE(mixxx::useStemInPlace(trackCollectionManager(), pOther, pStem, true).ok);
    EXPECT_FALSE(mixxx::useStemInPlace(trackCollectionManager(), pSource, pOther, true).ok);
    EXPECT_FALSE(isHidden(otherId));

    // A cue that the stem track gets while it is in place goes back.
    pStem->createAndAddCue(mixxx::CueType::HotCue,
            1,
            mixxx::audio::FramePos(22050),
            mixxx::audio::FramePos());
    pStem->setRating(5);

    TrackPointer pBackSource;
    TrackPointer pBackStem;
    // The source track names the link as well as the stem track.
    const mixxx::StemSwapResult back = mixxx::useOriginal(
            trackCollectionManager(), pSource, &pBackSource, &pBackStem);
    ASSERT_TRUE(back.ok) << back.message.toStdString();
    EXPECT_EQ(pSource, pBackSource);
    EXPECT_EQ(pStem, pBackStem);

    EXPECT_FALSE(links().sourceOfStem(stemId).isValid());
    EXPECT_FALSE(isHidden(sourceId));
    EXPECT_FALSE(isHidden(stemId));
    EXPECT_EQ(5, pSource->getRating());
    ASSERT_NE(nullptr, pSource->findHotcueByIndex(1));
    EXPECT_NEAR(22050.0, pSource->findHotcueByIndex(1)->getPosition().value(), 1.0);
    EXPECT_EQ((QList<TrackId>{otherId, sourceId}),
            playlists().getTrackIdsInPlaylistOrder(playlist));
    EXPECT_EQ((QSet<CrateId>{crateId}),
            internalCollection()->crates().collectCrateIdsOfTracks({sourceId}));
    EXPECT_TRUE(relations.readRelation(sourceId, otherId));

    // No link is left to undo.
    EXPECT_FALSE(mixxx::useOriginal(trackCollectionManager(), pStem).ok);
}

TEST_F(StemSwapTest, AStemTrackInUseKeepsItsCues) {
    const TrackPointer pSource = addTrack(QStringLiteral("-png.mp3"));
    const TrackPointer pStem = addTrack(QStringLiteral("-jpg.mp3"));
    ASSERT_TRUE(pSource && pStem);
    pSource->createAndAddCue(mixxx::CueType::HotCue,
            0,
            mixxx::audio::FramePos(11025),
            mixxx::audio::FramePos());
    pStem->createAndAddCue(mixxx::CueType::HotCue,
            0,
            mixxx::audio::FramePos(33075),
            mixxx::audio::FramePos());
    pSource->setPlayCounter(PlayCounter(3));

    ASSERT_TRUE(mixxx::useStemInPlace(trackCollectionManager(), pSource, pStem, false).ok);
    ASSERT_NE(nullptr, pStem->findHotcueByIndex(0));
    EXPECT_NEAR(33075.0, pStem->findHotcueByIndex(0)->getPosition().value(), 1.0);
    EXPECT_EQ(3, pStem->getTimesPlayed());
}

TEST_F(StemSwapTest, TheMenuActionsFindTheOtherTrackOfThePair) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString sourcePath = dir.filePath(QStringLiteral("a track.mp3"));
    const QString stemPath = dir.filePath(QStringLiteral("a track.stem.mp4"));
    const QString alonePath = dir.filePath(QStringLiteral("alone.mp3"));
    ASSERT_TRUE(QFile::copy(getTestFile(QStringLiteral("-png.mp3")), sourcePath));
    ASSERT_TRUE(QFile::copy(getTestFile(QStringLiteral("-png.mp3")), alonePath));
    ASSERT_TRUE(QFile::copy(
            getTestDir().filePath(QStringLiteral("stems/sin_AAC_256kbps_VBR.stem.mp4")),
            stemPath));
    const TrackPointer pSource = getOrAddTrackByLocation(sourcePath);
    const TrackPointer pAlone = getOrAddTrackByLocation(alonePath);
    ASSERT_TRUE(pSource && pAlone);
    const int playlist = playlists().createPlaylist(QStringLiteral("set"));
    ASSERT_TRUE(playlists().appendTracksToPlaylist({pSource->getId()}, playlist));

    mixxx::StemConversionManager manager(config(), trackCollectionManager());

    // The source track: the stem file next to it comes into the library.
    auto summary = manager.useStemsInPlace({pSource, pAlone});
    EXPECT_EQ(1, summary.changed);
    // The track with no stem file gives one line.
    EXPECT_EQ(1, summary.messages.size());
    const TrackId stemId = links().stemOfSource(pSource->getId());
    ASSERT_TRUE(stemId.isValid());
    const TrackPointer pStem = trackCollectionManager()->getTrackById(stemId);
    ASSERT_TRUE(pStem);
    EXPECT_QSTRING_EQ(stemPath, pStem->getLocation());
    EXPECT_EQ((QList<TrackId>{stemId}), playlists().getTrackIdsInPlaylistOrder(playlist));
    EXPECT_TRUE(isHidden(pSource->getId()));

    summary = manager.useOriginals({pStem});
    EXPECT_EQ(1, summary.changed);
    EXPECT_TRUE(summary.messages.isEmpty());
    EXPECT_EQ((QList<TrackId>{pSource->getId()}),
            playlists().getTrackIdsInPlaylistOrder(playlist));
    EXPECT_FALSE(isHidden(pSource->getId()));

    // The stem track: the source track is the track next to it with its name.
    summary = manager.useStemsInPlace({pStem});
    EXPECT_EQ(1, summary.changed);
    EXPECT_EQ(pSource->getId(), links().sourceOfStem(stemId));
    EXPECT_EQ((QList<TrackId>{stemId}), playlists().getTrackIdsInPlaylistOrder(playlist));

    // A track with no link gives one line.
    summary = manager.useOriginals({pAlone});
    EXPECT_EQ(0, summary.changed);
    EXPECT_EQ(1, summary.messages.size());
}

} // anonymous namespace
