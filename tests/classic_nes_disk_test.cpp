// SPDX-License-Identifier: MIT

// Tests of the Famicom Disk System games of the Classic NES Series (agblib/classic_nes), on a synthetic disk: reading
// the copy of a disk, the player's patch, how a program starts, the load of files, the program RAM, the sound channel
// and its clips, the lengths of songs, the errors, and the facts of Zelda II.
//
// The expected values come from the plan of the synthetic disk, and from the emulator's code and its runs in mGBA: the
// layout of the copy of a disk, which files a load takes, the RAM at the start and the stack after a PHP. The patches
// of Zelda II are the ones that play its songs in mGBA.

#include "agblib/testing/classic_nes_disk.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "xsflib/testing/check.h"

#include "agblib/agb/rom.h"
#include "agblib/classic_nes/boot.h"
#include "agblib/classic_nes/build.h"
#include "agblib/classic_nes/disk.h"
#include "agblib/classic_nes/player_patch.h"
#include "agblib/classic_nes/program.h"
#include "agblib/testing/classic_nes_cart.h"
#include "classic_nes_test_util.h"

namespace
{

namespace cart = agblib::testing::classic_nes_cart;
namespace disk = agblib::testing::classic_nes_disk;

using agblib::agb::kEwramBase;
using agblib::agb::Rom;
using agblib::classic_nes::ApplyPlayerPatch;
using agblib::classic_nes::ApuWrite;
using agblib::classic_nes::Boot;
using agblib::classic_nes::Build;
using agblib::classic_nes::ClipsOf;
using agblib::classic_nes::ContentSpan;
using agblib::classic_nes::DiskFile;
using agblib::classic_nes::FindGame;
using agblib::classic_nes::FramesBeforeFirstTick;
using agblib::classic_nes::Game;
using agblib::classic_nes::InspectSong;
using agblib::classic_nes::kNesRamSize;
using agblib::classic_nes::kPowerOnRam;
using agblib::classic_nes::PatchBytes;
using agblib::classic_nes::PlayerPatchOf;
using agblib::classic_nes::ProgramOf;
using agblib::classic_nes::ProgramRun;
using agblib::classic_nes::ReadBuild;
using agblib::classic_nes::ReadDisk;
using agblib::classic_nes::Request;
using agblib::classic_nes::RequestsOf;
using agblib::classic_nes::SongBytesOf;
using agblib::classic_nes::SongRecordOf;
using agblib::classic_nes::SongTicks;
using agblib::testing::classic_nes_tests::AppendStores;
using agblib::testing::classic_nes_tests::Stores;
using agblib::testing::classic_nes_tests::StoresAndNmi;
using xsflib::testing::ErrorOf;

using Bytes = std::vector<uint8_t>;

// The song that the tests of the player use.
constexpr Request kLooping = {disk::kMusic, disk::kLoopingSong, true};

// Writes `bytes` over the program's file in the NES program `program`, at the NES address `address`.
void PutCode(Bytes& program, uint16_t address, const Bytes& bytes)
{
    std::copy(bytes.begin(), bytes.end(), program.begin() + disk::kCodeFile + (address - disk::kCode));
}

// A NES program whose reset code runs `reset` and waits. `handler` is the code of the NMI's first handler.
Bytes SmallProgram(const Bytes& reset, const Bytes& handler = {0x40}, const Bytes& copy = disk::Disk())
{
    Bytes start = reset;
    const auto wait = static_cast<uint16_t>(disk::kReset + start.size());
    start.insert(start.end(), {0x4C, static_cast<uint8_t>(wait), static_cast<uint8_t>(wait >> 8)});
    Bytes program = disk::DiskProgram(copy);
    PutCode(program, disk::kReset, start);
    PutCode(program, disk::kHandler, handler);

    return program;
}

// The code of a handler that copies the bytes at `addresses` to the RAM from $30 on.
Bytes CopyingHandler(std::initializer_list<uint16_t> addresses)
{
    Bytes code;
    uint8_t to = 0x30;
    for (const uint16_t address : addresses)
    {
        code.insert(code.end(), {0xAD, static_cast<uint8_t>(address), static_cast<uint8_t>(address >> 8), 0x85, to});
        to++;
    }

    code.push_back(0x40);

    return code;
}

// Runs the start of `program` and one tick. The first handler of the NMI is selected in $0100 for that.
Bytes RamAfterTick(const Bytes& program, size_t disk_size = disk::Disk().size())
{
    const Bytes clips = disk::Clips();
    ProgramRun run(disk::DiskGameOf(program, disk_size), program, clips);
    run.Start();
    run.Tick();

    return {run.Ram().begin(), run.Ram().end()};
}

// The stores of a reset code, and one more that selects the first handler of the NMI.
Bytes StoresAndHandler(Stores stores)
{
    Bytes code = {0xA9, 0x40, 0x8D, 0x00, 0x01};
    const Bytes more = StoresAndNmi(stores);
    code.insert(code.end(), more.begin(), more.end());

    return code;
}

void TestReadDisk()
{
    const Bytes copy = disk::Disk();
    const std::vector<std::vector<DiskFile>> sides = ReadDisk(copy);
    XSFLIB_CHECK(sides.size() == 2 && sides[0].size() == 4 && sides[1].size() == 2);
    const std::vector<disk::File> start = disk::StartFiles();
    for (size_t i = 0; i < start.size(); i++)
    {
        const DiskFile& file = sides[0][i];
        XSFLIB_CHECK(file.id == start[i].id && file.address == start[i].address && file.type == start[i].type);
        XSFLIB_CHECK(Bytes(file.data.begin(), file.data.end()) == start[i].data);
    }

    // The data is in the copy, behind its headers.
    XSFLIB_CHECK(sides[0][0].data.data() == copy.data() + disk::kCodeFile);
    XSFLIB_CHECK(sides[1][1].id == disk::kMoreFile && sides[1][1].address == disk::kMusicData + 1);
    XSFLIB_CHECK(sides[1][1].data.size() == 1 && sides[1][1].data[0] == disk::kMore);

    // No disk, a side without files and a file without data.
    XSFLIB_CHECK(ReadDisk({}).empty());
    Bytes small;
    disk::AppendSide(small, 0, {});
    disk::AppendSide(small, 1, {{.id = 0x31, .address = 0x1234, .type = 2}});
    const std::vector<std::vector<DiskFile>> empty = ReadDisk(small);
    XSFLIB_CHECK(empty.size() == 2 && empty[0].empty() && empty[1].size() == 1);
    XSFLIB_CHECK(empty[1][0].id == 0x31 && empty[1][0].address == 0x1234 && empty[1][0].type == 2);
    XSFLIB_CHECK(empty[1][0].data.empty());

    // A copy that ends in the header of a side, in the header of a file or in its data.
    const auto error_of = [](const Bytes& bytes)
    {
        return ErrorOf<std::runtime_error>([&] { ReadDisk(bytes); });
    };
    const size_t first_side = copy.size() - 2 * (disk::kFileHeaderSize + 1) - disk::kSideHeaderSize;
    for (const size_t size : {size_t{1}, size_t{11}, size_t{12}, size_t{20}, size_t{21}, size_t{22}, first_side - 1,
                              first_side + 1, copy.size() - 1})
    {
        XSFLIB_CHECK(error_of(Bytes(copy.begin(), copy.begin() + static_cast<ptrdiff_t>(size))) ==
                     "the copy of the disk ends inside a side");
    }

    XSFLIB_CHECK(error_of(Bytes(copy.begin(), copy.begin() + static_cast<ptrdiff_t>(first_side))).empty());

    // Another byte than a side's number, the code of the count, the code of a file and the code of its data.
    const auto error_with = [&](size_t at, uint8_t value)
    {
        Bytes changed = copy;
        changed[at] = value;

        return error_of(changed);
    };
    XSFLIB_CHECK(error_with(6, 1) == "the copy of the disk has no side where one starts");
    XSFLIB_CHECK(error_with(first_side + 6, 0) == "the copy of the disk has no side where one starts");
    XSFLIB_CHECK(error_with(10, 3) == "the copy of the disk has no side where one starts");
    XSFLIB_CHECK(error_with(12, 4) == "the copy of the disk has no file where one starts");
    XSFLIB_CHECK(error_with(20, 3) == "the copy of the disk has no file where one starts");
}

void TestPlayerPatch()
{
    // The player of the second side's song. JSR the load with its two parameters, LDA #1, STA $E0, LDA #$40, STA $0100,
    // LDA #$90, STA $2000, the wait. The load: LDA #0, STA $0E, LDA #$FF, JSR $E3E7, LDA $0101, PHA, LDA #1, JMP $E207.
    const Bytes program = disk::DiskProgram();
    const Game game = disk::DiskGameOf(program);
    const std::vector<PatchBytes> player = PlayerPatchOf(game, {disk::kMusic, 0x01, true, 1});
    const Bytes code = {0x20, 0x18, 0x60, 0x50, 0x60, 0x62, 0x60, 0xA9, 0x01, 0x85, 0xE0, 0xA9, 0x40, 0x8D,
                        0x00, 0x01, 0xA9, 0x90, 0x8D, 0x00, 0x20, 0x4C, 0x15, 0x60, 0xA9, 0x00, 0x85, 0x0E,
                        0xA9, 0xFF, 0x20, 0xE7, 0xE3, 0xAD, 0x01, 0x01, 0x48, 0xA9, 0x01, 0x4C, 0x07, 0xE2};
    XSFLIB_CHECK(player.size() == 3);
    XSFLIB_CHECK(player[0].address == kEwramBase + disk::kCodeFile && player[0].bytes == code);

    // The address in the handler's JSR, and the byte of the disk's ID.
    const uint32_t code_base = kEwramBase + disk::kCodeFile - disk::kCode;
    XSFLIB_CHECK(player[1].address == code_base + 0x6042 && (player[1].bytes == Bytes{0x80, 0x60}));
    XSFLIB_CHECK(player[2].address == code_base + 0x6056 && (player[2].bytes == Bytes{0x01}));

    // A list of another page than the disk's ID.
    Game other_page = game;
    other_page.disk->states[1].files = 0x7162;
    const Bytes other_code = PlayerPatchOf(other_page, {disk::kMusic, 0x01, true, 1})[0].bytes;
    XSFLIB_CHECK(other_code[4] == 0x60 && other_code[5] == 0x62 && other_code[6] == 0x71);

    // The player's store reaches the zero page alone.
    XSFLIB_CHECK(PlayerPatchOf(game, {0x00FF, 0x01})[0].bytes[10] == 0xFF);
    XSFLIB_CHECK(ErrorOf<std::invalid_argument>([&] { PlayerPatchOf(game, {0x0100, 0x01}); }) ==
                 "the player of a disk stores requests in the zero page alone");

    // The patch in the program's bytes.
    Bytes patched = program;
    ApplyPlayerPatch(game, {disk::kMusic, 0x01, true, 1}, patched);
    Bytes expected = program;
    PutCode(expected, disk::kReset, code);
    PutCode(expected, 0x6042, {0x80, 0x60});
    PutCode(expected, 0x6056, {0x01});
    XSFLIB_CHECK(patched == expected);

    // The player's bytes that differ: the list, the request, the driver and the side.
    const std::vector<uint32_t> bytes = SongBytesOf(game);
    XSFLIB_CHECK((bytes == std::vector<uint32_t>{code_base + 0x6005, code_base + 0x6008, code_base + 0x6042,
                                                 code_base + 0x6043, code_base + 0x6056}));
    XSFLIB_CHECK((SongRecordOf(game, {disk::kMusic, 0x04, true}, bytes) == Bytes{0x60, 0x04, 0x80, 0x60, 0x00}));
    XSFLIB_CHECK((SongRecordOf(game, {disk::kMusic, 0x01, true, 1}, bytes) == Bytes{0x62, 0x01, 0x80, 0x60, 0x01}));
    XSFLIB_CHECK((SongRecordOf(game, {disk::kMusic, 0x01, false, 2, disk::kOtherDriver}, bytes) ==
                  Bytes{0x65, 0x01, 0x20, 0x61, 0x00}));

    // The frames before the first tick are those of the request's state.
    XSFLIB_CHECK(FramesBeforeFirstTick(game, kLooping) == 2);
    XSFLIB_CHECK(FramesBeforeFirstTick(game, {disk::kMusic, 0x01, true, 1}) == 3);

    // The cartridge of the game starts up to this NES program.
    const Rom rom = cart::Cart(program).ToRom();
    Build build;
    std::string error;
    XSFLIB_CHECK(ReadBuild(rom, build, error));
    XSFLIB_CHECK(ProgramOf(game, Boot(rom, build).ewram) == program);
}

void TestStart()
{
    // The start of the program, before any of its code but the stores.
    const Bytes program = SmallProgram(StoresAndHandler({}));
    Game game = disk::DiskGameOf(program);
    XSFLIB_CHECK(game.power_on_ram == kPowerOnRam);
    const Bytes clips = disk::Clips();
    ProgramRun run(game, program, clips);
    XSFLIB_CHECK(run.Ram()[0x0300] == kPowerOnRam);

    run.Start();

    // $0100 has $C0 before the program's first store.
    const Bytes untouched = SmallProgram(StoresAndNmi({}));
    ProgramRun before(disk::DiskGameOf(untouched), untouched, clips);
    before.Start();
    XSFLIB_CHECK(before.Ram()[0x0100] == 0xC0);

    // The RAM is 0 but for what the BIOS leaves: the count of the files up to the highest ID, which the graphics' file
    // is one of, and the bytes from $FA to $0103. The graphics' file isn't in the RAM. The program has stored $0100.
    Bytes expected(kNesRamSize);
    expected[0x0E] = 3;
    const Bytes from_fa = {0x2F, 0x00, 0x00, 0x00, 0x06, 0x10, 0x40, 0x80, 0x35, 0xAC};
    std::copy(from_fa.begin(), from_fa.end(), expected.begin() + 0xFA);
    XSFLIB_CHECK(Bytes(run.Ram().begin(), run.Ram().end()) == expected);
    XSFLIB_CHECK((run.Writes() == std::vector<ApuWrite>{{std::nullopt, 0x4015, 0x00}, {std::nullopt, 0x4015, 0x0F}}));
    XSFLIB_CHECK(run.Ticks() == 0 && !run.Sounds());

    run.Tick();

    // The NMI pushed the address of the wait and P, with the N flag of LDA #$80 and the interrupts on.
    XSFLIB_CHECK(run.Ticks() == 1 && run.Ram()[0x01FF] == 0x60 && run.Ram()[0x01FE] == 0x0A);
    XSFLIB_CHECK(run.Ram()[0x01FD] == 0x80);

    // PHP pushes P without the bits 4 and 5: SEC, LDA #1, PHP, PLA, STA $30, RTI. The NMI set the I flag, and the
    // BIOS's BIT $0100 the V flag. The stack's pointer is back where it was: the RTI returns to the wait.
    const Bytes ram =
        RamAfterTick(SmallProgram(StoresAndHandler({}), {0x38, 0xA9, 0x01, 0x08, 0x68, 0x85, 0x30, 0x40}));
    XSFLIB_CHECK(ram[0x30] == 0x45 && ram[0x01FC] == 0x45);
}

void TestPlayer()
{
    // The player loads its state's file, stores the request and waits.
    const Bytes program = disk::DiskProgram();
    const Game game = disk::DiskGameOf(program);
    Bytes patched = program;
    ApplyPlayerPatch(game, kLooping, patched);
    const Bytes clips = disk::Clips();
    ProgramRun run(game, patched, clips);

    run.Start();

    // The parameters, the count of the loaded files, one delay, the request and the NMI's handler.
    const auto ram = run.Ram();
    XSFLIB_CHECK(ram[0x00] == 0x50 && ram[0x01] == 0x60 && ram[0x02] == 0x60 && ram[0x03] == 0x60);
    XSFLIB_CHECK(ram[0x0E] == 1 && ram[0x21] == 1 && ram[0xE0] == disk::kLoopingSong && ram[0x0100] == 0x40);

    run.Tick();

    // The driver took the request and played a note. The game's logic, INC $20, didn't run.
    XSFLIB_CHECK(run.Sounds() && ram[0xE0] == 0 && ram[0x10] == disk::kLoopingSong && ram[0x11] == 1);
    XSFLIB_CHECK(ram[0x20] == 0 && ram[0x01FF] == 0x60 && ram[0x01FE] == 0x15);
    const std::vector<ApuWrite> writes = {
        {std::nullopt, 0x4015, 0x00},
        {std::nullopt, 0x4015, 0x0F},
        {0, 0x4000, 0xBF},
        {0, 0x4001, 0x08},
        {0, 0x4002, 0xFD},
        {0, 0x4003, 0x08},
    };
    XSFLIB_CHECK(run.Writes() == writes);

    // The songs. The looping one has the count of its state's file.
    const auto inspect = [&](const Request& request)
    {
        return InspectSong(game, program, request, clips, 1000);
    };
    const SongTicks first = inspect(kLooping);
    XSFLIB_CHECK(first.loop_start == 5 && first.loop_ticks == 6 && !first.end && !first.silent);
    XSFLIB_CHECK(first.first_ram == Bytes(ram.begin(), ram.end()));
    const SongTicks second = inspect({disk::kMusic, disk::kLoopingSong, true, 1});
    XSFLIB_CHECK(second.loop_start == 5 && second.loop_ticks == 16 && second.first_ram[0x0E] == 2);

    // A list without an ID loads the files that the disk starts with. The note is the other driver's.
    const SongTicks note = inspect({disk::kMusic, disk::kNoteSong, false, 2, disk::kOtherDriver});
    XSFLIB_CHECK(note.end == 5 && !note.loop_start && note.first_ram[0x0E] == 3);

    // The clip that starts again at each tick for 20 ticks, the one without a stop, and the single one. Its state
    // repeats before its end.
    XSFLIB_CHECK(inspect({disk::kMusic, disk::kClipSong, true}).end == 20);
    XSFLIB_CHECK(inspect({disk::kMusic, disk::kOneClip, true}).end == disk::kOneClipTicks);
    const SongTicks steady = inspect({disk::kMusic, disk::kSteadyClip, true});
    XSFLIB_CHECK(!steady.end && steady.loop_start == 1 && steady.loop_ticks == 1);
}

// The bytes at `addresses` of a tick's handler, once `program` with the player of kLooping has started and run a tick.
Bytes BytesAfterLoad(Bytes program, std::initializer_list<uint16_t> addresses, uint8_t state = 0,
                     size_t disk_size = disk::Disk().size())
{
    const Game game = disk::DiskGameOf(program, disk_size);
    ApplyPlayerPatch(game, {disk::kMusic, 0x00, true, state}, program);
    PutCode(program, disk::kHandler, CopyingHandler(addresses));
    const Bytes ram = RamAfterTick(program, disk_size);

    return {ram.begin() + 0x30, ram.begin() + 0x30 + static_cast<ptrdiff_t>(addresses.size())};
}

void TestLoad()
{
    // A load takes the listed files of its side alone. The first side has no file kMoreFile.
    const Bytes program = disk::DiskProgram();
    XSFLIB_CHECK((BytesAfterLoad(program, {0x7000, 0x7001, 0x000E}) == Bytes{disk::kFirstCount, 0x00, 1}));
    XSFLIB_CHECK((BytesAfterLoad(program, {0x7000, 0x7001, 0x000E}, 1) == Bytes{disk::kSecondCount, disk::kMore, 2}));

    // The second side's list without kMoreFile's ID.
    Bytes shorter = program;
    PutCode(shorter, disk::kSecondList + 1, {0xFF});
    XSFLIB_CHECK((BytesAfterLoad(shorter, {0x7000, 0x7001, 0x000E}, 1) == Bytes{disk::kSecondCount, 0x00, 1}));

    // A list without an ID, with another limit in the BIOS.
    Bytes lower = program;
    lower[0xE474] = 0x06;
    XSFLIB_CHECK((BytesAfterLoad(lower, {0x7000, 0x000E}, 2) == Bytes{0x00, 2}));

    // The files up to the limit are the ones that the disk starts with. A load doesn't clear the memory.
    Bytes higher = program;
    higher[0xE474] = disk::kMusicFile;
    XSFLIB_CHECK((BytesAfterLoad(higher, {0x7000, 0x7001}, 1) == Bytes{disk::kSecondCount, disk::kMore}));
    XSFLIB_CHECK((BytesAfterLoad(higher, {0x7000, 0x000E}, 2) == Bytes{disk::kFirstCount, 4}));

    // The code of $E207 on runs again for each delay.
    Bytes delays = program;
    ApplyPlayerPatch(disk::DiskGameOf(program), kLooping, delays);
    PutCode(delays, disk::kReset + 38, {0x03});
    XSFLIB_CHECK(RamAfterTick(delays)[0x21] == 3);

    // A side that the disk doesn't have.
    Bytes third = program;
    ApplyPlayerPatch(disk::DiskGameOf(program), kLooping, third);
    PutCode(third, disk::kDiskId + 6, {0x02});
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { RamAfterTick(third); }) ==
                 "the NES program loads from side 2, which the disk doesn't have");

    // $42 at another place is an undocumented opcode.
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { RamAfterTick(SmallProgram({0x42})); }) ==
                 "The 6502 code at 0x6000 has the undocumented opcode 0x42.");
}

