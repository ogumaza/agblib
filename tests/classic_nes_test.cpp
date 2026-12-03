// SPDX-License-Identifier: MIT

// Tests of the Classic NES Series' emulator (agblib/classic_nes), on a synthetic cartridge and on small NES programs
// that the tests write: the detection, the start of a game up to its NES program, the player's patch, the mapper, the
// lengths of songs, and the errors.
//
// The expected values come from the plan of the synthetic program, from the descriptions of the mapper MMC1 and of the
// APU in the NESdev wiki, and from the MCS6500 programming manual. The patches of The Legend of Zelda and Zelda II
// are the ones that play their songs in mGBA.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "xsflib/testing/check.h"

#include "agb_test_util.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/classic_nes/boot.h"
#include "agblib/classic_nes/build.h"
#include "agblib/classic_nes/player_patch.h"
#include "agblib/classic_nes/program.h"
#include "agblib/testing/agb_cart.h"
#include "agblib/testing/classic_nes_cart.h"
#include "classic_nes_test_util.h"

namespace
{

namespace cart = agblib::testing::classic_nes_cart;

using agblib::agb::kEwramBase;
using agblib::agb::kRomBase;
using agblib::agb::Rom;
using agblib::classic_nes::ApplyPlayerPatch;
using agblib::classic_nes::ApuWrite;
using agblib::classic_nes::Boot;
using agblib::classic_nes::BootedMemory;
using agblib::classic_nes::Build;
using agblib::classic_nes::ContentSpan;
using agblib::classic_nes::FindGame;
using agblib::classic_nes::FramesBeforeFirstTick;
using agblib::classic_nes::Game;
using agblib::classic_nes::Games;
using agblib::classic_nes::InspectSong;
using agblib::classic_nes::kNesRamSize;
using agblib::classic_nes::PatchBytes;
using agblib::classic_nes::PlayerPatchOf;
using agblib::classic_nes::ProgramOf;
using agblib::classic_nes::ProgramRun;
using agblib::classic_nes::ReadBuild;
using agblib::classic_nes::RegisterValue;
using agblib::classic_nes::Request;
using agblib::classic_nes::RequestsOf;
using agblib::classic_nes::RequestVariable;
using agblib::classic_nes::SongBytesOf;
using agblib::classic_nes::SongRecordOf;
using agblib::classic_nes::SongTicks;
using agblib::testing::agb_files::CartImage;
using agblib::testing::agb_tests::Marked;
using agblib::testing::classic_nes_tests::Stores;
using agblib::testing::classic_nes_tests::StoresAndNmi;
using xsflib::testing::ErrorOf;

// A NES program of one bank, at $8000 and at $C000. The reset code runs `reset` and waits, and the handler of the NMI
// is `handler`. Both are 6502 code.
constexpr uint16_t kReset = 0xC000;
constexpr uint16_t kHandler = 0xE000;

std::vector<uint8_t> SmallProgram(const std::vector<uint8_t>& reset, const std::vector<uint8_t>& handler,
                                  uint32_t banks = 1)
{
    std::vector<uint8_t> program(banks * cart::kProgramBankSize);
    std::vector<uint8_t> start = reset;
    const auto wait = static_cast<uint16_t>(kReset + start.size());
    start.insert(start.end(), {0x4C, static_cast<uint8_t>(wait), static_cast<uint8_t>(wait >> 8)});
    for (uint32_t bank = 0; bank < banks; bank++)
    {
        const uint32_t base = bank * cart::kProgramBankSize;
        std::copy(start.begin(), start.end(), program.begin() + base);
        std::copy(handler.begin(), handler.end(), program.begin() + base + (kHandler - kReset));
        cart::PutCode(program, bank, 0xFFFA, {0x00, 0xE0, 0x00, 0xC0, 0x00, 0xE0});
    }

    return program;
}

// The number of ticks, up to 600, in which the APU sounds before the first in which it doesn't, after a reset code that
// makes `stores`. `handler` is the handler of the NMI, an RTI by default.
uint32_t SoundingTicks(Stores stores, const std::vector<uint8_t>& handler = {0x40})
{
    ProgramRun run(SmallProgram(StoresAndNmi(stores), handler));
    run.Start();
    while (run.Ticks() < 600)
    {
        run.Tick();
        if (!run.Sounds())
        {
            return run.Ticks() - 1;
        }
    }

    return run.Ticks();
}

Build BuildOf(const Rom& rom)
{
    Build build;
    std::string error;
    XSFLIB_CHECK(ReadBuild(rom, build, error) && error.empty());

    return build;
}

// Checks that ReadBuild() fails on `image` with `error`.
void CheckBuildError(const CartImage& image, const std::string& error)
{
    const Rom rom = image.ToRom();
    Build build;
    std::string found;
    XSFLIB_CHECK(!ReadBuild(rom, build, found));
    XSFLIB_CHECK(found == error);
}

void TestBuild()
{
    const Rom rom = cart::Cart(cart::Program()).ToRom();
    const Build build = BuildOf(rom);

    XSFLIB_CHECK(build.entry == cart::kEntry && build.table == cart::kTable);
    const std::vector<RegisterValue> registers = {
        {0, cart::kLoaderSource},
        {1, cart::kLoader},
        {4, 0x040000D4},
        {6, cart::kLists},
        {7, 0x12},
        {8, 0x13},
        {9, 0x1F},
    };
    XSFLIB_CHECK(build.registers == registers);
    XSFLIB_CHECK(build.irq_stack == cart::kIrqStack);
    XSFLIB_CHECK(build.supervisor_stack == cart::kSupervisorStack);
    XSFLIB_CHECK(build.system_stack == cart::kSystemStack);
    XSFLIB_CHECK(build.loader_source == cart::kLoaderSource);
    XSFLIB_CHECK(build.loader == cart::kLoader && build.loader_size == cart::kLoaderSize);
    XSFLIB_CHECK(build.hook.exit == cart::kExit && build.hook.exit_instruction == 0xE8B58600);
    XSFLIB_CHECK(build.hook.exit_word == 0xE59FF04C && build.hook.address_word == cart::kAddressWord);
    XSFLIB_CHECK(build.exits == 2);
}

void TestFirstBuild()
{
    const Rom rom = cart::FirstCart(cart::Program()).ToRom();
    const Build build = BuildOf(rom);

    XSFLIB_CHECK(build.entry == cart::kEntry && build.table == cart::kTable);
    const std::vector<RegisterValue> registers = {
        {0, cart::kFirstLoaderSource},
        {1, cart::kLoader},
        {4, 0x040000D4},
        {5, 0x15C6001F},
    };
    XSFLIB_CHECK(build.registers == registers);
    XSFLIB_CHECK(build.irq_stack == cart::kIrqStack);
    XSFLIB_CHECK(build.supervisor_stack == cart::kSupervisorStack);
    XSFLIB_CHECK(build.system_stack == cart::kSystemStack);
    XSFLIB_CHECK(build.loader_source == cart::kFirstLoaderSource);
    XSFLIB_CHECK(build.loader == cart::kLoader && build.loader_size == cart::kFirstLoaderSize);
    XSFLIB_CHECK(build.hook.exit == cart::kFirstExit && build.hook.exit_instruction == 0 && build.hook.exit_word == 0);
    XSFLIB_CHECK(build.hook.address_word == cart::kFirstAddressWord);
    XSFLIB_CHECK(build.hook.continuation == cart::kFirstTarget);
    XSFLIB_CHECK(build.exits == 1);

    // The second generation's hook has no continuation.
    XSFLIB_CHECK(BuildOf(cart::Cart(cart::Program()).ToRom()).hook.continuation == 0);
}

void TestOtherFirstCartridges()
{
    // An entry code that differs in one word: not one of these games. Two of them point to a table with a rotated
    // offset.
    CartImage image = cart::FirstCart(cart::Program());
    for (const auto& [offset, word] : {std::pair{0x24u, 0xE24D1C0Cu}, {0x00u, 0xE28F0F01u}, {0x20u, 0xE28F0F01u}})
    {
        image = cart::FirstCart(cart::Program());
        image.Put32(cart::kEntry + offset, word);
        CheckBuildError(image, "");
    }

    // A stack that puts the loader outside the work memory, and a loader that is too large.
    const std::string table = "the NES emulator's entry code at 0x080000C0 has a table that can't be read";
    image = cart::FirstCart(cart::Program());
    image.Put32(cart::kTable + 4, kEwramBase + 0x7FA0);
    CheckBuildError(image, table);

    image = cart::FirstCart(cart::Program());
    image.Put8(cart::kFirstLoaderSource + 2, 0x05);
    CheckBuildError(image, table);

    // An entry code at the end of the cartridge, with its first table, its second table or the loader's data beyond the
    // end. The entry code of 0x38 bytes goes `before` bytes before the end. The last word is the IRQ's stack.
    const auto put_at_end = [&](uint32_t before, uint32_t first_table, uint32_t second_table)
    {
        image = cart::FirstCart(cart::Program());
        const uint32_t entry = kRomBase + cart::kCartSize - before;
        for (uint32_t i = 0; i < 0x38; i += 4)
        {
            image.Put32(entry + i, image.ToRom().U32(cart::kEntry + i));
        }

        image.Put32(kRomBase + cart::kCartSize - 4, cart::kIrqStack);
        image.Put32(entry, 0xE28F0000 | (first_table - 8));
        image.Put32(entry + 0x20, 0xE28F0000 | (second_table - 0x28));
        image.Put32(kRomBase, 0xEA000000 | (entry - kRomBase - 8) / 4);
        CheckBuildError(
            image, "the NES emulator's entry code at " + agblib::agb::Hex(entry) + " has a table that can't be read");
    };
    put_at_end(0x38 + 8, 0x38, 0x38);
    put_at_end(0x38 + 4, 0x10, 0x38);
    put_at_end(0x38 + 8, 0x10, 0x38);
    put_at_end(0x38 + 0x14, 0x38 + 0xC, 0x38);

    // A loader with no exit, and loaders whose exit doesn't follow its pointer to words in the loader.
    const std::string loader = "the NES emulator's loader at 0x03007400 isn't one that is known";
    const auto check_loader = [&](const std::vector<std::pair<size_t, uint32_t>>& changes)
    {
        std::vector<uint32_t> words = cart::FirstLoaderWords();
        for (const auto& [index, word] : changes)
        {
            words[index] = word;
        }

        image = cart::FirstCart(cart::Program());
        cart::PutLoader(image, cart::kFirstLoaderSource, words);
        CheckBuildError(image, loader);
    };
    check_loader({{15, 0xE8B58400}});
    check_loader({{14, 0xE28F5028}});
    check_loader({{14, 0xE24F50FF}});

    // The exit as the loader's first word.
    check_loader({{0, 0xE8B58600}, {15, 0}});

    // A continuation outside VRAM, and one that isn't a multiple of 4.
    check_loader({{8, 0x05FFFFFC}});
    check_loader({{8, 0x06018000}});
    check_loader({{8, 0x06000082}});
}

void TestOtherCartridges()
{
    // Another first word, and an entry code that differs in one word: not one of these games.
    CartImage image = cart::Cart(cart::Program());
    image.Put32(kRomBase, 0xE1A00000);
    CheckBuildError(image, "");

    image = cart::Cart(cart::Program());
    image.Put32(cart::kEntry + 0x24, 0xEF120000);
    CheckBuildError(image, "");

    // A branch to before the cartridge.
    image = cart::Cart(cart::Program());
    image.Put32(kRomBase, 0xEAFFFF00);
    CheckBuildError(image, "");

    // A table with the loader's data outside the cartridge, and one with the loader outside the work memory.
    const std::string table = "the NES emulator's entry code at 0x080000C0 has a table that can't be read";
    image = cart::Cart(cart::Program());
    image.Put32(cart::kTable, kRomBase + cart::kCartSize);
    CheckBuildError(image, table);

    image = cart::Cart(cart::Program());
    image.Put32(cart::kTable + 4, kEwramBase);
    CheckBuildError(image, table);

    // An entry code at the end of the cartridge, with the last registers of its table beyond the end.
    image = cart::Cart(cart::Program());
    constexpr uint32_t kEntryAtEnd = kRomBase + cart::kCartSize - 0x34;
    for (uint32_t i = 0; i < 0x34; i += 4)
    {
        image.Put32(kEntryAtEnd + i, image.ToRom().U32((i < 0x2C ? cart::kEntry : cart::kTable - 0x2C) + i));
    }

    image.Put32(kEntryAtEnd, 0xE28F5000 | (0x2C - 8));
    image.Put32(kRomBase, 0xEA000000 | (kEntryAtEnd - kRomBase - 8) / 4);
    CheckBuildError(image, "the NES emulator's entry code at 0x0801FFCC has a table that can't be read");

    // A loader that is too large.
    image = cart::Cart(cart::Program());
    image.Put8(cart::kLoaderSource + 2, 0x05);
    CheckBuildError(image, table);

    // A loader with no exit, with two, and with a word in use where a hook's address goes.
    const std::string loader = "the NES emulator's loader at 0x03007400 isn't one that is known";
    std::vector<uint32_t> words = cart::LoaderWords();
    words[3] = 0xE8B58400;
    image = cart::Cart(cart::Program());
    cart::PutLoader(image, cart::kLoaderSource, words);
    CheckBuildError(image, loader);

    words = cart::LoaderWords();
    words[2] = words[3];
    image = cart::Cart(cart::Program());
    cart::PutLoader(image, cart::kLoaderSource, words);
    CheckBuildError(image, loader);

    words = cart::LoaderWords();
    words.back() = 1;
    image = cart::Cart(cart::Program());
    cart::PutLoader(image, cart::kLoaderSource, words);
    CheckBuildError(image, loader);

    // Packed data of another type.
    image = cart::Cart(cart::Program());
    image.Put8(cart::kLoaderSource, 0x20);
    const Rom rom = image.ToRom();
    Build build;
    std::string error;
    XSFLIB_CHECK(!ReadBuild(rom, build, error));
    XSFLIB_CHECK(error.starts_with("the NES emulator's loader can't be unpacked: "));
}

void TestBoot()
{
    const std::vector<uint8_t> program = cart::Program();
    const Rom rom = cart::Cart(program).ToRom();
    const BootedMemory memory = Boot(rom, BuildOf(rom));

    XSFLIB_CHECK(memory.ewram.size() == agblib::agb::kEwramSize);
    XSFLIB_CHECK(ProgramOf(cart::GameOf(program), memory.ewram) == program);

    // The entry code and its table, the packed loader (its header, and a flag byte before each 8 bytes), the lists, the
    // code for VRAM and the NES program are read. The header and the free space aren't.
    const uint32_t loader_end = cart::kLoaderSource + 4 + cart::kLoaderSize + (cart::kLoaderSize + 7) / 8;
    XSFLIB_CHECK(memory.reads.size() == cart::kCartSize);
    XSFLIB_CHECK(Marked(memory.reads, kRomBase, cart::kEntry, false));
    XSFLIB_CHECK(Marked(memory.reads, cart::kEntry, cart::kEntry + 0x2C));
    XSFLIB_CHECK(Marked(memory.reads, cart::kTable, cart::kTable + 0x1C));
    XSFLIB_CHECK(Marked(memory.reads, cart::kTable + 0x1C, cart::kLoaderSource, false));
    XSFLIB_CHECK(Marked(memory.reads, cart::kLoaderSource, loader_end));
    XSFLIB_CHECK(Marked(memory.reads, loader_end, cart::kLists, false));
    XSFLIB_CHECK(Marked(memory.reads, cart::kLists, cart::kLists + 0x1C));
    XSFLIB_CHECK(Marked(memory.reads, cart::kLists + 0x20, cart::kLists + 0x3C));
    XSFLIB_CHECK(Marked(memory.reads, cart::kVramCode, cart::kVramCode + 0x10));
    XSFLIB_CHECK(Marked(memory.reads, cart::kProgram, cart::kProgram + cart::kProgramSize));
    XSFLIB_CHECK(Marked(memory.reads, cart::kProgram + cart::kProgramSize, kRomBase + cart::kCartSize, false));

    // Another program.
    std::vector<uint8_t> other = program;
    other[0x1234] ^= 1;
    const std::string error = ErrorOf<std::runtime_error>([&] { ProgramOf(cart::GameOf(other), memory.ewram); });
    XSFLIB_CHECK(error == "the NES program of TNES is another one (SHA-1 " + cart::GameOf(program).prg_sha1 + ")");
    Game outside = cart::GameOf(program);
    outside.prg += 0x31000;
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { ProgramOf(outside, memory.ewram); }) ==
                 "the NES program of TNES isn't in the work memory");

    // A start that doesn't come to the loader's last exit: the code in VRAM makes a BIOS call instead.
    CartImage stuck = cart::Cart(program);
    stuck.Put32(cart::kVramCode, 0xEF050000);
    const Rom stuck_rom = stuck.ToRom();
    const Build build = BuildOf(stuck_rom);
    XSFLIB_CHECK(!ErrorOf<std::runtime_error>([&] { Boot(stuck_rom, build); }).empty());
}

