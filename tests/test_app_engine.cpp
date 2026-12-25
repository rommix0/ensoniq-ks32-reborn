// The JUCE-free engine (Plan 7, Task 2): the machine through the resampler at the host rate, MIDI
// with block offsets (A3), GUI events (A4), the panel snapshot (A5, A6) and the RAM hand-off.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "app/engine.h"
#include "app/spsc_ring.h"
#include "check.h"
#include "ks32_firmware.h"
#include "player/resampler.h"

using namespace ens;
using ens::app::Engine;
using ens::app::Event;

namespace {

constexpr int kBlock = 480;  // 10 ms at 48 000 Hz

std::unique_ptr<Engine> makeEngine() {
    ks32::RomSet roms;
    if (!readKs32Roms(roms)) {
        std::printf("  skip: ROMs not found\n");
        return nullptr;
    }
    std::string err;
    auto e = Engine::create(roms, err);
    if (!e) {
        std::printf("  FAIL: ROMs present but rejected: %s\n", err.c_str());
        ++ens_test::failures();
        return nullptr;
    }
    e->prepare(48000, kBlock);
    return e;
}

// Renders ms of 10 ms blocks; the output is appended to out (left channel) when given.
void renderMs(Engine& e, int ms, std::vector<float>* out = nullptr) {
    float l[kBlock], r[kBlock];
    for (int b = 0; b < ms / 10; ++b) {
        e.render(l, r, kBlock);
        if (out) out->insert(out->end(), l, l + kBlock);
    }
}

std::unique_ptr<Engine> bootedEngine() {
    auto e = makeEngine();
    if (e) renderMs(*e, 3300);
    return e;
}

std::string shown(const ks32::PanelState& p) { return rowText(p, 0) + rowText(p, 1); }

int firstNonZero(const std::vector<float>& v) {
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i] != 0.0f) return static_cast<int>(i);
    return -1;
}

// A sysex of n bytes under the non-commercial id 7D, which the OS ignores.
std::vector<uint8_t> privateSysex(size_t n) {
    std::vector<uint8_t> sx(n, 0x00);
    sx[0] = 0xF0;
    sx[1] = 0x7D;
    sx.back() = 0xF7;
    return sx;
}

Event button(ks32::Button b, bool down) {
    return {Event::Kind::Button, static_cast<uint8_t>(b), down, 0};
}

}  // namespace

TEST(spsc_ring_fifo_and_full) {
    app::SpscRing<int, 4> q;
    for (int i = 0; i < 4; ++i) CHECK(q.push(i));
    CHECK(!q.push(4));
    for (int i = 0; i < 4; ++i) {
        int v = -1;
        CHECK(q.pop(v));
        CHECK_EQ(v, i);
    }
    int v;
    CHECK(!q.pop(v));
}

TEST(engine_create_rejects_wrong_rom_size) {
    ks32::RomSet roms;
    if (!readKs32Roms(roms)) {
        std::printf("  skip: ROMs not found\n");
        return;
    }
    roms.osUpper.pop_back();
    std::string err;
    CHECK(Engine::create(roms, err) == nullptr);
    CHECK(err.find("OS upper") != std::string::npos);
}

TEST(engine_matches_machine_and_resampler) {
    auto e = makeEngine();
    if (!e) return;
    auto m = loadKs32();
    if (!m) return;
    player::Resampler rs(ks32::kWavRate, 48000, 2);
    std::vector<float> ref;
    ref.reserve(2 * 48100);
    while (ref.size() < 2 * 48000) {
        int16_t s[2];
        m->runFrame(s[0], s[1]);
        rs.process(s, 1, ref);
    }
    float l[kBlock], r[kBlock];
    int bad = 0;
    for (int f = 0; f < 48000; f += kBlock) {
        e->render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i)
            if (l[i] != ref[2 * (f + i)] || r[i] != ref[2 * (f + i) + 1]) ++bad;
    }
    CHECK_EQ(bad, 0);
}

TEST(engine_render_larger_than_prepared_block) {
    auto a = makeEngine();
    if (!a) return;
    auto b = makeEngine();
    std::vector<float> al(2000), ar(2000), bl(2000), br(2000);
    int bad = 0;
    for (int n = 0; n < 50; ++n) {  // 2 s, past the start of the boot's sound
        a->render(al.data(), ar.data(), 2000);
        for (int k = 0; k < 4; ++k) b->render(bl.data() + 500 * k, br.data() + 500 * k, 500);
        if (al != bl || ar != br) ++bad;
    }
    CHECK_EQ(bad, 0);
}