// The count of the loaded files and the bytes at `addresses` after a load of the first side with one more file, `file`.
Bytes AfterLoadOf(const disk::File& file, std::initializer_list<uint16_t> addresses)
{
    std::vector<disk::File> files = disk::StartFiles();
    files.push_back(file);
    Bytes copy;
    disk::AppendSide(copy, 0, files);

    return BytesAfterLoad(disk::DiskProgram(copy), addresses, 0, copy.size());
}

void TestFilesOfALoad()
{
    // A file that ends at the end of the RAM or of the program RAM, and one that goes past it: the second counts, but
    // isn't loaded.
    constexpr uint8_t kId = disk::kMusicFile;
    const Bytes eight(8, 0x77);
    XSFLIB_CHECK((AfterLoadOf({kId, 0x07F8, 0, eight}, {0x000E, 0x07F8, 0x07FF}) == Bytes{1, 0x77, 0x77}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x07F9, 0, eight}, {0x000E, 0x07F9, 0x07FF}) == Bytes{1, 0x00, 0x00}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0xDFE0, 0, eight}, {0x000E, 0xDFE0, 0xDFE7}) == Bytes{1, 0x77, 0x77}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0xDFFF, 0, {0x77}}, {0x000E, 0xDFFF}) == Bytes{1, 0x77}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0xDFFF, 0, {0x77, 0x77}}, {0x000E, 0xDFFF}) == Bytes{1, 0x60}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x6140, 0, eight}, {0x000E, 0x6140}) == Bytes{1, 0x77}));

    // Files at other places, the last at the end of the memory.
    XSFLIB_CHECK((AfterLoadOf({kId, 0x0800, 0, eight}, {0x000E, 0x0040}) == Bytes{1, 0x00}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x5FFC, 0, eight}, {0x000E, 0x6000}) == Bytes{1, 0x20}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0xFFFF, 0, eight}, {0x000E, 0xFFFF, 0x0000}) == Bytes{1, 0xE1, 0x50}));

    // A file of the graphics counts, and isn't loaded.
    XSFLIB_CHECK((AfterLoadOf({kId, 0x7000, 1, eight}, {0x000E, 0x7000}) == Bytes{1, 0x00}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x7000, 2, eight}, {0x000E, 0x7000}) == Bytes{1, 0x00}));

    // A file without data isn't counted, and one of more than 32 KiB neither.
    XSFLIB_CHECK((AfterLoadOf({kId, 0x7000, 0, {}}, {0x000E, 0x7000}) == Bytes{0, 0x00}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x2000, 1, Bytes(0x8000)}, {0x000E}) == Bytes{1}));
    XSFLIB_CHECK((AfterLoadOf({kId, 0x2000, 1, Bytes(0x8001)}, {0x000E}) == Bytes{0}));
}