void TestFirstBoot()
{
    const std::vector<uint8_t> program = cart::Program();
    const Rom rom = cart::FirstCart(program).ToRom();
    const BootedMemory memory = Boot(rom, BuildOf(rom));

    XSFLIB_CHECK(ProgramOf(cart::GameOf(program), memory.ewram) == program);

    // The entry code, its tables, the packed loader, the lists, the code for VRAM and the NES program are read.
    const uint32_t loader_end =
        cart::kFirstLoaderSource + 4 + cart::kFirstLoaderSize + (cart::kFirstLoaderSize + 7) / 8;
    XSFLIB_CHECK(Marked(memory.reads, kRomBase, cart::kEntry, false));
    XSFLIB_CHECK(Marked(memory.reads, cart::kEntry, cart::kEntry + 0x38));
    XSFLIB_CHECK(Marked(memory.reads, cart::kTable, cart::kTable + 0x10));
    XSFLIB_CHECK(Marked(memory.reads, cart::kSecondTable, loader_end));
    XSFLIB_CHECK(Marked(memory.reads, loader_end, cart::kFirstLists, false));
    XSFLIB_CHECK(Marked(memory.reads, cart::kFirstLists, cart::kFirstLists + 0x18));
    XSFLIB_CHECK(Marked(memory.reads, cart::kVramCode, cart::kVramCode + 8));
    XSFLIB_CHECK(Marked(memory.reads, cart::kProgram, cart::kProgram + cart::kProgramSize));
    XSFLIB_CHECK(Marked(memory.reads, cart::kProgram + cart::kProgramSize, kRomBase + cart::kCartSize, false));

    // A start that doesn't come to the continuation: the second step's words leave to the loader's first instruction.
    std::vector<uint32_t> words = cart::FirstLoaderWords();
    words[11] = cart::kLoader;
    CartImage stuck = cart::FirstCart(program);
    cart::PutLoader(stuck, cart::kFirstLoaderSource, words);
    const Rom stuck_rom = stuck.ToRom();
    const Build build = BuildOf(stuck_rom);
    XSFLIB_CHECK(!ErrorOf<std::runtime_error>([&] { Boot(stuck_rom, build); }).empty());
}

