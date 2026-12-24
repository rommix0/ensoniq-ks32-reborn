#include "app/engine.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace ens::app {

namespace {
// DECISION A6: booted once the engine has run kBootMs of emulated time since power-on.
constexpr uint64_t kBootFrames = static_cast<uint64_t>(ks32::kBootMs) * ks32::kWavRate / 1000;
}  // namespace

std::unique_ptr<Engine> Engine::create(const ks32::RomSet& roms, std::string& err) {
    auto m = ks32::Machine::create(roms, err);
    if (!m) return nullptr;
    return std::unique_ptr<Engine>(new Engine(std::move(m)));
}

Engine::Engine(std::unique_ptr<ks32::Machine> m) : m_(std::move(m)), outSysex_(kMidiHeld), ram_(m_->ramImage().size()) {}

void Engine::prepare(double outRate, int maxBlock) {
    if (!(outRate > 0)) {  // a host with no rate (0 before setup, or NaN): unprepared, so silent (render)
        rs_.reset();
        return;
    }
    outRate_ = outRate;
    maxBlock_ = std::max(1, maxBlock);
    rs_ = std::make_unique<player::Resampler>(ks32::kWavRate, outRate, 2);
    // The machine is fed one frame at a time, so out_ never holds more than a piece plus the
    // frames one input frame completes: reserved here, appending never reallocates.
    const auto perFrame = static_cast<size_t>(std::ceil(outRate / ks32::kWavRate)) + 1;
    out_.clear();
    out_.reserve(2 * (static_cast<size_t>(maxBlock_) + perFrame));
}

bool Engine::loadRam(const std::vector<uint8_t>& img, std::string& err) {
    if (!m_->loadRamImage(img, err)) return false;
    frames_ = 0;  // a power cycle: the boot starts again
    midiHeld_.clear();  // and the bytes still on the way are lost with it
    runHead_ = runCount_ = 0;
    inParse_ = outParse_ = MidiParse{};
    outSysexLen_ = 0;
    commonLen_ = commonNeed_ = 0;
    booted_ = false;
    requested_ = current_ = -1;
    dirty_ = bootSelect_ = false;
    channel_ = 0;
    bankSeen_ = false;
    bankMsb_ = bankLsb_ = 0;
    selectLen_ = setSelLen_ = 0;
    setSelProgram_ = -1;
    notes_ = {};
    wantSet_ = {};
    // The machine keeps its analog inputs over a power cycle (K11); a boot must see the rest values (A16).
    for (size_t i = 0; i < wantAnalog_.size(); ++i) m_->setAnalog(static_cast<ks32::Analog>(i), ks32::kAnalogRest[i]);
    return true;
}

// DECISION A15: the engine tracks the program and bank on MIDI out and MIDI in after the boot, and
// sends the requested sound into MIDI in once, after the boot, if the machine is not already on it.
bool Engine::MidiParse::feed(uint8_t b) {
    if (b >= 0xF8) return false;  // real-time: running status stays
    if (b >= 0x80) {
        n = 0;
        sysex = b == 0xF0;
        status = b >= 0xF0 ? 0 : b;  // system messages end running status
        open = b < 0xF0 || sysex;
        return false;
    }
    if (sysex || status == 0) return false;
    d[n++] = b;
    open = n < ((status & 0xE0) == 0xC0 ? 1 : 2);
    if (open) return false;
    n = 0;
    return true;
}

void Engine::track(const MidiParse& p, bool fromIn) {
    const uint8_t type = p.status & 0xF0;
    if (fromIn) {  // DECISION A19: the mask follows note on/off on any channel; all notes off clears it
        auto& w = notes_[p.d[0] >> 6];
        const uint64_t bit = uint64_t{1} << (p.d[0] & 63);
        if (type == 0x90 && p.d[1] != 0) w |= bit;
        else if (type == 0x80 || type == 0x90) w &= ~bit;
        else if (type == 0xB0 && (p.d[0] == 0x7B || p.d[0] == 0x78)) notes_ = {};
    }
    if (!booted_) return;
    if (type == 0xB0 && (p.d[0] == 0x00 || p.d[0] == 0x20)) {
        (p.d[0] == 0 ? bankMsb_ : bankLsb_) = p.d[1];
        bankSeen_ = true;
    } else if (type == 0xC0) {
        current_ = p.d[0];
        if (!sending_) ++programSeq_;  // DECISION A18: a sound the host asked for is not a change to follow
        channel_ = p.status & 0x0F;
        uint8_t n = 0;
        if (bankSeen_) {
            const uint8_t bank[] = {static_cast<uint8_t>(0xB0 | channel_), 0x00, bankMsb_, 0x20, bankLsb_};
            for (const uint8_t b : bank) select_[n++] = b;
        }
        select_[n++] = p.status;  // the status byte, also when the firmware sent the data alone
        select_[n++] = p.d[0];
        selectLen_ = n;
    }
}