void TestMemory()
{
    // The program RAM keeps what is written, and the BIOS doesn't. $4032 says that a disk is ready. Other addresses
    // between the APU and the program RAM read 0.
    const Bytes ram = RamAfterTick(
        SmallProgram(StoresAndHandler({{0x6800, 0x11}, {0xDFE0, 0x22}, {0xE474, 0x33}, {0x5FFF, 0x44}, {0x4033, 0x55}}),
                     CopyingHandler({0x6800, 0xDFE0, 0xE474, 0x5FFF, 0x4032, 0x4031, 0x4033, 0xFFFB})));
    XSFLIB_CHECK((Bytes(ram.begin() + 0x30, ram.begin() + 0x38) ==
                  Bytes{0x11, 0x22, disk::kBootLimit, 0x00, 0x40, 0x00, 0x00, 0xE1}));

    // The state has the bytes that the program has written to the program RAM, with their addresses. The loaded files
    // aren't in it.
    const auto state_of = [](Stores stores)
    {
        const Bytes program = SmallProgram(StoresAndHandler(stores));
        const Bytes clips = disk::Clips();
        ProgramRun run(disk::DiskGameOf(program), program, clips);
        run.Start();

        return run.State();
    };
    const Bytes plain = state_of({{0x0030, 0x00}, {0x0030, 0x00}});
    const Bytes written = state_of({{0x6800, 0x00}, {0x0030, 0x00}});
    XSFLIB_CHECK(plain.size() == kNesRamSize + 7 && written.size() == plain.size() + 3);
    XSFLIB_CHECK((Bytes(written.end() - 3, written.end()) == Bytes{0x00, 0x68, 0x00}));
    XSFLIB_CHECK(state_of({{0x6800, 0x00}, {0x6800, 0x01}}).back() == 0x01);
    XSFLIB_CHECK(state_of({{0x6800, 0x00}, {0x6800, 0x01}}).size() == written.size());
    XSFLIB_CHECK(state_of({{0x6800, 0x00}, {0x6801, 0x00}}).size() == written.size() + 3);
    XSFLIB_CHECK(state_of({{0xE474, 0x01}, {0x4080, 0x01}}).size() == plain.size());
}