void TestGames()
{
    // The game of a cartridge, by its game code and its version (the header's byte 0xBC).
    const std::vector<uint8_t> program = cart::Program();
    const std::vector<Game> games = {cart::GameOf(program)};
    CartImage image = cart::Cart(program);
    XSFLIB_CHECK(FindGame(image.ToRom(), games) == &games[0]);
    XSFLIB_CHECK(FindGame(image.ToRom()) == nullptr);
    image.Put8(kRomBase + 0xBC, 1);
    XSFLIB_CHECK(FindGame(image.ToRom(), games) == nullptr);

    // The requests: 8 songs, then the effect.
    const std::vector<Request> requests = RequestsOf(games[0].requests);
    const std::vector<Request> expected = {
        {cart::kMusic, 0x01, true}, {cart::kMusic, 0x02, true}, {cart::kMusic, 0x04, true},
        {cart::kMusic, 0x08, true}, {cart::kMusic, 0x10, true}, {cart::kMusic, 0x20, true},
        {cart::kMusic, 0x40, true}, {cart::kMusic, 0x80, true}, {cart::kEffects, 0x01, false},
    };
    XSFLIB_CHECK(requests == expected);

    // A variable's bits leave requests out. Its values come after its bits, and before the next variable. Songs and
    // effects stay in their places.
    const std::vector<RequestVariable> variables = {
        {.address = 0x0300, .bits = 0x82, .values = {0x06, 0x90}, .song_bits = 0x02, .song_values = false},
        {.address = 0x0301, .bits = 0x01, .values = {0x03}, .song_bits = 0x02}};
    const std::vector<Request> some = {
        {0x0300, 0x02, true},  {0x0300, 0x80, false}, {0x0300, 0x06, false},
        {0x0300, 0x90, false}, {0x0301, 0x01, false}, {0x0301, 0x03, true},
    };
    XSFLIB_CHECK(RequestsOf(variables) == some);

    // The Legend of Zelda: 41 requests, the same in both releases. The songs are those of $0600 and $0602.
    image.Put8(kRomBase + 0xBC, 0);
    image.SetGameCode("FZLE");
    const Game* zelda = FindGame(image.ToRom());
    XSFLIB_CHECK(zelda == &Games()[0]);
    const std::vector<Request> all = RequestsOf(Games()[0].requests);
    XSFLIB_CHECK(all.size() == 41);
    XSFLIB_CHECK(all[0] == (Request{0x0600, 0x01, true}) && all[8] == (Request{0x0600, 0x06, true}));
    XSFLIB_CHECK(all[15] == (Request{0x0601, 0x40, false}) && all[16] == (Request{0x0601, 0x12, false}));
    XSFLIB_CHECK(all[17] == (Request{0x0602, 0x01, true}) && all[24] == (Request{0x0602, 0x80, true}));
    XSFLIB_CHECK(all[25] == (Request{0x0603, 0x01, false}) && all[40] == (Request{0x0604, 0x80, false}));
    for (const Request& request : all)
    {
        XSFLIB_CHECK(request.song == (request.address == 0x0600 || request.address == 0x0602));
    }

    // The content and the frames before the first tick, which is the same for each request of a cartridge.
    XSFLIB_CHECK((zelda->content == std::vector<ContentSpan>{{0xC0, 0x19C9C}}));
    XSFLIB_CHECK(FramesBeforeFirstTick(*zelda, all[0]) == 31 && FramesBeforeFirstTick(*zelda, all[40]) == 31);

    image.SetGameCode("FZLJ");
    const Game* japanese = FindGame(image.ToRom());
    XSFLIB_CHECK(japanese == &Games()[1] && RequestsOf(japanese->requests) == all);
}

void TestStates()
{
    // The requests of a variable have its state and its routine.
    const std::vector<RequestVariable> variables = {
        {.address = 0x00EB, .bits = 0x01, .values = {0x60}, .song_values = false, .state = 3},
        {.address = 0x00EB, .bits = 0x02, .values = {0x0C}, .song_bits = 0xFD, .driver = 0x8000},
    };
    const std::vector<Request> requests = {{0x00EB, 0x01, true, 3},
                                           {0x00EB, 0x60, false, 3},
                                           {0x00EB, 0x02, false, 0, 0x8000},
                                           {0x00EB, 0x0C, true, 0, 0x8000}};
    XSFLIB_CHECK(RequestsOf(variables) == requests);

    // A game with a state in $30, whose driver is another routine than the request's. The player stores the state.
    const std::vector<uint8_t> program = cart::Program();
    Game game = cart::GameOf(program);
    game.state_variable = 0x0030;
    game.driver = 0x8040;
    const Request request = {cart::kMusic, cart::kLoopingSong, true, 0x05, cart::kDriver};
    std::vector<uint8_t> patched = program;
    ApplyPlayerPatch(game, request, patched);
    ProgramRun run(patched);

    run.Start();

    XSFLIB_CHECK(run.Ram()[0x30] == 0x05 && run.Ram()[0x0600] == cart::kLoopingSong);
    XSFLIB_CHECK(InspectSong(game, program, request).loop_ticks == 6);
}

