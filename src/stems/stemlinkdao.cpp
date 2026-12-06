#include "stems/stemlinkdao.h"

#include <QSqlQuery>

#include "library/queryutil.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("StemLinkDao");

const QString kTable = QStringLiteral("muxic_stem_links");
const QString kStemColumn = QStringLiteral("stem_track_id");
const QString kSourceColumn = QStringLiteral("source_track_id");

const QString kCreateTable = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS muxic_stem_links ("
        "stem_track_id INTEGER PRIMARY KEY REFERENCES library(id),"
        "source_track_id INTEGER NOT NULL UNIQUE REFERENCES library(id))");

} // anonymous namespace

namespace mixxx {

void StemLinkDao::initialize(const QSqlDatabase& database) {
    m_database = database;
    QSqlQuery query(m_database);
    if (!query.exec(kCreateTable)) {
        LOG_FAILED_QUERY(query);
        return;
    }
    const int orphans = deleteOrphanedRows();
    if (orphans > 0) {
        kLogger.info() << "Removed" << orphans << "links of tracks that left the library";
    }
}

void StemLinkDao::finish() {
    m_database = QSqlDatabase();
}

bool StemLinkDao::link(TrackId stemTrackId, TrackId sourceTrackId) {
    if (!stemTrackId.isValid() || !sourceTrackId.isValid() ||
            stemTrackId == sourceTrackId || !m_database.isOpen()) {
        return false;
    }
    QSqlQuery query(m_database);
    // Each column is unique, thus the replace removes an old link of the
    // stem track and an old link of the source track.
    query.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO %1 (%2, %3) VALUES (:stemId, :sourceId)")
                          .arg(kTable, kStemColumn, kSourceColumn));
    query.bindValue(QStringLiteral(":stemId"), stemTrackId.toVariant());
    query.bindValue(QStringLiteral(":sourceId"), sourceTrackId.toVariant());
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }
    return true;
}

bool StemLinkDao::unlink(TrackId stemTrackId) {
    if (!stemTrackId.isValid() || !m_database.isOpen()) {
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM %1 WHERE %2=:stemId")
                          .arg(kTable, kStemColumn));
    query.bindValue(QStringLiteral(":stemId"), stemTrackId.toVariant());
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }
    return true;
}

TrackId StemLinkDao::readId(const QString& selectColumn,
        const QString& whereColumn,
        TrackId trackId) const {
    if (!trackId.isValid() || !m_database.isOpen()) {
        return TrackId();
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT %1 FROM %2 WHERE %3=:trackId")
                          .arg(selectColumn, kTable, whereColumn));
    query.bindValue(QStringLiteral(":trackId"), trackId.toVariant());
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return TrackId();
    }
    if (!query.next()) {
        return TrackId();
    }
    return TrackId(query.value(0));
}

TrackId StemLinkDao::sourceOfStem(TrackId stemTrackId) const {
    return readId(kSourceColumn, kStemColumn, stemTrackId);
}

TrackId StemLinkDao::stemOfSource(TrackId sourceTrackId) const {
    return readId(kStemColumn, kSourceColumn, sourceTrackId);
}

bool StemLinkDao::onPurgingTracks(const QList<TrackId>& trackIds) {
    if (!m_database.isOpen()) {
        return true;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
            "DELETE FROM %1 WHERE %2=:trackId OR %3=:trackId")
                          .arg(kTable, kStemColumn, kSourceColumn));
    for (const auto& trackId : trackIds) {
        query.bindValue(QStringLiteral(":trackId"), trackId.toVariant());
        if (!query.exec()) {
            LOG_FAILED_QUERY(query);
            return false;
        }
    }
    return true;
}

int StemLinkDao::deleteOrphanedRows() {
    if (!m_database.isOpen()) {
        return 0;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
            "DELETE FROM %1 WHERE %2 NOT IN (SELECT id FROM library) "
            "OR %3 NOT IN (SELECT id FROM library)")
                          .arg(kTable, kStemColumn, kSourceColumn));
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return 0;
    }
    return query.numRowsAffected();
}

} // namespace mixxx
