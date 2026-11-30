#include "backend.h"
#include "portalfilepicker.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMediaPlayer>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <algorithm>

namespace {

const QStringList kSpeakerPalette = {
    "#4ECDC4", "#FFD60A", "#FF6B6B", "#A78BFA", "#34D399", "#F59E0B", "#60A5FA", "#F472B6"
};

const QStringList kFemaleVoices = {
    "en-US-JennyNeural", "en-US-AriaNeural", "en-GB-SoniaNeural", "en-US-EmmaNeural",
    "en-US-AvaNeural", "en-AU-NatashaNeural", "en-CA-ClaraNeural", "en-US-MichelleNeural"
};

const QStringList kMaleVoices = {
    "en-US-GuyNeural", "en-US-DavisNeural", "en-GB-RyanNeural", "en-US-BrianNeural",
    "en-US-AndrewNeural", "en-AU-WilliamNeural", "en-CA-LiamNeural", "en-US-ChristopherNeural"
};

struct BuiltinVoice {
    const char *shortName;
    const char *display;
    const char *locale;
    const char *gender;
    const char *personalities;
};

const BuiltinVoice kDefaultVoices[] = {
    {"en-US-JennyNeural", "Jenny", "en-US", "Female", "Friendly, Considerate, Comfort"},
    {"en-US-GuyNeural", "Guy", "en-US", "Male", "Passion"},
    {"en-US-AriaNeural", "Aria", "en-US", "Female", "Positive, Confident"},
    {"en-US-DavisNeural", "Davis", "en-US", "Male", "Soothing, Calm"},
    {"en-US-EmmaNeural", "Emma", "en-US", "Female", "Cheerful, Clear, Conversational"},
    {"en-US-BrianNeural", "Brian", "en-US", "Male", "Approachable, Casual, Sincere"},
    {"en-US-AvaNeural", "Ava", "en-US", "Female", "Expressive, Caring, Pleasant"},
    {"en-US-AndrewNeural", "Andrew", "en-US", "Male", "Warm, Confident, Authentic"},
    {"en-US-ChristopherNeural", "Christopher", "en-US", "Male", "Reliable, Authority"},
    {"en-US-MichelleNeural", "Michelle", "en-US", "Female", "Friendly, Pleasant"},
    {"en-GB-SoniaNeural", "Sonia", "en-GB", "Female", "Friendly, Positive"},
    {"en-GB-RyanNeural", "Ryan", "en-GB", "Male", "Friendly, Positive"},
    {"en-GB-LibbyNeural", "Libby", "en-GB", "Female", "Friendly, Positive"},
    {"en-GB-ThomasNeural", "Thomas", "en-GB", "Male", "Friendly, Positive"},
    {"en-AU-NatashaNeural", "Natasha", "en-AU", "Female", "Friendly, Positive"},
    {"en-AU-WilliamNeural", "William", "en-AU", "Male", "Friendly, Positive"},
    {"en-CA-ClaraNeural", "Clara", "en-CA", "Female", "Friendly, Positive"},
    {"en-CA-LiamNeural", "Liam", "en-CA", "Male", "Friendly, Positive"},
};

QString cleanDisplayName(const QString &shortName, const QString &friendlyName) {
    // FriendlyName looks like: "Microsoft Jenny Online (Natural) - English (United States)"
    if (!friendlyName.isEmpty()) {
        static const QRegularExpression re(R"(^Microsoft\s+(.+?)\s+(?:Online|Multilingual))");
        const auto m = re.match(friendlyName);
        if (m.hasMatch())
            return m.captured(1).trimmed();
    }
    // Fallback from shortName: en-US-JennyNeural -> Jenny
    const QStringList parts = shortName.split('-');
    if (parts.size() >= 3) {
        QString name = parts.mid(2).join(' ');
        name.remove("Neural");
        return name.trimmed();
    }
    return shortName;
}

QString cleanSpeakerLabel(const QString &displayName) {
    QString label = displayName.trimmed();
    static const QRegularExpression suffixRe(R"(\s*(?:Multilingual|Expressive)$)",
                                             QRegularExpression::CaseInsensitiveOption);
    label.remove(suffixRe);
    return label.trimmed().isEmpty() ? displayName.trimmed() : label.trimmed();
}

int parsePauseTagMs(const QString &line) {
    static const QRegularExpression re(
        R"(^\s*[\[\(]\s*pause\s*[:=]?\s*(\d+(?:\.\d+)?)\s*(ms|s|sec|secs|seconds?)?\s*[\]\)]\s*$)",
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(line);
    if (!m.hasMatch())
        return -1;
    const double val = m.captured(1).toDouble();
    const QString unit = m.captured(2).toLower();
    if (unit == "ms")
        return qBound(0, static_cast<int>(qRound(val)), 30000);
    return qBound(0, static_cast<int>(qRound(val * 1000.0)), 30000);
}

QPair<QString, QString> matchSpeakerPrefix(const QString &line) {
    // Match "Speaker Name: spoken text" or "**Speaker Name:** spoken text"
    static const QRegularExpression re(
        R"(^\s*\*{0,2}([A-Za-z][A-Za-z0-9 ._-]{0,24}?)\*{0,2}\s*:\s*\*{0,2}\s*(.+)$)");
    const auto m = re.match(line);
    if (!m.hasMatch())
        return {};
    const QString speaker = m.captured(1).trimmed();
    const QString body = m.captured(2).trimmed();
    const QString lower = speaker.toLower();
    if (lower == "http" || lower == "https" || lower == "ftp" || lower == "note")
        return {};
    if (body.isEmpty())
        return {};
    return {speaker, body};
}

} // namespace

// ---------------- SpeakerModel ----------------

int SpeakerModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_speakers.size();
}

QVariant SpeakerModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_speakers.size())
        return {};
    const auto &s = m_speakers.at(index.row());
    const auto meta = m_voiceMeta.value(s.voice);
    switch (role) {
    case IdRole: return s.id;
    case NameRole: return s.name;
    case VoiceRole: return s.voice;
    case VoiceDisplayRole: return !meta.display.isEmpty() ? meta.display : cleanSpeakerLabel(cleanDisplayName(s.voice, {}));
    case RateRole: return s.rate;
    case PitchRole: return s.pitch;
    case DefaultPauseMsRole: return s.defaultPauseMs;
    case ColorRole: return s.color;
    case IsAutoPoolRole: return s.isAutoPool;
    case LocaleRole: {
        if (!meta.locale.isEmpty())
            return meta.locale;
        const QStringList parts = s.voice.split('-');
        return parts.size() >= 2 ? parts.at(0) + '-' + parts.at(1) : QString();
    }
    case GenderRole: return meta.gender;
    case LineCountRole: return m_lineCounts.value(s.id, 0);
    default: return {};
    }
}

QHash<int, QByteArray> SpeakerModel::roleNames() const {
    return {
        {IdRole, "speakerId"},
        {NameRole, "name"},
        {VoiceRole, "voice"},
        {VoiceDisplayRole, "voiceDisplay"},
        {RateRole, "rate"},
        {PitchRole, "pitch"},
        {DefaultPauseMsRole, "defaultPauseMs"},
        {ColorRole, "color"},
        {IsAutoPoolRole, "isAutoPool"},
        {LocaleRole, "locale"},
        {GenderRole, "gender"},
        {LineCountRole, "lineCount"}
    };
}

void SpeakerModel::setSpeakers(const QVector<Speaker> &speakers) {
    beginResetModel();
    m_speakers = speakers;
    endResetModel();
}

void SpeakerModel::setVoiceMetaLookup(const QHash<QString, VoiceMeta> &lookup) {
    m_voiceMeta = lookup;
    if (!m_speakers.isEmpty())
        emit dataChanged(index(0), index(m_speakers.size() - 1), {VoiceDisplayRole, LocaleRole, GenderRole});
}

void SpeakerModel::setLineCounts(const QHash<QString, int> &counts) {
    m_lineCounts = counts;
    if (!m_speakers.isEmpty())
        emit dataChanged(index(0), index(m_speakers.size() - 1), {LineCountRole});
}

void SpeakerModel::notifyUpdated(int row) {
    if (row >= 0 && row < m_speakers.size())
        emit dataChanged(index(row), index(row));
}

// ---------------- ScriptLineModel ----------------

int ScriptLineModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_lines.size();
}

const Speaker *ScriptLineModel::findSpeaker(const QString &id) const {
    if (!m_speakers)
        return nullptr;
    for (const auto &s : *m_speakers) {
        if (s.id == id)
            return &s;
    }
    return m_speakers->isEmpty() ? nullptr : &m_speakers->first();
}

QVariant ScriptLineModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_lines.size())
        return {};
    const auto &l = m_lines.at(index.row());
    const Speaker *sp = findSpeaker(l.speakerId);
    switch (role) {
    case IdRole: return l.id;
    case SpeakerIdRole: return l.speakerId;
    case SpeakerNameRole: return sp ? sp->name : QStringLiteral("Speaker");
    case SpeakerColorRole: return sp ? sp->color : QStringLiteral("#FFD60A");
    case SpeakerVoiceRole: return sp ? sp->voice : QString();
    case SpeakerVoiceDisplayRole: return sp ? cleanDisplayName(sp->voice, {}) : QString();
    case TextRole: return l.text;
    case PauseMsRole: return l.pauseMs;
    case HasRateOverrideRole: return l.hasRateOverride;
    case RateOverrideRole: return l.rateOverride;
    case HasPitchOverrideRole: return l.hasPitchOverride;
    case PitchOverrideRole: return l.pitchOverride;
    case ClipStateRole: return l.clipState;
    case ClipErrorRole: return l.clipError;
    case DurationMsRole: return l.durationMs;
    default: return {};
    }
}

QHash<int, QByteArray> ScriptLineModel::roleNames() const {
    return {
        {IdRole, "lineId"},
        {SpeakerIdRole, "speakerId"},
        {SpeakerNameRole, "speakerName"},
        {SpeakerColorRole, "speakerColor"},
        {SpeakerVoiceRole, "speakerVoice"},
        {SpeakerVoiceDisplayRole, "speakerVoiceDisplay"},
        {TextRole, "text"},
        {PauseMsRole, "pauseMs"},
        {HasRateOverrideRole, "hasRateOverride"},
        {RateOverrideRole, "rateOverride"},
        {HasPitchOverrideRole, "hasPitchOverride"},
        {PitchOverrideRole, "pitchOverride"},
        {ClipStateRole, "clipState"},
        {ClipErrorRole, "clipError"},
        {DurationMsRole, "durationMs"}
    };
}

void ScriptLineModel::setLines(const QVector<ScriptLine> &lines) {
    beginResetModel();
    m_lines = lines;
    endResetModel();
}

void ScriptLineModel::insertLine(int row, const ScriptLine &line) {
    const int pos = qBound(0, row, m_lines.size());
    beginInsertRows(QModelIndex(), pos, pos);
    m_lines.insert(pos, line);
    endInsertRows();
}

void ScriptLineModel::removeLineAt(int row) {
    if (row < 0 || row >= m_lines.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_lines.removeAt(row);
    endRemoveRows();
}

void ScriptLineModel::moveLineAt(int fromRow, int toRow) {
    if (fromRow < 0 || fromRow >= m_lines.size() || toRow < 0 || toRow >= m_lines.size() || fromRow == toRow)
        return;
    const int dest = toRow > fromRow ? toRow + 1 : toRow;
    if (!beginMoveRows(QModelIndex(), fromRow, fromRow, QModelIndex(), dest))
        return;
    m_lines.move(fromRow, toRow);
    endMoveRows();
}

void ScriptLineModel::setSpeakers(const QVector<Speaker> *speakers) {
    m_speakers = speakers;
}

void ScriptLineModel::notifyUpdated(int row) {
    if (row >= 0 && row < m_lines.size())
        emit dataChanged(index(row), index(row));
}

void ScriptLineModel::notifySpeakerChanged() {
    if (!m_lines.isEmpty())
        emit dataChanged(index(0), index(m_lines.size() - 1),
                         {SpeakerNameRole, SpeakerColorRole, SpeakerVoiceRole, SpeakerVoiceDisplayRole});
}

// ---------------- VoiceModel ----------------

int VoiceModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_filtered.size();
}

QVariant VoiceModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size())
        return {};
    const auto &v = m_filtered.at(index.row());
    switch (role) {
    case ShortNameRole: return v.shortName;
    case DisplayNameRole: return v.displayName;
    case FriendlyNameRole: return v.friendlyName;
    case LocaleRole: return v.locale;
    case GenderRole: return v.gender;
    case PersonalitiesRole: return v.personalities.join(", ");
    case CategoriesRole: return v.categories.join(", ");
    case IsFavoriteRole: return v.isFavorite;
    default: return {};
    }
}

QHash<int, QByteArray> VoiceModel::roleNames() const {
    return {
        {ShortNameRole, "shortName"},
        {DisplayNameRole, "displayName"},
        {FriendlyNameRole, "friendlyName"},
        {LocaleRole, "locale"},
        {GenderRole, "gender"},
        {PersonalitiesRole, "personalities"},
        {CategoriesRole, "categories"},
        {IsFavoriteRole, "isFavorite"}
    };
}

void VoiceModel::setAllVoices(const QVector<VoiceEntry> &voices) {
    m_allVoices = voices;
    for (auto &v : m_allVoices)
        v.isFavorite = m_favorites.contains(v.shortName);
    rebuildFiltered();
}

void VoiceModel::setFavorites(const QStringList &favorites) {
    m_favorites = favorites;
    for (auto &v : m_allVoices)
        v.isFavorite = m_favorites.contains(v.shortName);
    rebuildFiltered();
}

void VoiceModel::setSearch(const QString &s) {
    if (m_search == s) return;
    m_search = s;
    rebuildFiltered();
    emit filterChanged();
}

void VoiceModel::setLocaleFilter(const QString &l) {
    if (m_localeFilter == l) return;
    m_localeFilter = l;
    rebuildFiltered();
    emit filterChanged();
}

void VoiceModel::setGenderFilter(const QString &g) {
    if (m_genderFilter == g) return;
    m_genderFilter = g;
    rebuildFiltered();
    emit filterChanged();
}

void VoiceModel::setFavoritesOnly(bool f) {
    if (m_favoritesOnly == f) return;
    m_favoritesOnly = f;
    rebuildFiltered();
    emit filterChanged();
}

void VoiceModel::rebuildFiltered() {
    beginResetModel();
    m_filtered.clear();
    const QString q = m_search.trimmed().toLower();
    const QString loc = m_localeFilter.trimmed().toLower();
    const QString gen = m_genderFilter.trimmed().toLower();

    for (const auto &v : m_allVoices) {
        if (m_favoritesOnly && !v.isFavorite)
            continue;
        if (!loc.isEmpty() && loc != "all") {
            if (!v.locale.toLower().startsWith(loc))
                continue;
        }
        if (!gen.isEmpty() && gen != "all") {
            if (v.gender.toLower() != gen)
                continue;
        }
        if (!q.isEmpty()) {
            const bool match = v.shortName.toLower().contains(q)
                || v.displayName.toLower().contains(q)
                || v.friendlyName.toLower().contains(q)
                || v.locale.toLower().contains(q)
                || v.personalities.join(' ').toLower().contains(q)
                || v.categories.join(' ').toLower().contains(q);
            if (!match)
                continue;
        }
        m_filtered.append(v);
    }

    // Pin favorite voices to the top, then sort by locale and display name.
    std::stable_sort(m_filtered.begin(), m_filtered.end(), [](const VoiceEntry &a, const VoiceEntry &b) {
        if (a.isFavorite != b.isFavorite)
            return a.isFavorite;
        if (a.locale != b.locale) {
            // Put en-US, en-GB, en-AU, en-CA ahead of other locales.
            auto rank = [](const QString &l) {
                if (l == "en-US") return 0;
                if (l == "en-GB") return 1;
                if (l == "en-AU") return 2;
                if (l == "en-CA") return 3;
                if (l.startsWith("en-")) return 4;
                return 5;
            };
            const int ra = rank(a.locale), rb = rank(b.locale);
            if (ra != rb) return ra < rb;
            return a.locale < b.locale;
        }
        return a.displayName < b.displayName;
    });
    endResetModel();
}

// ---------------- Backend ----------------

