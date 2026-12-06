#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include "engine/engine.h"
#include "preferences/usersettings.h"
#include "stems/stemconversionjob.h"
#include "track/track_decl.h"

class TrackCollectionManager;
class QWidget;

namespace mixxx {

class DlgStemConversion;

/// The queue of the stem conversions. It runs one job at a time, because a
/// separation model takes the memory of the graphics card.
class StemConversionManager : public QObject {
    Q_OBJECT

  public:
    struct JobStatus {
        int id = 0;
        QString title;
        StemConversionJob::State state = StemConversionJob::State::Queued;
        double progress = 0.0;
        QString message;
        QString outputFilePath;
    };

    StemConversionManager(UserSettingsPointer pConfig,
            TrackCollectionManager* pTrackCollectionManager,
            QObject* pParent = nullptr);
    ~StemConversionManager() override;

    /// Put the tracks in the queue. Returns the number of new jobs.
    int enqueue(const TrackPointerList& tracks);

    void cancel(int jobId);
    void cancelAll();
    /// Drop the jobs that are done, failed or cancelled.
    void clearFinished();

    QList<JobStatus> jobStatuses() const;

    /// The result of a menu action on a list of tracks.
    struct SwapSummary {
        int changed = 0;
        /// One line per track that did not change.
        QStringList messages;
    };

    /// Put the stem file of each track in place of the track. A track of
    /// the list is a source track or its stem track. The stem file must
    /// exist.
    SwapSummary useStemsInPlace(const TrackPointerList& tracks);
    /// Put each source track back in place of its stem track.
    SwapSummary useOriginals(const TrackPointerList& tracks);

    /// Let a swap load the new track on each stopped deck that holds the
    /// old track. The owner connects loadTrackToPlayer first.
    void setDeckSwapEnabled(bool enabled) {
        m_deckSwapEnabled = enabled;
    }

    /// Load the new track on each stopped deck that holds the old track,
    /// at the same play position. A deck that plays keeps its track.
    void swapOnStoppedDecks(const TrackPointer& pOldTrack, const TrackPointer& pNewTrack);

    /// Show the one conversion window. It belongs to the top level window of
    /// the given widget.
    void showConversions(QWidget* pParent);

  signals:
    void jobsChanged();
    void loadTrackToPlayer(TrackPointer pTrack,
            const QString& group,
            mixxx::StemChannelSelection stemMask,
            bool play);

  private slots:
    void slotDeckTrackChanged(const QString& group,
            TrackPointer pNewTrack,
            TrackPointer pOldTrack);

  private:
    struct JobEntry {
        JobStatus status;
        QPointer<StemConversionJob> pJob;
    };

    void scheduleStartNext();
    void startNext();
    void onJobFinished(int jobId);
    void addStemTrackToLibrary(JobEntry* pEntry);
    int indexOfJob(int jobId) const;
    /// The track of the library that a stem file in the same directory
    /// comes from, or nullptr with a message.
    TrackPointer findSourceOfStemTrack(const TrackPointer& pStemTrack, QString* pMessage) const;
    bool isOutputPathTaken(const QString& outputFilePath) const;

    const UserSettingsPointer m_pConfig;
    TrackCollectionManager* const m_pTrackCollectionManager;

    QList<JobEntry> m_jobs;
    QPointer<DlgStemConversion> m_pDialog;
    int m_nextJobId;
    bool m_startScheduled;

    struct DeckPosition {
        TrackPointer pTrack;
        double playPosition = 0.0;
    };
    /// The play position that a deck gets when the new track is loaded.
    QHash<QString, DeckPosition> m_pendingDeckPositions;
    bool m_deckSwapEnabled;
    bool m_deckSignalConnected;
};

} // namespace mixxx
