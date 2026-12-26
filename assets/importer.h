// importer.h: the launcher's importer engine. The player drops folders, archives, disc images or installers; every file
// reachable in them (containers opened by the sniffer, nested up to kMaxNesting) is looked up in the compiled-in manifest
// by content: size first, then SHA-256 only when the size is one the manifest holds. A match is written to every
// destination that accepts it (a content can belong in several places and in more than one edition), each by staging
// and an atomic rename, so the data folder only ever holds verified files. Nothing is downloaded and nothing that is not
// in the manifest is written, except the supported PlayStation disc's converted content (ps1_disc.h, ps1_convert.h).
//
// Data folder (the SDL pref path in the launcher, any folder in a test):
//   assets/us/Theme Park Data/<dest>    the US edition's game folder
//   assets/eur/Theme Park Data/<dest>   the European edition's game folder
//   assets/us-pc/Theme Park Data/<dest>, assets/eur-pc/Theme Park Data/<dest>   the Windows discs' editions
//   assets/gold/<name>                  the Gold rides (manifest destinations "gold/<name>")
//   assets/lang/<Name>/<game path>      the language packs (destinations "lang/<Name>/<game path>"; Languages())
//   assets/ps1/data/levels/<theme>/...   converted PlayStation content, outside manifest verification
//   assets/tpi/data/...                  converted Theme Park Inc content (tpi_convert.h), outside manifest verification
//   assets/tpi/bonus/Data/...            the SimCoaster Bonus Disk's rides and coasters as on its disc (StoreTpiAddOn)
//   assets/.staging/                    files being written and big images being unpacked; emptied on every start
//   assets/verified.tsv                 size and modification time of every verified file (the startup check)
//   launcher.ini                        data folder, edition states, last choice (LauncherIni)
//
// Rules the matcher keeps:
// - Resource forks are matched by their own content and written as the manifest's "<dest>.rsrc" side files.
// - ".finfo" side files ("TYPE<tab>CREATOR<newline>") are made from the Finder info of the matched Data entry (HFS,
//   MacBinary, a macOS folder) and written only when their bytes hash to the manifest's value; a folder that already
//   holds "x.finfo" files supplies them as ordinary files.
// - An empty file or a Finder info file proves nothing by content, so it matches only when its path also ends with the
//   destination (case-insensitively, at a folder boundary). A language pack's empty file (alloweds.txt) matches when
//   its name is the destination's and a folder of its path is the language's name ("German/Filter/German/alloweds.txt").
// - A file that matches no content but whose path ends with a known destination is a "different version (not used)":
//   reported by destination, unless the same drop also held the right file for it (a disc's other languages). Every
//   other file is unknown: counted, never listed. A file whose bytes match is used whatever its name on the disc.
// - A repeated drop changes nothing: destinations that already hold a verified file are left alone and counted.
//
// Startup check: Open() finds the installed files by a stat sweep (size only). assets/verified.tsv holds one line per
// verified file ("edition<tab>dest<tab>size<tab>mtime", mtime in nanoseconds), written at the end of an import, of
// VerifyEdition, of RemoveEdition and of Open, each time to a temporary file renamed over it. Open compares each present
// file's size and modification time with its line: a file with no line, or another size or time, is rehashed (as
// VerifyEdition does) and removed when it no longer matches; an unchanged install costs only the stat sweep. A change
// that keeps both the size and the modification time is not seen, by design: VerifyEdition ("Check again") rehashes all.
//
// Edited settings files (tpw-port #94): a .sam destination (the game's text settings, not their .rsrc or .finfo side
// files) is present whatever its size, and one that no longer matches is the player's edit: the startup check and
// VerifyEdition keep it (the game reads it) instead of removing it, and it is never written to verified.tsv, so every
// start rehashes it again and OpenCheck::edited names it. A drop leaves it alone, as it does every present file. The
// launcher keeps a copy of every verified .sam, assets/<edition>/originals/<dest> (OriginalPath), made only from content
// that hashes to the manifest's: when a drop writes the file or finds it already there, when the startup check or
// VerifyEdition finds the installed file verified and no copy is there yet (so an install from before the copies gets
// them at its next start). RestoreOriginal puts the copy back over an edit; EditedFiles lists the edits, each with the
// line the game's parser would stop at (sam_check.h). (With no verified.tsv yet nothing is rehashed, so an edit made
// before then is kept but recorded and not named until it changes again or Check again; it gets no copy until its
// disc is dropped again.)
//
// Threading: Import() runs on the caller's thread; Start() runs it on a worker thread. Progress goes through a
// thread-safe queue the UI drains (ProgressQueue); Status(), Ini() and the other const calls may be made from any thread.
// Nothing throws across this interface.
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "manifest.h"
#include "source.h"