TEST(engine_boot_snapshot) {
    auto e = makeEngine();
    if (!e) return;
    renderMs(*e, 3000);
    CHECK(!e->snapshot().booted);
    renderMs(*e, 300);
    const app::Snapshot s = e->snapshot();
    CHECK(s.booted);
    std::printf("  display: [%s]\n", shown(s.panel).c_str());
    CHECK(rowText(s.panel, 0) == "ROM   00        ");
    CHECK(rowText(s.panel, 1) == " KS Grand Piano ");
    CHECK(s.panel.leds[8] == ks32::Led::On);  // Select Sound
}

// DECISION A3: a byte at offset 479 enters about 479 output frames later than one at offset 0.
TEST(engine_midi_offset_places_note) {
    auto a = bootedEngine();
    if (!a) return;
    auto b = bootedEngine();
    const uint8_t on[] = {0x90, 0x3C, 0x64};
    a->midi(0, on, 3);
    b->midi(479, on, 3);
    std::vector<float> oa, ob;
    renderMs(*a, 500, &oa);
    renderMs(*b, 500, &ob);
    const int fa = firstNonZero(oa), fb = firstNonZero(ob);
    std::printf("  first sound: %d and %d\n", fa, fb);
    CHECK(fa >= 0 && fb >= 0);
    CHECK(fb - fa >= 400 && fb - fa <= 560);
}

TEST(engine_chord_reaches_version_screen) {
    auto e = bootedEngine();
    if (!e) return;
    const Event steps[] = {
        button(ks32::Button::EditSeqPreset, true), button(ks32::Button::EditSeqPreset, false),
        button(ks32::Button::Bank9, true),         button(ks32::Button::Screen1, true),
        button(ks32::Button::Screen1, false),      button(ks32::Button::Bank9, false),
    };
    for (const Event& ev : steps) {
        CHECK(e->post(ev));
        renderMs(*e, 100);
    }
    const std::string s = shown(e->snapshot().panel);
    std::printf("  display: [%s]\n", s.c_str());
    CHECK(s.find("3.01") != std::string::npos);
}

// DECISION A3: a sysex longer than the DUART's wire queue (1024) is held and fed as the wire drains: none is
// dropped, and a note-on after it plays once the wire has carried it (3000 bytes at 3125 bytes/s, about 1 s).
TEST(engine_long_sysex_is_not_dropped) {
    auto e = bootedEngine();
    if (!e) return;
    const auto sx = privateSysex(3000);
    e->midi(0, sx.data(), static_cast<int>(sx.size()));
    const uint8_t on[] = {0x90, 0x3C, 0x64};
    e->midi(0, on, 3);
    std::vector<float> out;
    renderMs(*e, 800, &out);
    CHECK(firstNonZero(out) < 0);  // still on the wire
    renderMs(*e, 1000, &out);
    std::printf("  dropped: %u, first sound at %d\n", e->snapshot().midiDropped, firstNonZero(out));
    CHECK_EQ(e->snapshot().midiDropped, 0u);
    CHECK(firstNonZero(out) >= 0);
}

// DECISION A3: bytes beyond the engine's held store (kMidiHeld) are dropped and counted.
TEST(engine_midi_overflow_is_counted) {
    auto e = bootedEngine();
    if (!e) return;
    std::vector<uint8_t> flood(Engine::kMidiHeld + 100, 0x00);
    flood[0] = 0xF0;
    e->midi(0, flood.data(), static_cast<int>(flood.size()));
    renderMs(*e, 10);
    CHECK_EQ(e->snapshot().midiDropped, 100u);
}

// A full event queue at once: the panel link takes only whole events, and the rest wait.
TEST(engine_posts_never_split_a_panel_event) {
    auto e = bootedEngine();
    if (!e) return;
    for (int i = 0; i < 256; ++i) CHECK(e->post({Event::Kind::Key, 60, i % 2 == 0, 100}));
    CHECK(!e->post({Event::Kind::Key, 60, false, 100}));
    renderMs(*e, 1000);
    CHECK_EQ(e->machine().panelDropped(), 0u);
    CHECK_EQ(e->machine().duart().rxDropped(ks32::kPanelChannel), 0u);
    CHECK(e->snapshot().midiOutBytes > 0);  // the keys played: the firmware sends them on MIDI out
}

