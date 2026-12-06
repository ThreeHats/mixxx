#include "stems/stemconversionmanager.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlQuery>
#include <algorithm>

#include "control/controlobject.h"
#include "library/queryutil.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "mixer/playerinfo.h"
#include "mixer/playermanager.h"
#include "moc_stemconversionmanager.cpp"
#include "stems/dlgstemconversion.h"
#include "stems/stemswap.h"
#include "stems/stemtrackcopy.h"
#include "track/track.h"
#include "track/trackref.h"
#include "util/assert.h"
#include "util/fileinfo.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("StemConversionManager");

const QString kStemFileSuffix = QStringLiteral(".stem.mp4");

bool isStemFile(const QString& location) {
    return location.endsWith(kStemFileSuffix, Qt::CaseInsensitive);
}

QString trackLabel(const TrackPointer& pTrack) {
    const QString title = pTrack->getTitle();
    return title.isEmpty() ? pTrack->getLocation() : title;
}

} // anonymous namespace

namespace mixxx {

StemConversionManager::StemConversionManager(UserSettingsPointer pConfig,
        TrackCollectionManager* pTrackCollectionManager,
        QObject* pParent)
        : QObject(pParent),
          m_pConfig(std::move(pConfig)),
          m_pTrackCollectionManager(pTrackCollectionManager),
          m_nextJobId(1),
          m_startScheduled(false),
          m_deckSwapEnabled(false),
          m_deckSignalConnected(false) {
}

StemConversionManager::~StemConversionManager() {
    cancelAll();
}

int StemConversionManager::enqueue(const TrackPointerList& tracks) {
    const StemConversionSettings settings = StemConversionSettings::readFrom(m_pConfig);
    int added = 0;
    for (const TrackPointer& pTrack : tracks) {
        if (!pTrack) {
            continue;
        }
        auto* pJob = new StemConversionJob(settings, pTrack, this);
        JobEntry entry;
        entry.status.id = m_nextJobId++;
        entry.status.title = pJob->sourceTitle();
        entry.status.outputFilePath = pJob->outputFilePath();

        // Two jobs that write one file would race.
        if (isOutputPathTaken(entry.status.outputFilePath)) {
            entry.status.state = StemConversionJob::State::Failed;
            entry.status.message =
                    tr("Another conversion in the list writes \"%1\".")
                            .arg(entry.status.outputFilePath);
            delete pJob;
            m_jobs.append(entry);
            added++;
            continue;
        }

        entry.pJob = pJob;
        const int jobId = entry.status.id;
        connect(pJob, &StemConversionJob::changed, this, [this, jobId] {
            const int index = indexOfJob(jobId);
            if (index < 0 || !m_jobs.at(index).pJob) {
                return;
            }
            m_jobs[index].status.state = m_jobs.at(index).pJob->state();
            m_jobs[index].status.progress = m_jobs.at(index).pJob->progress();
            emit jobsChanged();
        });
        connect(pJob, &StemConversionJob::finished, this, [this, jobId] {
            onJobFinished(jobId);
        });
        m_jobs.append(entry);
        added++;
    }
    if (added > 0) {
        emit jobsChanged();
        scheduleStartNext();
    }
    return added;
}

bool StemConversionManager::isOutputPathTaken(const QString& outputFilePath) const {
    if (outputFilePath.isEmpty()) {
        return false;
    }
    for (const JobEntry& entry : m_jobs) {
        if (entry.pJob && entry.status.outputFilePath == outputFilePath) {
            return true;
        }
    }
    return false;
}

void StemConversionManager::cancel(int jobId) {
    const int index = indexOfJob(jobId);
    if (index < 0) {
        return;
    }
    if (m_jobs.at(index).pJob) {
        m_jobs.at(index).pJob->cancel();
    }
}

void StemConversionManager::cancelAll() {
    for (const JobEntry& entry : std::as_const(m_jobs)) {
        if (entry.pJob) {
            entry.pJob->cancel();
        }
    }
}

void StemConversionManager::clearFinished() {
    const int before = m_jobs.size();
    m_jobs.erase(std::remove_if(m_jobs.begin(),
                         m_jobs.end(),
                         [](const JobEntry& entry) {
                             return !entry.pJob;
                         }),
            m_jobs.end());
    if (m_jobs.size() != before) {
        emit jobsChanged();
    }
}

QList<StemConversionManager::JobStatus> StemConversionManager::jobStatuses() const {
    QList<JobStatus> statuses;
    statuses.reserve(m_jobs.size());
    for (const JobEntry& entry : m_jobs) {
        statuses.append(entry.status);
    }
    return statuses;
}

void StemConversionManager::scheduleStartNext() {
    if (m_startScheduled) {
        return;
    }
    // The event loop breaks the chain of a list of jobs that all fail at
    // once, thus no call frame nests per job.
    m_startScheduled = true;
    QMetaObject::invokeMethod(this, &StemConversionManager::startNext, Qt::QueuedConnection);
}

void StemConversionManager::startNext() {
    m_startScheduled = false;
    StemConversionJob* pNext = nullptr;
    for (const JobEntry& entry : std::as_const(m_jobs)) {
        if (!entry.pJob) {
            continue;
        }
        if (entry.pJob->state() != StemConversionJob::State::Queued) {
            // One job at a time.
            return;
        }
        if (!pNext) {
            pNext = entry.pJob;
        }
    }
    if (pNext) {
        pNext->start();
    }
}

void StemConversionManager::onJobFinished(int jobId) {
    const int index = indexOfJob(jobId);
    VERIFY_OR_DEBUG_ASSERT(index >= 0 && m_jobs.at(index).pJob) {
        return;
    }
    JobEntry& entry = m_jobs[index];
    entry.status.state = entry.pJob->state();
    entry.status.progress = entry.pJob->progress();
    entry.status.message = entry.pJob->errorMessage();
    entry.status.outputFilePath = entry.pJob->outputFilePath();

    if (entry.status.state == StemConversionJob::State::Succeeded) {
        addStemTrackToLibrary(&entry);
    }

    entry.pJob->deleteLater();
    entry.pJob.clear();
    emit jobsChanged();
    scheduleStartNext();
}

void StemConversionManager::addStemTrackToLibrary(JobEntry* pEntry) {
    VERIFY_OR_DEBUG_ASSERT(pEntry && pEntry->pJob && m_pTrackCollectionManager) {
        return;
    }
    const TrackPointer pSourceTrack = pEntry->pJob->sourceTrack();
    auto fileInfo = FileInfo(pEntry->status.outputFilePath);
    fileInfo.checkFileExists();
    const TrackPointer pStemTrack =
            m_pTrackCollectionManager->getOrAddTrack(TrackRef::fromFileInfo(fileInfo));
    if (!pStemTrack) {
        pEntry->status.state = StemConversionJob::State::Failed;
        pEntry->status.message = tr("The stem file cannot be added to the library.");
        return;
    }

    QStringList messages;
    bool inPlace = false;
    if (StemConversionSettings::readFrom(m_pConfig).replaceInPlace()) {
        const StemSwapResult result = useStemInPlace(
                m_pTrackCollectionManager, pSourceTrack, pStemTrack, true);
        inPlace = result.ok;
        if (result.ok) {
            swapOnStoppedDecks(pSourceTrack, pStemTrack);
        } else {
            messages.append(tr(
                    "The stem track is in the library, but not in "
                    "place of the source track. %1")
                                    .arg(result.message));
        }
    }
    if (!inPlace) {
        copyTrackToStem(*pSourceTrack, pStemTrack.get());
        m_pTrackCollectionManager->saveTrack(pStemTrack);
    }

    const audio::SampleRate sourceSampleRate = pSourceTrack->getSampleRate();
    const audio::SampleRate stemSampleRate = pStemTrack->getSampleRate();
    if (sourceSampleRate.isValid() && stemSampleRate.isValid() &&
            sourceSampleRate != stemSampleRate) {
        messages.append(
                tr("The stem file has %1 Hz and the source has %2 Hz. The cue "
                   "points and the grid keep their time, not their frame.")
                        .arg(QString::number(stemSampleRate.value()),
                                QString::number(sourceSampleRate.value())));
        kLogger.info() << "Stem file sample rate" << stemSampleRate
                       << "differs from the source rate" << sourceSampleRate;
    }
    if (!messages.isEmpty()) {
        pEntry->status.message = messages.join(QLatin1Char(' '));
    }
}

StemConversionManager::SwapSummary StemConversionManager::useStemsInPlace(
        const TrackPointerList& tracks) {
    SwapSummary summary;
    VERIFY_OR_DEBUG_ASSERT(m_pTrackCollectionManager) {
        return summary;
    }
    const StemConversionSettings settings = StemConversionSettings::readFrom(m_pConfig);
    for (const TrackPointer& pTrack : tracks) {
        if (!pTrack) {
            continue;
        }
        TrackPointer pSourceTrack;
        TrackPointer pStemTrack;
        QString message;
        if (isStemFile(pTrack->getLocation())) {
            pStemTrack = pTrack;
            pSourceTrack = findSourceOfStemTrack(pTrack, &message);
        } else {
            pSourceTrack = pTrack;
            const QString stemFilePath = settings.outputFilePathFor(pTrack->getLocation());
            if (QFileInfo::exists(stemFilePath)) {
                pStemTrack = m_pTrackCollectionManager->getOrAddTrack(
                        TrackRef::fromFilePath(stemFilePath));
            }
            if (!pStemTrack) {
                message = tr("It has no stem file. Convert it first.");
            }
        }
        if (!pSourceTrack || !pStemTrack) {
            summary.messages.append(QStringLiteral("%1: %2").arg(trackLabel(pTrack), message));
            continue;
        }
        // A stem track with cues was in use, thus it keeps its own cues
        // and its own grid.
        const bool copyTrackData = pStemTrack->getCuePoints().isEmpty();
        const StemSwapResult result = useStemInPlace(
                m_pTrackCollectionManager, pSourceTrack, pStemTrack, copyTrackData);
        if (!result.ok) {
            summary.messages.append(
                    QStringLiteral("%1: %2").arg(trackLabel(pTrack), result.message));
            continue;
        }
        swapOnStoppedDecks(pSourceTrack, pStemTrack);
        summary.changed++;
    }
    return summary;
}

StemConversionManager::SwapSummary StemConversionManager::useOriginals(
        const TrackPointerList& tracks) {
    SwapSummary summary;
    VERIFY_OR_DEBUG_ASSERT(m_pTrackCollectionManager) {
        return summary;
    }
    for (const TrackPointer& pTrack : tracks) {
        if (!pTrack) {
            continue;
        }
        TrackPointer pSourceTrack;
        TrackPointer pStemTrack;
        const StemSwapResult result = useOriginal(
                m_pTrackCollectionManager, pTrack, &pSourceTrack, &pStemTrack);
        if (!result.ok) {
            summary.messages.append(
                    QStringLiteral("%1: %2").arg(trackLabel(pTrack), result.message));
            continue;
        }
        swapOnStoppedDecks(pStemTrack, pSourceTrack);
        summary.changed++;
    }
    return summary;
}

TrackPointer StemConversionManager::findSourceOfStemTrack(
        const TrackPointer& pStemTrack, QString* pMessage) const {
    TrackCollection* const pCollection = m_pTrackCollectionManager->internalCollection();
    // A link names the source track, also when the files are apart.
    const TrackId linkedId = pCollection->stemLinks().sourceOfStem(pStemTrack->getId());
    if (linkedId.isValid()) {
        return m_pTrackCollectionManager->getTrackById(linkedId);
    }

    const QFileInfo stemFileInfo(pStemTrack->getLocation());
    QString baseName = stemFileInfo.fileName();
    baseName.chop(kStemFileSuffix.size());

    QList<TrackId> candidates;
    QSqlQuery query(pCollection->database());
    query.prepare(QStringLiteral(
            "SELECT library.id, track_locations.filename FROM library "
            "JOIN track_locations ON track_locations.id=library.location "
            "WHERE track_locations.directory=:directory"));
    query.bindValue(QStringLiteral(":directory"), stemFileInfo.absolutePath());
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
    }
    while (query.next()) {
        const QString fileName = query.value(1).toString();
        if (isStemFile(fileName)) {
            continue;
        }
        if (QFileInfo(fileName).completeBaseName() == baseName) {
            candidates.append(TrackId(query.value(0)));
        }
    }
    if (candidates.size() == 1) {
        return m_pTrackCollectionManager->getTrackById(candidates.constFirst());
    }
    *pMessage = candidates.isEmpty()
            ? tr("The library has no source track next to the stem file. "
                 "Select the source track.")
            : tr("More than one track next to the stem file has its name. "
                 "Select the source track.");
    return nullptr;
}