Backend::Backend(FilePicker *picker, const QString &cacheDir, const QString &pythonOverride, QObject *parent)
    : QObject(parent),
      m_picker(picker),
      m_pythonOverride(pythonOverride) {
    if (!m_picker) {
        m_picker = new PortalFilePicker(this);
        m_ownsPicker = true;
    }

    m_cacheDir = cacheDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        : cacheDir;
    if (m_cacheDir.isEmpty())
        m_cacheDir = QDir::homePath() + "/.cache/parlocue";
    m_clipsDir = m_cacheDir + "/clips";
    QDir().mkpath(m_clipsDir);

    m_ffmpegBin = QStandardPaths::findExecutable("ffmpeg");
    m_ffprobeBin = QStandardPaths::findExecutable("ffprobe");
    m_ffmpegAvailable = !m_ffmpegBin.isEmpty() && !m_ffprobeBin.isEmpty();

    m_lineModel.setSpeakers(&m_speakerModel.items());

    connect(this, &Backend::selectionChanged, this, &Backend::selectedSpeakerChanged);
    connect(this, &Backend::selectionChanged, this, &Backend::selectedLineChanged);
    connect(&m_speakerModel, &QAbstractItemModel::dataChanged, this, &Backend::selectedSpeakerChanged);
    connect(&m_speakerModel, &QAbstractItemModel::modelReset, this, &Backend::selectedSpeakerChanged);
    connect(&m_lineModel, &QAbstractItemModel::dataChanged, this, &Backend::selectedLineChanged);
    connect(&m_lineModel, &QAbstractItemModel::modelReset, this, &Backend::selectedLineChanged);

    ensureBridgeExtracted();
    loadFavorites();
    loadRecentProjects();
    loadGlobalPronunciations();
    loadCachedVoices();
    newProject();

    if (m_pythonOverride.isEmpty()) {
        m_pythonOverride = qEnvironmentVariable("PARLOCUE_TTS_PYTHON");
        if (m_pythonOverride.isEmpty())
            m_pythonOverride = qEnvironmentVariable("RECITE_TTS_PYTHON");
    }

    // Defer environment check cleanly unless in tests/CLI that call it synchronously.
    checkEnvironment();
}

Backend::~Backend() {
    cancelWork();
}

void Backend::initAudio() {
    if (m_player)
        return;
    m_audioOutput = new QAudioOutput(this);
    m_audioOutput->setVolume(1.0f);
    m_player = new QMediaPlayer(this);
    m_player->setAudioOutput(m_audioOutput);

    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        const bool nowPlaying = (state == QMediaPlayer::PlayingState);
        if (m_playing != nowPlaying) {
            m_playing = nowPlaying;
            if (!nowPlaying && state == QMediaPlayer::StoppedState) {
                m_playingFullScript = false;
                m_playingLineIndex = -1;
            }
            emit playbackChanged();
        }
    });
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 dur) {
        m_playbackDurationMs = dur;
        emit playbackChanged();
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 pos) {
        m_playbackPositionMs = pos;
        if (m_playingFullScript) {
            int foundLine = -1;
            for (const auto &seg : m_playbackSegments) {
                if (pos >= seg.startMs && pos < seg.endMs) {
                    foundLine = seg.lineIndex;
                    break;
                }
            }
            if (foundLine != m_playingLineIndex)
                m_playingLineIndex = foundLine;
        }
        emit playbackChanged();
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &err) {
        setBanner(tr("Playback error: %1").arg(err), true);
    });
}

void Backend::ensureBridgeExtracted() {
    m_bridgeScriptPath = m_cacheDir + "/tts_bridge.py";
    QFile res(":/tts_bridge.py");
    if (res.open(QIODevice::ReadOnly)) {
        const QByteArray bytes = res.readAll();
        QSaveFile out(m_bridgeScriptPath);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(bytes);
            out.commit();
        }
    }
}

QUrl Backend::manualPdfUrl() {
    const QString destPath = m_cacheDir + "/ParloCue_User_Manual.pdf";
    QFile res(":/docs/ParloCue_User_Manual.pdf");
    if (res.open(QIODevice::ReadOnly)) {
        const QByteArray bytes = res.readAll();
        bool needsWrite = !QFileInfo::exists(destPath) || QFileInfo(destPath).size() != bytes.size();
        if (!needsWrite) {
            QFile existing(destPath);
            if (!existing.open(QIODevice::ReadOnly) || existing.readAll() != bytes)
                needsWrite = true;
        }
        if (needsWrite) {
            QSaveFile out(destPath);
            if (out.open(QIODevice::WriteOnly)) {
                out.write(bytes);
                out.commit();
            }
        }
    }
    return QFileInfo::exists(destPath) ? QUrl::fromLocalFile(destPath) : QUrl();
}

bool Backend::openManualExternally() {
    const QUrl url = manualPdfUrl();
    if (!url.isValid()) {
        setBanner(tr("User manual PDF is unavailable."), true);
        return false;
    }
    const bool ok = QDesktopServices::openUrl(url);
    if (!ok)
        setBanner(tr("Could not launch external PDF viewer."), true);
    return ok;
}

QString Backend::resolveTtsPython() const {
    if (!m_pythonOverride.isEmpty() && QFileInfo::exists(m_pythonOverride))
        return m_pythonOverride;

    const QStringList candidates = {
        QDir::homePath() + "/.local/share/parlocue/venv/bin/python",
        QDir::homePath() + "/.local/share/recite/venv/bin/python",
        QDir::homePath() + "/.local/share/pipx/venvs/edge-tts/bin/python",
        QStandardPaths::findExecutable("python3")
    };
    for (const auto &py : candidates) {
        if (py.isEmpty() || !QFileInfo::exists(py))
            continue;
        QProcess probe;
        probe.start(py, {m_bridgeScriptPath, "check"});
        if (probe.waitForFinished(3000) && probe.exitCode() == 0)
            return py;
    }
    return {};
}

void Backend::checkEnvironment() {
    m_ttsChecking = true;
    emit ttsStatusChanged();

    m_ffmpegBin = QStandardPaths::findExecutable("ffmpeg");
    m_ffprobeBin = QStandardPaths::findExecutable("ffprobe");
    m_ffmpegAvailable = !m_ffmpegBin.isEmpty() && !m_ffprobeBin.isEmpty();

    m_ttsPython = resolveTtsPython();
    m_ttsAvailable = !m_ttsPython.isEmpty();

    if (!m_ffmpegAvailable) {
        m_ttsStatusMessage = tr("ffmpeg / ffprobe not found. Install ffmpeg to combine and export MP3 audio.");
    } else if (!m_ttsAvailable) {
        m_ttsStatusMessage = tr("edge-tts is not installed yet. Click Install Voices Engine to set up Clipchamp neural voices.");
    } else {
        m_ttsStatusMessage = tr("Ready — Microsoft Neural Voices");
    }

    m_ttsChecking = false;
    emit ttsStatusChanged();

    if (m_ttsAvailable && m_voiceModel.totalCount() <= 20)
        refreshVoices();
}

void Backend::installTts() {
    if (m_busy)
        return;

    const QString python3 = QStandardPaths::findExecutable("python3");
    if (python3.isEmpty()) {
        setBanner(tr("python3 was not found on PATH."), true);
        return;
    }

    m_busy = true;
    m_workCompleted = 0;
    m_workTotal = 0;
    m_workMessage = tr("Installing edge-tts voice engine…");
    emit workChanged();

    const QString venvDir = QDir::homePath() + "/.local/share/parlocue/venv";
    auto *proc = new QProcess(this);
    m_exportProc = proc;
    const QString cmd = QStringLiteral("python3 -m venv '%1' && '%1/bin/pip' install --upgrade edge-tts")
                            .arg(venvDir);
    connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus status) {
        const QString errText = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        m_busy = false;
        m_workMessage.clear();
        emit workChanged();
        if (code == 0 && status == QProcess::NormalExit) {
            checkEnvironment();
            setBanner(tr("edge-tts installed. Fetching voice catalog…"), false);
            refreshVoices();
        } else {
            setBanner(tr("Could not install edge-tts: %1").arg(errText.left(200)), true);
        }
    });
    proc->start("sh", {"-c", cmd});
}

void Backend::loadCachedVoices() {
    QVector<VoiceEntry> entries;
    const QString cacheFile = m_cacheDir + "/voices.json";
    QFile file(cacheFile);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray arr = QJsonDocument::fromJson(file.readAll()).array();
        for (const auto &val : arr) {
            const QJsonObject o = val.toObject();
            VoiceEntry v;
            v.shortName = o.value("shortName").toString();
            v.friendlyName = o.value("friendlyName").toString();
            v.displayName = cleanDisplayName(v.shortName, v.friendlyName);
            v.locale = o.value("locale").toString();
            v.gender = o.value("gender").toString();
            for (const auto &c : o.value("categories").toArray())
                v.categories.append(c.toString());
            for (const auto &p : o.value("personalities").toArray())
                v.personalities.append(p.toString());
            if (!v.shortName.isEmpty())
                entries.append(v);
        }
    }

    if (entries.isEmpty()) {
        for (const auto &b : kDefaultVoices) {
            VoiceEntry v;
            v.shortName = QString::fromUtf8(b.shortName);
            v.displayName = QString::fromUtf8(b.display);
            v.locale = QString::fromUtf8(b.locale);
            v.gender = QString::fromUtf8(b.gender);
            v.personalities = QString::fromUtf8(b.personalities).split(", ", Qt::SkipEmptyParts);
            entries.append(v);
        }
    }

    m_voiceModel.setAllVoices(entries);
    QHash<QString, VoiceMeta> lookup;
    for (const auto &v : entries) {
        const QString cleanLabel = cleanSpeakerLabel(v.displayName);
        lookup.insert(v.shortName, {
            QStringLiteral("%1 (%2)").arg(cleanLabel, v.locale),
            v.locale,
            v.gender
        });
    }
    m_speakerModel.setVoiceMetaLookup(lookup);
    emit voicesChanged();
}