TEST(engine_ram_handoff) {
    auto e = makeEngine();
    if (!e) return;
    renderMs(*e, 100);
    std::vector<uint8_t> v;
    CHECK(!e->takeRam(v));
    e->requestRam();
    renderMs(*e, 10);
    CHECK(e->takeRam(v));
    CHECK(v == e->machine().ramImage());
    CHECK(!e->takeRam(v));
}

// ---- Plan 8, Task 2: the current sound, the requested sound, analogs, the note mask (A15, A16, A19).

namespace {
void press(Engine& e, ks32::Button b) {  // 100 ms held, 300 ms apart (as Task 1's runs)
    e.post(button(b, true));
    renderMs(e, 100);
    e.post(button(b, false));
    renderMs(e, 200);
}
void midiBytes(Engine& e, std::initializer_list<uint8_t> v) {
    const std::vector<uint8_t> b(v);
    e.midi(0, b.data(), static_cast<int>(b.size()));
}
// setProgram before every block, for ms.
void renderWanting(Engine& e, int n, int ms) {
    for (int i = 0; i < ms / 10; ++i) {
        e.setProgram(n);
        renderMs(e, 10);
    }
}
std::vector<uint8_t> selectOf(const app::Snapshot& s) { return {s.select.begin(), s.select.begin() + s.selectLen}; }
}  // namespace

TEST(engine_tracks_boot_as_program_zero) {
    auto e = makeEngine();
    if (!e) return;
    renderMs(*e, 3000);
    CHECK_EQ(e->snapshot().program, -1);
    renderMs(*e, 300);
    const app::Snapshot s = e->snapshot();
    CHECK_EQ(s.program, 0);
    CHECK_EQ(s.programsSent, 0u);
    CHECK_EQ(s.selectLen, 0);
}

TEST(engine_tracks_panel_pick) {
    auto e = bootedEngine();
    if (!e) return;
    press(*e, ks32::Button::UpYes);
    press(*e, ks32::Button::UpYes);
    renderMs(*e, 200);
    const app::Snapshot s = e->snapshot();
    CHECK_EQ(s.program, 2);
    CHECK(selectOf(s) == (std::vector<uint8_t>{0xC0, 0x02}));
}

TEST(engine_tracks_midi_in_program) {
    auto e = bootedEngine();
    if (!e) return;
    midiBytes(*e, {0xC0, 0x05});
    renderMs(*e, 500);
    const app::Snapshot s = e->snapshot();
    CHECK_EQ(s.program, 5);
    CHECK(shown(s.panel).find("ROM   05") != std::string::npos);
    CHECK_EQ(s.programsSent, 0u);
}

TEST(engine_restores_program_after_warm_boot) {
    auto a = bootedEngine();
    if (!a) return;
    midiBytes(*a, {0xC0, 0x37});
    renderMs(*a, 500);
    const std::vector<uint8_t> ram = a->machine().ramImage();
    auto b = makeEngine();
    std::string err;
    CHECK(b->loadRam(ram, err));
    renderWanting(*b, 55, 3300 + 500);
    const app::Snapshot s = b->snapshot();
    CHECK(rowText(s.panel, 0).find("ROM   55") != std::string::npos);
    CHECK_EQ(s.program, 55);
    CHECK_EQ(s.programsSent, 1u);
}

TEST(engine_panel_pick_is_not_undone) {
    auto e = bootedEngine();
    if (!e) return;
    renderWanting(*e, 0, 100);
    press(*e, ks32::Button::UpYes);
    CHECK_EQ(e->snapshot().program, 1);
    renderWanting(*e, 0, 500);
    CHECK_EQ(e->snapshot().program, 1);
    CHECK_EQ(e->snapshot().programsSent, 0u);
    renderWanting(*e, 1, 100);
    CHECK_EQ(e->snapshot().programsSent, 0u);
    renderWanting(*e, 7, 500);
    const app::Snapshot s = e->snapshot();
    CHECK_EQ(s.programsSent, 1u);
    CHECK(rowText(s.panel, 0).find("ROM   07") != std::string::npos);
    CHECK_EQ(s.program, 7);
}