namespace tpw::assets {

struct TpiAddOnResult;  // tpi_convert.h

// ---- launcher.ini

struct LauncherIni {
    std::string dataFolder;                       // where assets/ lives (empty: the folder launcher.ini is in)
    std::string lastChoice;                       // the edition the player last started ("us", "eur"), or empty
    std::map<std::string, std::string> editions;  // "us", "eur", "gold" -> "unlocked", "partial" or "absent"
    std::vector<std::pair<std::string, std::string>> extra;  // other keys, kept as they were (for later units)
};

// A missing file gives the defaults and true; a malformed line is skipped. False with a message only on a read error.
bool LoadLauncherIni(const std::string& path, LauncherIni& out, std::string& err);
// Written to a temporary file beside it, then renamed over it.
bool SaveLauncherIni(const std::string& path, const LauncherIni& ini, std::string& err);
// The data folder for a pref path: launcher.ini's data_folder when it names one, else the pref path itself.
std::string ResolveDataRoot(const std::string& prefPath);

// ---- state of an edition

struct FileGap {
    std::string dest;                         // exact path in the game's folder
    std::string effect;                       // what the player loses, in plain words
    bool essential = true;                   // blocks Play
};

struct EditionStatus {
    Edition edition = kEditionUs;
    size_t records = 0, present = 0;             // every record of the edition, optional ones included
    size_t required = 0, requiredPresent = 0;
    size_t files = 0, filesPresent = 0;          // records that are files of their own, not .rsrc/.finfo side files
    // of those files, the ones Play waits for: not the optional ones or the films. One is present with the side files it
    // needs (a Mac font's resource fork), so all of them are present exactly when the edition is unlocked.
    size_t needed = 0, neededPresent = 0;
    size_t missing[3] = {};                      // required records still missing, by the disc they come from (DiscSource)
    size_t missingFiles[3] = {};                 // the same in files of their own, one without a side file it needs too
    uint64_t bytesPresent = 0;
    bool unlocked = false;                       // every required record is present
    size_t edited = 0;                           // present .sam files kept as the player's edit (EditedFiles)
    size_t repaired = 0;                         // present settings repaired from the original defaults
    size_t introFilms = 0, introFilmsPresent = 0; // logical films, either accepted format counts
    std::vector<FileGap> gaps;                   // missing required files, including non-essential intro films
    // "absent" (nothing present), "partial" or "unlocked": the launcher.ini word.
    const char* StateWord() const;
};

// Shared by the importer and its host fixtures. Bits are Edition masks, indexed by manifest record.
EditionStatus DescribeEdition(Edition edition, const std::vector<uint8_t>& present,
                              const std::vector<uint8_t>& edited = {}, const std::vector<uint8_t>& repaired = {});

// The disc a DiscSource tag means, for "still missing" texts: "the US Mac CD", "the PC CD", "the Gold CD".
const char* SourceDiscName(DiscSource source);

// ---- state of a language pack (the kEditionLanguages records under lang/<name>/)

struct LanguageStatus {
    enum class State : uint8_t { Absent, Partial, Available };
    std::string name;                 // as ManifestLanguages() spells it; an unofficial translation's ID
    bool unofficial = false;         // a player-supplied translation, isolated from verified game files
    // what names it: a known release by its hashes, its text's letters, the player's answer, or that nothing does; never
    // the name of the dropped file alone
    std::string description;
    std::string changes;             // the kinds of files the translation actually supplies
    State state = State::Absent;
    bool oldTables = false;           // kLanguageOldTables: available all the same, the run-time layer adapts them
    bool baseDateFonts = false;       // kLanguageBaseDateFonts: its date fonts are the base edition's
    bool baseDateFontsPresent = false;  // and an installed edition (US or European) holds all four
    // required records and how many of them are present, by kind: the text folder (tables, fonts, residx.dat, the code
    // page files), swears.txt, the 3 meshes and the 20 speech files
    size_t text = 0, textPresent = 0;
    size_t filter = 0, filterPresent = 0;
    size_t meshes = 0, meshesPresent = 0;
    size_t speech = 0, speechPresent = 0;
    size_t optional = 0, optionalPresent = 0;  // alloweds.txt and the Splash/Welcome pictures
    // "available", "partial" or "absent"
    const char* StateWord() const;
    // One plain line for the log and --verify, e.g. "French: available", "Spanish: available, older text tables, date
    // fonts from the base edition", "German: partial, 3 of 20 speech files missing", "Dutch: absent".
    std::string Line() const;
};

// ---- progress

struct ImportProgress {
    enum class Kind : uint8_t {
        Scanning,          // opening what was dropped and the containers inside it; total grows
        Hashing,           // working on file n of total (bytes of totalBytes done so far, the current file included)
        Written,           // path: the destination just written ("eur/data/...")
        AlreadyThere,      // path: a destination that already held the verified file
        DifferentVersion,  // path: a known destination whose content in the drop differs (not used); sent at the end
        Error,             // message: something could not be read or written (the import goes on unless it says so)
        Content,           // message: a content conversion's result, such as the PlayStation rides
        Finished,          // the last event of an import; message: ImportReport::Summary()
    };
    Kind kind = Kind::Scanning;
    uint64_t n = 0, total = 0;
    uint64_t bytes = 0, totalBytes = 0;
    std::string path;     // the file being read ("<dropped name>/<inside>/<entry>"), or a destination
    std::string message;
};

// A bounded multi-producer queue. Hashing events past the bound are dropped (Latest() still has the newest);
// every other kind is always kept.
class ProgressQueue {
public:
    void Push(const ImportProgress& p);
    bool Pop(ImportProgress& out);
    std::vector<ImportProgress> Drain();
    ImportProgress Latest() const;  // the newest event pushed, for a UI that only shows the current state
    void Clear();

private:
    static constexpr size_t kBound = 4096;
    mutable std::mutex mutex_;
    std::deque<ImportProgress> queue_;
    ImportProgress latest_;
};

// ---- the result of one drop

struct ImportReport {
    bool cancelled = false;
    bool aborted = false;              // stopped by a write error (a full disk); errors says why
    bool firstRelease = false;         // this drop matched several known changed files of the US 1999 disc
    uint64_t entries = 0;              // files seen, the contents of opened containers included
    uint64_t containers = 0;           // archives, images and installers opened
    uint64_t hashed = 0, bytesHashed = 0;
    uint64_t matched = 0;              // files whose content (or Finder info) is in the manifest
    uint64_t written = 0;              // destinations written by this drop
    uint64_t alreadyThere = 0;         // destinations that already held the verified file
    std::vector<std::string> differentVersions;  // destinations ("data/..."), sorted, whose file in the drop has other content
    uint64_t unknownFiles = 0, unknownBytes = 0; // counted, never listed
    std::vector<std::string> errors;
    std::vector<std::string> playStation;  // recognised discs and their conversion result, one plain line per disc
    bool playStationConverted = false;
    std::vector<std::string> themeParkInc;  // recognised Theme Park Inc copies and their conversion result, one plain line each
    bool themeParkIncConverted = false;
    // The SimCoaster Bonus Disk (tpi_disc.h TpiStatus::AddOn): one plain line each. Added: its rides are now in the
    // converted worlds; already: they were before this drop (re-adding changed nothing).
    std::vector<std::string> themeParkIncAddOn;
    bool themeParkIncAddOnAdded = false;
    bool themeParkIncAddOnAlready = false;
    std::vector<std::string> playStation2;  // recognised PS2 discs (ps2_disc.h) and their conversion result, one plain line each
    bool playStation2Converted = false;
    std::vector<std::string> translations;  // what ImporterConfig::sourceSupplement took, one plain line each
    // Why text tables the drop held were not taken as a translation (SupplementResult::notes), one plain line each: the
    // game's own, or English. Said for a drop that is not a disc, which would otherwise say nothing about them.
    std::vector<std::string> notTranslations;
    // The programs (.exe files) the drop held that are no installer or archive the importer opens, by name. None is
    // ever run: a translation's own installer is unpacked first.
    std::vector<std::string> programs;
    // Destinations ("data/...", sorted) the drop holds only in a translation's version: files ImporterConfig::
    // sourceSupplement took in place of the game's own, so a disc translated in place does not have them.
    std::vector<std::string> translatedOnly;
    // InstallShield setups of the game the importer cannot open, by folder ("Мир SIM.iso/ThemeParkWorld"): a SETUP.INI
    // or DATA.TAG that names the game beside a data1.cab or data1.hdr with InstallShield's signature. Nothing in them is
    // read but those small files and the signature.
    std::vector<std::string> installers;
    // The game's icon (icon.h) when this drop wrote <data folder>/icon.png: where it came from ("TP.ico, 64x64, 8-bit");
    // empty when the drop held none, or none better than the one already there.
    std::string icon;
    // us, eur, gold, (3: unused, the language packs are `languages`), us-pc, eur-pc after the drop: EditionIndex order
    EditionStatus status[6];
    std::vector<LanguageStatus> languages;  // every language pack after the drop, in the manifest's order
    bool ChangedNothing() const {
        return written == 0 && !playStationConverted && !themeParkIncConverted && !themeParkIncAddOnAdded &&
               !playStation2Converted;
    }
    // One plain line for the log and the Finished event, e.g. "Nothing new: 1683 files were already in place."
    std::string Summary() const;
};

// ---- edited settings files

// A .sam file of an edition kept as the player's edit (importer.h, Edited settings files).
struct EditedFile {
    std::string dest;            // the manifest destination, "data/levels/Standard.sam"
    std::string path;            // where it is installed
    bool original = false;       // a copy of the verified file is kept (hashed again), so RestoreOriginal can put it back
    int unreadableLine = 0;      // the line the game's parser stops at (sam_check.h), 0 when it reads the whole file
    bool repaired = false;       // defaults filled damaged/missing keys; readable player lines were retained
};

// ---- the importer

// What Open()'s startup check did (assets/verified.tsv).
struct OpenCheck {
    bool hadRecord = false;      // verified.tsv was there; without it nothing is rehashed, it is only written
    uint64_t checked = 0;        // present files compared with their line
    uint64_t rehashed = 0;       // files with no line or another size or time, hashed again
    // us, eur, gold, language packs, us-pc, eur-pc (EditionIndex): rehashed files that no longer matched, removed
    uint64_t removed[6] = {0, 0, 0, 0, 0, 0};
    uint64_t Removed() const { return removed[0] + removed[1] + removed[2] + removed[3] + removed[4] + removed[5]; }
    // The home screen's notice when files were removed, e.g. "3 files of the European edition had changed and were
    // removed; drop its disc to restore them." Empty when nothing was.
    std::string Notice() const;
    // edited .sam files kept (the section above), as "us/data/levels/Standard.sam", in manifest order
    std::vector<std::string> edited;
    std::vector<std::string> repaired;
    // The log's line for them, e.g. "kept 1 edited .sam file, which the game reads: us/data/levels/Standard.sam
    // (Customized settings on the edition's tile restores an original)." Empty when there is none.
    std::string Kept() const;
};

// launcher.ini's record of the last PlayStation disc converted from a file of its own (LauncherIni::extra): its path
// and SHA-256, so the launcher can convert it again when the converter changes (ps1_convert.h kPs1ConverterVersion).
inline constexpr const char* kPs1DiscPathKey = "ps1_disc_path";
inline constexpr const char* kPs1DiscSha256Key = "ps1_disc_sha256";
// The same for the last Theme Park Inc copy converted (tpi_disc.h TpiDisc::path and sha256; the hash is empty for a
// folder), for tpi_convert.h kTpiConverterVersion.
inline constexpr const char* kTpiDiscPathKey = "tpi_disc_path";
inline constexpr const char* kTpiDiscSha256Key = "tpi_disc_sha256";

// What ImporterConfig::sourceSupplement did with one source: its counts and errors, a line for the report per thing it
// took, and the entries it took (their paths in that source), which are then neither unknown files nor other versions.
// Notes say why something it looked at and did not take is not its kind (ImportReport::notTranslations).
struct SupplementResult {
    uint64_t written = 0, alreadyThere = 0;
    std::vector<std::string> errors;
    std::vector<std::string> lines;
    std::vector<std::string> notes;
    std::set<std::string> claimed;
};

struct ImporterConfig {
    std::string dataRoot;           // the data folder (assets/ is created in it)
    std::string iniPath;            // empty: dataRoot/launcher.ini
    unsigned editions = kEditionUs | kEditionEur | kEditionGold | kEditionLanguages | kEditionUsPc | kEditionEurPc;  // which editions a drop may write
    uint64_t spillOver = 64ull << 20;  // big compressed images are unpacked into assets/.staging first (sniff.h)
    // Optional caller-owned importer extension. The default importer remains manifest-only. Called once per source
    // after other games are recognised; it may only write its own isolated content, and reports its counts/errors.
    std::function<SupplementResult(Source&, const std::atomic<bool>&)> sourceSupplement;
    std::function<std::vector<LanguageStatus>()> extraLanguages;
    // Takes one line at a time for the log file (never the window), such as a folder of the drop that could not be
    // opened. Called on the thread the import runs on. Unset: nothing is said.
    std::function<void(const std::string&)> log;
};

class Importer {
public:
    explicit Importer(ImporterConfig config);
    ~Importer();  // cancels and joins a running import
    Importer(const Importer&) = delete;
    Importer& operator=(const Importer&) = delete;

