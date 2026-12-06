#pragma once

#include <QList>
#include <QSqlDatabase>

#include "track/trackid.h"

namespace mixxx {

/// Reads and writes the fork table muxic_stem_links. A row says that a stem
/// track stands in place of its source track: the playlists and the crates
/// hold the stem track, and the source track is hidden.
///
/// The table is outside the schema of upstream, thus this class makes it
/// when the database opens. The muxic hub reads the table to give Plex the
/// source file of a stem track.
class StemLinkDao {
  public:
    /// Makes the table if it is absent and keeps the connection.
    void initialize(const QSqlDatabase& database);
    void finish();

    /// Writes the link. A link of one of the two tracks that exists is
    /// replaced.
    bool link(TrackId stemTrackId, TrackId sourceTrackId);
    /// Removes the link of the stem track.
    bool unlink(TrackId stemTrackId);

    /// The source track of a stem track, or an invalid id.
    TrackId sourceOfStem(TrackId stemTrackId) const;
    /// The stem track that stands in place of a source track, or an invalid
    /// id.
    TrackId stemOfSource(TrackId sourceTrackId) const;

    /// Removes the links of tracks that leave the library. Call it inside
    /// the purge transaction, in the idiom of CrateStorage.
    bool onPurgingTracks(const QList<TrackId>& trackIds);

    /// Removes the links of track ids that the library does not have. The
    /// hub can purge a track while Mixxx is closed. Returns the number of
    /// rows.
    int deleteOrphanedRows();

  private:
    TrackId readId(const QString& selectColumn,
            const QString& whereColumn,
            TrackId trackId) const;

    QSqlDatabase m_database;
};

} // namespace mixxx