void Backend::saveCachedVoices(const QJsonArray &arr) {
    QSaveFile file(m_cacheDir + "/voices.json");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void Backend::loadFavorites() {
    QFile file(m_cacheDir + "/favorites.json");
    QStringList favs;
    if (file.open(QIODevice::ReadOnly)) {
        for (const auto &v : QJsonDocument::fromJson(file.readAll()).array())
            favs.append(v.toString());
    } else {
        favs = {"en-US-JennyNeural", "en-US-GuyNeural", "en-US-AriaNeural", "en-GB-SoniaNeural", "en-GB-RyanNeural"};
    }
    m_voiceModel.setFavorites(favs);
}

void Backend::saveFavorites() {
    QSaveFile file(m_cacheDir + "/favorites.json");
    if (file.open(QIODevice::WriteOnly)) {
        QJsonArray arr;
        for (const auto &f : m_voiceModel.favorites())
            arr.append(f);
        file.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void Backend::loadRecentProjects() {
    m_recentProjects.clear();
    QFile file(m_cacheDir + "/recent.json");
    if (file.open(QIODevice::ReadOnly)) {
        for (const auto &v : QJsonDocument::fromJson(file.readAll()).array()) {
            const QString p = v.toString();
            if (!p.isEmpty() && QFileInfo::exists(p) && !m_recentProjects.contains(p))
                m_recentProjects.append(p);
        }
    }
    if (m_recentProjects.size() > 8)
        m_recentProjects = m_recentProjects.mid(0, 8);
    emit recentProjectsChanged();
}

void Backend::saveRecentProjects() {
    QSaveFile file(m_cacheDir + "/recent.json");
    if (file.open(QIODevice::WriteOnly)) {
        QJsonArray arr;
        for (const auto &p : m_recentProjects)
            arr.append(p);
        file.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void Backend::recordRecentProject(const QString &path) {
    const QString abs = QFileInfo(path).absoluteFilePath();
    if (abs.isEmpty())
        return;
    m_recentProjects.removeAll(abs);
    m_recentProjects.prepend(abs);
    while (m_recentProjects.size() > 8)
        m_recentProjects.removeLast();
    saveRecentProjects();
    emit recentProjectsChanged();
}

QVariantList Backend::recentProjects() const {
    QVariantList out;
    for (const auto &p : m_recentProjects) {
        const QFileInfo fi(p);
        out.append(QVariantMap{
            {"path", p},
            {"name", fi.fileName()},
            {"dir", fi.absolutePath()}
        });
    }
    return out;
}

void Backend::clearRecentProjects() {
    if (m_recentProjects.isEmpty())
        return;
    m_recentProjects.clear();
    saveRecentProjects();
    emit recentProjectsChanged();
}

void Backend::loadGlobalPronunciations() {
    m_globalPronunciations.clear();
    QFile file(m_cacheDir + "/pronunciations.json");
    if (file.open(QIODevice::ReadOnly)) {
        for (const auto &v : QJsonDocument::fromJson(file.readAll()).array()) {
            const QJsonObject o = v.toObject();
            const QString match = o.value("match").toString().trimmed();
            const QString repl = o.value("replacement").toString().trimmed();
            if (!match.isEmpty() && !repl.isEmpty())
                m_globalPronunciations.append({match, repl, o.value("wholeWord").toBool(true)});
        }
    }
    emit pronunciationsChanged();
}

void Backend::saveGlobalPronunciations() {
    QSaveFile file(m_cacheDir + "/pronunciations.json");
    if (file.open(QIODevice::WriteOnly)) {
        QJsonArray arr;
        for (const auto &r : m_globalPronunciations) {
            arr.append(QJsonObject{
                {"match", r.match},
                {"replacement", r.replacement},
                {"wholeWord", r.wholeWord}
            });
        }
        file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        file.commit();
    }
}

QVariantList Backend::globalPronunciations() const {
    QVariantList out;
    for (const auto &r : m_globalPronunciations) {
        out.append(QVariantMap{
            {"match", r.match},
            {"replacement", r.replacement},
            {"wholeWord", r.wholeWord}
        });
    }
    return out;
}

QVariantList Backend::projectPronunciations() const {
    QVariantList out;
    for (const auto &r : m_projectPronunciations) {
        out.append(QVariantMap{
            {"match", r.match},
            {"replacement", r.replacement},
            {"wholeWord", r.wholeWord}
        });
    }
    return out;
}

void Backend::addPronunciationRule(bool isProject, const QString &match, const QString &replacement, bool wholeWord) {
    const QString m = match.trimmed();
    const QString r = replacement.trimmed();
    if (m.isEmpty() || r.isEmpty())
        return;

    auto &list = isProject ? m_projectPronunciations : m_globalPronunciations;
    if (isProject)
        pushUndoSnapshot();

    bool replaced = false;
    for (auto &rule : list) {
        if (rule.match.compare(m, Qt::CaseInsensitive) == 0) {
            rule.match = m;
            rule.replacement = r;
            rule.wholeWord = wholeWord;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        list.append({m, r, wholeWord});

    if (isProject)
        markDirty();
    else
        saveGlobalPronunciations();

    updateClipStatesFromCache();
    emit pronunciationsChanged();
}

void Backend::removePronunciationRule(bool isProject, int index) {
    auto &list = isProject ? m_projectPronunciations : m_globalPronunciations;
    if (index < 0 || index >= list.size())
        return;
    if (isProject)
        pushUndoSnapshot();
    list.removeAt(index);
    if (isProject)
        markDirty();
    else
        saveGlobalPronunciations();

    updateClipStatesFromCache();
    emit pronunciationsChanged();
}

void Backend::updateSpeakerLineCounts() {
    QHash<QString, int> counts;
    const auto &speakers = m_speakerModel.items();
    QSet<QString> validIds;
    for (const auto &s : speakers)
        validIds.insert(s.id);
    const QString fallbackId = speakers.isEmpty() ? QString() : speakers.first().id;
    for (const auto &l : m_lineModel.items()) {
        const QString id = validIds.contains(l.speakerId) ? l.speakerId : fallbackId;
        if (!id.isEmpty())
            counts[id] = counts.value(id, 0) + 1;
    }
    m_speakerModel.setLineCounts(counts);
}

void Backend::refreshVoices() {
    if (!m_ttsAvailable || m_voicesLoading)
        return;

    m_voicesLoading = true;
    emit voicesChanged();

    auto *proc = new QProcess(this);
    m_voicesProc = proc;
    connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus status) {
        const QByteArray out = proc->readAllStandardOutput();
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        m_voicesLoading = false;

        if (code == 0 && status == QProcess::NormalExit) {
            const QJsonDocument doc = QJsonDocument::fromJson(out);
            if (doc.isArray() && !doc.array().isEmpty()) {
                saveCachedVoices(doc.array());
                loadCachedVoices();
                return;
            }
        }
        if (!err.isEmpty())
            setBanner(tr("Could not fetch voice list: %1").arg(err.left(180)), true);
        emit voicesChanged();
    });
    proc->start(m_ttsPython, {m_bridgeScriptPath, "voices"});
}

bool Backend::fetchVoicesSync(QString *errorOut) {
    if (!m_ttsAvailable) {
        if (errorOut) *errorOut = m_ttsStatusMessage;
        return false;
    }
    QProcess proc;
    proc.start(m_ttsPython, {m_bridgeScriptPath, "voices"});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
        if (errorOut)
            *errorOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    if (!doc.isArray()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid voice JSON from tts_bridge");
        return false;
    }
    saveCachedVoices(doc.array());
    loadCachedVoices();
    return true;
}

void Backend::toggleFavoriteVoice(const QString &shortName) {
    QStringList favs = m_voiceModel.favorites();
    if (favs.contains(shortName))
        favs.removeAll(shortName);
    else
        favs.append(shortName);
    m_voiceModel.setFavorites(favs);
    saveFavorites();
}

QString Backend::voiceDisplayName(const QString &shortName) const {
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.shortName == shortName)
            return QStringLiteral("%1 · %2 · %3").arg(v.displayName, v.locale, v.gender);
    }
    return cleanDisplayName(shortName, {});
}

// ---------------- Formatting & Pure Helpers ----------------

QString Backend::formatRate(int ratePercent) {
    const int clamped = qBound(-50, ratePercent, 100);
    return clamped >= 0 ? QStringLiteral("+%1%").arg(clamped)
                        : QStringLiteral("%1%").arg(clamped);
}

QString Backend::formatPitch(int pitchHz) {
    const int clamped = qBound(-50, pitchHz, 50);
    return clamped >= 0 ? QStringLiteral("+%1Hz").arg(clamped)
                        : QStringLiteral("%1Hz").arg(clamped);
}

QString Backend::clipCacheKey(const QString &text, const QString &voice, int rate, int pitch) {
    const QByteArray payload = QStringLiteral("%1\n%2\n%3\n%4")
                                   .arg(voice, formatRate(rate), formatPitch(pitch), text.trimmed())
                                   .toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex().left(24));
}

QString Backend::sanitizeFilePart(const QString &name) {
    QString clean = name.trimmed();
    clean.replace(QRegularExpression("[^A-Za-z0-9_-]+"), "_");
    clean.remove(QRegularExpression("^_+|_+$"));
    return clean.isEmpty() ? QStringLiteral("Speaker") : clean;
}

QString Backend::cleanScriptText(const QString &text) {
    const QStringList inputLines = text.split(QRegularExpression("\r?\n"));
    QStringList cleanedLines;
    cleanedLines.reserve(inputLines.size());

    static const QRegularExpression fenceRe(R"(^\s*(?:`{3,}|~{3,})[A-Za-z0-9_-]*\s*$)");
    static const QRegularExpression hrRe(R"(^\s*[-*_~=]{3,}\s*$)");
    static const QRegularExpression tableSepRe(R"(^\s*\|?[\s:|-]+\|[\s:|-]*$)");
    static const QRegularExpression mdLinkRe(R"(\[([^\]]+)\]\([^)\s]+\))");
    static const QRegularExpression blockquoteRe(R"(^\s*(?:>\s*)+)");
    static const QRegularExpression headingRe(R"(^\s*#{1,6}\s+)");
    static const QRegularExpression bulletRe(
        R"(^\s*(?:[-*+•◦▪▫‣⁃∙●○■□◆◇★☆✓✔✗✘✕✖►▸▹▶◀➤➢➣]+)\s+)");
    static const QRegularExpression arrowRe(R"(<--+>|<->|<==>|==>|-->|->|<-|<--|=>|<=)");
    static const QRegularExpression innerUnderscoreRe(R"((?<=\w)_(?=\w))");
    static const QRegularExpression nonNumericHashRe(R"(#(?!\d))");
    static const QRegularExpression multiSpaceRe(R"([ \t]{2,})");
    static const QRegularExpression spaceBeforePunctRe(R"([ \t]+([,.;:!?](?:\s|$)))");

    for (QString line : inputLines) {
        if (fenceRe.match(line).hasMatch() || hrRe.match(line).hasMatch() || tableSepRe.match(line).hasMatch())
            continue;

        line.replace(mdLinkRe, QStringLiteral(R"(\1)"));

        // Strip leading blockquote, heading, and list bullet markers (including nested combinations).
        QString prev;
        do {
            prev = line;
            line.remove(blockquoteRe);
            line.remove(headingRe);
            line.remove(bulletRe);
        } while (line != prev);

        line.replace(arrowRe, QStringLiteral(" "));
        line.replace(innerUnderscoreRe, QStringLiteral(" "));
        line.remove(nonNumericHashRe);

        QString out;
        out.reserve(line.size());
        for (int i = 0; i < line.size(); ++i) {
            const QChar ch = line.at(i);
            uint cp = ch.unicode();
            if (ch.isHighSurrogate() && i + 1 < line.size() && line.at(i + 1).isLowSurrogate()) {
                cp = QChar::surrogateToUcs4(ch, line.at(i + 1));
                ++i;
            }

            if (cp == '*' || cp == '_' || cp == '`' || cp == '~' || cp == '^'
                || cp == '\\' || cp == '<' || cp == '>' || cp == '{' || cp == '}') {
                continue;
            }
            if (cp == '|') {
                out.append(QLatin1Char(' '));
                continue;
            }
            // Strip bullets, arrows, variation selectors, and zero-width formatters.
            if (cp == 0x2022 || cp == 0x2023 || cp == 0x2043 || cp == 0x2219 || cp == 0x25E6
                || cp == 0x2190 || cp == 0x2191 || cp == 0x2192 || cp == 0x2193
                || cp == 0x2194 || cp == 0x21D0 || cp == 0x21D2
                || cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xFEFF
                || cp == 0xFE0E || cp == 0xFE0F || cp == 0x00AD) {
                continue;
            }
            const QChar::Category cat = QChar::category(cp);
            if (cat == QChar::Symbol_Other || cat == QChar::Symbol_Modifier)
                continue;

            if (cp <= 0xFFFF) {
                out.append(QChar(static_cast<ushort>(cp)));
            } else {
                out.append(QChar::highSurrogate(cp));
                out.append(QChar::lowSurrogate(cp));
            }
        }

        out.replace(multiSpaceRe, QStringLiteral(" "));
        out.replace(spaceBeforePunctRe, QStringLiteral(R"(\1)"));
        out = out.trimmed();
        if (!out.isEmpty())
            cleanedLines.append(out);
    }

    return cleanedLines.join(QLatin1Char('\n'));
}

QString Backend::buildFfmpegFilterScript(const QVector<int> &pauseMsPerClip, bool normalize) {
    if (pauseMsPerClip.isEmpty())
        return {};
    QStringList parts;
    QStringList concatInputs;
    for (int i = 0; i < pauseMsPerClip.size(); ++i) {
        const int pause = qMax(0, pauseMsPerClip.at(i));
        QString chain = QStringLiteral("[%1:a]aresample=44100,aformat=sample_fmts=fltp:channel_layouts=stereo")
                            .arg(i);
        if (pause > 0 && i < pauseMsPerClip.size() - 1) {
            const double sec = pause / 1000.0;
            chain += QStringLiteral(",apad=pad_dur=%1").arg(QString::number(sec, 'f', 3));
        } else if (pause > 0 && pauseMsPerClip.size() == 1) {
            const double sec = pause / 1000.0;
            chain += QStringLiteral(",apad=pad_dur=%1").arg(QString::number(sec, 'f', 3));
        }
        chain += QStringLiteral("[a%1]").arg(i);
        parts.append(chain);
        concatInputs.append(QStringLiteral("[a%1]").arg(i));
    }

    if (normalize) {
        parts.append(QStringLiteral("%1concat=n=%2:v=0:a=1[joined];[joined]loudnorm=I=-14:TP=-1.5:LRA=11[out]")
                         .arg(concatInputs.join(QString()))
                         .arg(pauseMsPerClip.size()));
    } else {
        parts.append(QStringLiteral("%1concat=n=%2:v=0:a=1[out]")
                         .arg(concatInputs.join(QString()))
                         .arg(pauseMsPerClip.size()));
    }
    return parts.join(";\n");
}

QString Backend::applyPronunciations(const QString &text, const QVector<PronunciationRule> &rules) {
    if (text.isEmpty() || rules.isEmpty())
        return text;
    QString out = text;
    for (const auto &rule : rules) {
        if (rule.match.isEmpty())
            continue;
        const QString escaped = QRegularExpression::escape(rule.match);
        const QString pattern = rule.wholeWord
            ? QStringLiteral(R"((?<![\p{L}\p{N}_])%1(?![\p{L}\p{N}_]))").arg(escaped)
            : escaped;
        const QRegularExpression re(pattern, QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        out.replace(re, rule.replacement);
    }
    return out;
}

QString Backend::effectiveSpokenText(const QString &text) const {
    // Per-project overrides apply first, then global rules.
    QString out = applyPronunciations(text, m_projectPronunciations);
    out = applyPronunciations(out, m_globalPronunciations);
    return out;
}

QString Backend::formatSrtTimestamp(qint64 ms) {
    if (ms < 0) ms = 0;
    const qint64 hrs = ms / 3600000;
    const qint64 mins = (ms % 3600000) / 60000;
    const qint64 secs = (ms % 60000) / 1000;
    const qint64 millis = ms % 1000;
    return QStringLiteral("%1:%2:%3,%4")
        .arg(hrs, 2, 10, QChar('0'))
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'))
        .arg(millis, 3, 10, QChar('0'));
}

QString Backend::formatChapterTimestamp(qint64 ms) {
    if (ms < 0) ms = 0;
    const qint64 totalSec = ms / 1000;
    const qint64 hrs = totalSec / 3600;
    const qint64 mins = (totalSec % 3600) / 60;
    const qint64 secs = totalSec % 60;
    if (hrs > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hrs)
            .arg(mins, 2, 10, QChar('0'))
            .arg(secs, 2, 10, QChar('0'));
    }
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QChar('0'));
}

QString Backend::formatDuration(qint64 ms) {
    if (ms < 0) ms = 0;
    const qint64 totalSec = ms / 1000;
    const qint64 mins = totalSec / 60;
    const qint64 secs = totalSec % 60;
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QChar('0'));
}

// ---------------- Undo / Redo & Snapshot ----------------

ProjectSnapshot Backend::captureSnapshot() const {
    return {m_title, m_defaultPauseMs, m_speakerModel.items(), m_lineModel.items(), m_projectPronunciations};
}

void Backend::restoreSnapshot(const ProjectSnapshot &snap) {
    m_title = snap.title;
    m_defaultPauseMs = snap.defaultPauseMs;
    m_projectPronunciations = snap.projectPronunciations;
    m_speakerModel.setSpeakers(snap.speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_lineModel.setLines(snap.lines);
    updateSpeakerLineCounts();
    if (m_selectedSpeakerIndex >= m_speakerModel.items().size())
        m_selectedSpeakerIndex = qMax(0, m_speakerModel.items().size() - 1);
    if (m_selectedLineIndex >= m_lineModel.items().size())
        m_selectedLineIndex = qMax(0, m_lineModel.items().size() - 1);
    updateClipStatesFromCache();
    emit projectChanged();
    emit selectionChanged();
    emit linesChanged();
    emit pronunciationsChanged();
}

void Backend::pushUndoSnapshot() {
    m_undoStack.append(captureSnapshot());
    if (m_undoStack.size() > 50)
        m_undoStack.removeFirst();
    m_redoStack.clear();
    emit historyChanged();
}

void Backend::undo() {
    if (m_undoStack.isEmpty())
        return;
    m_redoStack.append(captureSnapshot());
    const auto snap = m_undoStack.takeLast();
    restoreSnapshot(snap);
    markDirty();
    emit historyChanged();
}

void Backend::redo() {
    if (m_redoStack.isEmpty())
        return;
    m_undoStack.append(captureSnapshot());
    const auto snap = m_redoStack.takeLast();
    restoreSnapshot(snap);
    markDirty();
    emit historyChanged();
}

void Backend::saveUndoPoint() {
    pushUndoSnapshot();
}

QVariantMap Backend::selectedSpeaker() const {
    const auto &speakers = m_speakerModel.items();
    if (m_selectedSpeakerIndex < 0 || m_selectedSpeakerIndex >= speakers.size())
        return {};
    const auto &s = speakers.at(m_selectedSpeakerIndex);
    int lineCountForSp = 0;
    for (const auto &l : m_lineModel.items()) {
        if (l.speakerId == s.id)
            ++lineCountForSp;
    }
    return {
        {"id", s.id},
        {"name", s.name},
        {"voice", s.voice},
        {"voiceDisplay", voiceDisplayName(s.voice)},
        {"rate", s.rate},
        {"pitch", s.pitch},
        {"defaultPauseMs", s.defaultPauseMs},
        {"color", s.color},
        {"isAutoPool", s.isAutoPool},
        {"lineCount", lineCountForSp}
    };
}

QVariantMap Backend::selectedLine() const {
    const auto &lines = m_lineModel.items();
    if (m_selectedLineIndex < 0 || m_selectedLineIndex >= lines.size())
        return {};
    const auto &l = lines.at(m_selectedLineIndex);
    const Speaker *sp = speakerById(l.speakerId);
    return {
        {"id", l.id},
        {"speakerId", l.speakerId},
        {"speakerName", sp ? sp->name : QString()},
        {"text", l.text},
        {"pauseMs", l.pauseMs},
        {"hasRateOverride", l.hasRateOverride},
        {"rateOverride", l.rateOverride},
        {"hasPitchOverride", l.hasPitchOverride},
        {"pitchOverride", l.pitchOverride},
        {"speakerRate", sp ? sp->rate : 0},
        {"speakerPitch", sp ? sp->pitch : 0}
    };
}

void Backend::markDirty() {
    if (!m_dirty) {
        m_dirty = true;
        emit projectChanged();
    }
}

void Backend::setBanner(const QString &msg, bool isError) {
    m_statusBanner = msg;
    m_statusBannerIsError = isError;
    emit bannerChanged();
}

void Backend::dismissBanner() {
    m_statusBanner.clear();
    m_statusBannerIsError = false;
    emit bannerChanged();
}

QString Backend::newId(const QString &prefix) {
    return QStringLiteral("%1%2").arg(prefix).arg(++m_idCounter);
}

QString Backend::nextSpeakerColor(int index) const {
    return kSpeakerPalette.at(index % kSpeakerPalette.size());
}

QString inferGenderHint(const QString &name) {
    static const QSet<QString> kMaleHints = {
        // Roles & honorifics
        "man", "male", "boy", "mr", "sir", "father", "dad", "daddy", "papa",
        "grandpa", "grandfather", "granddad", "brother", "uncle", "son", "husband",
        "boyfriend", "nephew", "king", "prince", "guy", "gentleman", "groom",
        "waiter", "waitor", "host", "actor", "he", "him", "his", "senor", "señor", "don",
        // Common male names
        "aaron", "adam", "alan", "albert", "alejandro", "alex", "andrew", "anthony",
        "arthur", "austin", "ben", "benjamin", "billy", "bobby", "brandon", "brian",
        "bruce", "bryan", "caleb", "carl", "carlos", "charles", "charlie", "chris",
        "christian", "christopher", "connor", "daniel", "david", "dennis", "diego",
        "donald", "douglas", "dylan", "edward", "elijah", "eric", "ethan", "eugene",
        "evan", "felix", "frank", "gabriel", "gary", "gavin", "george", "gerald",
        "gregory", "harold", "harry", "henry", "hugo", "isaac", "ivan", "jack",
        "jacob", "james", "jason", "jeffrey", "jeremy", "jerry", "jesse", "joe",
        "john", "jonathan", "jordan", "jose", "joseph", "joshua", "juan", "julian",
        "justin", "keith", "kenneth", "kevin", "kyle", "larry", "lawrence", "leo",
        "liam", "logan", "louis", "lucas", "luis", "luke", "marcus", "mark",
        "mason", "mateo", "matthew", "max", "michael", "miguel", "nathan",
        "nathaniel", "nicholas", "nick", "noah", "oliver", "oscar", "owen",
        "pablo", "patrick", "paul", "peter", "philip", "ralph", "randy", "raymond",
        "richard", "robert", "roger", "ronald", "roy", "russell", "ryan", "sam",
        "samuel", "scott", "sean", "sebastian", "simon", "stephen", "steven",
        "terry", "thomas", "timothy", "tobias", "tom", "tyler", "victor",
        "vincent", "walter", "wayne", "wesley", "william", "willie", "zachary"
    };
    static const QSet<QString> kFemaleHints = {
        // Roles & honorifics
        "woman", "female", "girl", "ms", "mrs", "miss", "madam", "madame", "maam",
        "ma'am", "lady", "mother", "mom", "mommy", "mama", "grandma", "grandmother",
        "nana", "sister", "aunt", "daughter", "wife", "girlfriend", "niece",
        "queen", "princess", "bride", "waitress", "hostess", "actress", "she", "her",
        "senora", "señora", "senorita", "señorita", "dona", "doña",
        // Common female names
        "abigail", "alice", "amanda", "amber", "amelia", "amy", "ana", "andrea",
        "angela", "anna", "aria", "ashley", "audrey", "aurora", "ava", "avery",
        "barbara", "bella", "betty", "beverly", "brittany", "brooklyn", "camila",
        "carol", "caroline", "catherine", "charlotte", "chloe", "christina",
        "christine", "claire", "clara", "crystal", "daniela", "danielle", "denise",
        "diana", "donna", "eleanor", "elena", "elizabeth", "ella", "ellie",
        "emilia", "emily", "emma", "evelyn", "everly", "gabriela", "genesis",
        "grace", "hannah", "harper", "hazel", "heather", "helen", "isabella",
        "jane", "jennifer", "jenny", "jessica", "julia", "julie", "karen", "kate",
        "katherine", "katie", "kennedy", "kimberly", "kinsley", "laura", "lauren",
        "layla", "leah", "lillian", "lily", "linda", "lisa", "lucia", "lucy",
        "luna", "madison", "margaret", "maria", "marie", "marilyn", "mary",
        "maya", "megan", "melissa", "mia", "michelle", "mila", "nancy", "natalia",
        "natalie", "naomi", "nicole", "nora", "nova", "olivia", "paisley",
        "patricia", "paula", "penelope", "rachel", "rebecca", "riley", "rosa",
        "rose", "ruth", "samantha", "sandra", "sarah", "savannah", "scarlett",
        "sharon", "skylar", "sofia", "sophia", "sophie", "stella", "stephanie",
        "susan", "theresa", "tiffany", "valeria", "vanessa", "victoria", "violet",
        "willow", "zoe", "zoey"
    };

    const QStringList tokens = name.toLower().split(QRegularExpression("[^\\p{L}\\p{N}']+"), Qt::SkipEmptyParts);
    for (const QString &tok : tokens) {
        if (kMaleHints.contains(tok))
            return QStringLiteral("Male");
        if (kFemaleHints.contains(tok))
            return QStringLiteral("Female");
    }
    return {};
}

QString Backend::pickVoiceForSpeakerName(const QString &name, int existingCount) const {
    const QString gender = inferGenderHint(name);
    if (gender == QLatin1String("Male"))
        return kMaleVoices.at(existingCount % kMaleVoices.size());
    if (gender == QLatin1String("Female"))
        return kFemaleVoices.at(existingCount % kFemaleVoices.size());
    if (existingCount % 2 == 0)
        return kFemaleVoices.at((existingCount / 2) % kFemaleVoices.size());
    return kMaleVoices.at((existingCount / 2) % kMaleVoices.size());
}

QString Backend::voiceLocale(const QString &shortName) const {
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.shortName == shortName)
            return v.locale;
    }
    const QStringList parts = shortName.split('-');
    if (parts.size() >= 2)
        return parts.at(0) + '-' + parts.at(1);
    return {};
}