    // Creates assets/, empties assets/.staging, finds which destinations already hold a file of an accepted size,
    // rehashes the ones whose size or modification time changed since verified.tsv was written (the startup check
    // above), loads launcher.ini and writes it back with the current edition states. Call once before anything else.
    bool Open(std::string& err);
    // The last Open()'s startup check.
    OpenCheck LastOpenCheck() const;
    // Where the startup check's record is kept (assets/verified.tsv).
    std::string VerifiedPath() const { return assetsDir_ + "/verified.tsv"; }

    // One drop: every path is a folder or a file (an archive, an image, a .cue, an installer or a game file).
    // Runs on the calling thread.
    ImportReport Import(const std::vector<std::string>& paths);

    // The same on a worker thread; false (with a message) when one is already running.
    bool Start(const std::vector<std::string>& paths, std::string& err);
    bool Running() const;
    void Cancel();         // the running import stops within the file it is on; nothing half-written stays
    ImportReport Wait();   // joins the worker and returns its report (an empty report when none ran)

    ProgressQueue& Progress() { return progress_; }

    EditionStatus Status(Edition edition) const;
    // Every language pack (ManifestLanguages() order): available when every required file is present (and, for a
    // kLanguageBaseDateFonts one, an installed edition has the date fonts), absent when none of its own files is (a file
    // whose content another language has too does not count), partial otherwise.
    std::vector<LanguageStatus> Languages() const;
    // Rehashes every present file of an edition; a file that no longer matches is removed (an edited .sam is kept). Returns the number removed,
    // or -1 with a message.
    long VerifyEdition(Edition edition, std::string& err);
    // Deletes assets/<edition>/ (assets/lang/ for kEditionLanguages), its kept originals with it, and forgets it. Not
    // while an import runs.
    bool RemoveEdition(Edition edition, std::string& err);