void TestZeldaII()
{
    CartImage image = cart::Cart(cart::Program());
    image.SetGameCode("FLBE");
    const Game* zelda = FindGame(image.ToRom());
    XSFLIB_CHECK(zelda != nullptr);

    // 54 requests: the title song, the music of the states, then the requests of the title's driver and of the game's.
    const std::vector<Request> all = RequestsOf(zelda->requests);
    XSFLIB_CHECK(all.size() == 54);
    XSFLIB_CHECK(all[0] == (Request{0x00EA, 0x01, true, 0, 0x8000}) && all[1] == (Request{0x00EB, 0x01, true}));
    XSFLIB_CHECK(all[9] == (Request{0x00EB, 0x10, true, 1}) && all[10] == (Request{0x00EB, 0x01, true, 3}));
    XSFLIB_CHECK(all[19] == (Request{0x00EB, 0x08, true, 6}) && all[20] == (Request{0x00EB, 0x01, false, 0, 0x8000}));
    XSFLIB_CHECK(all[24] == (Request{0x00E9, 0x01}) && all[25] == (Request{0x00E9, 0x02}));
    XSFLIB_CHECK(all[26] == (Request{0x00EC, 0x01}) && all[33] == (Request{0x00EC, 0x80}));
    XSFLIB_CHECK(all[34] == (Request{0x00EC, 0x60}) && all[35] == (Request{0x00EC, 0xC0, true}));
    XSFLIB_CHECK(all[36] == (Request{0x00ED, 0x02}) && all[42] == (Request{0x00EE, 0x01}));
    XSFLIB_CHECK(all[53] == (Request{0x00EF, 0x40}));

    // The songs: the music, and the tunes of $EC.
    const std::set<size_t> tunes = {29, 30, 31, 35};
    for (size_t i = 0; i < all.size(); i++)
    {
        XSFLIB_CHECK(all[i].song == (i < 20 || tunes.contains(i)));
    }

    // A song of a palace, and the title song: the player stores the state, and calls the request's driver.
    const std::vector<PatchBytes> palace = PlayerPatchOf(*zelda, {0x00EB, 0x02, true, 3});
    const std::vector<uint8_t> start = {0xA9, 0x02, 0x8D, 0xEB, 0x00, 0xA9, 0x03, 0x8D, 0x07,
                                        0x07, 0xA9, 0xA0, 0x8D, 0x00, 0x20, 0xD0, 0xFE};
    const std::vector<uint8_t> handler = {0xA9, 0x06, 0x20, 0xCC, 0xFF, 0x20, 0x00, 0x90, 0x40};
    XSFLIB_CHECK(palace.size() == 2);
    XSFLIB_CHECK(palace[0].address == 0x0201C010 && palace[0].bytes == start);
    XSFLIB_CHECK(palace[1].address == 0x0201C07B && palace[1].bytes == handler);

    const std::vector<PatchBytes> title = PlayerPatchOf(*zelda, all[0]);
    const std::vector<uint8_t> title_handler = {0xA9, 0x06, 0x20, 0xCC, 0xFF, 0x20, 0x00, 0x80, 0x40};
    XSFLIB_CHECK(title.size() == 2 && title[0].bytes[3] == 0xEA && title[0].bytes[6] == 0x00);
    XSFLIB_CHECK(title[1].bytes == title_handler);
}

void TestSongRecords()
{
    using Bytes = std::vector<uint8_t>;

    // The Legend of Zelda's players differ in the value and in the low byte of the variable's address.
    const Game& zelda = Games()[0];
    const std::vector<uint32_t> bytes = SongBytesOf(zelda);
    XSFLIB_CHECK((bytes == std::vector<uint32_t>{0x0201E453, 0x0201E455}));
    XSFLIB_CHECK((SongRecordOf(zelda, {0x0602, 0x40}, bytes) == Bytes{0x40, 0x02}));

    // Zelda II's also differ in the state, and in the high byte of the driver's address.
    CartImage image = cart::Cart(cart::Program());
    image.SetGameCode("FLBE");
    const Game& second = *FindGame(image.ToRom());
    const std::vector<uint32_t> four = SongBytesOf(second);
    XSFLIB_CHECK((four == std::vector<uint32_t>{0x0201C011, 0x0201C013, 0x0201C016, 0x0201C082}));
    XSFLIB_CHECK((SongRecordOf(second, {0x00EB, 0x20, true, 5}, four) == Bytes{0x20, 0xEB, 0x05, 0x90}));
    XSFLIB_CHECK((SongRecordOf(second, {0x00EA, 0x01, true, 0, 0x8000}, four) == Bytes{0x01, 0xEA, 0x00, 0x80}));

    // The last byte of each part is a byte of the player. The one before a part and the one after it aren't.
    const Request song = {0x00EB, 0x20, true, 5};
    const std::vector<uint32_t> ends = {0x0201C020, 0x0201C083};
    XSFLIB_CHECK((SongRecordOf(second, song, ends) == Bytes{0xFE, 0x40}));
    for (const uint32_t address : {0x0201C00F, 0x0201C021, 0x0201C07A, 0x0201C084})
    {
        XSFLIB_CHECK(
            ErrorOf<std::invalid_argument>([&] { SongRecordOf(second, song, std::vector<uint32_t>{address}); }) ==
            "a byte of the song's record isn't in the player");
    }

    // Players that differ in 5 bytes: the fifth is the high byte of the variable's address.
    Game many = second;
    many.requests.push_back({.address = 0x0100, .bits = 0x01});
    XSFLIB_CHECK(
        (SongBytesOf(many) == std::vector<uint32_t>{0x0201C011, 0x0201C013, 0x0201C014, 0x0201C016, 0x0201C082}));

    // A game without requests.
    many.requests.clear();
    XSFLIB_CHECK(SongBytesOf(many).empty());
}

void TestPlayerPatch()
{
    // The Legend of Zelda's song of $0600 = 1.
    const std::vector<PatchBytes> zelda = PlayerPatchOf(Games()[0], {0x0600, 0x01});
    const std::vector<uint8_t> start = {0xA9, 0x01, 0x8D, 0x00, 0x06, 0xA9, 0xA0, 0x8D, 0x00, 0x20, 0xD0, 0xFE};
    const std::vector<uint8_t> handler = {0xA9, 0x00, 0x20, 0xAC, 0xFF, 0x20, 0x25, 0x98, 0x40};
    XSFLIB_CHECK(zelda.size() == 2);
    XSFLIB_CHECK(zelda[0].address == 0x0201E452 && zelda[0].bytes == start);
    XSFLIB_CHECK(zelda[1].address == 0x0201E484 && zelda[1].bytes == handler);

    // The same song of the Japanese release, whose reset code, handler and bank switch are elsewhere.
    const std::vector<PatchBytes> japanese = PlayerPatchOf(Games()[1], {0x0600, 0x01});
    std::vector<uint8_t> japanese_handler = handler;
    japanese_handler[3] = 0xCC;
    XSFLIB_CHECK(japanese[0].address == 0x0201E45A && japanese[0].bytes == start);
    XSFLIB_CHECK(japanese[1].address == 0x0201E4F6 && japanese[1].bytes == japanese_handler);

    // Another request changes the value and the variable's address alone.
    const std::vector<PatchBytes> other = PlayerPatchOf(Games()[0], {0x0704, 0x80});
    std::vector<uint8_t> changed = start;
    changed[1] = 0x80;
    changed[3] = 0x04;
    changed[4] = 0x07;
    XSFLIB_CHECK(other[0].bytes == changed && other[0].address == zelda[0].address);
    XSFLIB_CHECK(other[1].bytes == handler && other[1].address == zelda[1].address);

    // The patch of the synthetic program, in its bytes.
    const std::vector<uint8_t> program = cart::Program();
    const Game game = cart::GameOf(program);
    std::vector<uint8_t> patched = program;
    ApplyPlayerPatch(game, {cart::kEffects, 0x01}, patched);
    std::vector<uint8_t> expected = program;
    cart::PutCode(expected, 3, cart::kResetEnd,
                  {0xA9, 0x01, 0x8D, 0x01, 0x06, 0xA9, 0xA0, 0x8D, 0x00, 0x20, 0xD0, 0xFE});
    cart::PutCode(expected, 3, cart::kNmiHandler, {0xA9, 0x01, 0x20, 0x80, 0xC0, 0x20, 0x00, 0x80, 0x40});
    XSFLIB_CHECK(patched == expected);

    // A program of another size than the game's.
    for (const size_t size : {cart::kProgramSize - 0x4000, cart::kProgramSize + 0x4000, 0x4000u})
    {
        std::vector<uint8_t> other_size(size);
        const std::string error = "the NES program of TNES has another size";
        XSFLIB_CHECK(
            ErrorOf<std::invalid_argument>([&] { ApplyPlayerPatch(game, {cart::kMusic, 0x01}, other_size); }) == error);
        XSFLIB_CHECK(ErrorOf<std::invalid_argument>([&] { InspectSong(game, other_size, {cart::kMusic, 0x01}); }) ==
                     error);
    }
}