QString Backend::speakerLabelForVoice(const QString &shortName) const {
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.shortName == shortName)
            return cleanSpeakerLabel(v.displayName.isEmpty() ? cleanDisplayName(v.shortName, v.friendlyName) : v.displayName);
    }
    return cleanSpeakerLabel(cleanDisplayName(shortName, {}));
}

QString Backend::pickRandomVoice(const QString &speakerName, const QSet<QString> &usedVoices,
                                 const QSet<QString> &usedLocales, const QString &avoidVoice,
                                 const QSet<QString> &usedNameKeys) const {
    QVector<VoiceEntry> pool;
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.locale.startsWith(QLatin1String("en-"), Qt::CaseInsensitive)
            || v.locale.compare(QLatin1String("en"), Qt::CaseInsensitive) == 0) {
            pool.append(v);
        }
    }
    if (pool.isEmpty())
        pool = m_voiceModel.allVoices();
    if (pool.isEmpty())
        return QStringLiteral("en-US-JennyNeural");

    const QString gender = inferGenderHint(speakerName);
    if (!gender.isEmpty()) {
        QVector<VoiceEntry> genderMatches;
        for (const auto &v : pool) {
            if (v.gender.compare(gender, Qt::CaseInsensitive) == 0)
                genderMatches.append(v);
        }
        if (!genderMatches.isEmpty())
            pool = genderMatches;
    }

    auto filterOut = [](const QVector<VoiceEntry> &in, const auto &pred) {
        QVector<VoiceEntry> out;
        for (const auto &v : in) {
            if (pred(v))
                out.append(v);
        }
        return out.isEmpty() ? in : out;
    };

    if (!avoidVoice.isEmpty())
        pool = filterOut(pool, [&](const VoiceEntry &v) { return v.shortName != avoidVoice; });

    pool = filterOut(pool, [&](const VoiceEntry &v) { return !usedVoices.contains(v.shortName); });

    if (!usedNameKeys.isEmpty()) {
        pool = filterOut(pool, [&](const VoiceEntry &v) {
            const QString label = cleanSpeakerLabel(
                v.displayName.isEmpty() ? cleanDisplayName(v.shortName, v.friendlyName) : v.displayName);
            return !usedNameKeys.contains(label.toLower());
        });
    }

    pool = filterOut(pool, [&](const VoiceEntry &v) { return !usedLocales.contains(v.locale); });

    // Pick uniformly by dialect/locale first so every English accent has equal chance.
    QStringList locales;
    for (const auto &v : pool) {
        if (!locales.contains(v.locale))
            locales.append(v.locale);
    }
    const QString chosenLocale = locales.at(QRandomGenerator::global()->bounded(locales.size()));
    QVector<VoiceEntry> localePool;
    for (const auto &v : pool) {
        if (v.locale == chosenLocale)
            localePool.append(v);
    }
    return localePool.at(QRandomGenerator::global()->bounded(localePool.size())).shortName;
}

QSet<QString> Backend::activeSpeakerIds(const QVector<Speaker> &speakers, const QVector<ScriptLine> &lines) const {
    QSet<QString> validIds;
    for (const auto &s : speakers)
        validIds.insert(s.id);

    QSet<QString> active;
    for (const auto &l : lines) {
        if (validIds.contains(l.speakerId))
            active.insert(l.speakerId);
        else if (!speakers.isEmpty())
            active.insert(speakers.first().id);
    }
    if (active.isEmpty() && !speakers.isEmpty())
        active.insert(speakers.first().id);
    return active;
}

void Backend::ensureExtraRandomizedSpeakers(QVector<Speaker> &speakers, const QVector<ScriptLine> &lines,
                                            bool refreshAutoPool) {
    const QSet<QString> activeIds = activeSpeakerIds(speakers, lines);

    for (auto &s : speakers) {
        if (activeIds.contains(s.id))
            s.isAutoPool = false;
    }

    if (refreshAutoPool) {
        QVector<Speaker> kept;
        kept.reserve(speakers.size());
        for (const auto &s : speakers) {
            if (!s.isAutoPool || activeIds.contains(s.id))
                kept.append(s);
        }
        speakers = std::move(kept);
    }

    const int targetTotal = qMax(1, activeIds.size()) + kExtraRandomizedSpeakers;
    if (speakers.size() >= targetTotal)
        return;

    QSet<QString> usedVoices;
    QSet<QString> usedLocales;
    QSet<QString> usedNameKeys;
    QSet<QString> existingNamesLower;
    for (const auto &s : speakers) {
        usedVoices.insert(s.voice);
        const QString loc = voiceLocale(s.voice);
        if (!loc.isEmpty())
            usedLocales.insert(loc);
        existingNamesLower.insert(s.name.trimmed().toLower());
        usedNameKeys.insert(s.name.trimmed().toLower());
        usedNameKeys.insert(speakerLabelForVoice(s.voice).toLower());
    }

    QSet<QString> allEnglishLocales;
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.locale.startsWith(QLatin1String("en-"), Qt::CaseInsensitive)
            || v.locale.compare(QLatin1String("en"), Qt::CaseInsensitive) == 0) {
            allEnglishLocales.insert(v.locale);
        }
    }

    while (speakers.size() < targetTotal) {
        if (!allEnglishLocales.isEmpty() && usedLocales.size() >= allEnglishLocales.size())
            usedLocales.clear();

        const QString voice = pickRandomVoice({}, usedVoices, usedLocales, {}, usedNameKeys);
        const QString baseName = speakerLabelForVoice(voice);
        QString uniqueName = baseName.isEmpty() ? tr("Speaker %1").arg(speakers.size() + 1) : baseName;
        int suffix = 2;
        while (existingNamesLower.contains(uniqueName.toLower())) {
            uniqueName = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
        }

        Speaker sp;
        sp.id = newId("s");
        sp.name = uniqueName;
        sp.voice = voice;
        sp.defaultPauseMs = m_defaultPauseMs;
        sp.color = nextSpeakerColor(speakers.size());
        sp.isAutoPool = true;
        speakers.append(sp);

        usedVoices.insert(voice);
        const QString loc = voiceLocale(voice);
        if (!loc.isEmpty())
            usedLocales.insert(loc);
        existingNamesLower.insert(uniqueName.toLower());
        usedNameKeys.insert(uniqueName.toLower());
        usedNameKeys.insert(baseName.toLower());
    }
}

const Speaker *Backend::speakerById(const QString &id) const {
    for (const auto &s : m_speakerModel.items()) {
        if (s.id == id)
            return &s;
    }
    return m_speakerModel.items().isEmpty() ? nullptr : &m_speakerModel.items().first();
}

Speaker *Backend::mutableSpeakerById(const QString &id) {
    for (auto &s : m_speakerModel.items()) {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

QString Backend::clipPathForLine(const ScriptLine &line) const {
    const Speaker *sp = speakerById(line.speakerId);
    const QString voice = sp ? sp->voice : QStringLiteral("en-US-JennyNeural");
    const int rate = line.hasRateOverride ? line.rateOverride : (sp ? sp->rate : 0);
    const int pitch = line.hasPitchOverride ? line.pitchOverride : (sp ? sp->pitch : 0);
    const QString spoken = effectiveSpokenText(line.text);
    const QString key = clipCacheKey(spoken, voice, rate, pitch);
    return m_clipsDir + "/" + key + ".mp3";
}

void Backend::updateClipStatesFromCache() {
    auto &lines = m_lineModel.items();
    for (int i = 0; i < lines.size(); ++i) {
        auto &line = lines[i];
        if (line.text.trimmed().isEmpty()) {
            line.clipState = "idle";
            continue;
        }
        const QString path = clipPathForLine(line);
        const QFileInfo fi(path);
        if (fi.exists() && fi.size() > 0) {
            line.clipState = "ready";
            line.clipError.clear();
        } else if (line.clipState != "synthesizing") {
            line.clipState = "idle";
        }
        m_lineModel.notifyUpdated(i);
    }
}

int Backend::wordCount() const {
    int total = 0;
    static const QRegularExpression ws("\\s+");
    for (const auto &l : m_lineModel.items()) {
        const QString trimmed = l.text.trimmed();
        if (!trimmed.isEmpty())
            total += trimmed.split(ws, Qt::SkipEmptyParts).size();
    }
    return total;
}

qint64 Backend::estimatedDurationMs() const {
    qint64 totalMs = 0;
    static const QRegularExpression ws("\\s+");
    const auto &lines = m_lineModel.items();
    int lastNonEmpty = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (!lines.at(i).text.trimmed().isEmpty())
            lastNonEmpty = i;
    }
    if (lastNonEmpty < 0)
        return 0;

    for (int i = 0; i < lines.size(); ++i) {
        const auto &line = lines.at(i);
        const QString trimmed = line.text.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (line.durationMs > 0) {
            totalMs += line.durationMs;
        } else {
            const Speaker *sp = speakerById(line.speakerId);
            const int rate = line.hasRateOverride ? line.rateOverride : (sp ? sp->rate : 0);
            const double mult = qMax(0.5, 1.0 + rate / 100.0);
            const int words = trimmed.split(ws, Qt::SkipEmptyParts).size();
            totalMs += static_cast<qint64>(qRound((words / (150.0 * mult)) * 60000.0));
        }
        if (i < lastNonEmpty)
            totalMs += qMax(0, line.pauseMs);
    }
    return totalMs;
}

// ---------------- Project Lifecycle ----------------

void Backend::newProject() {
    stopPlayback();
    m_title = tr("Untitled Script");
    m_projectPath.clear();
    m_dirty = false;
    m_defaultPauseMs = 600;
    m_undoStack.clear();
    m_redoStack.clear();
    m_projectPronunciations.clear();

    Speaker narrator;
    narrator.id = newId("s");
    narrator.name = tr("Narrator");
    narrator.voice = "en-US-JennyNeural";
    narrator.color = nextSpeakerColor(0);

    ScriptLine line1;
    line1.id = newId("l");
    line1.speakerId = narrator.id;
    line1.text = {};
    line1.pauseMs = m_defaultPauseMs;

    QVector<Speaker> speakers{narrator};
    const QVector<ScriptLine> lines{line1};
    ensureExtraRandomizedSpeakers(speakers, lines, true);

    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_lineModel.setLines(lines);
    updateSpeakerLineCounts();
    m_selectedSpeakerIndex = 0;
    m_selectedLineIndex = 0;

    emit projectChanged();
    emit selectionChanged();
    emit linesChanged();
    emit historyChanged();
    emit pronunciationsChanged();
}

void Backend::setProjectTitle(const QString &title) {
    if (m_title == title) return;
    pushUndoSnapshot();
    m_title = title;
    markDirty();
    emit projectChanged();
}

void Backend::setDefaultPauseMs(int ms) {
    const int clamped = qBound(0, ms, 30000);
    if (m_defaultPauseMs == clamped) return;
    pushUndoSnapshot();
    m_defaultPauseMs = clamped;
    markDirty();
    emit projectChanged();
}

void Backend::setSelectedSpeakerIndex(int idx) {
    if (idx < 0 || idx >= m_speakerModel.items().size()) return;
    if (m_selectedSpeakerIndex == idx) return;
    m_selectedSpeakerIndex = idx;
    emit selectionChanged();
}

void Backend::setSelectedLineIndex(int idx) {
    if (idx < 0 || idx >= m_lineModel.items().size()) return;
    if (m_selectedLineIndex == idx) return;
    m_selectedLineIndex = idx;
    emit selectionChanged();
}

bool Backend::loadFromFile(const QString &path, QString *errorOut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        const QString err = tr("Cannot open %1: %2").arg(path, file.errorString());
        if (errorOut) *errorOut = err;
        setBanner(err, true);
        return false;
    }

    const QByteArray raw = file.readAll();
    // Plain text scripts (.txt) can be opened straight into the parser!
    if (path.endsWith(".txt", Qt::CaseInsensitive) || path.endsWith(".md", Qt::CaseInsensitive)) {
        newProject();
        m_title = QFileInfo(path).completeBaseName();
        importScriptText(QString::fromUtf8(raw), true, {}, true);
        m_dirty = false;
        emit projectChanged();
        return true;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString err = tr("Invalid project file: %1").arg(parseErr.errorString());
        if (errorOut) *errorOut = err;
        setBanner(err, true);
        return false;
    }

    const QJsonObject root = doc.object();
    QVector<Speaker> speakers;
    for (const auto &v : root.value("speakers").toArray()) {
        const QJsonObject o = v.toObject();
        Speaker s;
        s.id = o.value("id").toString(newId("s"));
        s.name = o.value("name").toString("Speaker");
        s.voice = o.value("voice").toString("en-US-JennyNeural");
        s.rate = qBound(-50, o.value("rate").toInt(0), 100);
        s.pitch = qBound(-50, o.value("pitch").toInt(0), 50);
        s.defaultPauseMs = qBound(0, o.value("defaultPauseMs").toInt(600), 30000);
        s.color = o.value("color").toString(nextSpeakerColor(speakers.size()));
        s.isAutoPool = o.value("autoPool").toBool(false);
        speakers.append(s);
    }
    if (speakers.isEmpty()) {
        Speaker s;
        s.id = newId("s");
        s.name = tr("Narrator");
        s.color = nextSpeakerColor(0);
        speakers.append(s);
    }

    QVector<ScriptLine> lines;
    for (const auto &v : root.value("lines").toArray()) {
        const QJsonObject o = v.toObject();
        ScriptLine l;
        l.id = o.value("id").toString(newId("l"));
        l.speakerId = o.value("speakerId").toString(speakers.first().id);
        l.text = o.value("text").toString();
        l.pauseMs = qBound(0, o.value("pauseMs").toInt(600), 30000);
        l.hasRateOverride = o.value("hasRateOverride").toBool(false);
        l.rateOverride = qBound(-50, o.value("rateOverride").toInt(0), 100);
        l.hasPitchOverride = o.value("hasPitchOverride").toBool(false);
        l.pitchOverride = qBound(-50, o.value("pitchOverride").toInt(0), 50);
        lines.append(l);
    }

    QVector<PronunciationRule> projectRules;
    for (const auto &v : root.value("pronunciations").toArray()) {
        const QJsonObject o = v.toObject();
        const QString match = o.value("match").toString().trimmed();
        const QString repl = o.value("replacement").toString().trimmed();
        if (!match.isEmpty() && !repl.isEmpty())
            projectRules.append({match, repl, o.value("wholeWord").toBool(true)});
    }

    stopPlayback();
    m_undoStack.clear();
    m_redoStack.clear();
    m_title = root.value("title").toString(QFileInfo(path).completeBaseName());
    m_defaultPauseMs = qBound(0, root.value("defaultPauseMs").toInt(600), 30000);
    m_projectPath = path;
    m_dirty = false;
    m_projectPronunciations = projectRules;
    ensureExtraRandomizedSpeakers(speakers, lines, true);
    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_lineModel.setLines(lines);
    updateSpeakerLineCounts();
    m_selectedSpeakerIndex = 0;
    m_selectedLineIndex = 0;
    updateClipStatesFromCache();
    recordRecentProject(path);

    emit projectChanged();
    emit selectionChanged();
    emit linesChanged();
    emit historyChanged();
    emit pronunciationsChanged();
    return true;
}