    // The edition's .sam files kept as the player's edit, in manifest order. Reads each one for its read check.
    std::vector<EditedFile> EditedFiles(Edition edition) const;
    // Puts the kept copy of the verified file back over the edited .sam `dest` ("data/levels/Standard.sam"); the copy
    // is hashed again first. Not while an import runs.
    bool RestoreOriginal(Edition edition, const std::string& dest, std::string& err);
    // Where the copy of a verified .sam is kept: assets/<edition>/originals/<dest>.
    std::string OriginalPath(Edition edition, const ManifestRecord& record) const;

    LauncherIni Ini() const;
    bool SetLastChoice(const std::string& choice, std::string& err);

    // Where an edition's game folder is (assets/us/Theme Park Data, assets/eur/Theme Park Data, assets/gold, assets/lang,
    // assets/us-pc/Theme Park Data, assets/eur-pc/Theme Park Data),
    // and where a record of it is written.
    std::string GameFolder(Edition edition) const;
    std::string DestinationPath(Edition edition, const ManifestRecord& record) const;

    const ImporterConfig& Config() const { return config_; }

private:
    struct Work;
    struct Run;
    struct Stamp;
    bool ScanInstalled(std::vector<Stamp>* found);
    void CheckChanged(std::vector<Stamp>& found);
    bool RecordStamps(const std::vector<Stamp>* found);
    ImportReport DoImport(const std::vector<std::string>& paths);
    // filePath: the dropped file this source was opened from (for a Theme Park Inc copy's remembered path), else "".
    void Enumerate(Run& run, const std::shared_ptr<Source>& source, const std::string& display,
                   const std::string& folderRoot, int depth, const std::string& filePath = std::string());
    void EnumeratePath(Run& run, const std::string& path);
    bool OpenVolumes(Run& run, const std::vector<std::shared_ptr<Blob>>& volumes, const std::string& display, int depth);
    bool PlayStationImage(Run& run, const std::shared_ptr<Blob>& blob, const std::string& display,
                          const std::string& path = std::string());
    void Process(Run& run, Work& work);
    void Unmatched(Run& run, const Entry& entry, const std::string& display);
    bool Install(Run& run, std::string staged, const std::vector<std::pair<Edition, uint32_t>>& targets);
    bool WriteSmall(Run& run, const std::vector<uint8_t>& bytes, Edition edition, uint32_t record);
    void Count(Run& run, Edition edition, uint32_t record, bool written);
    void MarkPresent(Edition edition, uint32_t record, bool present);  // also clears the record's edited bit
    void MarkEdited(Edition edition, uint32_t record);
    void ImportPlayerSettings(Run& run);
    bool ValidatePlayerSam(Edition edition, uint32_t record, std::string& err);
    void SetSamRepaired(Edition edition, uint32_t record, const std::string& text, bool repaired);
    void KeepOriginal(Edition edition, uint32_t record, const std::vector<uint8_t>* verified);
    bool IsPresent(Edition edition, uint32_t record) const;
    std::vector<uint32_t> RecordsByPath(const std::string& path) const;
    std::string NewStagingPath();
    bool SaveIniLocked(std::string& err);
    // Keeps a converted PlayStation disc's path and hash in launcher.ini (kPs1DiscPathKey, kPs1DiscSha256Key).
    void RememberPs1Disc(const std::string& path, const std::string& sha256);
    // Keeps a converted Theme Park Inc copy's path and hash in launcher.ini (kTpiDiscPathKey, kTpiDiscSha256Key).
    void RememberTpiDisc(const std::string& path, const std::string& sha256);
    // A launcher.ini value kept by the importer (kTpiDiscPathKey ...); empty when there is none.
    std::string IniValue(const char* key) const;
    // The SimCoaster Bonus Disks of a drop (TpiStatus::AddOn): kept in the data folder, then added to the worlds by the
    // drop's own converted copy (copyResult) or, without one, by converting the remembered copy again.
    void StoreTpiAddOns(Run& run);
    void AddTpiAddOns(Run& run, const TpiAddOnResult* copyResult);
    EditionStatus StatusLocked(Edition edition) const;
    std::vector<LanguageStatus> LanguagesLocked() const;

    ImporterConfig config_;
    std::string assetsDir_, assetsCanon_, stagingDir_, iniPath_;
    mutable std::mutex mutex_;              // guards present_, edited_, ini_
    std::vector<uint8_t> present_;          // per record: Edition bits whose destination holds a file
    std::vector<uint8_t> edited_;           // per record: Edition bits whose present file is the player's edit (.sam)
    std::vector<uint8_t> repaired_;         // per record: settings repaired from original defaults (persisted by hash)
    LauncherIni ini_;
    std::multimap<std::string, uint32_t> byPath_;  // lower-case destination -> record
    std::map<uint64_t, std::vector<uint32_t>> bySize_;  // size of an accepted content -> records (editions allowed)
    ProgressQueue progress_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    std::atomic<unsigned> staged_{0};
    std::thread worker_;
    ImportReport workerReport_;
    bool opened_ = false;
    std::mutex stampMutex_;                 // one writer of verified.tsv at a time
    OpenCheck openCheck_;                   // guarded by mutex_
};

}  // namespace tpw::assets