void TestRun()
{
    // The looping song, by its plan.
    const std::vector<uint8_t> program = cart::Program();
    std::vector<uint8_t> patched = program;
    ApplyPlayerPatch(cart::GameOf(program), {cart::kMusic, cart::kLoopingSong}, patched);
    ProgramRun run(patched);

    run.Start();

    // The reset code has cleared the pages 0 and 6, and the player has stored the request. The stack's pointer is at
    // $FF, and nothing else has written to the RAM.
    XSFLIB_CHECK(run.Ticks() == 0 && run.Ram()[0x10] == 0 && run.Ram()[0x0600] == cart::kLoopingSong);
    XSFLIB_CHECK(run.Ram()[0x01FF] == run.Ram()[0x07FF]);
    XSFLIB_CHECK((run.Writes() == std::vector<ApuWrite>{{std::nullopt, 0x4015, 0x0F}}));

    run.Tick();

    // The driver took the request and played a note. The game's logic, INC $20, didn't run. The NMI pushed the address
    // of the wait, where the player ends.
    XSFLIB_CHECK(run.Ticks() == 1 && run.Sounds());
    XSFLIB_CHECK(run.Ram()[0x0600] == 0 && run.Ram()[0x10] == cart::kLoopingSong && run.Ram()[0x11] == 1);
    XSFLIB_CHECK(run.Ram()[0x20] == 0);
    XSFLIB_CHECK(run.Ram()[0x01FF] == 0xC0 && run.Ram()[0x01FE] == 0x4A);

    // It also pushed P: the N flag of the player's LDA #$A0, the I flag of the reset, and bit 5 clear.
    XSFLIB_CHECK(run.Ram()[0x01FD] == 0x84);
    const std::vector<ApuWrite> writes = {
        {std::nullopt, 0x4015, 0x0F}, {0, 0x4000, 0xBF}, {0, 0x4001, 0x08}, {0, 0x4002, 0xFD}, {0, 0x4003, 0x08},
    };
    XSFLIB_CHECK(run.Writes() == writes);

    // The RAM at power-on, as a game has it. The reset code doesn't clear page 3.
    XSFLIB_CHECK(ProgramRun(patched).Ram()[0x0300] == 0xDA && ProgramRun(patched, 0x00).Ram()[0x0300] == 0x00);
    Game cleared = cart::GameOf(program);
    cleared.power_on_ram = 0x00;
    const Request request = {cart::kMusic, cart::kLoopingSong};
    XSFLIB_CHECK(InspectSong(cleared, program, request).first_ram[0x0300] == 0x00);
    XSFLIB_CHECK(InspectSong(cart::GameOf(program), program, request).first_ram[0x0300] == 0xDA);

    // The counter goes up to 10 and back to 5.
    for (int i = 0; i < 9; i++)
    {
        run.Tick();
    }

    XSFLIB_CHECK(run.Ram()[0x11] == 10);

    run.Tick();

    XSFLIB_CHECK(run.Ram()[0x11] == 5);
    XSFLIB_CHECK(run.Writes().size() == 1 + 4 * 11 && run.Writes().back() == (ApuWrite{10, 0x4003, 0x08}));
}

void TestSongs()
{
    const std::vector<uint8_t> program = cart::Program();
    const Game game = cart::GameOf(program);
    const auto inspect = [&](uint16_t address, uint8_t value, uint32_t max_ticks = 10000)
    {
        return InspectSong(game, program, {address, value}, {}, max_ticks);
    };

    const SongTicks looping = inspect(cart::kMusic, cart::kLoopingSong);
    XSFLIB_CHECK(!looping.silent && !looping.end);
    XSFLIB_CHECK(looping.loop_start == 5 && looping.loop_ticks == 6);

    // The RAM after the first tick: the request is taken, and the song's counter is 1.
    XSFLIB_CHECK(looping.first_ram.size() == kNesRamSize && looping.first_ram[0x0600] == 0);
    XSFLIB_CHECK(looping.first_ram[0x10] == cart::kLoopingSong && looping.first_ram[0x11] == 1);

    const SongTicks ending = inspect(cart::kMusic, cart::kEndingSong);
    XSFLIB_CHECK(!ending.silent && ending.end == 5);
    XSFLIB_CHECK(!ending.loop_start && !ending.loop_ticks);
    XSFLIB_CHECK(ending.first_ram.size() == kNesRamSize && ending.first_ram[0x10] == cart::kEndingSong);

    const SongTicks silent = inspect(cart::kMusic, cart::kSilentSong);
    XSFLIB_CHECK(silent.silent && silent.end == 0 && !silent.loop_start);

    // The state never repeats within the ticks, so there's neither an end nor a loop.
    const SongTicks counting = inspect(cart::kMusic, cart::kCountingSong, 300);
    XSFLIB_CHECK(!counting.silent && !counting.end && !counting.loop_start && !counting.loop_ticks);

    // The note goes on long after the state repeats.
    XSFLIB_CHECK(inspect(cart::kMusic, cart::kLongNoteSong).end == 127);

    // The first tick plays the note and leaves 8 in X and $FD in A. Each later one leaves 1 in A.
    const SongTicks steady = inspect(cart::kMusic, cart::kSteadySong);
    XSFLIB_CHECK(!steady.end && steady.loop_start == 2 && steady.loop_ticks == 1);

    XSFLIB_CHECK(inspect(cart::kEffects, cart::kNoteEffect).end == 5);

    // A driver that runs into data, and one that never returns.
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { inspect(cart::kMusic, cart::kBadSong); }) ==
                 "The 6502 code at 0x81c0 has the undocumented opcode 0x02.");
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { inspect(cart::kMusic, cart::kStuckSong); }) ==
                 "the NES program doesn't come to a wait");
}

void TestRunErrors()
{
    for (const size_t size : {size_t{0}, size_t{0x2000}, size_t{0x44000}})
    {
        const std::string error =
            ErrorOf<std::invalid_argument>([&] { const ProgramRun run{std::vector<uint8_t>(size)}; });
        XSFLIB_CHECK(error == "the NES program isn't a whole number of banks of MMC1");
    }

    // NOP and a JMP back to it.
    ProgramRun stuck(SmallProgram({0xEA, 0x4C, 0x00, 0xC0}, {0x40}));
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { stuck.Start(); }) == "the NES program doesn't come to a wait");

    ProgramRun off(SmallProgram({0xA9, 0x00, 0x8D, 0x00, 0x20}, {0x40}));
    off.Start();
    XSFLIB_CHECK(ErrorOf<std::runtime_error>([&] { off.Tick(); }) == "the NES program waits with the NMI off");
}