bool Backend::saveToFile(const QString &path, QString *errorOut) {
    QJsonObject root;
    root.insert("version", 1);
    root.insert("title", m_title);
    root.insert("defaultPauseMs", m_defaultPauseMs);

    QJsonArray spArr;
    for (const auto &s : m_speakerModel.items()) {
        QJsonObject o;
        o.insert("id", s.id);
        o.insert("name", s.name);
        o.insert("voice", s.voice);
        o.insert("rate", s.rate);
        o.insert("pitch", s.pitch);
        o.insert("defaultPauseMs", s.defaultPauseMs);
        o.insert("color", s.color);
        if (s.isAutoPool)
            o.insert("autoPool", true);
        spArr.append(o);
    }
    root.insert("speakers", spArr);

    QJsonArray lineArr;
    for (const auto &l : m_lineModel.items()) {
        QJsonObject o;
        o.insert("id", l.id);
        o.insert("speakerId", l.speakerId);
        o.insert("text", l.text);
        o.insert("pauseMs", l.pauseMs);
        o.insert("hasRateOverride", l.hasRateOverride);
        o.insert("rateOverride", l.rateOverride);
        o.insert("hasPitchOverride", l.hasPitchOverride);
        o.insert("pitchOverride", l.pitchOverride);
        lineArr.append(o);
    }
    root.insert("lines", lineArr);

    if (!m_projectPronunciations.isEmpty()) {
        QJsonArray pronArr;
        for (const auto &r : m_projectPronunciations) {
            pronArr.append(QJsonObject{
                {"match", r.match},
                {"replacement", r.replacement},
                {"wholeWord", r.wholeWord}
            });
        }
        root.insert("pronunciations", pronArr);
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        const QString err = tr("Cannot save %1: %2").arg(path, file.errorString());
        if (errorOut) *errorOut = err;
        setBanner(err, true);
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        const QString err = tr("Failed to write %1: %2").arg(path, file.errorString());
        if (errorOut) *errorOut = err;
        setBanner(err, true);
        return false;
    }

    m_projectPath = path;
    if (m_title == tr("Untitled Script") || m_title.isEmpty())
        m_title = QFileInfo(path).completeBaseName();
    m_dirty = false;
    recordRecentProject(path);
    emit projectChanged();
    setBanner(tr("Saved %1").arg(QFileInfo(path).fileName()), false);
    return true;
}

void Backend::openDroppedFile(const QString &fileUrlOrPath) {
    QString localPath = fileUrlOrPath.trimmed();
    if (localPath.isEmpty())
        return;
    const QUrl url(localPath);
    if (url.isLocalFile())
        localPath = url.toLocalFile();

    const QFileInfo fi(localPath);
    if (!fi.exists() || !fi.isFile()) {
        setBanner(tr("File not found: %1").arg(localPath), true);
        return;
    }

    const QString ext = fi.suffix().toLower();
    if (ext == "parlocue" || ext == "recite" || ext == "txt" || ext == "md") {
        loadFromFile(localPath);
    } else if (ext == "docx" || ext == "doc" || ext == "pdf") {
        QString text;
        QString err;
        if (!extractDocumentText(localPath, &text, &err)) {
            setBanner(err, true);
            return;
        }
        emit documentTextExtracted(text, fi.completeBaseName());
    } else {
        setBanner(tr("Unsupported dropped file: .%1 (use .parlocue, .txt, .docx, .doc, or .pdf)").arg(ext), true);
    }
}

void Backend::openProjectDialog() {
    const QList<FileFilter> filters = {
        {tr("ParloCue & Script Files"), {"*.parlocue", "*.recite", "*.txt"}},
        {tr("ParloCue Projects (*.parlocue; *.recite)"), {"*.parlocue", "*.recite"}},
        {tr("Text Scripts (*.txt)"), {"*.txt"}}
    };
    m_picker->openFile(tr("Open Script Project"), filters, [this](const QString &path) {
        if (!path.isEmpty())
            loadFromFile(path);
    });
}

void Backend::saveProjectDialog() {
    const QString suggested = sanitizeFilePart(m_title) + ".parlocue";
    const QList<FileFilter> filters = {
        {tr("ParloCue Projects (*.parlocue)"), {"*.parlocue"}}
    };
    m_picker->saveFile(tr("Save Script Project"), suggested, filters, [this](const QString &path) {
        if (path.isEmpty()) return;
        QString out = path;
        if (!out.endsWith(".parlocue", Qt::CaseInsensitive) && !out.endsWith(".recite", Qt::CaseInsensitive))
            out += ".parlocue";
        saveToFile(out);
    });
}

void Backend::saveProject() {
    if (m_projectPath.isEmpty()) {
        saveProjectDialog();
        return;
    }
    saveToFile(m_projectPath);
}

// ---------------- Script Editing ----------------

void Backend::addLine(int afterIndex, const QString &speakerId, const QString &text) {
    pushUndoSnapshot();
    auto lines = m_lineModel.items();
    QString spId = speakerId;
    if (spId.isEmpty()) {
        if (afterIndex >= 0 && afterIndex < lines.size())
            spId = lines.at(afterIndex).speakerId;
        else if (m_selectedSpeakerIndex >= 0 && m_selectedSpeakerIndex < m_speakerModel.items().size())
            spId = m_speakerModel.items().at(m_selectedSpeakerIndex).id;
        else if (!m_speakerModel.items().isEmpty())
            spId = m_speakerModel.items().first().id;
    }
    const Speaker *sp = speakerById(spId);

    ScriptLine line;
    line.id = newId("l");
    line.speakerId = spId;
    line.text = text;
    line.pauseMs = sp ? sp->defaultPauseMs : m_defaultPauseMs;

    const int insertPos = (afterIndex >= 0 && afterIndex < lines.size()) ? afterIndex + 1 : lines.size();
    m_lineModel.insertLine(insertPos, line);
    m_selectedLineIndex = insertPos;
    updateSpeakerLineCounts();
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
    emit selectionChanged();
}

void Backend::duplicateLine(int index) {
    const auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    pushUndoSnapshot();
    ScriptLine copy = lines.at(index);
    copy.id = newId("l");
    m_lineModel.insertLine(index + 1, copy);
    m_selectedLineIndex = index + 1;
    updateSpeakerLineCounts();
    markDirty();
    emit linesChanged();
    emit selectionChanged();
}

void Backend::removeLine(int index) {
    const auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    pushUndoSnapshot();
    m_lineModel.removeLineAt(index);
    if (m_lineModel.items().isEmpty()) {
        ScriptLine empty;
        empty.id = newId("l");
        empty.speakerId = m_speakerModel.items().isEmpty() ? QString() : m_speakerModel.items().first().id;
        empty.pauseMs = m_defaultPauseMs;
        m_lineModel.insertLine(0, empty);
    }
    m_selectedLineIndex = qBound(0, index, m_lineModel.items().size() - 1);
    updateSpeakerLineCounts();
    markDirty();
    emit linesChanged();
    emit selectionChanged();
}

void Backend::moveLine(int fromIndex, int toIndex) {
    const auto &lines = m_lineModel.items();
    if (fromIndex < 0 || fromIndex >= lines.size() || toIndex < 0 || toIndex >= lines.size() || fromIndex == toIndex)
        return;
    pushUndoSnapshot();
    m_lineModel.moveLineAt(fromIndex, toIndex);
    m_selectedLineIndex = toIndex;
    markDirty();
    emit linesChanged();
    emit selectionChanged();
}

void Backend::setLineText(int index, const QString &text) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    if (lines[index].text == text) return;
    lines[index].text = text;
    // Update cache status without resetting the model so the TextArea keeps focus.
    const QString path = clipPathForLine(lines[index]);
    const QFileInfo fi(path);
    lines[index].clipState = (!text.trimmed().isEmpty() && fi.exists() && fi.size() > 0) ? "ready" : "idle";
    lines[index].clipError.clear();
    m_lineModel.notifyUpdated(index);
    markDirty();
    emit linesChanged();
}

void Backend::commitLineText(int index, const QString &text) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    if (lines[index].text == text) return;
    pushUndoSnapshot();
    setLineText(index, text);
}

void Backend::setLineSpeaker(int index, const QString &speakerId, bool applyToAllOfSameSpeaker) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    const QString oldSpeakerId = lines[index].speakerId;
    if (oldSpeakerId == speakerId) return;
    pushUndoSnapshot();
    if (applyToAllOfSameSpeaker) {
        for (int i = 0; i < lines.size(); ++i) {
            if (lines[i].speakerId == oldSpeakerId) {
                lines[i].speakerId = speakerId;
                m_lineModel.notifyUpdated(i);
            }
        }
    } else {
        lines[index].speakerId = speakerId;
        m_lineModel.notifyUpdated(index);
    }
    bool speakerListChanged = false;
    auto speakers = m_speakerModel.items();
    for (auto &s : speakers) {
        if (s.id == speakerId && s.isAutoPool) {
            s.isAutoPool = false;
            speakerListChanged = true;
            break;
        }
    }
    const int beforeSize = speakers.size();
    ensureExtraRandomizedSpeakers(speakers, lines, false);
    if (speakers.size() != beforeSize || speakerListChanged) {
        m_speakerModel.setSpeakers(speakers);
        m_lineModel.setSpeakers(&m_speakerModel.items());
    }
    updateSpeakerLineCounts();
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
}

int Backend::lineCountForSpeaker(const QString &speakerId) const {
    int count = 0;
    for (const auto &line : m_lineModel.items()) {
        if (line.speakerId == speakerId)
            ++count;
    }
    return count;
}

void Backend::cycleLineSpeaker(int index) {
    const auto &speakers = m_speakerModel.items();
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size() || speakers.size() <= 1) return;
    int cur = 0;
    for (int i = 0; i < speakers.size(); ++i) {
        if (speakers.at(i).id == lines.at(index).speakerId) {
            cur = i;
            break;
        }
    }
    const int next = (cur + 1) % speakers.size();
    setLineSpeaker(index, speakers.at(next).id);
}

void Backend::setLinePause(int index, int pauseMs) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    const int clamped = qBound(0, pauseMs, 30000);
    if (lines[index].pauseMs == clamped) return;
    pushUndoSnapshot();
    lines[index].pauseMs = clamped;
    m_lineModel.notifyUpdated(index);
    markDirty();
    emit linesChanged();
}

void Backend::setLineRateOverride(int index, bool enabled, int rate) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    pushUndoSnapshot();
    lines[index].hasRateOverride = enabled;
    lines[index].rateOverride = qBound(-50, rate, 100);
    m_lineModel.notifyUpdated(index);
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
}

void Backend::setLinePitchOverride(int index, bool enabled, int pitch) {
    auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    pushUndoSnapshot();
    lines[index].hasPitchOverride = enabled;
    lines[index].pitchOverride = qBound(-50, pitch, 50);
    m_lineModel.notifyUpdated(index);
    updateClipStatesFromCache();
    markDirty();
}

void Backend::applyDefaultPauseToAll() {
    pushUndoSnapshot();
    auto &lines = m_lineModel.items();
    for (int i = 0; i < lines.size(); ++i) {
        lines[i].pauseMs = m_defaultPauseMs;
        m_lineModel.notifyUpdated(i);
    }
    markDirty();
    emit linesChanged();
}

// ---------------- Speaker Editing ----------------

void Backend::addSpeaker(const QString &name) {
    pushUndoSnapshot();
    auto speakers = m_speakerModel.items();
    Speaker sp;
    sp.id = newId("s");
    const QString trimmedName = name.trimmed();
    const QString baseName = trimmedName.isEmpty()
        ? tr("Lecture %1").arg(speakers.size() + 1)
        : trimmedName;
    sp.voice = pickVoiceForSpeakerName(baseName, speakers.size());
    if (trimmedName.isEmpty()) {
        const QString voiceDisp = cleanDisplayName(sp.voice, {});
        sp.name = voiceDisp.isEmpty()
            ? baseName
            : QStringLiteral("%1 (%2)").arg(baseName, voiceDisp);
    } else {
        sp.name = trimmedName;
    }
    sp.defaultPauseMs = m_defaultPauseMs;
    sp.color = nextSpeakerColor(speakers.size());
    speakers.append(sp);
    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_selectedSpeakerIndex = speakers.size() - 1;
    m_lineModel.notifySpeakerChanged();
    markDirty();
    emit selectionChanged();
}

void Backend::removeSpeaker(int index) {
    auto speakers = m_speakerModel.items();
    if (speakers.size() <= 1 || index < 0 || index >= speakers.size())
        return;
    pushUndoSnapshot();
    const QString removedId = speakers.at(index).id;
    speakers.removeAt(index);
    const QString fallbackId = speakers.first().id;
    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());

    auto &lines = m_lineModel.items();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].speakerId == removedId)
            lines[i].speakerId = fallbackId;
    }
    m_lineModel.notifySpeakerChanged();
    updateSpeakerLineCounts();
    updateClipStatesFromCache();
    m_selectedSpeakerIndex = qBound(0, index, speakers.size() - 1);
    markDirty();
    emit selectionChanged();
}

void Backend::reassignSpeakerLines(const QString &fromSpeakerId, const QString &toSpeakerId) {
    if (fromSpeakerId.isEmpty() || toSpeakerId.isEmpty() || fromSpeakerId == toSpeakerId)
        return;
    if (speakerIndexForId(toSpeakerId) < 0)
        return;

    auto &lines = m_lineModel.items();
    bool anyChanged = false;
    for (const auto &l : lines) {
        if (l.speakerId == fromSpeakerId) {
            anyChanged = true;
            break;
        }
    }
    if (!anyChanged)
        return;

    pushUndoSnapshot();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].speakerId == fromSpeakerId) {
            lines[i].speakerId = toSpeakerId;
            m_lineModel.notifyUpdated(i);
        }
    }

    auto speakers = m_speakerModel.items();
    bool listChanged = false;
    for (auto &s : speakers) {
        if (s.id == toSpeakerId && s.isAutoPool) {
            s.isAutoPool = false;
            listChanged = true;
            break;
        }
    }
    const int beforeSize = speakers.size();
    ensureExtraRandomizedSpeakers(speakers, lines, false);
    if (speakers.size() != beforeSize || listChanged) {
        m_speakerModel.setSpeakers(speakers);
        m_lineModel.setSpeakers(&m_speakerModel.items());
    }

    updateSpeakerLineCounts();
    m_lineModel.notifySpeakerChanged();
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
    emit selectedSpeakerChanged();
}

void Backend::setSpeakerName(int index, const QString &name) {
    auto &speakers = m_speakerModel.items();
    if (index < 0 || index >= speakers.size()) return;
    const QString clean = name.trimmed();
    if (clean.isEmpty() || speakers[index].name == clean) return;
    pushUndoSnapshot();
    speakers[index].name = clean;
    speakers[index].isAutoPool = false;
    m_speakerModel.notifyUpdated(index);
    m_lineModel.notifySpeakerChanged();
    markDirty();
}

