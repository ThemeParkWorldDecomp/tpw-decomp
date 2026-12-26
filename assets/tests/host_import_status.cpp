// Synthetic manifest presence masks only. No original game files are needed.
// The checks are assert()s and the build is Release (-DNDEBUG), which would compile every one of them out.
#undef NDEBUG
#include "importer.h"
#include <cassert>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

using namespace tpw::assets;

namespace {
size_t Index(Edition edition, const char* dest) {
    const auto* record = FindByDest(edition, dest);
    assert(record);
    return static_cast<size_t>(record - ManifestRecords());
}

std::vector<uint8_t> Full(Edition edition) {
    std::vector<uint8_t> present(ManifestRecordCount());
    for (size_t i = 0; i < present.size(); ++i)
        if (ManifestRecords()[i].editions & edition) present[i] = edition;
    return present;
}

void ClearFilm(std::vector<uint8_t>& present, Edition edition, size_t i) {
    present[i] = 0;
    const auto* other = FilmCounterpart(ManifestRecords()[i], edition);
    if (other) present[static_cast<size_t>(other - ManifestRecords())] = 0;
}

// DescribeEdition, with what every status must keep: Play waits exactly while a needed file is missing, and the missing
// files, less the films (which Play does without), are the needed ones the count lacks.
EditionStatus Describe(Edition edition, const std::vector<uint8_t>& present, const std::vector<uint8_t>& edited = {}) {
    const EditionStatus s = DescribeEdition(edition, present, edited);
    assert(s.needed > 0 && s.unlocked == (s.neededPresent == s.needed));
    assert(s.missingFiles[0] + s.missingFiles[1] + s.missingFiles[2] ==
           s.needed - s.neededPresent + s.introFilms - s.introFilmsPresent);
    return s;
}

// The Mac fonts are empty files whose content is their resource fork, a side file Play needs. A copy of the CD that lost the
// forks has every file of its own: those fonts are still missing (17 of them), and each is named with the way to get it.
void ForkCases(Edition edition) {
    const ManifestRecord* records = ManifestRecords();
    std::vector<size_t> sides, owners;
    for (size_t i = 0; i < ManifestRecordCount(); ++i) {
        const ManifestRecord& r = records[i];
        if (!(r.editions & edition) || !(r.flags & (kFlagRsrc | kFlagFinfo))) continue;
        if (!(r.flags & kFlagRequired)) {   // one that is not needed (Finder info) takes nothing from its file
            std::vector<uint8_t> present = Full(edition);
            present[i] = 0;
            assert(Describe(edition, present).unlocked);
            continue;
        }
        const std::string dest = r.dest;
        const size_t owner = Index(edition, dest.substr(0, dest.rfind('.')).c_str());
        // the count is of files of their own, so a needed side file needs one that is needed too
        assert((records[owner].flags & kFlagRequired) && records[owner].group != kGroupMovies);
        assert(records[owner].source == r.source);
        sides.push_back(i);
        owners.push_back(owner);
    }
    assert(sides.size() == (IsWindowsEdition(edition) || edition == kEditionGold ? 0 : 17));
    const EditionStatus full = Describe(edition, Full(edition));
    for (size_t lost = 1; lost <= sides.size(); ++lost) {
        std::vector<uint8_t> present = Full(edition);
        for (size_t k = 0; k < lost; ++k) present[sides[k]] = 0;
        EditionStatus s = Describe(edition, present);
        assert(!s.unlocked && s.filesPresent == s.files);
        assert(s.needed == full.needed && s.neededPresent + lost == full.needed);
        assert(s.missing[kSourceMacCd] == lost && s.missingFiles[kSourceMacCd] == lost && s.gaps.size() == lost);
        for (const FileGap& gap : s.gaps) {
            assert(gap.essential && gap.effect.find("resource fork") != std::string::npos);
            assert(gap.effect.find("disc image") != std::string::npos);
        }
        // a font missing with its fork is one file, not two
        for (size_t k = 0; k < lost; ++k) present[owners[k]] = 0;
        s = Describe(edition, present);
        assert(s.neededPresent + lost == full.needed && s.missingFiles[kSourceMacCd] == lost && s.gaps.size() == 2 * lost);
    }
}

void EditionCases(Edition edition) {
    auto present = Full(edition);
    auto status = Describe(edition, present);
    assert(status.unlocked);
    assert(status.required > 0 && status.requiredPresent == status.required);
    assert(status.gaps.empty() && status.edited == 0);
    assert(status.records == CountRecords(edition));
    assert(status.records == status.present);
    assert(status.introFilms > 0 && status.introFilmsPresent == status.introFilms);
    const auto full = status;

    // Removing either or both accepted movie formats is one logical missing film.
    const size_t film = Index(edition, IsWindowsEdition(edition) ? "data/Movies/jug.tgq" : "data/Movies/jug.mov");
    ClearFilm(present, edition, film);
    status = Describe(edition, present);
    assert(status.unlocked && status.gaps.size() == 1);
    assert(!status.gaps[0].essential && status.gaps[0].dest == ManifestRecords()[film].dest);
    assert(status.gaps[0].effect.find("skipped") != std::string::npos);
    assert(status.gaps[0].effect.find("other films still play") != std::string::npos);
    assert(status.introFilmsPresent + 1 == full.introFilmsPresent);

    // All missing films still allow Play. The counts provide the skip-intro lock's reason.
    for (size_t i = 0; i < present.size(); ++i)
        if (ManifestRecords()[i].group == kGroupMovies) present[i] = 0;
    status = Describe(edition, present);
    assert(status.unlocked && status.introFilmsPresent == 0);
    assert(status.gaps.size() == status.introFilms);
    for (const auto& gap : status.gaps) {
        assert(!gap.essential && !gap.dest.empty());
        assert(gap.effect.find("skipped") != std::string::npos);
    }

    present = Full(edition);
    present[Index(edition, "data/ui.wad")] = 0;
    status = Describe(edition, present);
    assert(!status.unlocked && status.gaps.size() == 1);
    assert(status.gaps[0].essential && status.gaps[0].dest == "data/ui.wad");
    assert(status.gaps[0].effect.find("menus") != std::string::npos);
    assert(status.gaps[0].effect.find("Play waits") != std::string::npos);

    // No required file outside the movies has silently become optional, including resource forks.
    for (size_t i = 0; i < present.size(); ++i) {
        const auto& r = ManifestRecords()[i];
        if (!(r.editions & edition) || !(r.flags & kFlagRequired) || r.group == kGroupMovies) continue;
        present = Full(edition);
        present[i] = 0;
        status = Describe(edition, present);
        assert(!status.unlocked && status.gaps.size() == 1);
        assert(status.gaps[0].essential && status.gaps[0].dest == r.dest);
        assert(status.neededPresent + 1 == status.needed);
        assert(!status.gaps[0].effect.empty());
    }

    // The 400 and 512 pixel wide start pictures, which the game never reads: an edition without them plays (a 2005 disc),
    // whether one of them, one folder or both are missing or differ (a file that differs is not present). The Windows
    // discs' only; the US Mac CD has neither folder. The pictures of the other folders are read, and still needed.
    auto inFolder = [&](size_t i, const char* width) {
        const ManifestRecord& r = ManifestRecords()[i];
        const std::string prefix = std::string("data/init/") + width + "/";
        std::string dest = r.dest;
        for (char& c : dest) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return (r.editions & edition) && dest.compare(0, prefix.size(), prefix) == 0;
    };
    auto withoutFolders = [&](const std::vector<const char*>& widths, size_t& gone) {
        std::vector<uint8_t> have = Full(edition);
        gone = 0;
        for (size_t i = 0; i < have.size(); ++i)
            for (const char* width : widths)
                if (inFolder(i, width)) have[i] = 0, ++gone;
        return have;
    };
    const bool european = !IsUsGame(edition), usWindows = IsUsGame(edition) && IsWindowsEdition(edition);
    size_t gone = 0;
    for (size_t i = 0; i < present.size(); ++i) {
        if (!inFolder(i, "400") && !inFolder(i, "512")) continue;
        present = Full(edition);
        present[i] = 0;
        status = Describe(edition, present);
        assert(status.unlocked && status.gaps.empty() && status.filesPresent + 1 == status.files);
        assert(status.required == full.required && status.requiredPresent == full.required);
    }
    struct Case { std::vector<const char*> widths; size_t eur, usPc; };
    for (const Case& c : {Case{{"400"}, 17, 0}, Case{{"512"}, 17, 4}, Case{{"400", "512"}, 34, 4}}) {
        present = withoutFolders(c.widths, gone);
        status = Describe(edition, present);
        assert(gone == (european ? c.eur : usWindows ? c.usPc : 0));
        assert(status.unlocked && status.gaps.empty());
        assert(status.required == full.required && status.requiredPresent == full.required);
        // one it does read is still needed beside them
        present[Index(edition, european ? "data/Init/640/legal.tga" : "data/init/640/legal.tga")] = 0;
        assert(!Describe(edition, present).unlocked);
    }
    for (const char* width : {"640", "800", "1024"}) {
        present = withoutFolders({width}, gone);
        status = Describe(edition, present);
        assert(gone > 0 && !status.unlocked && status.gaps.size() == gone);
    }

    // Edited settings count only when present. A missing SAM still requires the player's own disc.
    present = Full(edition);
    const size_t sam = Index(edition, "data/med.sam");
    std::vector<uint8_t> edited(present.size());
    edited[sam] = edition;
    status = Describe(edition, present, edited);
    assert(status.unlocked && status.edited == 1 && status.gaps.empty());
    present[sam] = 0;
    status = Describe(edition, present, edited);
    assert(!status.unlocked && status.edited == 0);
    assert(status.gaps.size() == 1 && status.gaps[0].dest == "data/med.sam");

    if (!IsWindowsEdition(edition)) {
        // A Mac edition's MOV is satisfied by its TGQ counterpart, and conversely.
        const auto* other = FilmCounterpart(ManifestRecords()[film], edition);
        assert(other && (other->flags & kFlagRequired));
        const size_t tgq = static_cast<size_t>(other - ManifestRecords());
        present = Full(edition);
        present[film] = 0;
        status = Describe(edition, present);
        assert(status.unlocked && status.gaps.empty());
        assert(status.introFilmsPresent == full.introFilmsPresent);
        present[film] = edition;
        present[tgq] = 0;
        status = Describe(edition, present);
        assert(status.unlocked && status.gaps.empty());
        assert(status.introFilmsPresent == full.introFilmsPresent);
    }
    // Other edition bits cannot satisfy this edition, and a short vector means absent, without an overread.
    std::vector<uint8_t> wrong(ManifestRecordCount(), edition == kEditionUs ? kEditionEur : kEditionUs);
    status = Describe(edition, wrong);
    assert(!status.unlocked && status.present == 0 && status.introFilmsPresent == 0);
    status = Describe(edition, {});
    assert(!status.unlocked && status.present == 0 && !status.gaps.empty());
}
}

int main() {
    EditionCases(kEditionUsPc);
    EditionCases(kEditionEurPc);
    EditionCases(kEditionUs);
    EditionCases(kEditionEur);
    for (Edition edition : {kEditionUs, kEditionEur, kEditionUsPc, kEditionEurPc, kEditionGold}) ForkCases(edition);
}