// The banks at $8000 and $C000 once a program of 4 banks has made `stores`. Each bank has its number at its offset
// 0x3000.
std::array<uint8_t, 2> BanksAfter(Stores stores)
{
    std::vector<uint8_t> code = StoresAndNmi(stores);

    // LDA $B000, STA $00, LDA $F000, STA $01.
    code.insert(code.end(), {0xAD, 0x00, 0xB0, 0x85, 0x00, 0xAD, 0x00, 0xF0, 0x85, 0x01});
    std::vector<uint8_t> program = SmallProgram(code, {0x40}, 4);
    for (uint8_t bank = 0; bank < 4; bank++)
    {
        cart::PutCode(program, bank, 0xF000, {bank});
    }

    ProgramRun run(program);
    run.Start();

    return {run.Ram()[0], run.Ram()[1]};
}

using Banks = std::array<uint8_t, 2>;

void TestMapper()
{
    // At power-on, the first bank is at $8000 and the last at $C000.
    XSFLIB_CHECK((BanksAfter({}) == Banks{0, 3}));

    // Five writes to $E000 to $FFFF, the lowest bit first, set the bank at $8000: 2, at different addresses there.
    XSFLIB_CHECK((BanksAfter({{0xE000, 0}, {0xFFFF, 1}, {0xE123, 0}, {0xE000, 0}, {0xE000, 0}}) == Banks{2, 3}));

    // The control register's bits 2 and 3 are the mode. 2: the first bank at $8000, and the bank 1 at $C000. The bits
    // above the lowest don't count.
    XSFLIB_CHECK((BanksAfter({{0x8000, 0x7E},
                              {0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 1},
                              {0x8000, 0},
                              {0xE000, 1},
                              {0xE000, 0},
                              {0xE000, 0},
                              {0xE000, 0},
                              {0xE000, 0}}) == Banks{0, 1}));

    // 0: the two banks of the pair that contains the bank 3.
    XSFLIB_CHECK((BanksAfter({{0xE000, 1},
                              {0xE000, 1},
                              {0xE000, 0},
                              {0xE000, 0},
                              {0xE000, 0},
                              {0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 0}}) == Banks{2, 3}));

    // A write with bit 7 set drops the bits so far. The mode goes back to 3.
    XSFLIB_CHECK((BanksAfter({{0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 0},
                              {0x8000, 1},
                              {0x8000, 0},
                              {0xE000, 1},
                              {0xE000, 1},
                              {0x8000, 0x80},
                              {0xE000, 0},
                              {0xE000, 1},
                              {0xE000, 0},
                              {0xE000, 0},
                              {0xE000, 0}}) == Banks{2, 3}));

    // The other two registers, of the graphics' banks, leave the banks of the program alone.
    XSFLIB_CHECK((BanksAfter({{0xA000, 1},
                              {0xA000, 1},
                              {0xA000, 1},
                              {0xA000, 1},
                              {0xA000, 1},
                              {0xC000, 1},
                              {0xC000, 1},
                              {0xC000, 1},
                              {0xC000, 1},
                              {0xC000, 1}}) == Banks{0, 3}));
}

void TestMemory()
{
    // The RAM repeats each 2 KiB up to $1FFF, and the cartridge's RAM is at $6000 to $7FFF. LDA $0803, STA $0000 copies
    // what STA $1803 wrote to $0003. LDA $6005 reads what was written there.
    std::vector<uint8_t> code = StoresAndNmi({{0x1803, 0x5A}, {0x6005, 0x66}});
    code.insert(code.end(), {0xAD, 0x03, 0x08, 0x85, 0x00, 0xAD, 0x05, 0x60, 0x85, 0x01});
    ProgramRun run(SmallProgram(code, {0x40}));
    run.Start();
    XSFLIB_CHECK(run.Ram()[3] == 0x5A && run.Ram()[0] == 0x5A && run.Ram()[1] == 0x66);

    // The state contains the RAM, the mapper and the cartridge's RAM up to its last written byte.
    ProgramRun plain(SmallProgram(StoresAndNmi({}), {0x40}));
    plain.Start();
    XSFLIB_CHECK(run.State().size() == plain.State().size() + 6);
    XSFLIB_CHECK(run.State().back() == 0x66);

    // The vertical blank shows in each copy of the PPU's status, and a read clears it. A controller's read is 0. Its
    // port and the sprites' DMA are no registers of the APU.
    std::vector<uint8_t> reads = StoresAndNmi({{0x4014, 2}, {0x4016, 1}, {0x4017, 0x40}, {0x4018, 1}});
    reads.insert(reads.end(),
                 {0xAD, 0x02, 0x20, 0x85, 0x00, 0xAD, 0xFA, 0x3F, 0x85, 0x01, 0xAD, 0x16, 0x40, 0x85, 0x02});
    ProgramRun ports(SmallProgram(reads, {0x40}));
    ports.Start();
    XSFLIB_CHECK(ports.Ram()[0] == 0x80 && ports.Ram()[1] == 0x00 && ports.Ram()[2] == 0);
    XSFLIB_CHECK((ports.Writes() == std::vector<ApuWrite>{{std::nullopt, 0x4017, 0x40}}));

    // PHP pushes P without the bits 4 and 5: SEC, LDA #1, PHP, PLA, STA $30.
    std::vector<uint8_t> push = StoresAndNmi({});
    push.insert(push.end(), {0x38, 0xA9, 0x01, 0x08, 0x68, 0x85, 0x30});
    ProgramRun pushes(SmallProgram(push, {0x40}));
    pushes.Start();
    XSFLIB_CHECK(pushes.Ram()[0x30] == 0x05);

    // A cartridge doesn't have the Disk System's channel.
    ProgramRun no_channel(SmallProgram(StoresAndNmi({{0x4080, 0x20}, {0x4083, 0x01}}), {0x40}));
    no_channel.Start();
    no_channel.Tick();
    XSFLIB_CHECK(no_channel.Writes().empty() && !no_channel.Sounds());

    // A reset code can wait for a vertical blank, for its end and for another: BIT $2002 with BPL, BMI and BPL. An NMI
    // comes in a vertical blank: LDA $3FFA, STA $00, RTI.
    std::vector<uint8_t> waits = StoresAndNmi({});
    waits.insert(waits.end(),
                 {0x2C, 0x02, 0x20, 0x10, 0xFB, 0x2C, 0x02, 0x20, 0x30, 0xFB, 0x2C, 0x02, 0x20, 0x10, 0xFB});
    ProgramRun blanks(SmallProgram(waits, {0xAD, 0xFA, 0x3F, 0x85, 0x00, 0x40}));
    blanks.Start();
    for (int i = 0; i < 2; i++)
    {
        blanks.Tick();
        XSFLIB_CHECK(blanks.Ram()[0] == 0x80);
    }

    // The NMI's enable is the top bit of $2000, and of its copies up to $3FFF.
    ProgramRun copies(SmallProgram({0xA9, 0x80, 0x8D, 0xF8, 0x3F}, {0xE6, 0x05, 0x40}));
    copies.Start();
    const uint8_t before = copies.Ram()[5];
    copies.Tick();
    XSFLIB_CHECK(copies.Ram()[5] == static_cast<uint8_t>(before + 1));
}