// DECISION A15: a program the host asks for while a sysex crosses MIDI in waits for the sysex's end, so it never
// cuts into it, and goes out then.
TEST(engine_select_waits_for_sysex_end) {
    auto e = bootedEngine();
    if (!e) return;
    renderMs(*e, 200);
    const uint32_t sent = e->snapshot().programsSent;
    const auto sx = privateSysex(3000);
    e->midi(0, sx.data(), static_cast<int>(sx.size()));
    renderMs(*e, 10);  // 1024 bytes on the wire, the rest held
    e->setProgram(5);
    renderMs(*e, 100);
    CHECK_EQ(e->snapshot().programsSent, sent);  // waits: the sysex is still on its way
    renderMs(*e, 1500);                          // 3000 bytes at 3125 a second
    CHECK_EQ(e->snapshot().programsSent, sent + 1);
    CHECK_EQ(e->snapshot().program, 5);
    // A sysex that never ends (no F7) holds it only while its bytes are on their way.
    e->midi(0, sx.data(), 100);
    renderMs(*e, 10);
    e->setProgram(6);
    renderMs(*e, 300);
    CHECK_EQ(e->snapshot().programsSent, sent + 2);
}

// A18: programSeq counts tracked changes (panel, MIDI in), not the engine's own sends; adoptProgram never sends.
TEST(engine_program_seq_and_adopt) {
    auto e = bootedEngine();
    if (!e) return;
    const uint32_t s0 = e->snapshot().programSeq;
    press(*e, ks32::Button::UpYes);
    renderMs(*e, 100);
    midiBytes(*e, {0xC0, 0x05});
    renderMs(*e, 200);
    CHECK_EQ(e->snapshot().programSeq, s0 + 2);
    for (int i = 0; i < 10; ++i) {
        e->adoptProgram(9);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->snapshot().programsSent, 0u);
    CHECK_EQ(e->snapshot().program, 5);
    renderWanting(*e, 7, 200);  // a real send
    const app::Snapshot s = e->snapshot();
    CHECK_EQ(s.programsSent, 1u);
    CHECK_EQ(s.program, 7);
    CHECK_EQ(s.programSeq, s0 + 2);
}

// Task 1's kinds that come back: the selection's tracked bytes, replayed with setSelect after a warm boot.
// Plays the panel steps on a fresh engine, takes the tracked select and the RAM, and replays on another.
static void roundTrip(const std::vector<ks32::Button>& steps, const std::vector<uint8_t>& expectSelect,
                      const char* shownRow0, int program) {
    auto a = bootedEngine();
    if (!a) return;
    for (const auto b : steps) press(*a, b);
    renderMs(*a, 300);
    const app::Snapshot sa = a->snapshot();
    std::printf("  tracked:");
    for (const uint8_t b : selectOf(sa)) std::printf(" %02X", b);
    std::printf("  display: [%s]\n", shown(sa.panel).c_str());
    CHECK(selectOf(sa) == expectSelect);
    CHECK(rowText(sa.panel, 0).find(shownRow0) != std::string::npos);
    CHECK_EQ(sa.program, program);
    const std::vector<uint8_t> ram = a->machine().ramImage();
    auto b = makeEngine();
    std::string err;
    CHECK(b->loadRam(ram, err));
    b->setSelect(sa.select.data(), sa.selectLen);
    renderWanting(*b, program, 3300 + 500);
    const app::Snapshot sb = b->snapshot();
    std::printf("  restored: [%s]\n", shown(sb.panel).c_str());
    CHECK(rowText(sb.panel, 0).find(shownRow0) != std::string::npos);
    CHECK_EQ(sb.program, program);
    CHECK_EQ(sb.programsSent, 1u);
    CHECK(selectOf(sb) == expectSelect);
}

TEST(engine_restores_task1_kinds) {
    // INT 34: BankSet, Bank 3, Screen 4.
    roundTrip({ks32::Button::BankSet, ks32::Button::Bank3, ks32::Button::Screen4},
              {0xB0, 0x00, 0x00, 0x20, 0x00, 0xC0, 0x22}, "INT   34", 34);
    // A ROM sound picked after BankSet and back to ROM: the bank LSB 1 comes before the C0.
    roundTrip({ks32::Button::BankSet, ks32::Button::BankSet, ks32::Button::Bank5, ks32::Button::Screen5},
              {0xB0, 0x00, 0x00, 0x20, 0x01, 0xC0, 0x37}, "ROM   55", 55);
    // INT 00: the boot leaves the machine on program 0 (ROM 00), so the select is sent although the
    // program number already matches.
    roundTrip({ks32::Button::BankSet, ks32::Button::Bank0, ks32::Button::Screen0},
              {0xB0, 0x00, 0x00, 0x20, 0x00, 0xC0, 0x00}, "INT   00", 0);
}

