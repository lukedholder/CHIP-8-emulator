#include <catch2/catch_test_macros.hpp>

#include "chip8.hpp"
#include "disasm.hpp"

#include <vector>

namespace {

// Build a machine loaded with a program at 0x200
Chip8 machineWith(std::vector<uint8_t> program, Quirks q = Quirks::chip8()) {
    Chip8 chip8(q);
    chip8.loadROM(program.data(), program.size());
    return chip8;
}

} // namespace

TEST_CASE("FX33 splits a byte into decimal digits") {
    // 6A89 = V10 = 137 ; A400 = I = 0x400 ; FA33 = BCD of V10
    auto chip8 = machineWith({0x6A, 0x89, 0xA4, 0x00, 0xFA, 0x33});
    chip8.cycle();
    chip8.cycle();
    chip8.cycle();

    CHECK(chip8.peek(0x400) == 1);
    CHECK(chip8.peek(0x401) == 3);
    CHECK(chip8.peek(0x402) == 7);
}

TEST_CASE("8XY4 wraps and sets the carry flag") {
    // V0 = 200 ; V1 = 100 ; V0 += V1
    auto chip8 = machineWith({0x60, 0xC8, 0x61, 0x64, 0x80, 0x14});
    chip8.cycle();
    chip8.cycle();
    chip8.cycle();

    CHECK(chip8.reg(0) == 44);
    CHECK(chip8.reg(0xF) == 1);
}

TEST_CASE("8XY5 clears VF on borrow and sets it otherwise") {
    SECTION("borrow") {
        auto chip8 = machineWith({0x60, 0x0A, 0x61, 0x14, 0x80, 0x15});
        chip8.cycle();
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.reg(0) == 246);   // 10 - 20 wraps
        CHECK(chip8.reg(0xF) == 0);
    }
    SECTION("no borrow") {
        auto chip8 = machineWith({0x60, 0x14, 0x61, 0x0A, 0x80, 0x15});
        chip8.cycle();
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.reg(0) == 10);
        CHECK(chip8.reg(0xF) == 1);
    }
}

TEST_CASE("the flag write wins when VF is the destination") {
    // VF = 200 ; V1 = 100 ; VF += V1  → VF holds the carry, not the sum
    auto chip8 = machineWith({0x6F, 0xC8, 0x61, 0x64, 0x8F, 0x14});
    chip8.cycle();
    chip8.cycle();
    chip8.cycle();

    CHECK(chip8.reg(0xF) == 1);
}

TEST_CASE("FX29 points I at the font glyph for a digit") {
    auto chip8 = machineWith({0x60, 0x07, 0xF0, 0x29});
    chip8.cycle();
    chip8.cycle();

    CHECK(chip8.indexRegister() == Chip8::FONTSET_START_ADDRESS + 7 * 5);
}

TEST_CASE("2NNN and 00EE round-trip through the stack") {
    // 2204 = call 0x204 ; (0x202 unused) ; 00EE = return
    auto chip8 = machineWith({0x22, 0x04, 0x00, 0x00, 0x00, 0xEE});

    chip8.cycle();
    CHECK(chip8.programCounter() == 0x204);
    CHECK(chip8.stackPointer() == 1);

    chip8.cycle();
    CHECK(chip8.programCounter() == 0x202);
    CHECK(chip8.stackPointer() == 0);
}

TEST_CASE("FX55 stores an inclusive register range") {
    // V0=1 V1=2 V2=3 ; I=0x400 ; F255 stores V0..V2
    auto chip8 = machineWith({0x60, 0x01, 0x61, 0x02, 0x62, 0x03,
                              0xA4, 0x00, 0xF2, 0x55});
    for (int i = 0; i < 5; ++i) {
        chip8.cycle();
    }

    CHECK(chip8.peek(0x400) == 1);
    CHECK(chip8.peek(0x401) == 2);
    CHECK(chip8.peek(0x402) == 3);   // inclusive — V2 must be stored
}

TEST_CASE("the load/store quirk controls whether I advances") {
    const std::vector<uint8_t> program{0xA4, 0x00, 0xF2, 0x55};

    SECTION("COSMAC: I advances by X+1") {
        auto chip8 = machineWith(program, Quirks::chip8());
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.indexRegister() == 0x403);
    }
    SECTION("SUPER-CHIP: I is unchanged") {
        auto chip8 = machineWith(program, Quirks::superChip());
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.indexRegister() == 0x400);
    }
}