// The bytes come from saved state, so only `Bn 00 xx 20 yy` (a bank select; each pair may repeat the
// `Bn`) and one final `Cn pp`, all on one channel and at most 8 bytes, are taken; anything else is
// ignored and a bare `Cn pp` is sent.
void Engine::setSelect(const uint8_t* bytes, int len) {
    setSelLen_ = 0;
    setSelProgram_ = -1;
    if (len < 2 || len > static_cast<int>(setSel_.size())) return;
    if ((bytes[0] & 0xF0) != 0xB0 && (bytes[0] & 0xF0) != 0xC0) return;  // it starts with its status
    const uint8_t ch = bytes[0] & 0x0F;
    int i = 0;
    while (len - i > 2) {
        if (bytes[i] == (0xB0 | ch)) ++i;
        if (len - i <= 2 || (bytes[i] != 0x00 && bytes[i] != 0x20) || bytes[i + 1] >= 0x80) return;
        i += 2;
    }
    if (len - i != 2 || bytes[i] != (0xC0 | ch) || bytes[i + 1] >= 0x80) return;
    for (int k = 0; k < len; ++k) setSel_[static_cast<size_t>(k)] = bytes[k];
    setSelLen_ = static_cast<uint8_t>(len);
    setSelProgram_ = bytes[len - 1];
}

void Engine::setProgram(int n) {
    n = std::clamp(n, 0, 127);
    if (n != requested_) {  // DECISION A15: only a changed request is sent; panel picks stay
        requested_ = n;
        dirty_ = true;
    }
}

// DECISION A18: a value the host parameter followed from the snapshot is taken as the request without
// a send, so a stale follow never sends a sound back.
void Engine::adoptProgram(int n) { requested_ = std::clamp(n, 0, 127); }

// DECISION A16: an analog set by the host is held and applied at a block start once booted, so the
// boot's own reads see the rest values (A6); only the inputs the host has set are touched.
void Engine::setAnalog(ks32::Analog a, uint16_t raw) {
    const auto i = static_cast<size_t>(a);
    if (i >= wantAnalog_.size()) return;
    wantAnalog_[i] = raw & 0x3FF;
    wantSet_[i] = true;
}

void Engine::sendSelect(const uint8_t* b, int n) {
    MidiParse p;  // the bytes go into the machine and through the tracker, as if sent from outside
    sending_ = true;
    for (int i = 0; i < n; ++i) {
        m_->midiIn(b[i]);
        if (p.feed(b[i])) track(p, false);
    }
    sending_ = false;
}

void Engine::blockStart() {
    if (!booted_ && frames_ >= kBootFrames) {
        booted_ = bootSelect_ = true;
        current_ = 0;  // OS v3.01 powers on to ROM 00 (Plan 6)
        dirty_ = true;
    }
    if (!booted_) return;
    if (dirty_) {
        // DECISION A15: at the boot's end the restored select goes out once when it selects the request,
        // even for program 0: the boot leaves ROM 00, and INT 00 differs from it only in its bank.
        const bool restore = setSelLen_ > 0 && setSelProgram_ == requested_;
        const bool send = requested_ >= 0 && (requested_ != current_ || (bootSelect_ && restore));
        // DECISION A15: the select goes on the wire ahead of the bytes still held (A3), so only between two
        // messages there, never inside a sysex or a split message, and with room for it; otherwise it waits. A
        // message left open with nothing more on its way (a sysex with no F7) does not hold it.
        const size_t len = restore ? static_cast<size_t>(setSelLen_) : 2;
        const bool wait = (inParse_.open && midiWaiting() > 0) ||
                          m_->duart().rxQueued(ks32::kMidiChannel) + len > duart::Duart::kRxQueue;
        if (send && !wait) {
            if (restore) {
                sendSelect(setSel_.data(), setSelLen_);
            } else {
                const uint8_t bare[] = {static_cast<uint8_t>(0xC0 | channel_), static_cast<uint8_t>(requested_)};
                sendSelect(bare, 2);
            }
            current_ = requested_;
            ++programsSent_;
        }
        if (!send || !wait) dirty_ = bootSelect_ = false;
    }
    for (size_t i = 0; i < wantAnalog_.size(); ++i) {
        const auto a = static_cast<ks32::Analog>(i);
        if (wantSet_[i] && m_->analog(a) != wantAnalog_[i]) m_->setAnalog(a, wantAnalog_[i]);
    }
}