TEST(engine_analog_waits_for_boot) {
    auto e = makeEngine();
    if (!e) return;
    for (int i = 0; i < 100; ++i) {
        e->setAnalog(ks32::Analog::PitchWheel, 0x100);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->machine().analog(ks32::Analog::PitchWheel), 0x200);
    for (int i = 0; i < 230; ++i) {
        e->setAnalog(ks32::Analog::PitchWheel, 0x100);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->machine().analog(ks32::Analog::PitchWheel), 0x100);
}

TEST(engine_note_mask) {
    auto e = bootedEngine();
    if (!e) return;
    auto notes = [&] { renderMs(*e, 10); return e->snapshot().notes; };
    midiBytes(*e, {0x90, 0x3C, 0x64});
    CHECK_EQ(notes()[0], uint64_t{1} << 60);
    midiBytes(*e, {0x94, 0x40, 0x64});
    CHECK_EQ(notes()[1], uint64_t{1});
    midiBytes(*e, {0x80, 0x3C, 0x00});
    CHECK_EQ(notes()[0], uint64_t{0});
    midiBytes(*e, {0x94, 0x40, 0x00});
    CHECK_EQ(notes()[1], uint64_t{0});
    midiBytes(*e, {0x90, 0x3C, 0x64});
    renderMs(*e, 10);
    midiBytes(*e, {0xB0, 0x7B, 0x00});
    const auto n = notes();
    CHECK(n[0] == 0 && n[1] == 0);
}

TEST(engine_load_ram_resets_analogs) {
    auto e = bootedEngine();
    if (!e) return;
    for (int i = 0; i < 10; ++i) {
        e->setAnalog(ks32::Analog::PitchWheel, 0x100);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->machine().analog(ks32::Analog::PitchWheel), 0x100);
    const std::vector<uint8_t> ram = e->machine().ramImage();
    std::string err;
    CHECK(e->loadRam(ram, err));
    for (int i = 0; i < 100; ++i) {
        e->setAnalog(ks32::Analog::PitchWheel, 0x100);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->machine().analog(ks32::Analog::PitchWheel), 0x200);
    for (int i = 0; i < 230; ++i) {
        e->setAnalog(ks32::Analog::PitchWheel, 0x100);
        renderMs(*e, 10);
    }
    CHECK_EQ(e->machine().analog(ks32::Analog::PitchWheel), 0x100);
}

TEST(engine_set_select_ignores_bad_bytes) {
    auto a = bootedEngine();
    if (!a) return;
    const std::vector<uint8_t> ram = a->machine().ramImage();
    auto b = makeEngine();
    std::string err;
    CHECK(b->loadRam(ram, err));
    const uint8_t bad[] = {0x90, 0x3C, 0x64, 0xC0, 0x05};
    b->setSelect(bad, 5);
    renderWanting(*b, 5, 3300 + 500);
    const app::Snapshot s = b->snapshot();
    CHECK_EQ(s.programsSent, 1u);
    CHECK(rowText(s.panel, 0).find("ROM   05") != std::string::npos);
    CHECK(s.notes[0] == 0 && s.notes[1] == 0);
    CHECK(selectOf(s) == (std::vector<uint8_t>{0xC0, 0x05}));
}

namespace {

struct OutMsg {
    int offset;
    std::vector<uint8_t> bytes;
};
void collectOut(void* ctx, int offset, const uint8_t* d, int n) {
    static_cast<std::vector<OutMsg>*>(ctx)->push_back({offset, {d, d + n}});
}

// System/MIDI, Screen 8: "System Excl= OFF" on a new memory; Up turns it on.
void sysexOn(Engine& e) {
    press(e, ks32::Button::SystemMidi);
    press(e, ks32::Button::Screen8);
    press(e, ks32::Button::UpYes);
    CHECK(shown(e.snapshot().panel).find("System Excl= ON") != std::string::npos);
}

// The sysex the OS sends for "all programs" (message type 02), nybblized: found by sending each type and
// watching MIDI out (docs/ks32-hardware-interface.md, "MIDI out").
constexpr uint8_t kAskPrograms[] = {0xF0, 0x0F, 0x06, 0x00, 0x00, 0x00, 0x00, 0x02, 0xF7};
constexpr size_t kProgramsDump = 32647;

}  // namespace