// The ticks that sound, of 20, after `stores` before the first tick and `later` in the third one. The ticks that sound
// are the first ones.
uint32_t TicksThatSound(Stores stores, Stores later = {})
{
    // INC $30, LDA $30, CMP #3, BEQ over an RTI, the stores, RTI.
    Bytes handler = {0xE6, 0x30, 0xA5, 0x30, 0xC9, 0x03, 0xF0, 0x01, 0x40};
    AppendStores(handler, later);
    handler.push_back(0x40);
    const Bytes program = SmallProgram(StoresAndHandler(stores), handler);
    const Bytes clips = disk::Clips();
    ProgramRun run(disk::DiskGameOf(program), program, clips);
    run.Start();
    uint32_t ticks = 0;
    bool on = true;
    for (int i = 0; i < 20; i++)
    {
        run.Tick();
        XSFLIB_CHECK(on || !run.Sounds());
        on = run.Sounds();
        ticks += on;
    }

    return ticks;
}

void TestSoundChannel()
{
    // The log has the channel's registers and its wavetable.
    const Bytes program = SmallProgram(StoresAndHandler(
        {{0x403F, 0x01}, {0x4040, 0x02}, {0x407F, 0x03}, {0x4080, 0x04}, {0x4089, 0x05}, {0x408A, 6}}));
    const Bytes clips = disk::Clips();
    ProgramRun run(disk::DiskGameOf(program), program, clips);
    run.Start();
    std::vector<ApuWrite> writes = run.Writes();
    writes.erase(writes.begin(), writes.begin() + 2);
    const std::vector<ApuWrite> expected = {
        {std::nullopt, 0x4040, 0x02},
        {std::nullopt, 0x407F, 0x03},
        {std::nullopt, 0x4080, 0x04},
        {std::nullopt, 0x4089, 0x05},
    };
    XSFLIB_CHECK(writes == expected);

    // The APU's on and off bits aren't the channel's.
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x20}, {0x4015, 0x00}}) == 3);
}