void TestStatus()
{
    // A note of 5 ticks, with a handler that stores the APU's status: LDA $4015, STA $00, RTI. A tick's handler runs
    // before its clocks. The sixth handler is therefore the first to read 0.
    ProgramRun run(
        SmallProgram(StoresAndNmi({{0x4015, 0x0F}, {0x4000, 0x1F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x00}}),
                     {0xAD, 0x15, 0x40, 0x85, 0x00, 0x40}));
    run.Start();
    run.Tick();
    std::vector<uint8_t> statuses = {run.Ram()[0]};
    while (run.Ticks() < 7)
    {
        run.Tick();
        statuses.push_back(run.Ram()[0]);
    }

    XSFLIB_CHECK((statuses == std::vector<uint8_t>{1, 1, 1, 1, 1, 0, 0}));

    // The bits of the other channels: pulse 2, the triangle, the noise and the DMC.
    ProgramRun all(SmallProgram(StoresAndNmi({{0x4015, 0x0E},
                                              {0x4004, 0x1F},
                                              {0x4007, 0x08},
                                              {0x4008, 0x7F},
                                              {0x400B, 0x08},
                                              {0x400C, 0x1F},
                                              {0x400F, 0x08},
                                              {0x4010, 0x00},
                                              {0x4013, 0xFF},
                                              {0x4015, 0x1E}}),
                                {0xAD, 0x15, 0x40, 0x85, 0x00, 0x40}));
    all.Start();
    all.Tick();
    XSFLIB_CHECK(all.Ram()[0] == 0x1E);
}

// The state after the reset code `reset`.
std::vector<uint8_t> StateAtStart(const std::vector<uint8_t>& reset)
{
    ProgramRun run(SmallProgram(reset, {0x40}));
    run.Start();

    return run.State();
}

// A handler that reads the APU's status and leaves the RAM and the registers as they were: LDA $4015, LDA #0, RTI.
std::vector<uint8_t> ReadingHandler()
{
    return {0xAD, 0x15, 0x40, 0xA9, 0x00, 0x40};
}

// The state after the first tick of a reset code that makes `stores`. Each store is as long as another.
std::vector<uint8_t> StateAfter(Stores stores, const std::vector<uint8_t>& handler = ReadingHandler())
{
    ProgramRun run(SmallProgram(StoresAndNmi(stores), handler));
    run.Start();
    run.Tick();

    return run.State();
}

void TestState()
{
    // The CPU's registers: LDA #1, INX, INY, TXS and SEC, and the PC, by the place of the wait.
    XSFLIB_CHECK(StateAtStart({0xEA, 0xEA}) == StateAtStart({0x18, 0x18}));
    for (const std::vector<uint8_t>& code :
         {std::vector<uint8_t>{0xA9, 0x01}, {0xEA, 0xE8}, {0xEA, 0xC8}, {0xEA, 0x9A}, {0xEA, 0x38}, {0xEA}})
    {
        XSFLIB_CHECK(StateAtStart({0xEA, 0xEA}) != StateAtStart(code));
    }

    // The APU is part of the state once the program has read its status.
    const Stores noise = {{0x4015, 0x08}, {0x400C, 0x1F}, {0x400F, 0x08}};
    const Stores longer_noise = {{0x4015, 0x08}, {0x400C, 0x1F}, {0x400F, 0x00}};
    XSFLIB_CHECK(StateAfter(noise, {0x40}) == StateAfter(longer_noise, {0x40}));
    XSFLIB_CHECK(StateAfter(noise) != StateAfter(longer_noise));

    // What a channel's status depends on: whether the channel is on, its length counter, and the bit that halts it.
    const auto differ = [](Stores a, Stores b)
    {
        return StateAfter(a) != StateAfter(b);
    };
    XSFLIB_CHECK(!differ({{0x4015, 0x0F}, {0x4002, 0x00}}, {{0x4015, 0x0F}, {0x4002, 0x01}}));
    XSFLIB_CHECK(differ({{0x4015, 0x0F}}, {{0x4015, 0x07}}));
    for (const uint16_t channel : std::initializer_list<uint16_t>{0x4000, 0x4004, 0x4008, 0x400C})
    {
        const auto last = static_cast<uint16_t>(channel + 3);
        XSFLIB_CHECK(differ({{0x4015, 0x0F}, {last, 0x00}}, {{0x4015, 0x0F}, {last, 0x08}}));
        const uint8_t halt = channel == 0x4008 ? 0x80 : 0x20;
        XSFLIB_CHECK(differ({{channel, 0x00}}, {{channel, halt}}));
    }

    // The DMC: its rate, its loop, the length of the next sample, the bytes of the one that plays, and the cycles of
    // the byte that plays. A looping sample of 1 byte of 432 cycles has the cycles alone to tell its ticks apart.
    XSFLIB_CHECK(differ({{0x4010, 0x00}}, {{0x4010, 0x01}}));
    XSFLIB_CHECK(differ({{0x4010, 0x00}}, {{0x4010, 0x40}}));
    XSFLIB_CHECK(differ({{0x4013, 0x00}}, {{0x4013, 0x01}}));
    XSFLIB_CHECK(
        differ({{0x4013, 0x01}, {0x4015, 0x10}, {0x4013, 0x00}}, {{0x4013, 0x02}, {0x4015, 0x10}, {0x4013, 0x00}}));
    ProgramRun run(SmallProgram(StoresAndNmi({{0x4010, 0x4F}, {0x4015, 0x10}}), ReadingHandler()));
    run.Start();
    run.Tick();
    const std::vector<uint8_t> first = run.State();
    run.Tick();
    XSFLIB_CHECK(run.State() != first);
}

// Songs whose drivers keep their state outside the RAM.
void TestSongsOfOtherState()
{
    const auto inspect = [](std::initializer_list<uint8_t> driver)
    {
        std::vector<uint8_t> program = cart::Program();
        cart::PutCode(program, cart::kDriverBank, cart::kDriver, driver);

        return InspectSong(cart::GameOf(program), program, {cart::kMusic, 0x01}, {}, 10000);
    };

    // A driver that counts its ticks in X: CPX #0, and a note each 200 ticks with LDX #200. DEX, RTS. The note lasts 5
    // ticks, by its length counter.
    const SongTicks counting =
        inspect({0xE0, 0x00, 0xD0, 0x16, 0xA2, 0xC8, 0xA9, 0x1F, 0x8D, 0x00, 0x40, 0xA9, 0x08, 0x8D,
                 0x01, 0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0xA9, 0x00, 0x8D, 0x03, 0x40, 0xCA, 0x60});
    XSFLIB_CHECK(!counting.end && counting.loop_start == 1 && counting.loop_ticks == 200);

    // A driver that reads the APU's status and starts the next of 5 notes when the last has ended: LDA $4015, AND #1,
    // BNE to the RTS, LDA $11, CMP #5, BEQ to the RTS, INC $11 and the note. Each lasts 127 ticks.
    const SongTicks notes = inspect({0xAD, 0x15, 0x40, 0x29, 0x01, 0xD0, 0x1C, 0xA5, 0x11, 0xC9, 0x05, 0xF0,
                                     0x16, 0xE6, 0x11, 0xA9, 0x1F, 0x8D, 0x00, 0x40, 0xA9, 0x08, 0x8D, 0x01,
                                     0x40, 0xA9, 0xFD, 0x8D, 0x02, 0x40, 0xA9, 0x08, 0x8D, 0x03, 0x40, 0x60});
    XSFLIB_CHECK(notes.end == 5 * 127 && !notes.loop_start && !notes.loop_ticks);
}