// DECISION A24: MIDI out reaches the host as whole messages, in order, inside the block.
TEST(engine_midi_out_whole_messages) {
    auto e = makeEngine();
    if (!e) return;
    std::vector<OutMsg> out;
    e->setMidiOut(collectOut, &out);
    renderMs(*e, 3300);
    // The boot sends its controllers under running status: each comes out with its own status byte.
    CHECK(!out.empty());
    bool whole = true, program = false;
    for (const auto& m : out) {
        whole &= m.bytes[0] >= 0x80 && m.offset >= 0 && m.offset < kBlock;
        whole &= m.bytes.size() == ((m.bytes[0] & 0xE0) == 0xC0 ? 2u : 3u);
        program |= m.bytes == std::vector<uint8_t>{0xC0, 0x00};
    }
    CHECK(whole && program);

    out.clear();
    CHECK(e->post({Event::Kind::Key, 60, true, 100}));
    renderMs(*e, 100);
    CHECK(e->post({Event::Kind::Key, 60, false, 100}));
    renderMs(*e, 100);
    bool on = false, off = false;
    for (const auto& m : out) {
        const bool note = m.bytes.size() == 3 && m.bytes[1] == 60;
        on |= note && (m.bytes[0] & 0xF0) == 0x90 && m.bytes[2] > 0;
        off |= note && ((m.bytes[0] & 0xF0) == 0x80 || ((m.bytes[0] & 0xF0) == 0x90 && m.bytes[2] == 0));
    }
    CHECK(on && off);

    press(*e, ks32::Button::SelectSound);
    out.clear();
    press(*e, ks32::Button::Play);  // DECISION A14: MIDI Start, a real-time byte
    bool start = false;
    for (const auto& m : out) start |= m.bytes == std::vector<uint8_t>{0xFA};
    CHECK(start);
    press(*e, ks32::Button::StopContinue);

    // Identity Request (MIDI 1.0 universal sysex), answered once System Excl is on.
    sysexOn(*e);
    out.clear();
    const uint8_t ask[] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};
    e->midi(0, ask, 6);
    renderMs(*e, 500);
    const std::vector<uint8_t> reply = {0xF0, 0x7E, 0x00, 0x06, 0x02, 0x0F, 0x06, 0x00,
                                        0x00, 0x00, 0x00, 0x00, 0x03, 0x01, 0xF7};
    CHECK_EQ(out.size(), size_t{1});
    CHECK(!out.empty() && out[0].bytes == reply);
}

// DECISION A2, A3, A24: MIDI out is drained as the machine runs, so one host block far longer than the DUART's 256
// characters (82 ms) loses none of a dump; and the dump goes back in as one message in one block, none dropped.
TEST(engine_program_dump_out_and_in) {
    auto e = bootedEngine();
    if (!e) return;
    sysexOn(*e);
    std::vector<OutMsg> out;
    e->setMidiOut(collectOut, &out);
    constexpr int kLong = 12 * 48000;  // 12 s in one call: 32 647 characters take 10.4 s
    e->prepare(48000, kLong);
    std::vector<float> l(kLong), r(kLong);
    e->midi(0, kAskPrograms, sizeof kAskPrograms);
    e->render(l.data(), r.data(), kLong);
    CHECK_EQ(e->machine().duart().txDropped(ks32::kMidiChannel), 0u);
    CHECK_EQ(out.size(), size_t{1});
    if (out.size() != 1) return;
    const auto dump = out[0].bytes;
    std::printf("  dump: %zu bytes, ending at output frame %d\n", dump.size(), out[0].offset);
    CHECK_EQ(dump.size(), kProgramsDump);
    CHECK(dump.front() == 0xF0 && dump.back() == 0xF7);
    CHECK(out[0].offset > 10 * 48000);  // where the wire ended it, not the block's start

    out.clear();
    e->midi(0, dump.data(), static_cast<int>(dump.size()));
    e->render(l.data(), r.data(), kLong);
    const app::Snapshot s = e->snapshot();
    std::printf("  after sending it back: [%s], %zu messages out\n", shown(s.panel).c_str(), out.size());
    CHECK_EQ(s.midiDropped, 0u);
    CHECK_EQ(e->machine().duart().overruns(ks32::kMidiChannel), 0u);
    CHECK(shown(s.panel).find("error") == std::string::npos);
}

// A host with no rate yet (0 or NaN): silent, no crash.
TEST(engine_prepare_without_a_rate_is_silent) {
    auto e = makeEngine();
    if (!e) return;
    for (const double rate : {0.0, std::nan("")}) {
        e->prepare(rate, kBlock);
        std::vector<float> l(kBlock, 1.0f), r(kBlock, 1.0f);
        e->render(l.data(), r.data(), kBlock);
        CHECK(firstNonZero(l) < 0 && firstNonZero(r) < 0);
    }
}