void StemConversionManager::swapOnStoppedDecks(
        const TrackPointer& pOldTrack, const TrackPointer& pNewTrack) {
    if (!m_deckSwapEnabled || !pOldTrack || !pNewTrack) {
        return;
    }
    if (!m_deckSignalConnected) {
        connect(&PlayerInfo::instance(),
                &PlayerInfo::trackChanged,
                this,
                &StemConversionManager::slotDeckTrackChanged);
        m_deckSignalConnected = true;
    }
    const QMap<QString, TrackPointer> loadedTracks = PlayerInfo::instance().getLoadedTracks();
    for (auto it = loadedTracks.constBegin(); it != loadedTracks.constEnd(); ++it) {
        const QString& group = it.key();
        // The track cache holds one object for each track.
        if (it.value() != pOldTrack || !PlayerManager::isDeckGroup(group)) {
            continue;
        }
        // A deck that plays keeps its track. The next load from a playlist
        // gets the new track.
        if (ControlObject::get(ConfigKey(group, QStringLiteral("play"))) > 0) {
            continue;
        }
        DeckPosition deckPosition;
        deckPosition.pTrack = pNewTrack;
        deckPosition.playPosition =
                ControlObject::get(ConfigKey(group, QStringLiteral("playposition")));
        m_pendingDeckPositions.insert(group, deckPosition);
        emit loadTrackToPlayer(pNewTrack, group, StemChannelSelection(), false);
    }
}