void Backend::setSpeakerVoice(int index, const QString &shortName) {
    auto &speakers = m_speakerModel.items();
    if (index < 0 || index >= speakers.size() || shortName.isEmpty()) return;
    if (speakers[index].voice == shortName) return;
    pushUndoSnapshot();
    const QString oldDisplay = cleanDisplayName(speakers[index].voice, {});
    const QString newDisplay = cleanDisplayName(shortName, {});
    const QString oldSuffix = QStringLiteral(" (%1)").arg(oldDisplay);
    if (!oldDisplay.isEmpty() && !newDisplay.isEmpty() && speakers[index].name.endsWith(oldSuffix)) {
        speakers[index].name = speakers[index].name.left(speakers[index].name.size() - oldSuffix.size())
                               + QStringLiteral(" (%1)").arg(newDisplay);
    }
    speakers[index].voice = shortName;
    speakers[index].isAutoPool = false;
    m_speakerModel.notifyUpdated(index);
    m_lineModel.notifySpeakerChanged();
    updateClipStatesFromCache();
    markDirty();
}

int Backend::speakerIndexForId(const QString &speakerId) const {
    const auto &speakers = m_speakerModel.items();
    for (int i = 0; i < speakers.size(); ++i) {
        if (speakers.at(i).id == speakerId)
            return i;
    }
    return -1;
}

void Backend::randomizeSpeakerVoices() {
    auto speakers = m_speakerModel.items();
    if (speakers.isEmpty())
        return;

    pushUndoSnapshot();
    QSet<QString> usedVoices;
    QSet<QString> usedLocales;
    QSet<QString> usedNameKeys;
    QSet<QString> existingNamesLower;

    QSet<QString> allEnglishLocales;
    for (const auto &v : m_voiceModel.allVoices()) {
        if (v.locale.startsWith(QLatin1String("en-"), Qt::CaseInsensitive)
            || v.locale.compare(QLatin1String("en"), Qt::CaseInsensitive) == 0) {
            allEnglishLocales.insert(v.locale);
        }
    }

    // First randomize script / user-defined speakers (preserving names and gender hints).
    for (auto &sp : speakers) {
        if (sp.isAutoPool)
            continue;
        if (!allEnglishLocales.isEmpty() && usedLocales.size() >= allEnglishLocales.size())
            usedLocales.clear();
        const QString oldDisplay = cleanDisplayName(sp.voice, {});
        sp.voice = pickRandomVoice(sp.name, usedVoices, usedLocales, sp.voice);
        const QString newDisplay = cleanDisplayName(sp.voice, {});
        const QString oldSuffix = QStringLiteral(" (%1)").arg(oldDisplay);
        if (!oldDisplay.isEmpty() && !newDisplay.isEmpty() && sp.name.endsWith(oldSuffix)) {
            sp.name = sp.name.left(sp.name.size() - oldSuffix.size())
                      + QStringLiteral(" (%1)").arg(newDisplay);
        }
        usedVoices.insert(sp.voice);
        const QString loc = voiceLocale(sp.voice);
        if (!loc.isEmpty())
            usedLocales.insert(loc);
        existingNamesLower.insert(sp.name.trimmed().toLower());
        usedNameKeys.insert(sp.name.trimmed().toLower());
        usedNameKeys.insert(speakerLabelForVoice(sp.voice).toLower());
    }

    // Then refresh auto-pool speakers with brand-new randomized voices and names.
    for (auto &sp : speakers) {
        if (!sp.isAutoPool)
            continue;
        if (!allEnglishLocales.isEmpty() && usedLocales.size() >= allEnglishLocales.size())
            usedLocales.clear();
        sp.voice = pickRandomVoice({}, usedVoices, usedLocales, sp.voice, usedNameKeys);
        const QString baseName = speakerLabelForVoice(sp.voice);
        QString uniqueName = baseName.isEmpty() ? sp.name : baseName;
        int suffix = 2;
        while (existingNamesLower.contains(uniqueName.toLower())) {
            uniqueName = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
        }
        sp.name = uniqueName;
        usedVoices.insert(sp.voice);
        const QString loc = voiceLocale(sp.voice);
        if (!loc.isEmpty())
            usedLocales.insert(loc);
        existingNamesLower.insert(uniqueName.toLower());
        usedNameKeys.insert(uniqueName.toLower());
        usedNameKeys.insert(baseName.toLower());
    }

    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_lineModel.notifySpeakerChanged();
    updateClipStatesFromCache();
    markDirty();
    emit selectedSpeakerChanged();
}

void Backend::setSpeakerRate(int index, int rate) {
    auto &speakers = m_speakerModel.items();
    if (index < 0 || index >= speakers.size()) return;
    const int clamped = qBound(-50, rate, 100);
    if (speakers[index].rate == clamped) return;
    speakers[index].rate = clamped;
    speakers[index].isAutoPool = false;
    m_speakerModel.notifyUpdated(index);
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
}

void Backend::setSpeakerPitch(int index, int pitch) {
    auto &speakers = m_speakerModel.items();
    if (index < 0 || index >= speakers.size()) return;
    const int clamped = qBound(-50, pitch, 50);
    if (speakers[index].pitch == clamped) return;
    speakers[index].pitch = clamped;
    speakers[index].isAutoPool = false;
    m_speakerModel.notifyUpdated(index);
    updateClipStatesFromCache();
    markDirty();
}

void Backend::setSpeakerDefaultPause(int index, int pauseMs) {
    auto &speakers = m_speakerModel.items();
    if (index < 0 || index >= speakers.size()) return;
    const int clamped = qBound(0, pauseMs, 30000);
    if (speakers[index].defaultPauseMs == clamped) return;
    speakers[index].defaultPauseMs = clamped;
    speakers[index].isAutoPool = false;
    m_speakerModel.notifyUpdated(index);
    markDirty();
}

// ---------------- Script Parser / Import ----------------

QVariantMap Backend::parseScriptPreview(const QString &rawText, bool detectSpeakers,
                                        const QString &fallbackSpeakerId,
                                        bool stripSymbols) const {
    const QStringList rawLines = rawText.split(QRegularExpression("\r?\n"));

    struct ParsedLine {
        QString speakerName;
        QString text;
        int pauseMs;
    };
    QVector<ParsedLine> parsed;
    QStringList detectedNames;

    QString fallbackName = m_speakerModel.items().isEmpty()
        ? QStringLiteral("Narrator")
        : m_speakerModel.items().first().name;
    if (!fallbackSpeakerId.isEmpty()) {
        if (const Speaker *sp = speakerById(fallbackSpeakerId))
            fallbackName = sp->name;
    }

    QString currentSpeaker = fallbackName;
    QString currentPara;
    const QString firstHeadingPlaceholder = QStringLiteral("\x01__parlocue_lecture_1__");
    int headingSectionCount = 0;
    bool hadIntroBeforeHeading = false;
    bool sawContentSinceLastHeading = false;
    static const QRegularExpression mdHeadingLineRe(R"(^\s*#{1,6}\s+(.+)$)");

    auto flushPara = [&]() {
        const QString cleaned = currentPara.trimmed();
        if (!cleaned.isEmpty()) {
            parsed.append({currentSpeaker, cleaned, m_defaultPauseMs});
            if (!detectedNames.contains(currentSpeaker, Qt::CaseInsensitive))
                detectedNames.append(currentSpeaker);
        }
        currentPara.clear();
    };

    for (const QString &rawLine : rawLines) {
        QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) {
            flushPara();
            continue;
        }

        const int pauseTag = parsePauseTagMs(trimmed);
        if (pauseTag >= 0) {
            flushPara();
            if (!parsed.isEmpty())
                parsed.last().pauseMs = pauseTag;
            continue;
        }

        const auto headingMatch = mdHeadingLineRe.match(trimmed);
        if (headingMatch.hasMatch()) {
            QString headingText = headingMatch.captured(1).trimmed();
            if (stripSymbols)
                headingText = cleanScriptText(headingText);
            if (headingText.isEmpty()) {
                flushPara();
                continue;
            }
            const int headingPauseTag = parsePauseTagMs(headingText);
            if (headingPauseTag >= 0) {
                flushPara();
                if (!parsed.isEmpty())
                    parsed.last().pauseMs = headingPauseTag;
                continue;
            }

            flushPara();
            if (detectSpeakers) {
                if (headingSectionCount == 0) {
                    if (parsed.isEmpty()) {
                        headingSectionCount = 1;
                        currentSpeaker = firstHeadingPlaceholder;
                    } else {
                        hadIntroBeforeHeading = true;
                        headingSectionCount = 1;
                        currentSpeaker = QStringLiteral("Lecture 1");
                    }
                } else if (sawContentSinceLastHeading) {
                    ++headingSectionCount;
                    currentSpeaker = QStringLiteral("Lecture %1").arg(headingSectionCount);
                }
                sawContentSinceLastHeading = false;
            }
            currentPara = headingText;
            flushPara();
            continue;
        }

        if (stripSymbols) {
            trimmed = cleanScriptText(trimmed);
            if (trimmed.isEmpty()) {
                flushPara();
                continue;
            }
            const int cleanedPauseTag = parsePauseTagMs(trimmed);
            if (cleanedPauseTag >= 0) {
                flushPara();
                if (!parsed.isEmpty())
                    parsed.last().pauseMs = cleanedPauseTag;
                continue;
            }
        }

        sawContentSinceLastHeading = true;

        if (detectSpeakers) {
            const auto spMatch = matchSpeakerPrefix(trimmed);
            if (!spMatch.first.isEmpty()) {
                flushPara();
                currentSpeaker = spMatch.first;
                currentPara = spMatch.second;
                continue;
            }
        }

        if (!currentPara.isEmpty())
            currentPara += ' ';
        currentPara += trimmed;
    }
    flushPara();

    if (headingSectionCount > 0) {
        const QString resolvedFirst = (headingSectionCount >= 2 || hadIntroBeforeHeading)
            ? QStringLiteral("Lecture 1")
            : fallbackName;
        for (auto &p : parsed) {
            if (p.speakerName == firstHeadingPlaceholder)
                p.speakerName = resolvedFirst;
        }
        detectedNames.clear();
        for (const auto &p : parsed) {
            if (!detectedNames.contains(p.speakerName, Qt::CaseInsensitive))
                detectedNames.append(p.speakerName);
        }
    }

    QVariantList lineList;
    for (const auto &p : parsed) {
        QVariantMap m;
        m.insert("speaker", p.speakerName);
        m.insert("text", p.text);
        m.insert("pauseMs", p.pauseMs);
        lineList.append(m);
    }

    QVariantMap result;
    result.insert("lines", lineList);
    result.insert("speakers", detectedNames);
    result.insert("lineCount", parsed.size());
    result.insert("speakerCount", detectedNames.size());
    return result;
}

void Backend::importScriptText(const QString &rawText, bool detectSpeakers,
                               const QString &fallbackSpeakerId, bool replaceExisting,
                               bool randomizeVoices, bool stripSymbols) {
    const QVariantMap preview = parseScriptPreview(rawText, detectSpeakers, fallbackSpeakerId, stripSymbols);
    const QVariantList parsedLines = preview.value("lines").toList();
    if (parsedLines.isEmpty())
        return;

    pushUndoSnapshot();

    QVector<Speaker> speakers = m_speakerModel.items();
    QSet<QString> newlyAddedIds;
    auto findOrAddSpeaker = [&](const QString &name) -> QString {
        for (auto &s : speakers) {
            if (s.name.compare(name, Qt::CaseInsensitive) == 0) {
                s.isAutoPool = false;
                return s.id;
            }
        }
        Speaker sp;
        sp.id = newId("s");
        sp.name = name;
        sp.voice = pickVoiceForSpeakerName(name, speakers.size());
        sp.defaultPauseMs = m_defaultPauseMs;
        sp.color = nextSpeakerColor(speakers.size());
        sp.isAutoPool = false;
        speakers.append(sp);
        newlyAddedIds.insert(sp.id);
        return sp.id;
    };

    QVector<ScriptLine> lines = replaceExisting ? QVector<ScriptLine>() : m_lineModel.items();
    // Drop a single blank starter line when appending to an untouched project.
    if (!replaceExisting && lines.size() == 1 && lines.first().text.trimmed().isEmpty())
        lines.clear();

    QSet<QString> importedSpeakerIds;
    for (const auto &v : parsedLines) {
        const QVariantMap m = v.toMap();
        ScriptLine line;
        line.id = newId("l");
        line.speakerId = findOrAddSpeaker(m.value("speaker").toString());
        importedSpeakerIds.insert(line.speakerId);
        line.text = m.value("text").toString();
        line.pauseMs = m.value("pauseMs", m_defaultPauseMs).toInt();
        lines.append(line);
    }

    if (replaceExisting) {
        QVector<Speaker> activeSpeakers;
        activeSpeakers.reserve(importedSpeakerIds.size());
        for (auto &sp : speakers) {
            if (importedSpeakerIds.contains(sp.id)) {
                sp.color = nextSpeakerColor(activeSpeakers.size());
                activeSpeakers.append(sp);
            }
        }
        speakers = std::move(activeSpeakers);
    }

    if (randomizeVoices) {
        const QSet<QString> &targetIds = replaceExisting ? importedSpeakerIds : newlyAddedIds;
        QSet<QString> usedVoices;
        QSet<QString> usedLocales;
        if (!replaceExisting) {
            for (const auto &sp : speakers) {
                if (!targetIds.contains(sp.id) && !sp.isAutoPool) {
                    usedVoices.insert(sp.voice);
                    const QString loc = voiceLocale(sp.voice);
                    if (!loc.isEmpty())
                        usedLocales.insert(loc);
                }
            }
        }
        for (auto &sp : speakers) {
            if (!targetIds.contains(sp.id))
                continue;
            sp.voice = pickRandomVoice(sp.name, usedVoices, usedLocales);
            usedVoices.insert(sp.voice);
            const QString loc = voiceLocale(sp.voice);
            if (!loc.isEmpty())
                usedLocales.insert(loc);
        }
    }

    ensureExtraRandomizedSpeakers(speakers, lines, true);

    m_speakerModel.setSpeakers(speakers);
    m_lineModel.setSpeakers(&m_speakerModel.items());
    m_lineModel.setLines(lines);
    updateSpeakerLineCounts();
    m_selectedSpeakerIndex = 0;
    m_selectedLineIndex = 0;
    updateClipStatesFromCache();
    markDirty();
    emit linesChanged();
    emit selectionChanged();
}

void Backend::importDocumentDialog() {
    const QList<FileFilter> filters = {
        {tr("Word & PDF Documents (*.docx; *.doc; *.pdf)"), {"*.docx", "*.doc", "*.pdf"}},
        {tr("Word Documents (*.docx; *.doc)"), {"*.docx", "*.doc"}},
        {tr("PDF Documents (*.pdf)"), {"*.pdf"}}
    };
    m_picker->openFile(tr("Import Word or PDF Script"), filters, [this](const QString &path) {
        if (path.isEmpty())
            return;
        QString text;
        QString err;
        if (!extractDocumentText(path, &text, &err)) {
            setBanner(err, true);
            return;
        }
        emit documentTextExtracted(text, QFileInfo(path).completeBaseName());
    });
}