ks32::Machine& Engine::machine() { return *m_; }

// DECISION A4: the queue holds 256 events; they are applied at the start of the next block, in
// post order.
bool Engine::post(const Event& e) { return events_.push(e); }

Snapshot Engine::snapshot() const {
    std::lock_guard<std::mutex> lock(snapMu_);
    return snap_;
}

void Engine::requestRam() { ramWanted_.store(true, std::memory_order_release); }

bool Engine::takeRam(std::vector<uint8_t>& out) {
    if (!ramReady_.load(std::memory_order_acquire)) return false;
    out.assign(ram_.begin(), ram_.end());
    ramReady_.store(false, std::memory_order_release);
    return true;
}

// DECISION A3: a byte at offset o enters before machine frame floor(o * 29762 / outRate) of the block, or
// later, once the DUART's wire queue (A1) has room for it, so a long sysex crosses blocks at the wire's pace as
// a MIDI cable would carry it. The engine holds kMidiHeld bytes in kMidiRuns runs; the rest are dropped and counted.
void Engine::midi(int offset, const uint8_t* data, int size) {
    if (size <= 0) return;
    const uint64_t at =
        frames_ + (offset > 0 ? static_cast<uint64_t>(offset * static_cast<double>(ks32::kWavRate) / outRate_) : 0);
    MidiRun* last = runCount_ ? &runs_[(runHead_ + runCount_ - 1) % kMidiRuns] : nullptr;
    const bool join = last && last->frame == at;
    if (!join && runCount_ == kMidiRuns) {
        storeDropped_ += static_cast<uint32_t>(size);
        return;
    }
    const auto n = static_cast<uint32_t>(std::min(static_cast<size_t>(size), kMidiHeld - midiHeld_.size()));
    for (uint32_t i = 0; i < n; ++i) midiHeld_.push(data[i]);
    storeDropped_ += static_cast<uint32_t>(size) - n;
    if (n == 0) return;
    if (join) last->left += n;
    else runs_[(runHead_ + runCount_++) % kMidiRuns] = {at, n};
}

void Engine::apply(const Event& e) {
    switch (e.kind) {
        case Event::Kind::Button:
            m_->button(static_cast<ks32::Button>(e.id), e.down);
            break;
        case Event::Kind::Key:
            m_->key(e.id, e.down, static_cast<uint8_t>(std::min<uint16_t>(e.value, 127)));
            break;
        case Event::Kind::Analog:
            if (e.id < std::size(ks32::kAnalogRest)) {
                m_->setAnalog(static_cast<ks32::Analog>(e.id), e.value);
                wantAnalog_[e.id] = e.value & 0x3FF;  // so a block start does not undo it (A16)
                wantSet_[e.id] = true;
            }
            break;
    }
}

void Engine::feedMidi(uint64_t upTo) {
    const auto& d = m_->duart();
    while (runCount_ && runs_[runHead_].frame <= upTo && d.rxQueued(ks32::kMidiChannel) < duart::Duart::kRxQueue) {
        uint8_t b = 0;
        midiHeld_.pop(b);
        m_->midiIn(b);
        if (inParse_.feed(b)) track(inParse_, true);
        if (--runs_[runHead_].left == 0) {
            runHead_ = (runHead_ + 1) % kMidiRuns;
            --runCount_;
        }
    }
}

void Engine::emitMidi(const uint8_t* d, int n) {
    if (outFn_) outFn_(outCtx_, outAt_, d, n);
}

