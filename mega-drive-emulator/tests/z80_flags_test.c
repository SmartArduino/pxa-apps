/* Verify the PicoDrive Z80 arithmetic and register mapping. GPL-2.0-or-later. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include "cpu/cz80/cz80.h"

enum { ADD, ADC, SUB, SBC, CP };

static void check_arithmetic(void)
{
    cz80_struc cpu;
    uint8_t code[1u << CZ80_FETCH_SFT] = {0};
    static const uint8_t opcodes[] = {0xc6, 0xce, 0xd6, 0xde, 0xfe};
    Cz80_Init(&cpu);
    Cz80_Set_Fetch(&cpu, 0, sizeof(code) - 1, (FPTR)code);
    for (unsigned op = 0; op < sizeof(opcodes); ++op) {
        const bool subtract = op >= SUB;
        code[0] = opcodes[op];
        for (int a = 0; a < 256; ++a) {
            for (int operand = 0; operand < 256; ++operand) {
                code[1] = (uint8_t)operand;
                for (int carry = 0; carry < 2; ++carry) {
                    int c = op == ADC || op == SBC ? carry : 0;
                    int result = subtract ? a - operand - c : a + operand + c;
                    int low = subtract ? (a & 15) - (operand & 15) - c
                                       : (a & 15) + (operand & 15) + c;
                    int sa = (a ^ 128) - 128, so = (operand ^ 128) - 128;
                    int signed_result = subtract ? sa - so - c : sa + so + c;
                    unsigned value = (uint8_t)result;
                    unsigned flags = value & CZ80_SF;
                    flags |= (op == CP ? (unsigned)operand : value) & (CZ80_YF | CZ80_XF);
                    if (value == 0) flags |= CZ80_ZF;
                    if (low < 0 || low > 15) flags |= CZ80_HF;
                    if (signed_result < -128 || signed_result > 127) flags |= CZ80_VF;
                    if (result < 0 || result > 255) flags |= CZ80_CF;
                    if (subtract) flags |= CZ80_NF;
                    Cz80_Set_Reg(&cpu, CZ80_PC, 0);
                    Cz80_Set_Reg(&cpu, CZ80_FA, (carry << 8) | a);
                    assert(Cz80_Exec(&cpu, 7) == 7);
                    assert(Cz80_Get_Reg(&cpu, CZ80_FA) == ((flags << 8) | (op == CP ? (unsigned)a : value)));
                    assert(Cz80_Get_Reg(&cpu, CZ80_PC) == 2);
                }
            }
        }
    }
}

static void check_registers(void)
{
    cz80_struc cpu;
    uint8_t code[1u << CZ80_FETCH_SFT] = {
        0x06, 0x01, 0x0e, 0x02, 0x16, 0x03, 0x1e, 0x04,
        0x26, 0x05, 0x2e, 0x06, 0x3e, 0x07,
    };
    Cz80_Init(&cpu);
    Cz80_Set_Fetch(&cpu, 0, sizeof(code) - 1, (FPTR)code);
    Cz80_Reset(&cpu);
    assert(Cz80_Exec(&cpu, 49) == 49);
    assert(Cz80_Get_Reg(&cpu, CZ80_PC) == 14);
    assert(Cz80_Get_Reg(&cpu, CZ80_BC) == 0x0102);
    assert(Cz80_Get_Reg(&cpu, CZ80_DE) == 0x0304);
    assert(Cz80_Get_Reg(&cpu, CZ80_HL) == 0x0506);
    assert(Cz80_Get_Reg(&cpu, CZ80_FA) == 0x0007);
}

int main(void)
{
    check_registers();
    check_arithmetic();
    return 0;
}