bool Backend::extractDocumentText(const QString &path, QString *textOut, QString *errorOut) const {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        if (errorOut) *errorOut = tr("File not found: %1").arg(path);
        return false;
    }

    const QString ext = info.suffix().toLower();
    QString extracted;

    if (ext == "docx") {
        QString py = QStandardPaths::findExecutable("python3");
        if (py.isEmpty() && !m_ttsPython.isEmpty() && QFileInfo::exists(m_ttsPython))
            py = m_ttsPython;
        if (py.isEmpty()) {
            if (errorOut) *errorOut = tr("Python 3 is required to import .docx files.");
            return false;
        }
        QProcess proc;
        proc.start(py, {m_bridgeScriptPath, "extract-docx", "--file", path});
        if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
            const QString errMsg = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            if (errorOut) {
                *errorOut = errMsg.isEmpty()
                    ? tr("Could not extract text from Word document.")
                    : tr("Could not extract text from Word document: %1").arg(errMsg);
            }
            return false;
        }
        extracted = QString::fromUtf8(proc.readAllStandardOutput());
    } else if (ext == "pdf") {
        const QString pdftotext = QStandardPaths::findExecutable("pdftotext");
        if (pdftotext.isEmpty()) {
            if (errorOut) *errorOut = tr("pdftotext (poppler) is required to import PDF files.");
            return false;
        }
        QProcess proc;
        proc.start(pdftotext, {"-enc", "UTF-8", path, "-"});
        if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
            const QString errMsg = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            if (errorOut) {
                *errorOut = errMsg.isEmpty()
                    ? tr("Could not extract text from PDF file.")
                    : tr("Could not extract text from PDF file: %1").arg(errMsg);
            }
            return false;
        }
        extracted = QString::fromUtf8(proc.readAllStandardOutput());
    } else if (ext == "doc") {
        QString soffice = QStandardPaths::findExecutable("soffice");
        if (soffice.isEmpty())
            soffice = QStandardPaths::findExecutable("libreoffice");
        if (soffice.isEmpty()) {
            if (errorOut) *errorOut = tr("LibreOffice (soffice) is required to import legacy .doc files. Save as .docx or .pdf instead.");
            return false;
        }
        QTemporaryDir tmpDir;
        if (!tmpDir.isValid()) {
            if (errorOut) *errorOut = tr("Could not create temporary directory for document conversion.");
            return false;
        }
        QProcess proc;
        proc.start(soffice, {"--headless", "--convert-to", "txt:Text", "--outdir", tmpDir.path(), path});
        if (!proc.waitForFinished(45000) || proc.exitCode() != 0) {
            const QString errMsg = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            if (errorOut) {
                *errorOut = errMsg.isEmpty()
                    ? tr("Could not convert legacy .doc file.")
                    : tr("Could not convert legacy .doc file: %1").arg(errMsg);
            }
            return false;
        }
        const QString outTxt = tmpDir.filePath(info.completeBaseName() + ".txt");
        QFile f(outTxt);
        if (!f.open(QIODevice::ReadOnly)) {
            if (errorOut) *errorOut = tr("Converted text output not found for .doc file.");
            return false;
        }
        extracted = QString::fromUtf8(f.readAll());
    } else {
        if (errorOut) *errorOut = tr("Unsupported document format: .%1 (use .docx, .doc, or .pdf)").arg(ext);
        return false;
    }

    extracted.replace("\r\n", "\n");
    extracted = extracted.trimmed();
    if (extracted.isEmpty()) {
        if (errorOut) {
            *errorOut = (ext == "pdf")
                ? tr("No selectable text found in PDF (it may be a scanned image).")
                : tr("The selected document does not contain any text.");
        }
        return false;
    }

    if (textOut)
        *textOut = extracted;
    return true;
}

// ---------------- Playback & Synthesis ----------------

void Backend::primaryAction() {
    if (m_playing) {
        stopPlayback();
        return;
    }
    playAll();
}

void Backend::stopPlayback() {
    if (m_player)
        m_player->stop();
    m_playing = false;
    m_playingFullScript = false;
    m_playingLineIndex = -1;
    m_playbackPositionMs = 0;
    emit playbackChanged();
}

void Backend::seekPlayback(qint64 positionMs) {
    if (m_player)
        m_player->setPosition(positionMs);
}

void Backend::sampleVoice(const QString &shortName, int rate, int pitch) {
    if (!m_ttsAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    const QString sampleText = tr("Hello! This is a preview of how I sound when reading your script.");
    const QString key = clipCacheKey(sampleText, shortName, rate, pitch);
    const QString outPath = m_clipsDir + "/" + key + ".mp3";

    if (QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0) {
        initAudio();
        stopPlayback();
        m_playingLineIndex = -1;
        m_playingFullScript = false;
        m_player->setSource(QUrl::fromLocalFile(outPath));
        m_player->play();
        return;
    }

    auto *tmpText = new QTemporaryFile(m_cacheDir + "/sample_XXXXXX.txt", this);
    if (!tmpText->open()) {
        tmpText->deleteLater();
        return;
    }
    tmpText->write(sampleText.toUtf8());
    tmpText->close();

    m_busy = true;
    m_workCompleted = 0;
    m_workTotal = 1;
    m_workMessage = tr("Generating voice sample…");
    emit workChanged();

    auto *proc = new QProcess(this);
    m_activeSynthProcs.append(proc);
    connect(proc, &QProcess::finished, this, [this, proc, tmpText, outPath](int code, QProcess::ExitStatus status) {
        m_activeSynthProcs.removeAll(proc);
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        tmpText->deleteLater();
        m_busy = false;
        m_workMessage.clear();
        emit workChanged();

        if (code == 0 && status == QProcess::NormalExit && QFileInfo::exists(outPath)) {
            initAudio();
            stopPlayback();
            m_playingLineIndex = -1;
            m_playingFullScript = false;
            m_player->setSource(QUrl::fromLocalFile(outPath));
            m_player->play();
        } else if (!err.isEmpty()) {
            setBanner(tr("Voice sample failed: %1").arg(err.left(180)), true);
        }
    });
    proc->start(m_ttsPython, {
        m_bridgeScriptPath, "synthesize",
        "--text-file", tmpText->fileName(),
        "--voice", shortName,
        "--rate", formatRate(rate),
        "--pitch", formatPitch(pitch),
        "--out", outPath
    });
}

void Backend::playLine(int index) {
    const auto &lines = m_lineModel.items();
    if (index < 0 || index >= lines.size()) return;
    const auto &line = lines.at(index);
    if (line.text.trimmed().isEmpty()) {
        setBanner(tr("Line %1 has no text to speak.").arg(index + 1), true);
        return;
    }
    if (!m_ttsAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }

    const QString clipPath = clipPathForLine(line);
    if (QFileInfo::exists(clipPath) && QFileInfo(clipPath).size() > 0) {
        initAudio();
        stopPlayback();
        m_playingLineIndex = index;
        m_playingFullScript = false;
        m_player->setSource(QUrl::fromLocalFile(clipPath));
        m_player->play();
        emit playbackChanged();
        return;
    }

    m_pendingSinglePlayKey = clipPath;
    m_pendingSinglePlayLine = index;
    startBatchSynthesis({index}, PendingAction::None);
}

void Backend::playFromLine(int startIndex) {
    if (!m_ttsAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    if (!m_ffmpegAvailable) {
        setBanner(tr("ffmpeg is required to stitch script preview."), true);
        return;
    }

    const auto &lines = m_lineModel.items();
    const int from = qBound(0, startIndex, qMax(0, lines.size() - 1));
    QVector<int> nonEmpty;
    for (int i = from; i < lines.size(); ++i) {
        if (!lines.at(i).text.trimmed().isEmpty())
            nonEmpty.append(i);
    }
    if (nonEmpty.isEmpty()) {
        setBanner(tr("Add some script text before playing."), true);
        return;
    }

    m_pendingPlayStartLine = from;
    m_pendingSinglePlayLine = -1;
    m_pendingSinglePlayKey.clear();
    startBatchSynthesis(nonEmpty, PendingAction::PlayAll);
}

void Backend::playAll() {
    playFromLine(0);
}

void Backend::startBatchSynthesis(const QVector<int> &lineIndices, PendingAction nextAction) {
    if (m_busy)
        return;

    m_synthQueue.clear();
    m_pendingAction = nextAction;
    m_workCompleted = 0;
    m_workTotal = 0;

    auto &lines = m_lineModel.items();
    for (int idx : lineIndices) {
        if (idx < 0 || idx >= lines.size()) continue;
        const auto &line = lines.at(idx);
        if (line.text.trimmed().isEmpty()) continue;

        const QString outPath = clipPathForLine(line);
        if (QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0) {
            lines[idx].clipState = "ready";
            m_lineModel.notifyUpdated(idx);
            continue;
        }

        const Speaker *sp = speakerById(line.speakerId);
        const QString voice = sp ? sp->voice : QStringLiteral("en-US-JennyNeural");
        const int rate = line.hasRateOverride ? line.rateOverride : (sp ? sp->rate : 0);
        const int pitch = line.hasPitchOverride ? line.pitchOverride : (sp ? sp->pitch : 0);

        SynthTask task;
        task.lineIndex = idx;
        task.text = effectiveSpokenText(line.text.trimmed());
        task.voice = voice;
        task.rate = formatRate(rate);
        task.pitch = formatPitch(pitch);
        task.outPath = outPath;
        m_synthQueue.append(task);

        lines[idx].clipState = "synthesizing";
        lines[idx].clipError.clear();
        m_lineModel.notifyUpdated(idx);
    }

    m_workTotal = m_synthQueue.size();
    if (m_synthQueue.isEmpty()) {
        finishBatchSynthesis();
        return;
    }

    m_busy = true;
    m_workMessage = tr("Generating audio (%1/%2)…").arg(0).arg(m_workTotal);
    emit workChanged();
    pumpSynthesisQueue();
}

void Backend::pumpSynthesisQueue() {
    while (m_activeSynthProcs.size() < 3 && !m_synthQueue.isEmpty()) {
        const SynthTask task = m_synthQueue.takeFirst();
        auto *tmpText = new QTemporaryFile(m_cacheDir + "/line_XXXXXX.txt", this);
        if (!tmpText->open()) {
            tmpText->deleteLater();
            continue;
        }
        tmpText->write(task.text.toUtf8());
        tmpText->close();

        auto *proc = new QProcess(this);
        m_activeSynthProcs.append(proc);
        connect(proc, &QProcess::finished, this,
                [this, proc, tmpText, task](int code, QProcess::ExitStatus status) {
            m_activeSynthProcs.removeAll(proc);
            const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
            proc->deleteLater();
            tmpText->deleteLater();

            auto &lines = m_lineModel.items();
            if (task.lineIndex >= 0 && task.lineIndex < lines.size()) {
                if (code == 0 && status == QProcess::NormalExit && QFileInfo::exists(task.outPath)) {
                    lines[task.lineIndex].clipState = "ready";
                    lines[task.lineIndex].clipError.clear();
                } else {
                    lines[task.lineIndex].clipState = "error";
                    lines[task.lineIndex].clipError = err.isEmpty() ? tr("Synthesis failed") : err;
                }
                m_lineModel.notifyUpdated(task.lineIndex);
            }

            ++m_workCompleted;
            m_workMessage = tr("Generating audio (%1/%2)…").arg(m_workCompleted).arg(m_workTotal);
            emit workChanged();

            if (!m_synthQueue.isEmpty()) {
                pumpSynthesisQueue();
            } else if (m_activeSynthProcs.isEmpty()) {
                finishBatchSynthesis();
            }
        });

        proc->start(m_ttsPython, {
            m_bridgeScriptPath, "synthesize",
            "--text-file", tmpText->fileName(),
            "--voice", task.voice,
            "--rate", task.rate,
            "--pitch", task.pitch,
            "--out", task.outPath
        });
    }
}

void Backend::finishBatchSynthesis() {
    m_busy = false;
    m_workMessage.clear();
    emit workChanged();

    // Check if any requested lines failed.
    const auto &lines = m_lineModel.items();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).clipState == "error") {
            setSelectedLineIndex(i);
            setBanner(tr("Line %1 synthesis failed: %2").arg(i + 1).arg(lines.at(i).clipError.left(180)), true);
            m_pendingAction = PendingAction::None;
            m_pendingSinglePlayLine = -1;
            return;
        }
    }

    if (m_pendingSinglePlayLine >= 0 && QFileInfo::exists(m_pendingSinglePlayKey)) {
        const int idx = m_pendingSinglePlayLine;
        const QString path = m_pendingSinglePlayKey;
        m_pendingSinglePlayLine = -1;
        m_pendingSinglePlayKey.clear();
        initAudio();
        stopPlayback();
        m_playingLineIndex = idx;
        m_playingFullScript = false;
        m_player->setSource(QUrl::fromLocalFile(path));
        m_player->play();
        emit playbackChanged();
        return;
    }

    const PendingAction action = m_pendingAction;
    m_pendingAction = PendingAction::None;

    if (action == PendingAction::PlayAll) {
        runStitchForPreview(m_pendingPlayStartLine);
    } else if (action == PendingAction::ExportCombined) {
        runExportCombined(m_pendingCombinedPath);
    } else if (action == PendingAction::ExportClips) {
        runExportClips(m_pendingClipsDir);
    } else if (action == PendingAction::ExportBoth) {
        runExportClips(m_pendingClipsDir);
        runExportCombined(m_pendingCombinedPath);
    } else if (action == PendingAction::ExportBySpeaker) {
        runExportBySpeaker(m_pendingBySpeakerDir);
    }
}

void Backend::cancelWork() {
    m_synthQueue.clear();
    for (QProcess *p : std::as_const(m_activeSynthProcs)) {
        if (p && p->state() != QProcess::NotRunning) {
            p->kill();
            p->waitForFinished(1000);
        }
    }
    m_activeSynthProcs.clear();
    if (m_exportProc && m_exportProc->state() != QProcess::NotRunning) {
        m_exportProc->kill();
        m_exportProc->waitForFinished(1000);
    }
    if (m_voicesProc && m_voicesProc->state() != QProcess::NotRunning) {
        m_voicesProc->kill();
        m_voicesProc->waitForFinished(1000);
    }
    m_pendingAction = PendingAction::None;
    m_pendingSinglePlayLine = -1;
    m_busy = false;
    m_workMessage.clear();
    updateClipStatesFromCache();
    emit workChanged();
}

qint64 Backend::probeDurationMs(const QString &filePath) const {
    if (m_ffprobeBin.isEmpty())
        return 0;
    QProcess proc;
    proc.start(m_ffprobeBin, {
        "-v", "error", "-show_entries", "format=duration",
        "-of", "default=noprint_wrappers=1:nokey=1", filePath
    });
    if (!proc.waitForFinished(5000) || proc.exitCode() != 0)
        return 0;
    const double sec = QString::fromUtf8(proc.readAllStandardOutput()).trimmed().toDouble();
    return static_cast<qint64>(qRound(sec * 1000.0));
}

bool Backend::runFfmpegStitch(const QStringList &clipPaths, const QVector<int> &pausesMs,
                              const QString &outPath, int bitrateKbps, bool normalize, QString *errorOut) const {
    if (clipPaths.isEmpty()) {
        if (errorOut) *errorOut = tr("No audio clips to combine.");
        return false;
    }
    if (m_ffmpegBin.isEmpty()) {
        if (errorOut) *errorOut = tr("ffmpeg not found.");
        return false;
    }

    const QString filterScript = buildFfmpegFilterScript(pausesMs, normalize);
    QTemporaryFile scriptFile(m_cacheDir + "/ffmpeg_filter_XXXXXX.txt");
    if (!scriptFile.open()) {
        if (errorOut) *errorOut = tr("Could not create temporary filter script.");
        return false;
    }
    scriptFile.write(filterScript.toUtf8());
    scriptFile.close();

    const QString tmpOut = outPath + ".tmp.mp3";
    QFile::remove(tmpOut);

    QStringList args{"-loglevel", "error"};
    for (const auto &p : clipPaths)
        args << "-i" << p;
    args << "-/filter_complex" << scriptFile.fileName()
         << "-map" << "[out]"
         << "-c:a" << "libmp3lame"
         << "-b:a" << QStringLiteral("%1k").arg(bitrateKbps)
         << "-y" << tmpOut;

    QProcess proc;
    proc.start(m_ffmpegBin, args);
    if (!proc.waitForFinished(120000) || proc.exitCode() != 0) {
        QFile::remove(tmpOut);
        if (errorOut)
            *errorOut = QString::fromUtf8(proc.readAllStandardError()).trimmed().right(400);
        return false;
    }

    QFile::remove(outPath);
    if (!QFile::rename(tmpOut, outPath)) {
        QFile::remove(tmpOut);
        if (errorOut) *errorOut = tr("Failed to write output file %1").arg(outPath);
        return false;
    }
    return true;
}

void Backend::runStitchForPreview(int startLineIndex) {
    QStringList clips;
    QVector<int> pauses;
    QVector<PlaybackSegment> segments;
    qint64 cursor = 0;

    auto &lines = m_lineModel.items();
    const int from = qBound(0, startLineIndex, qMax(0, lines.size() - 1));
    int lastNonEmpty = -1;
    for (int i = from; i < lines.size(); ++i) {
        if (!lines[i].text.trimmed().isEmpty())
            lastNonEmpty = i;
    }

    for (int i = from; i < lines.size(); ++i) {
        if (lines[i].text.trimmed().isEmpty())
            continue;
        const QString path = clipPathForLine(lines[i]);
        if (!QFileInfo::exists(path))
            continue;
        if (lines[i].durationMs <= 0) {
            lines[i].durationMs = probeDurationMs(path);
            m_lineModel.notifyUpdated(i);
        }
        const qint64 dur = qMax<qint64>(100, lines[i].durationMs);
        const int pause = (i < lastNonEmpty) ? lines[i].pauseMs : 0;
        segments.append({i, cursor, cursor + dur + pause});
        cursor += dur + pause;
        clips.append(path);
        pauses.append(lines[i].pauseMs);
    }

    const QString previewPath = m_cacheDir + "/preview_full.mp3";
    QString err;
    if (!runFfmpegStitch(clips, pauses, previewPath, 192, false, &err)) {
        setBanner(tr("Could not assemble preview: %1").arg(err), true);
        return;
    }

    m_playbackSegments = segments;
    initAudio();
    stopPlayback();
    m_playingFullScript = true;
    m_playingLineIndex = segments.isEmpty() ? -1 : segments.first().lineIndex;
    m_player->setSource(QUrl::fromLocalFile(previewPath));
    m_player->play();
    emit playbackChanged();
    emit linesChanged();
}