void TestClips()
{
    // A write of the volume starts the clip of the list for the frequency's high byte, by its low byte and the volume.
    XSFLIB_CHECK(TicksThatSound({}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4080, 0x20}, {0x4082, 0x10}, {0x4083, 0x01}}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x20}}) == 3);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x21}}) == 8);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x22}}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x11}, {0x4083, 0x01}, {0x4080, 0x20}}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x71}, {0x4080, 0x20}}) == 3);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x02}, {0x4080, 0x20}}) == 0);

    // An entry without a volume.
    XSFLIB_CHECK(TicksThatSound({{0x4083, 0x01}, {0x4080, 0x20}}) == 1);
    XSFLIB_CHECK(TicksThatSound({{0x4083, 0x01}, {0x4080, 0x00}}) == 1);
    XSFLIB_CHECK(TicksThatSound({{0x4083, 0x01}, {0x4080, 0xA0}}) == 1);

    // The wavetable's last byte selects the row. An entry with the volume before the last one, and one of those that
    // the emulator's counter selects.
    XSFLIB_CHECK(TicksThatSound({{0x407F, 0x07}, {0x4040, 0x01}, {0x4082, 0x05}, {0x4083, 0x0A}, {0x4080, 0x20}}) == 3);
    XSFLIB_CHECK(TicksThatSound({{0x407F, 0x01}, {0x4082, 0x05}, {0x4083, 0x0A}, {0x4080, 0x20}}) == 3);
    XSFLIB_CHECK(TicksThatSound({{0x4040, 0x01}, {0x4082, 0x05}, {0x4083, 0x0A}, {0x4080, 0x30}}) == 0);
    XSFLIB_CHECK(TicksThatSound({{0x4040, 0x01}, {0x4082, 0x05}, {0x4083, 0x0A}, {0x4080, 0x30}, {0x4080, 0x20}}) == 2);
    XSFLIB_CHECK(
        TicksThatSound(
            {{0x4040, 0x01}, {0x4082, 0x05}, {0x4083, 0x0A}, {0x4080, 0x30}, {0x4080, 0x20}, {0x4080, 0x20}}) == 3);

    // A stop of a clip that the mixer hasn't started yet has no effect.
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x20}, {0x4080, 0x80}}) == 3);
    XSFLIB_CHECK(TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x20}, {0x4083, 0x80}}) == 3);
    XSFLIB_CHECK(TicksThatSound(
                     {{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x20}, {0x4082, 0}, {0x4083, 0}, {0x4080, 0x20}}) == 3);

    // What stops the clip of 8 ticks in the third one, what it goes on through, and what another clip replaces.
    const auto later = [](Stores stores)
    {
        return TicksThatSound({{0x4082, 0x10}, {0x4083, 0x01}, {0x4080, 0x21}}, stores);
    };
    XSFLIB_CHECK(later({{0x4080, 0x80}}) == 2);
    XSFLIB_CHECK(later({{0x4083, 0x80}}) == 2 && later({{0x4083, 0xFF}}) == 2);
    XSFLIB_CHECK(later({{0x4083, 0x81}, {0x4080, 0x20}}) == 2);
    XSFLIB_CHECK(later({{0x4082, 0x00}, {0x4083, 0x00}, {0x4080, 0x20}}) == 2);
    XSFLIB_CHECK(later({{0x4082, 0x00}, {0x4083, 0x7F}}) == 8 && later({{0x4081, 0x80}}) == 8);
    XSFLIB_CHECK(later({{0x4082, 0x80}}) == 8 && later({{0x407F, 0x80}}) == 8);
    XSFLIB_CHECK(later({{0x4083, 0x00}, {0x4080, 0x20}}) == 8 && later({{0x4080, 0x22}}) == 8);
    XSFLIB_CHECK(later({{0x4080, 0x20}}) == 5 && later({{0x4080, 0x21}}) == 10);

    // A lookup of a row outside the bank.
    XSFLIB_CHECK(
        ErrorOf<std::runtime_error>([] { TicksThatSound({{0x4040, 0xFF}, {0x4083, 0x01}, {0x4080, 0x20}}); }) ==
        "a lookup goes past the bank of the Disk System's clips");

    // The bank of the game's cartridge.
    const Bytes program = disk::DiskProgram();
    const Rom rom = disk::DiskCart(program).ToRom();
    Game game = disk::DiskGameOf(program);
    const Bytes bank = disk::Clips();
    const auto clips = ClipsOf(game, rom);
    XSFLIB_CHECK(Bytes(clips.begin(), clips.end()) == bank);
    XSFLIB_CHECK(ClipsOf(cart::GameOf(program), rom).empty());

    // A bank at the end of the image, and one that goes past it or ends before its start.
    const auto size = static_cast<uint32_t>(rom.Size());
    const auto error_of = [&](const ContentSpan& span)
    {
        game.disk->clips = span;

        return ErrorOf<std::runtime_error>([&] { ClipsOf(game, rom); });
    };
    const std::string missing = "the bank of clips of TNES isn't in the cartridge";
    XSFLIB_CHECK(error_of({size - 4, size}).empty());
    XSFLIB_CHECK(error_of({size - 4, size + 1}) == missing && error_of({8, 4}) == missing);

    // A run whose clips aren't the game's.
    const auto refuses = [&](const Bytes& other)
    {
        return ErrorOf<std::invalid_argument>([&] { const ProgramRun run(disk::DiskGameOf(program), program, other); });
    };
    XSFLIB_CHECK(refuses(bank).empty());
    XSFLIB_CHECK(refuses({}) == "the clips aren't the bank of the game");
    XSFLIB_CHECK(refuses(Bytes(bank.begin(), bank.end() - 4)) == "the clips aren't the bank of the game");
    Bytes larger = bank;
    larger.push_back(0);
    XSFLIB_CHECK(refuses(larger) == "the clips aren't the bank of the game");
}