// The channels' sounds, by the NESdev wiki's pages of the APU. A tick has 4 clocks of the envelopes and the linear
// counter and 2 of the length counters and the sweeps.
void TestPulses()
{
    // The length counters: 10 half frames are 5 ticks, 254 are 127, 2 are 1 and 30 are 15. The pulses 1 and 2.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x1F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x00}}) == 5);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x1F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 127);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 2}, {0x4004, 0x1F}, {0x4005, 0x08}, {0x4006, 0xFD}, {0x4007, 0x18}}) == 1);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 2}, {0x4004, 0x1F}, {0x4005, 0x08}, {0x4006, 0xFD}, {0x4007, 0xF8}}) == 15);

    // The table of the lengths, in half frames, by the top 5 bits of the channel's last register.
    constexpr std::array<uint32_t, 32> kHalfFrames = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                                      12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
    for (size_t i = 0; i < kHalfFrames.size(); i++)
    {
        const auto last = static_cast<uint8_t>(i << 3);
        const uint32_t ticks =
            SoundingTicks({{0x4015, 1}, {0x4000, 0x1F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, last}});
        XSFLIB_CHECK(ticks == kHalfFrames[i] / 2);
    }

    // A halted length counter. A channel that is off gets no length, and one that is turned off loses it.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x00}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 2}, {0x4000, 0x3F}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x00}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4002, 0xFD}, {0x4003, 0x00}, {0x4015, 0}}) == 0);

    XSFLIB_CHECK(SoundingTicks({{0x4015, 2}, {0x4004, 0x3F}, {0x4006, 0xFD}, {0x4007, 0x00}, {0x4015, 0}}) == 0);

    // The envelope: 15 at the first clock, then one step down at each (V + 1) clocks, down to 0. With V = 0, the 16th
    // clock gives 0, in the fourth tick. With V = 3, the 61st clock does. With V = 4, the 76th, in the 19th tick. With
    // the loop bit, the envelope starts again at 15.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x00}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 4);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x03}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 15);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x04}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 19);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x20}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x30}, {0x4001, 0x08}, {0x4002, 0xFD}, {0x4003, 0x08}}) == 0);

    // A period under 8 is silent. So is one whose sweep's target is over $7FF, with the sweep off and the shift 0: the
    // target is twice the period, or 0 with the negate bit.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x08}, {0x4002, 0x07}, {0x4003, 0x00}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x08}, {0x4002, 0x08}, {0x4003, 0x00}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x00}, {0x4002, 0x00}, {0x4003, 0x04}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x00}, {0x4002, 0xFF}, {0x4003, 0x03}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x08}, {0x4002, 0x00}, {0x4003, 0x04}}) == 600);

    // A sweep up by half at each half frame: $300, $480, $6C0. The next target is over $7FF, and the second tick is
    // silent. With a divider of 2 half frames, the period moves at the first half frame and at the third.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x81}, {0x4002, 0x00}, {0x4003, 0x03}}) == 1);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x91}, {0x4002, 0x00}, {0x4003, 0x03}}) == 2);

    // With the sweep off, the period stays, whatever the shift.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x01}, {0x4002, 0x00}, {0x4003, 0x03}}) == 600);

    // A write of the sweep's register starts its divider again. LDA #$B1, STA $4001, RTI in each tick: the divider of 4
    // half frames never ends, and the period stays at $480 after its first move.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0xB1}, {0x4002, 0x00}, {0x4003, 0x03}},
                               {0xA9, 0xB1, 0x8D, 0x01, 0x40, 0x40}) == 600);

    // A sweep down by half: $20, $10, 8 and 4 on pulse 2. It is silent under 8. Pulse 1 subtracts one more: $20,
    // $F and 7.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 2}, {0x4004, 0x3F}, {0x4005, 0x89}, {0x4006, 0x20}, {0x4007, 0x00}}) == 2);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 1}, {0x4000, 0x3F}, {0x4001, 0x89}, {0x4002, 0x20}, {0x4003, 0x00}}) == 1);
}

void TestOtherChannels()
{
    // The triangle: the linear counter's value at the first clock, then one less at each, or the length counter's end.
    // With the control bit, both stay.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0x04}, {0x400A, 0xFD}, {0x400B, 0x08}}) == 1);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0x05}, {0x400A, 0xFD}, {0x400B, 0x08}}) == 2);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0x7F}, {0x400A, 0xFD}, {0x400B, 0x00}}) == 5);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0xFF}, {0x400A, 0xFD}, {0x400B, 0x00}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0x00}, {0x400A, 0xFD}, {0x400B, 0x08}}) == 0);

    // The periods 0 and 1 are above what can be heard. The triangle without a length is silent, when the channel is off
    // at the write or is turned off after it.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0xFF}, {0x400A, 0x01}, {0x400B, 0x08}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0xFF}, {0x400A, 0x02}, {0x400B, 0x08}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 8}, {0x4008, 0xFF}, {0x400A, 0xFD}, {0x400B, 0x08}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x4008, 0xFF}, {0x400A, 0xFD}, {0x400B, 0x08}, {0x4015, 0}}) == 0);

    // The noise, with a length of 10 half frames and with an envelope.
    XSFLIB_CHECK(SoundingTicks({{0x4015, 8}, {0x400C, 0x1F}, {0x400E, 0x05}, {0x400F, 0x00}}) == 5);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 8}, {0x400C, 0x00}, {0x400E, 0x05}, {0x400F, 0x08}}) == 4);

    XSFLIB_CHECK(SoundingTicks({{0x4015, 4}, {0x400C, 0x3F}, {0x400E, 0x05}, {0x400F, 0x08}}) == 0);
    XSFLIB_CHECK(SoundingTicks({{0x4015, 8}, {0x400C, 0x3F}, {0x400E, 0x05}, {0x400F, 0x08}, {0x4015, 0}}) == 0);

    // The DMC, by its bytes at a frame of 29,780.5 cycles: 1 byte of 432 cycles, 257 bytes of 432 cycles (3.7 frames),
    // 4,081 bytes of 3,424 cycles (469.2 frames) and a sample that loops.
    XSFLIB_CHECK(SoundingTicks({{0x4010, 0x0F}, {0x4013, 0x00}, {0x4015, 0x10}}) == 1);
    XSFLIB_CHECK(SoundingTicks({{0x4010, 0x0F}, {0x4013, 0x10}, {0x4015, 0x10}}) == 4);
    XSFLIB_CHECK(SoundingTicks({{0x4010, 0x00}, {0x4013, 0xFF}, {0x4015, 0x10}}) == 470);
    XSFLIB_CHECK(SoundingTicks({{0x4010, 0x4F}, {0x4013, 0x00}, {0x4015, 0x10}}) == 600);
    XSFLIB_CHECK(SoundingTicks({{0x4010, 0x4F}, {0x4013, 0x00}, {0x4015, 0x10}, {0x4015, 0x00}}) == 0);

    // A sample starts with its first byte whole. 81 bytes of 432 cycles last 1.2 frames. With a handler that starts the
    // sample when it has ended, it starts at every other tick: LDA $4015, AND #$10, BNE to the RTI, LDA #$10, STA
    // $4015, INC $00, RTI.
    ProgramRun again(
        SmallProgram(StoresAndNmi({{0x4010, 0x0F}, {0x4013, 0x05}, {0x0000, 0x00}}),
                     {0xAD, 0x15, 0x40, 0x29, 0x10, 0xD0, 0x07, 0xA9, 0x10, 0x8D, 0x15, 0x40, 0xE6, 0x00, 0x40}));
    again.Start();
    while (again.Ticks() < 10)
    {
        again.Tick();
    }

    XSFLIB_CHECK(again.Ram()[0] == 5);

    // 17 bytes of 1,808 cycles last 1.03 frames. With a handler that stops and starts the sample at each tick, it never
    // ends: LDA $4015, STA $00, LDA #0, STA $4015, LDA #$10, STA $4015, RTI.
    ProgramRun stopped(
        SmallProgram(StoresAndNmi({{0x4010, 0x06}, {0x4013, 0x01}, {0x4015, 0x10}}),
                     {0xAD, 0x15, 0x40, 0x85, 0x00, 0xA9, 0x00, 0x8D, 0x15, 0x40, 0xA9, 0x10, 0x8D, 0x15, 0x40, 0x40}));
    stopped.Start();
    while (stopped.Ticks() < 10)
    {
        stopped.Tick();
        XSFLIB_CHECK(stopped.Ram()[0] == 0x10);
    }
}

} // namespace

int main()
{
    TestBuild();
    TestFirstBuild();
    TestOtherFirstCartridges();
    TestOtherCartridges();
    TestBoot();
    TestFirstBoot();
    TestGames();
    TestStates();
    TestZeldaII();
    TestSongRecords();
    TestPlayerPatch();
    TestRun();
    TestSongs();
    TestRunErrors();
    TestMapper();
    TestMemory();
    TestStatus();
    TestState();
    TestSongsOfOtherState();
    TestPulses();
    TestOtherChannels();

    return xsflib::testing::Summary("Classic NES Series");
}