// DECISION A24: MIDI out as whole messages. A status byte ends a sysex in progress without F7 (dropped) and
// a system common message; a sysex longer than kMidiHeld is dropped.
void Engine::midiOutByte(uint8_t b) {
    if (b >= 0xF8) {  // real-time: alone, anywhere
        emitMidi(&b, 1);
        return;
    }
    if (outParse_.feed(b)) {
        track(outParse_, false);
        const uint8_t m[3] = {outParse_.status, outParse_.d[0], outParse_.d[1]};
        emitMidi(m, (outParse_.status & 0xE0) == 0xC0 ? 2 : 3);
        return;
    }
    if (b >= 0x80) {
        if (b == 0xF7 && outSysexLen_ > 0 && outSysexLen_ < outSysex_.size()) {
            outSysex_[outSysexLen_++] = b;
            emitMidi(outSysex_.data(), static_cast<int>(outSysexLen_));
        }
        outSysexLen_ = 0;
        commonLen_ = commonNeed_ = 0;
        if (b == 0xF0) {
            outSysex_[0] = b;
            outSysexLen_ = 1;
        } else if (b >= 0xF1 && b <= 0xF3) {
            common_[0] = b;
            commonLen_ = 1;
            commonNeed_ = b == 0xF2 ? 3 : 2;
        } else if (b == 0xF6) {
            emitMidi(&b, 1);
        }
        return;
    }
    if (outSysexLen_ > 0) {  // past the store the length stays at its size and the F7 drops it
        if (outSysexLen_ < outSysex_.size()) outSysex_[outSysexLen_++] = b;
    } else if (commonNeed_ > 0) {
        common_[commonLen_++] = b;
        if (commonLen_ == commonNeed_) {
            emitMidi(common_, commonLen_);
            commonLen_ = commonNeed_ = 0;
        }
    }
}

void Engine::render(float* l, float* r, int frames) {
    if (!rs_) {  // not prepared
        std::fill_n(l, std::max(0, frames), 0.0f);
        std::fill_n(r, std::max(0, frames), 0.0f);
        return;
    }
    // DECISION A4: a button or key goes on the panel link only when it has room for both bytes,
    // so an event is never split; the rest wait for the next block, in order.
    for (;;) {
        if (!holding_ && !events_.pop(held_)) break;
        holding_ = true;
        if (held_.kind != Event::Kind::Analog && m_->panelRoom() < 2) break;
        apply(held_);
        holding_ = false;
    }
    blockStart();
    outFrames_ = frames;
    for (int done = 0; done < frames;) {
        const int n = std::min(frames - done, maxBlock_);
        outBase_ = done;
        renderPiece(l + done, r + done, n);
        done += n;
    }
    feedMidi(UINT64_MAX);  // bytes due after the frames this block ran; any the wire has no room for stay held
    // DECISION A5: published under try_lock; the block is skipped when the GUI holds the lock.
    if (snapMu_.try_lock()) {
        snap_.panel = m_->panel();
        snap_.booted = frames_ >= kBootFrames;
        snap_.frames = frames_;
        snap_.midiDropped = storeDropped_ + m_->duart().rxDropped(ks32::kMidiChannel);
        snap_.midiOutBytes = midiOut_;
        snap_.program = static_cast<int16_t>(current_);
        snap_.select = select_;
        snap_.selectLen = selectLen_;
        snap_.notes = notes_;
        snap_.programsSent = programsSent_;
        snap_.programSeq = programSeq_;
        snapMu_.unlock();
    }
    // The acquire on ramReady_ pairs with takeRam's release, so its reads of ram_ end before this
    // copy; the exchange takes the request first, so one made during the copy is kept.
    if (!ramReady_.load(std::memory_order_acquire) && ramWanted_.exchange(false, std::memory_order_acquire)) {
        std::copy(m_->ramImage().begin(), m_->ramImage().end(), ram_.begin());
        ramReady_.store(true, std::memory_order_release);
    }
}

void Engine::renderPiece(float* l, float* r, int frames) {
    const auto want = 2 * static_cast<size_t>(frames);
    while (out_.size() < want) {
        feedMidi(frames_);
        int16_t s[2];
        m_->runFrame(s[0], s[1]);
        ++frames_;
        // DECISION A2: MIDI out is drained every machine frame and counted (the DUART's 256 characters are 82 ms of
        // line, shorter than a long host block); DECISION A24: and handed out whole, at the output frame reached.
        outAt_ = std::clamp(outBase_ + static_cast<int>(out_.size() / 2), 0, std::max(0, outFrames_ - 1));
        for (uint8_t b; m_->popMidiOut(b);) {
            ++midiOut_;
            midiOutByte(b);
        }
        rs_->process(s, 1, out_);
    }
    for (int i = 0; i < frames; ++i) {
        l[i] = out_[2 * static_cast<size_t>(i)];
        r[i] = out_[2 * static_cast<size_t>(i) + 1];
    }
    out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(want));  // the leftover stays
}

}  // namespace ens::app