void TestErrors()
{
    // A disk or a BIOS outside the NES program.
    const Bytes program = disk::DiskProgram();
    const Bytes clips = disk::Clips();
    const auto error_of = [&](uint32_t disk_size, uint32_t bios)
    {
        Game game = disk::DiskGameOf(program);
        game.disk->disk_size = disk_size;
        game.disk->bios = bios;

        return ErrorOf<std::invalid_argument>([&] { const ProgramRun run(game, program, clips); });
    };
    const std::string no_room = "the NES program has no room for the disk and the BIOS";
    const auto size = static_cast<uint32_t>(disk::Disk().size());
    XSFLIB_CHECK(error_of(size, disk::kBios).empty());
    XSFLIB_CHECK(error_of(0, disk::kBios) == no_room);
    XSFLIB_CHECK(error_of(disk::kProgramSize + 1, disk::kBios) == no_room);
    XSFLIB_CHECK(error_of(size, disk::kBios + 1) == no_room);
    XSFLIB_CHECK(error_of(size, disk::kProgramSize + 1) == no_room);

    // A copy that isn't a disk.
    const Game game = disk::DiskGameOf(program, size - 1);
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { const ProgramRun run(game, program, clips); }) ==
                 "the copy of the disk ends inside a side");
}

void TestZeldaII()
{
    auto image = cart::Cart(cart::Program());
    image.SetGameCode("FLBJ");
    const Game* zelda = FindGame(image.ToRom());
    XSFLIB_CHECK(zelda != nullptr && zelda->disk);
    XSFLIB_CHECK((zelda->content == std::vector<ContentSpan>{{0xC0, 0x1F894}, {0x2B0000, 0x3F7AEC}}));
    XSFLIB_CHECK((zelda->disk->clips == ContentSpan{0x2B0000, 0x3F7AEC}));

    // 51 requests: the title song, the music of the states, then the requests of the title's driver and of the game's.
    const std::vector<Request> all = RequestsOf(zelda->requests);
    XSFLIB_CHECK(all.size() == 51);
    XSFLIB_CHECK(all[0] == (Request{0x00EA, 0x01, true, 0, 0xC15C}));
    const std::vector<Request> music = {
        {0x00EB, 0x01, true, 1}, {0x00EB, 0x02, true, 1}, {0x00EB, 0x04, true, 1}, {0x00EB, 0x10, true, 1},
        {0x00EB, 0x01, true, 2}, {0x00EB, 0x02, true, 2}, {0x00EB, 0x04, true, 2}, {0x00EB, 0x08, true, 2},
        {0x00EB, 0x10, true, 2}, {0x00EB, 0x01, true, 3}, {0x00EB, 0x02, true, 3}, {0x00EB, 0x08, true, 3},
        {0x00EB, 0x40, true, 3}, {0x00EB, 0x01, true, 4}, {0x00EB, 0x02, true, 4}, {0x00EB, 0x04, true, 4},
        {0x00EB, 0x08, true, 4}, {0x00EB, 0x20, true, 4}, {0x00EB, 0x40, true, 4}};
    XSFLIB_CHECK(std::equal(music.begin(), music.end(), all.begin() + 1));
    XSFLIB_CHECK(all[20] == (Request{0x00EB, 0x01, false, 0, 0xC15C}));
    XSFLIB_CHECK(all[24] == (Request{0x00EC, 0x01, true, 1}) && all[30] == (Request{0x00EC, 0xC0, true, 1}));
    XSFLIB_CHECK(all[31] == (Request{0x00EC, 0x60, false, 2}));
    XSFLIB_CHECK(all[32] == (Request{0x00EC, 0x40, true, 4}) && all[33] == (Request{0x00EC, 0x80, true, 4}));
    XSFLIB_CHECK(all[34] == (Request{0x00ED, 0x02, false, 1}) && all[40] == (Request{0x00EE, 0x01, false, 1}));
    XSFLIB_CHECK(all[45] == (Request{0x00EF, 0x02, false, 1}) && all[50] == (Request{0x00EF, 0x40, false, 1}));

    // The songs: the music, the lists of notes of the Disk System's channel, and the chords of $EE.
    const std::set<size_t> tunes = {24, 25, 26, 27, 30, 32, 33, 41};
    for (size_t i = 0; i < all.size(); i++)
    {
        XSFLIB_CHECK(all[i].song == (i < 20 || tunes.contains(i)));
    }

    // A palace's song: the list of the palaces' files at $84DF on side 1, and the driver that the game calls.
    const std::vector<PatchBytes> palace = PlayerPatchOf(*zelda, all[11]);
    const Bytes code = {0x20, 0xAF, 0x6C, 0x71, 0x84, 0xDF, 0x84, 0xA9, 0x02, 0x85, 0xEB, 0xA9, 0x40, 0x8D,
                        0x00, 0x01, 0xA9, 0x90, 0x8D, 0x00, 0x20, 0x4C, 0xAC, 0x6C, 0xA9, 0x00, 0x85, 0x0E,
                        0xA9, 0xFF, 0x20, 0xE7, 0xE3, 0xAD, 0x01, 0x01, 0x48, 0xA9, 0x01, 0x4C, 0x07, 0xE2};
    XSFLIB_CHECK(palace.size() == 3);
    XSFLIB_CHECK(palace[0].address == 0x02000A55 && palace[0].bytes == code);
    XSFLIB_CHECK(palace[1].address == 0x02000A9D && (palace[1].bytes == Bytes{0x40, 0x63}));
    XSFLIB_CHECK(palace[2].address == 0x02002235 && (palace[2].bytes == Bytes{0x01}));

    // The bytes that differ, and the records of the title song, of one song of each state and of the last request.
    const std::vector<uint32_t> bytes = SongBytesOf(*zelda);
    XSFLIB_CHECK(
        (bytes == std::vector<uint32_t>{0x02000A5A, 0x02000A5D, 0x02000A5F, 0x02000A9D, 0x02000A9E, 0x02002235}));
    const auto record = [&](size_t number)
    {
        return SongRecordOf(*zelda, all[number], bytes);
    };
    XSFLIB_CHECK((record(0) == Bytes{0xE7, 0x01, 0xEA, 0x5C, 0xC1, 0x00}));
    XSFLIB_CHECK((record(1) == Bytes{0xCA, 0x01, 0xEB, 0x40, 0x63, 0x01}));
    XSFLIB_CHECK((record(5) == Bytes{0xD8, 0x01, 0xEB, 0x40, 0x63, 0x01}));
    XSFLIB_CHECK((record(10) == Bytes{0xDF, 0x01, 0xEB, 0x40, 0x63, 0x01}));
    XSFLIB_CHECK((record(14) == Bytes{0xC6, 0x01, 0xEB, 0x40, 0x63, 0x00}));
    XSFLIB_CHECK((record(50) == Bytes{0xCA, 0x40, 0xEF, 0x40, 0x63, 0x01}));

    XSFLIB_CHECK(FramesBeforeFirstTick(*zelda, all[0]) == 28 && FramesBeforeFirstTick(*zelda, all[1]) == 27);
    XSFLIB_CHECK(FramesBeforeFirstTick(*zelda, all[14]) == 27 && FramesBeforeFirstTick(*zelda, all[50]) == 27);
}

} // namespace

int main()
{
    TestReadDisk();
    TestPlayerPatch();
    TestStart();
    TestPlayer();
    TestLoad();
    TestFilesOfALoad();
    TestMemory();
    TestSoundChannel();
    TestClips();
    TestErrors();
    TestZeldaII();

    return xsflib::testing::Summary("Classic NES Series disks");
}