void StemConversionManager::slotDeckTrackChanged(const QString& group,
        TrackPointer pNewTrack,
        TrackPointer pOldTrack) {
    Q_UNUSED(pOldTrack);
    const auto it = m_pendingDeckPositions.constFind(group);
    if (it == m_pendingDeckPositions.constEnd()) {
        return;
    }
    if (!pNewTrack) {
        // The deck ejects the old track before it loads the new track.
        return;
    }
    const DeckPosition deckPosition = it.value();
    m_pendingDeckPositions.erase(it);
    if (pNewTrack != deckPosition.pTrack) {
        return;
    }
    // The two files have one length, thus the same fraction is the same
    // time.
    ControlObject::set(ConfigKey(group, QStringLiteral("playposition")),
            deckPosition.playPosition);
}

void StemConversionManager::showConversions(QWidget* pParent) {
    QWidget* pTopLevel = pParent ? pParent->window() : nullptr;
    if (!m_pDialog) {
        m_pDialog = new DlgStemConversion(pTopLevel, this);
    }
    m_pDialog->show();
    m_pDialog->raise();
    m_pDialog->activateWindow();
}

int StemConversionManager::indexOfJob(int jobId) const {
    for (int index = 0; index < m_jobs.size(); ++index) {
        if (m_jobs.at(index).status.id == jobId) {
            return index;
        }
    }
    return -1;
}

} // namespace mixxx