// ---------------- Export ----------------

void Backend::exportCombinedDialog(int bitrateKbps, bool normalize, bool exportSrt, bool exportChapters) {
    if (!m_ttsAvailable || !m_ffmpegAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    const QString suggested = sanitizeFilePart(m_title) + ".mp3";
    const QList<FileFilter> filters = {{tr("MP3 Audio (*.mp3)"), {"*.mp3"}}};
    m_picker->saveFile(tr("Export Combined MP3"), suggested, filters,
                       [this, bitrateKbps, normalize, exportSrt, exportChapters](const QString &path) {
        if (path.isEmpty()) return;
        QString out = path;
        if (!out.endsWith(".mp3", Qt::CaseInsensitive))
            out += ".mp3";
        m_pendingCombinedPath = out;
        m_pendingBitrate = bitrateKbps;
        m_pendingNormalize = normalize;
        m_pendingExportSrt = exportSrt;
        m_pendingExportChapters = exportChapters;

        QVector<int> nonEmpty;
        for (int i = 0; i < m_lineModel.items().size(); ++i)
            if (!m_lineModel.items().at(i).text.trimmed().isEmpty())
                nonEmpty.append(i);
        startBatchSynthesis(nonEmpty, PendingAction::ExportCombined);
    });
}

void Backend::exportClipsDialog(int bitrateKbps) {
    if (!m_ttsAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    m_picker->openDirectory(tr("Choose Folder for Individual MP3 Clips"), [this, bitrateKbps](const QString &dir) {
        if (dir.isEmpty()) return;
        m_pendingClipsDir = dir;
        m_pendingBitrate = bitrateKbps;

        QVector<int> nonEmpty;
        for (int i = 0; i < m_lineModel.items().size(); ++i)
            if (!m_lineModel.items().at(i).text.trimmed().isEmpty())
                nonEmpty.append(i);
        startBatchSynthesis(nonEmpty, PendingAction::ExportClips);
    });
}

void Backend::exportBothDialog(int bitrateKbps, bool normalize, bool exportSrt, bool exportChapters) {
    if (!m_ttsAvailable || !m_ffmpegAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    const QString suggested = sanitizeFilePart(m_title) + ".mp3";
    const QList<FileFilter> filters = {{tr("MP3 Audio (*.mp3)"), {"*.mp3"}}};
    m_picker->saveFile(tr("Export Combined MP3"), suggested, filters,
                       [this, bitrateKbps, normalize, exportSrt, exportChapters](const QString &mp3Path) {
        if (mp3Path.isEmpty()) return;
        QString out = mp3Path;
        if (!out.endsWith(".mp3", Qt::CaseInsensitive))
            out += ".mp3";
        m_picker->openDirectory(tr("Choose Folder for Individual MP3 Clips"),
                                [this, out, bitrateKbps, normalize, exportSrt, exportChapters](const QString &dir) {
            if (dir.isEmpty()) return;
            m_pendingCombinedPath = out;
            m_pendingClipsDir = dir;
            m_pendingBitrate = bitrateKbps;
            m_pendingNormalize = normalize;
            m_pendingExportSrt = exportSrt;
            m_pendingExportChapters = exportChapters;

            QVector<int> nonEmpty;
            for (int i = 0; i < m_lineModel.items().size(); ++i)
                if (!m_lineModel.items().at(i).text.trimmed().isEmpty())
                    nonEmpty.append(i);
            startBatchSynthesis(nonEmpty, PendingAction::ExportBoth);
        });
    });
}

void Backend::exportBySpeakerDialog(int bitrateKbps, bool normalize) {
    if (!m_ttsAvailable || !m_ffmpegAvailable) {
        setBanner(m_ttsStatusMessage, true);
        return;
    }
    m_picker->openDirectory(tr("Choose Folder for Per-Speaker MP3 Sections"),
                            [this, bitrateKbps, normalize](const QString &dir) {
        if (dir.isEmpty()) return;
        m_pendingBySpeakerDir = dir;
        m_pendingBitrate = bitrateKbps;
        m_pendingNormalize = normalize;

        QVector<int> nonEmpty;
        for (int i = 0; i < m_lineModel.items().size(); ++i)
            if (!m_lineModel.items().at(i).text.trimmed().isEmpty())
                nonEmpty.append(i);
        startBatchSynthesis(nonEmpty, PendingAction::ExportBySpeaker);
    });
}

void Backend::runExportCombined(const QString &outPath) {
    QStringList clips;
    QVector<int> pauses;
    for (const auto &line : m_lineModel.items()) {
        if (line.text.trimmed().isEmpty()) continue;
        clips.append(clipPathForLine(line));
        pauses.append(line.pauseMs);
    }
    QString err;
    if (runFfmpegStitch(clips, pauses, outPath, m_pendingBitrate, m_pendingNormalize, &err)) {
        QStringList extras;
        if (m_pendingExportSrt || m_pendingExportChapters) {
            const QFileInfo fi(outPath);
            const QString basePath = fi.absolutePath() + "/" + fi.completeBaseName();
            const QString srtPath = m_pendingExportSrt ? basePath + ".srt" : QString();
            const QString chPath = m_pendingExportChapters ? basePath + "_chapters.txt" : QString();
            QString subErr;
            if (exportSubtitlesSync(srtPath, chPath, &subErr)) {
                if (!srtPath.isEmpty()) extras.append(".srt");
                if (!chPath.isEmpty()) extras.append("chapters");
            } else {
                setBanner(tr("Exported MP3, but subtitle export failed: %1").arg(subErr), true);
                emit exportCompleted(true, subErr);
                return;
            }
        }
        const QString msg = extras.isEmpty()
            ? tr("Exported %1").arg(QFileInfo(outPath).fileName())
            : tr("Exported %1 (+ %2)").arg(QFileInfo(outPath).fileName(), extras.join(", "));
        setBanner(msg, false);
        emit exportCompleted(true, msg);
    } else {
        setBanner(tr("Export failed: %1").arg(err), true);
        emit exportCompleted(false, err);
    }
}

void Backend::runExportClips(const QString &dirPath) {
    QString err;
    if (exportClipsSync(dirPath, m_pendingBitrate, &err)) {
        const QString msg = tr("Exported individual clips to %1").arg(dirPath);
        setBanner(msg, false);
        emit exportCompleted(true, msg);
    } else {
        setBanner(tr("Clip export failed: %1").arg(err), true);
        emit exportCompleted(false, err);
    }
}

void Backend::runExportBySpeaker(const QString &dirPath) {
    QString err;
    if (exportBySpeakerSync(dirPath, m_pendingBitrate, m_pendingNormalize, &err)) {
        const QString msg = tr("Exported speaker sections to %1").arg(dirPath);
        setBanner(msg, false);
        emit exportCompleted(true, msg);
    } else {
        setBanner(tr("Section export failed: %1").arg(err), true);
        emit exportCompleted(false, err);
    }
}

bool Backend::synthesizeAllSync(QString *errorOut) {
    if (!m_ttsAvailable) {
        if (errorOut) *errorOut = m_ttsStatusMessage;
        return false;
    }
    auto &lines = m_lineModel.items();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].text.trimmed().isEmpty())
            continue;
        const QString outPath = clipPathForLine(lines[i]);
        if (QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0) {
            lines[i].clipState = "ready";
            continue;
        }
        const Speaker *sp = speakerById(lines[i].speakerId);
        const QString voice = sp ? sp->voice : QStringLiteral("en-US-JennyNeural");
        const int rate = lines[i].hasRateOverride ? lines[i].rateOverride : (sp ? sp->rate : 0);
        const int pitch = lines[i].hasPitchOverride ? lines[i].pitchOverride : (sp ? sp->pitch : 0);

        QTemporaryFile tmpText(m_cacheDir + "/cli_line_XXXXXX.txt");
        if (!tmpText.open()) {
            if (errorOut) *errorOut = tr("Could not create temporary text file.");
            return false;
        }
        tmpText.write(effectiveSpokenText(lines[i].text.trimmed()).toUtf8());
        tmpText.close();

        QProcess proc;
        proc.start(m_ttsPython, {
            m_bridgeScriptPath, "synthesize",
            "--text-file", tmpText.fileName(),
            "--voice", voice,
            "--rate", formatRate(rate),
            "--pitch", formatPitch(pitch),
            "--out", outPath
        });
        if (!proc.waitForFinished(60000) || proc.exitCode() != 0) {
            if (errorOut)
                *errorOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            return false;
        }
        lines[i].clipState = "ready";
    }
    return true;
}

bool Backend::exportCombinedSync(const QString &outputPath, int bitrateKbps, bool normalize, QString *errorOut) {
    if (!synthesizeAllSync(errorOut))
        return false;
    QStringList clips;
    QVector<int> pauses;
    for (const auto &line : m_lineModel.items()) {
        if (line.text.trimmed().isEmpty()) continue;
        clips.append(clipPathForLine(line));
        pauses.append(line.pauseMs);
    }
    return runFfmpegStitch(clips, pauses, outputPath, bitrateKbps, normalize, errorOut);
}

bool Backend::exportClipsSync(const QString &dirPath, int bitrateKbps, QString *errorOut) {
    if (!synthesizeAllSync(errorOut))
        return false;
    QDir().mkpath(dirPath);
    int num = 0;
    for (const auto &line : m_lineModel.items()) {
        if (line.text.trimmed().isEmpty()) continue;
        ++num;
        const Speaker *sp = speakerById(line.speakerId);
        const QString spName = sanitizeFilePart(sp ? sp->name : QStringLiteral("Speaker"));
        const QString dest = QStringLiteral("%1/%2_%3.mp3")
                                 .arg(dirPath)
                                 .arg(num, 3, 10, QChar('0'))
                                 .arg(spName);
        const QString src = clipPathForLine(line);
        if (!m_ffmpegBin.isEmpty() && bitrateKbps > 0) {
            const QString tmp = dest + ".tmp.mp3";
            QFile::remove(tmp);
            QProcess proc;
            proc.start(m_ffmpegBin, {
                "-i", src, "-ar", "44100", "-ac", "2",
                "-c:a", "libmp3lame", "-b:a", QStringLiteral("%1k").arg(bitrateKbps),
                "-y", tmp
            });
            if (proc.waitForFinished(30000) && proc.exitCode() == 0 && QFileInfo::exists(tmp)) {
                QFile::remove(dest);
                if (!QFile::rename(tmp, dest)) {
                    QFile::remove(tmp);
                    if (errorOut) *errorOut = tr("Failed to write %1").arg(dest);
                    return false;
                }
                continue;
            }
            QFile::remove(tmp);
        }
        QFile::remove(dest);
        if (!QFile::copy(src, dest)) {
            if (errorOut) *errorOut = tr("Failed to copy clip to %1").arg(dest);
            return false;
        }
    }
    return true;
}

bool Backend::exportBySpeakerSync(const QString &dirPath, int bitrateKbps, bool normalize, QString *errorOut) {
    if (!synthesizeAllSync(errorOut))
        return false;
    QDir().mkpath(dirPath);

    struct Section {
        QString speakerId;
        QString speakerName;
        QStringList clips;
        QVector<int> pauses;
    };
    QVector<Section> sections;
    for (const auto &line : m_lineModel.items()) {
        if (line.text.trimmed().isEmpty())
            continue;
        const Speaker *sp = speakerById(line.speakerId);
        const QString spId = sp ? sp->id : line.speakerId;
        const QString spName = sp ? sp->name : QStringLiteral("Speaker");
        if (sections.isEmpty() || sections.last().speakerId != spId)
            sections.append({spId, spName, {}, {}});
        sections.last().clips.append(clipPathForLine(line));
        sections.last().pauses.append(line.pauseMs);
    }

    if (sections.isEmpty()) {
        if (errorOut) *errorOut = tr("No non-empty lines to export.");
        return false;
    }

    for (int i = 0; i < sections.size(); ++i) {
        const auto &sec = sections.at(i);
        const QString dest = QStringLiteral("%1/%2_%3.mp3")
                                 .arg(dirPath)
                                 .arg(i + 1, 2, 10, QChar('0'))
                                 .arg(sanitizeFilePart(sec.speakerName));
        if (!runFfmpegStitch(sec.clips, sec.pauses, dest, bitrateKbps, normalize, errorOut))
            return false;
    }
    return true;
}

bool Backend::exportSubtitlesSync(const QString &srtPath, const QString &chaptersPath, QString *errorOut) {
    if (srtPath.isEmpty() && chaptersPath.isEmpty())
        return true;
    if (!synthesizeAllSync(errorOut))
        return false;

    QStringList srtBlocks;
    QStringList chapterLines;
    qint64 cursorMs = 0;
    int cueNum = 0;
    QString prevSpeakerId;

    auto &lines = m_lineModel.items();
    int lastNonEmpty = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (!lines.at(i).text.trimmed().isEmpty())
            lastNonEmpty = i;
    }
    if (lastNonEmpty < 0) {
        if (errorOut) *errorOut = tr("No script lines to export subtitles for.");
        return false;
    }

    for (int i = 0; i < lines.size(); ++i) {
        const QString text = lines[i].text.trimmed();
        if (text.isEmpty())
            continue;
        const QString clipPath = clipPathForLine(lines[i]);
        qint64 durMs = lines[i].durationMs;
        if (durMs <= 0 && QFileInfo::exists(clipPath)) {
            durMs = probeDurationMs(clipPath);
            lines[i].durationMs = durMs;
        }
        if (durMs <= 0)
            durMs = 1000;

        const qint64 startMs = cursorMs;
        const qint64 endMs = startMs + durMs;
        ++cueNum;

        const Speaker *sp = speakerById(lines[i].speakerId);
        const QString spId = sp ? sp->id : lines[i].speakerId;
        const QString spName = sp ? sp->name : QStringLiteral("Speaker");

        srtBlocks.append(QStringLiteral("%1\n%2 --> %3\n%4\n")
                             .arg(cueNum)
                             .arg(formatSrtTimestamp(startMs), formatSrtTimestamp(endMs), text));

        // Add chapter marker on speaker transitions or long-pause heading lines (>= 3s pause).
        const bool isNewSection = (cueNum == 1) || (spId != prevSpeakerId) || (lines[i].pauseMs >= 3000);
        if (isNewSection) {
            QString label = (lines[i].pauseMs >= 3000 && text.size() <= 90)
                ? text
                : QStringLiteral("%1 — %2").arg(spName, text.left(60) + (text.size() > 60 ? QStringLiteral("…") : QString()));
            label.replace('\n', ' ');
            chapterLines.append(QStringLiteral("%1 %2").arg(formatChapterTimestamp(startMs), label));
        }
        prevSpeakerId = spId;

        cursorMs = endMs + ((i < lastNonEmpty) ? qMax(0, lines[i].pauseMs) : 0);
    }

    if (!srtPath.isEmpty()) {
        QSaveFile f(srtPath);
        if (!f.open(QIODevice::WriteOnly)) {
            if (errorOut) *errorOut = tr("Cannot write %1: %2").arg(srtPath, f.errorString());
            return false;
        }
        f.write(srtBlocks.join('\n').toUtf8());
        if (!f.commit()) {
            if (errorOut) *errorOut = tr("Failed to commit %1").arg(srtPath);
            return false;
        }
    }

    if (!chaptersPath.isEmpty()) {
        QSaveFile f(chaptersPath);
        if (!f.open(QIODevice::WriteOnly)) {
            if (errorOut) *errorOut = tr("Cannot write %1: %2").arg(chaptersPath, f.errorString());
            return false;
        }
        f.write((chapterLines.join('\n') + '\n').toUtf8());
        if (!f.commit()) {
            if (errorOut) *errorOut = tr("Failed to commit %1").arg(chaptersPath);
            return false;
        }
    }
    return true;
}