TEST_CASE("disassembler produces standard mnemonics") {
    CHECK(disassemble(0x00E0) == "CLS");
    CHECK(disassemble(0xA22A) == "LD    I, 22A");
    CHECK(disassemble(0xD01F) == "DRW   V0, V1, F");
    CHECK(disassemble(0x8124) == "ADD   V1, V2");
    CHECK(disassemble(0xFFFF) == "DW    FFFF");
}

TEST_CASE("the shift quirk applies to 8XY6 and 8XYE alike") {
    // V0 = 0x10 (VX) ; V1 = 0x81 (VY) ; then shift V0 using V1
    const std::vector<uint8_t> setup{0x60, 0x10, 0x61, 0x81};
    auto with = [&](uint8_t lo) {
        std::vector<uint8_t> program = setup;
        program.push_back(0x80);
        program.push_back(lo);
        return program;
    };

    SECTION("COSMAC: 8XY6 shifts VY right") {
        auto chip8 = machineWith(with(0x16), Quirks::chip8());
        chip8.cycle(); chip8.cycle(); chip8.cycle();
        CHECK(chip8.reg(0) == 0x40);
        CHECK(chip8.reg(0xF) == 1);
    }
    SECTION("COSMAC: 8XYE shifts VY left") {
        auto chip8 = machineWith(with(0x1E), Quirks::chip8());
        chip8.cycle(); chip8.cycle(); chip8.cycle();
        CHECK(chip8.reg(0) == 0x02);
        CHECK(chip8.reg(0xF) == 1);
    }
    SECTION("SUPER-CHIP: 8XY6 shifts VX right") {
        auto chip8 = machineWith(with(0x16), Quirks::superChip());
        chip8.cycle(); chip8.cycle(); chip8.cycle();
        CHECK(chip8.reg(0) == 0x08);
        CHECK(chip8.reg(0xF) == 0);
    }
    SECTION("SUPER-CHIP: 8XYE shifts VX left") {
        auto chip8 = machineWith(with(0x1E), Quirks::superChip());
        chip8.cycle(); chip8.cycle(); chip8.cycle();
        CHECK(chip8.reg(0) == 0x20);
        CHECK(chip8.reg(0xF) == 0);
    }
}

TEST_CASE("the load/store quirk applies to FX65 as well as FX55") {
    const std::vector<uint8_t> program{0xA4, 0x00, 0xF2, 0x65};

    SECTION("COSMAC: I advances by X+1") {
        auto chip8 = machineWith(program, Quirks::chip8());
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.indexRegister() == 0x403);
    }
    SECTION("SUPER-CHIP: I is unchanged") {
        auto chip8 = machineWith(program, Quirks::superChip());
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.indexRegister() == 0x400);
    }
}

TEST_CASE("FX0A completes when the key is released, not when pressed") {
    auto chip8 = machineWith({0xF5, 0x0A});

    chip8.cycle();
    CHECK(chip8.programCounter() == 0x200);     // no key yet: still waiting

    chip8.keypadState()[0x7] = 1;
    chip8.cycle();
    CHECK(chip8.programCounter() == 0x200);     // held down: still waiting

    chip8.keypadState()[0x7] = 0;
    chip8.cycle();
    CHECK(chip8.programCounter() == 0x202);     // released: done
    CHECK(chip8.reg(5) == 0x7);
}

TEST_CASE("the display-wait quirk allows one draw per frame") {
    // D001 draws a 1-row sprite ; 602A sets V0 = 0x2A
    const std::vector<uint8_t> program{0xD0, 0x01, 0x60, 0x2A};

    SECTION("COSMAC: execution halts until the next 60 Hz tick") {
        auto chip8 = machineWith(program, Quirks::chip8());
        chip8.cycle();              // draw
        chip8.cycle();              // blocked by the display wait
        CHECK(chip8.reg(0) == 0);
        chip8.tickTimers();         // vertical blank
        chip8.cycle();
        CHECK(chip8.reg(0) == 0x2A);
    }
    SECTION("SUPER-CHIP: no wait") {
        auto chip8 = machineWith(program, Quirks::superChip());
        chip8.cycle();
        chip8.cycle();
        CHECK(chip8.reg(0) == 0x2A);
    }
    SECTION("the debugger can step past a pending wait") {
        auto chip8 = machineWith(program, Quirks::chip8());
        chip8.cycle();
        chip8.endDisplayWait();
        chip8.cycle();
        CHECK(chip8.reg(0) == 0x2A);
    }
}