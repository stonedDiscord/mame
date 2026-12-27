// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Texas Instruments TMS370 instruction decoding

    Shared by the CPU core and the disassembler.  See the TMS370 Microcontroller
    Family User's Guide (SPNU127), chapter 16 and appendix F.
*/
#ifndef MAME_CPU_TMS370_370OPS_H
#define MAME_CPU_TMS370_370OPS_H

#pragma once

#include <iterator>
#include <utility>

namespace tms370 {

enum mode
{
	AM_NONE, AM_ACC, AM_BREG, AM_REG, AM_PORT, AM_IMM, AM_DIRECT, AM_INDEXED,
	AM_INDIRECT, AM_STACK, AM_STATUS, AM_PAIR, AM_WORD, AM_WORD_B, AM_OFFSET, AM_TRAP
};

enum operation
{
	OP_ADC, OP_ADD, OP_AND, OP_BR, OP_BTJO, OP_BTJZ, OP_CALL, OP_CALLR,
	OP_CLR, OP_CMP, OP_COMPL, OP_DAC, OP_DEC, OP_LDST, OP_DIV, OP_DJNZ,
	OP_DSB, OP_IDLE, OP_ILLEGAL, OP_INC, OP_INCW, OP_INV, OP_JC, OP_JG,
	OP_JGE, OP_JHS, OP_JL, OP_JLE, OP_JLO, OP_JMP, OP_JMPL, OP_JN,
	OP_JNC, OP_JNV, OP_JNZ, OP_JP, OP_JPZ, OP_JV, OP_JZ, OP_LDSP,
	OP_MOV, OP_MOVW, OP_MPY, OP_NOP, OP_OR, OP_POP, OP_PUSH, OP_RL,
	OP_RLC, OP_RR, OP_RRC, OP_RTI, OP_RTS, OP_SBB, OP_SETC, OP_STSP,
	OP_SUB, OP_SWAP, OP_TRAP, OP_TST, OP_XCHB, OP_XOR
};

struct instruction
{
	operation op;
	const char *name;
	mode src;
	mode dst;
	int cycles;
};

// Cycle counts exclude the two extra cycles for a taken jump.
// The time for DIV depends on the operands (55 to 63 cycles), the documented average is used.
inline constexpr instruction DECODE[] =
{
	// 00
	{ OP_JMP,     "jmp",     AM_NONE,     AM_NONE,   5 },
	{ OP_JN,      "jn",      AM_NONE,     AM_NONE,   5 },
	{ OP_JZ,      "jz",      AM_NONE,     AM_NONE,   5 },
	{ OP_JC,      "jc",      AM_NONE,     AM_NONE,   5 },
	{ OP_JP,      "jp",      AM_NONE,     AM_NONE,   5 },
	{ OP_JPZ,     "jpz",     AM_NONE,     AM_NONE,   5 },
	{ OP_JNZ,     "jnz",     AM_NONE,     AM_NONE,   5 },
	{ OP_JNC,     "jnc",     AM_NONE,     AM_NONE,   5 },
	{ OP_JV,      "jv",      AM_NONE,     AM_NONE,   5 },
	{ OP_JL,      "jl",      AM_NONE,     AM_NONE,   5 },
	{ OP_JLE,     "jle",     AM_NONE,     AM_NONE,   5 },
	{ OP_JHS,     "jhs",     AM_NONE,     AM_NONE,   5 },
	{ OP_JNV,     "jnv",     AM_NONE,     AM_NONE,   5 },
	{ OP_JGE,     "jge",     AM_NONE,     AM_NONE,   5 },
	{ OP_JG,      "jg",      AM_NONE,     AM_NONE,   5 },
	{ OP_JLO,     "jlo",     AM_NONE,     AM_NONE,   5 },
	// 10
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_REG,      AM_ACC,    7 },
	{ OP_AND,     "and",     AM_REG,      AM_ACC,    7 },
	{ OP_OR,      "or",      AM_REG,      AM_ACC,    7 },
	{ OP_XOR,     "xor",     AM_REG,      AM_ACC,    7 },
	{ OP_BTJO,    "btjo",    AM_REG,      AM_ACC,    9 },
	{ OP_BTJZ,    "btjz",    AM_REG,      AM_ACC,    9 },
	{ OP_ADD,     "add",     AM_REG,      AM_ACC,    7 },
	{ OP_ADC,     "adc",     AM_REG,      AM_ACC,    7 },
	{ OP_SUB,     "sub",     AM_REG,      AM_ACC,    7 },
	{ OP_SBB,     "sbb",     AM_REG,      AM_ACC,    7 },
	{ OP_MPY,     "mpy",     AM_REG,      AM_ACC,   46 },
	{ OP_CMP,     "cmp",     AM_REG,      AM_ACC,    7 },
	{ OP_DAC,     "dac",     AM_REG,      AM_ACC,    9 },
	{ OP_DSB,     "dsb",     AM_REG,      AM_ACC,    9 },
	// 20
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_PORT,   8 },
	{ OP_MOV,     "mov",     AM_IMM,      AM_ACC,    6 },
	{ OP_AND,     "and",     AM_IMM,      AM_ACC,    6 },
	{ OP_OR,      "or",      AM_IMM,      AM_ACC,    6 },
	{ OP_XOR,     "xor",     AM_IMM,      AM_ACC,    6 },
	{ OP_BTJO,    "btjo",    AM_IMM,      AM_ACC,    8 },
	{ OP_BTJZ,    "btjz",    AM_IMM,      AM_ACC,    8 },
	{ OP_ADD,     "add",     AM_IMM,      AM_ACC,    6 },
	{ OP_ADC,     "adc",     AM_IMM,      AM_ACC,    6 },
	{ OP_SUB,     "sub",     AM_IMM,      AM_ACC,    6 },
	{ OP_SBB,     "sbb",     AM_IMM,      AM_ACC,    6 },
	{ OP_MPY,     "mpy",     AM_IMM,      AM_ACC,   45 },
	{ OP_CMP,     "cmp",     AM_IMM,      AM_ACC,    6 },
	{ OP_DAC,     "dac",     AM_IMM,      AM_ACC,    8 },
	{ OP_DSB,     "dsb",     AM_IMM,      AM_ACC,    8 },
	// 30
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_REG,      AM_BREG,   7 },
	{ OP_AND,     "and",     AM_REG,      AM_BREG,   7 },
	{ OP_OR,      "or",      AM_REG,      AM_BREG,   7 },
	{ OP_XOR,     "xor",     AM_REG,      AM_BREG,   7 },
	{ OP_BTJO,    "btjo",    AM_REG,      AM_BREG,   9 },
	{ OP_BTJZ,    "btjz",    AM_REG,      AM_BREG,   9 },
	{ OP_ADD,     "add",     AM_REG,      AM_BREG,   7 },
	{ OP_ADC,     "adc",     AM_REG,      AM_BREG,   7 },
	{ OP_SUB,     "sub",     AM_REG,      AM_BREG,   7 },
	{ OP_SBB,     "sbb",     AM_REG,      AM_BREG,   7 },
	{ OP_MPY,     "mpy",     AM_REG,      AM_BREG,  46 },
	{ OP_CMP,     "cmp",     AM_REG,      AM_BREG,   7 },
	{ OP_DAC,     "dac",     AM_REG,      AM_BREG,   9 },
	{ OP_DSB,     "dsb",     AM_REG,      AM_BREG,   9 },
	// 40
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_REG,      AM_REG,    9 },
	{ OP_AND,     "and",     AM_REG,      AM_REG,    9 },
	{ OP_OR,      "or",      AM_REG,      AM_REG,    9 },
	{ OP_XOR,     "xor",     AM_REG,      AM_REG,    9 },
	{ OP_BTJO,    "btjo",    AM_REG,      AM_REG,   11 },
	{ OP_BTJZ,    "btjz",    AM_REG,      AM_REG,   11 },
	{ OP_ADD,     "add",     AM_REG,      AM_REG,    9 },
	{ OP_ADC,     "adc",     AM_REG,      AM_REG,    9 },
	{ OP_SUB,     "sub",     AM_REG,      AM_REG,    9 },
	{ OP_SBB,     "sbb",     AM_REG,      AM_REG,    9 },
	{ OP_MPY,     "mpy",     AM_REG,      AM_REG,   48 },
	{ OP_CMP,     "cmp",     AM_REG,      AM_REG,    9 },
	{ OP_DAC,     "dac",     AM_REG,      AM_REG,   11 },
	{ OP_DSB,     "dsb",     AM_REG,      AM_REG,   11 },
	// 50
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_BREG,     AM_PORT,   8 },
	{ OP_MOV,     "mov",     AM_IMM,      AM_BREG,   6 },
	{ OP_AND,     "and",     AM_IMM,      AM_BREG,   6 },
	{ OP_OR,      "or",      AM_IMM,      AM_BREG,   6 },
	{ OP_XOR,     "xor",     AM_IMM,      AM_BREG,   6 },
	{ OP_BTJO,    "btjo",    AM_IMM,      AM_BREG,   8 },
	{ OP_BTJZ,    "btjz",    AM_IMM,      AM_BREG,   8 },
	{ OP_ADD,     "add",     AM_IMM,      AM_BREG,   6 },
	{ OP_ADC,     "adc",     AM_IMM,      AM_BREG,   6 },
	{ OP_SUB,     "sub",     AM_IMM,      AM_BREG,   6 },
	{ OP_SBB,     "sbb",     AM_IMM,      AM_BREG,   6 },
	{ OP_MPY,     "mpy",     AM_IMM,      AM_BREG,  45 },
	{ OP_CMP,     "cmp",     AM_IMM,      AM_BREG,   6 },
	{ OP_DAC,     "dac",     AM_IMM,      AM_BREG,   8 },
	{ OP_DSB,     "dsb",     AM_IMM,      AM_BREG,   8 },
	// 60
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_BREG,     AM_ACC,    8 },
	{ OP_AND,     "and",     AM_BREG,     AM_ACC,    8 },
	{ OP_OR,      "or",      AM_BREG,     AM_ACC,    8 },
	{ OP_XOR,     "xor",     AM_BREG,     AM_ACC,    8 },
	{ OP_BTJO,    "btjo",    AM_BREG,     AM_ACC,   10 },
	{ OP_BTJZ,    "btjz",    AM_BREG,     AM_ACC,   10 },
	{ OP_ADD,     "add",     AM_BREG,     AM_ACC,    8 },
	{ OP_ADC,     "adc",     AM_BREG,     AM_ACC,    8 },
	{ OP_SUB,     "sub",     AM_BREG,     AM_ACC,    8 },
	{ OP_SBB,     "sbb",     AM_BREG,     AM_ACC,    8 },
	{ OP_MPY,     "mpy",     AM_BREG,     AM_ACC,   47 },
	{ OP_CMP,     "cmp",     AM_BREG,     AM_ACC,    8 },
	{ OP_DAC,     "dac",     AM_BREG,     AM_ACC,   10 },
	{ OP_DSB,     "dsb",     AM_BREG,     AM_ACC,   10 },
	// 70
	{ OP_INCW,    "incw",    AM_IMM,      AM_PAIR,  11 },
	{ OP_MOV,     "mov",     AM_REG,      AM_PORT,  10 },
	{ OP_MOV,     "mov",     AM_IMM,      AM_REG,    8 },
	{ OP_AND,     "and",     AM_IMM,      AM_REG,    8 },
	{ OP_OR,      "or",      AM_IMM,      AM_REG,    8 },
	{ OP_XOR,     "xor",     AM_IMM,      AM_REG,    8 },
	{ OP_BTJO,    "btjo",    AM_IMM,      AM_REG,   10 },
	{ OP_BTJZ,    "btjz",    AM_IMM,      AM_REG,   10 },
	{ OP_ADD,     "add",     AM_IMM,      AM_REG,    8 },
	{ OP_ADC,     "adc",     AM_IMM,      AM_REG,    8 },
	{ OP_SUB,     "sub",     AM_IMM,      AM_REG,    8 },
	{ OP_SBB,     "sbb",     AM_IMM,      AM_REG,    8 },
	{ OP_MPY,     "mpy",     AM_IMM,      AM_REG,   47 },
	{ OP_CMP,     "cmp",     AM_IMM,      AM_REG,    8 },
	{ OP_DAC,     "dac",     AM_IMM,      AM_REG,   10 },
	{ OP_DSB,     "dsb",     AM_IMM,      AM_REG,   10 },
	// 80
	{ OP_MOV,     "mov",     AM_PORT,     AM_ACC,    8 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_AND,     "and",     AM_ACC,      AM_PORT,   9 },
	{ OP_OR,      "or",      AM_ACC,      AM_PORT,   9 },
	{ OP_XOR,     "xor",     AM_ACC,      AM_PORT,   9 },
	{ OP_BTJO,    "btjo",    AM_ACC,      AM_PORT,  10 },
	{ OP_BTJZ,    "btjz",    AM_ACC,      AM_PORT,  10 },
	{ OP_MOVW,    "movw",    AM_WORD,     AM_PAIR,  13 },
	{ OP_JMPL,    "jmpl",    AM_DIRECT,   AM_NONE,   9 },
	{ OP_MOV,     "mov",     AM_DIRECT,   AM_ACC,   10 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_DIRECT,10 },
	{ OP_BR,      "br",      AM_DIRECT,   AM_NONE,   9 },
	{ OP_CMP,     "cmp",     AM_DIRECT,   AM_ACC,   11 },
	{ OP_CALL,    "call",    AM_DIRECT,   AM_NONE,  13 },
	{ OP_CALLR,   "callr",   AM_DIRECT,   AM_NONE,  15 },
	// 90
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_PORT,     AM_BREG,   8 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_AND,     "and",     AM_BREG,     AM_PORT,   9 },
	{ OP_OR,      "or",      AM_BREG,     AM_PORT,   9 },
	{ OP_XOR,     "xor",     AM_BREG,     AM_PORT,   9 },
	{ OP_BTJO,    "btjo",    AM_BREG,     AM_PORT,  10 },
	{ OP_BTJZ,    "btjz",    AM_BREG,     AM_PORT,  10 },
	{ OP_MOVW,    "movw",    AM_PAIR,     AM_PAIR,  12 },
	{ OP_JMPL,    "jmpl",    AM_INDIRECT, AM_NONE,   8 },
	{ OP_MOV,     "mov",     AM_INDIRECT, AM_ACC,    9 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_INDIRECT, 9 },
	{ OP_BR,      "br",      AM_INDIRECT, AM_NONE,   8 },
	{ OP_CMP,     "cmp",     AM_INDIRECT, AM_ACC,   10 },
	{ OP_CALL,    "call",    AM_INDIRECT, AM_NONE,  12 },
	{ OP_CALLR,   "callr",   AM_INDIRECT, AM_NONE,  14 },
	// a0
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_MOV,     "mov",     AM_PORT,     AM_REG,   10 },
	{ OP_AND,     "and",     AM_IMM,      AM_PORT,  10 },
	{ OP_OR,      "or",      AM_IMM,      AM_PORT,  10 },
	{ OP_XOR,     "xor",     AM_IMM,      AM_PORT,  10 },
	{ OP_BTJO,    "btjo",    AM_IMM,      AM_PORT,  11 },
	{ OP_BTJZ,    "btjz",    AM_IMM,      AM_PORT,  11 },
	{ OP_MOVW,    "movw",    AM_WORD_B,   AM_PAIR,  15 },
	{ OP_JMPL,    "jmpl",    AM_INDEXED,  AM_NONE,  11 },
	{ OP_MOV,     "mov",     AM_INDEXED,  AM_ACC,   12 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_INDEXED,12 },
	{ OP_BR,      "br",      AM_INDEXED,  AM_NONE,  11 },
	{ OP_CMP,     "cmp",     AM_INDEXED,  AM_ACC,   13 },
	{ OP_CALL,    "call",    AM_INDEXED,  AM_NONE,  15 },
	{ OP_CALLR,   "callr",   AM_INDEXED,  AM_NONE,  17 },
	// b0
	{ OP_TST,     "tst",     AM_ACC,      AM_NONE,   9 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_DEC,     "dec",     AM_ACC,      AM_NONE,   8 },
	{ OP_INC,     "inc",     AM_ACC,      AM_NONE,   8 },
	{ OP_INV,     "inv",     AM_ACC,      AM_NONE,   8 },
	{ OP_CLR,     "clr",     AM_ACC,      AM_NONE,   8 },
	{ OP_XCHB,    "xchb",    AM_ACC,      AM_NONE,  10 },
	{ OP_SWAP,    "swap",    AM_ACC,      AM_NONE,  11 },
	{ OP_PUSH,    "push",    AM_ACC,      AM_NONE,   9 },
	{ OP_POP,     "pop",     AM_ACC,      AM_NONE,   9 },
	{ OP_DJNZ,    "djnz",    AM_ACC,      AM_NONE,  10 },
	{ OP_COMPL,   "compl",   AM_ACC,      AM_NONE,   8 },
	{ OP_RR,      "rr",      AM_ACC,      AM_NONE,   8 },
	{ OP_RRC,     "rrc",     AM_ACC,      AM_NONE,   8 },
	{ OP_RL,      "rl",      AM_ACC,      AM_NONE,   8 },
	{ OP_RLC,     "rlc",     AM_ACC,      AM_NONE,   8 },
	// c0
	{ OP_MOV,     "mov",     AM_ACC,      AM_BREG,   9 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_DEC,     "dec",     AM_BREG,     AM_NONE,   8 },
	{ OP_INC,     "inc",     AM_BREG,     AM_NONE,   8 },
	{ OP_INV,     "inv",     AM_BREG,     AM_NONE,   8 },
	{ OP_CLR,     "clr",     AM_BREG,     AM_NONE,   8 },
	{ OP_XCHB,    "xchb",    AM_BREG,     AM_NONE,  10 },
	{ OP_SWAP,    "swap",    AM_BREG,     AM_NONE,  11 },
	{ OP_PUSH,    "push",    AM_BREG,     AM_NONE,   9 },
	{ OP_POP,     "pop",     AM_BREG,     AM_NONE,   9 },
	{ OP_DJNZ,    "djnz",    AM_BREG,     AM_NONE,  10 },
	{ OP_COMPL,   "compl",   AM_BREG,     AM_NONE,   8 },
	{ OP_RR,      "rr",      AM_BREG,     AM_NONE,   8 },
	{ OP_RRC,     "rrc",     AM_BREG,     AM_NONE,   8 },
	{ OP_RL,      "rl",      AM_BREG,     AM_NONE,   8 },
	{ OP_RLC,     "rlc",     AM_BREG,     AM_NONE,   8 },
	// d0
	{ OP_MOV,     "mov",     AM_ACC,      AM_REG,    7 },
	{ OP_MOV,     "mov",     AM_BREG,     AM_REG,    7 },
	{ OP_DEC,     "dec",     AM_REG,      AM_NONE,   6 },
	{ OP_INC,     "inc",     AM_REG,      AM_NONE,   6 },
	{ OP_INV,     "inv",     AM_REG,      AM_NONE,   6 },
	{ OP_CLR,     "clr",     AM_REG,      AM_NONE,   6 },
	{ OP_XCHB,    "xchb",    AM_REG,      AM_NONE,   8 },
	{ OP_SWAP,    "swap",    AM_REG,      AM_NONE,   9 },
	{ OP_PUSH,    "push",    AM_REG,      AM_NONE,   7 },
	{ OP_POP,     "pop",     AM_REG,      AM_NONE,   7 },
	{ OP_DJNZ,    "djnz",    AM_REG,      AM_NONE,   8 },
	{ OP_COMPL,   "compl",   AM_REG,      AM_NONE,   6 },
	{ OP_RR,      "rr",      AM_REG,      AM_NONE,   6 },
	{ OP_RRC,     "rrc",     AM_REG,      AM_NONE,   6 },
	{ OP_RL,      "rl",      AM_REG,      AM_NONE,   6 },
	{ OP_RLC,     "rlc",     AM_REG,      AM_NONE,   6 },
	// e0
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	{ OP_TRAP,    "trap",    AM_TRAP,     AM_NONE,  14 },
	// f0
	{ OP_LDST,    "ldst",    AM_IMM,      AM_NONE,   6 },
	{ OP_MOV,     "mov",     AM_STACK,    AM_ACC,    7 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_STACK,  7 },
	{ OP_CMP,     "cmp",     AM_STACK,    AM_ACC,    8 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_ILLEGAL, "illegal", AM_NONE,     AM_NONE,   4 },
	{ OP_IDLE,    "idle",    AM_NONE,     AM_NONE,   6 },
	{ OP_MOV,     "mov",     AM_IMM,      AM_PORT,  10 },
	{ OP_SETC,    "setc",    AM_NONE,     AM_NONE,   7 },
	{ OP_RTS,     "rts",     AM_NONE,     AM_NONE,   9 },
	{ OP_RTI,     "rti",     AM_NONE,     AM_NONE,  12 },
	{ OP_PUSH,    "push",    AM_STATUS,   AM_NONE,   8 },
	{ OP_POP,     "pop",     AM_STATUS,   AM_NONE,   8 },
	{ OP_LDSP,    "ldsp",    AM_NONE,     AM_NONE,   7 },
	{ OP_STSP,    "stsp",    AM_NONE,     AM_NONE,   8 },
	{ OP_NOP,     "nop",     AM_NONE,     AM_NONE,   7 },
	// f4 e8-ef, f4 f8
	{ OP_MOVW,    "movw",    AM_OFFSET,   AM_PAIR,  20 },
	{ OP_JMPL,    "jmpl",    AM_OFFSET,   AM_NONE,  16 },
	{ OP_MOV,     "mov",     AM_OFFSET,   AM_ACC,   17 },
	{ OP_MOV,     "mov",     AM_ACC,      AM_OFFSET,17 },
	{ OP_BR,      "br",      AM_OFFSET,   AM_NONE,  16 },
	{ OP_CMP,     "cmp",     AM_OFFSET,   AM_ACC,   18 },
	{ OP_CALL,    "call",    AM_OFFSET,   AM_NONE,  20 },
	{ OP_CALLR,   "callr",   AM_OFFSET,   AM_NONE,  22 },
	{ OP_DIV,     "div",     AM_REG,      AM_ACC,   57 },
};

struct operand
{
	mode type;
	unsigned value = 0;
	unsigned base = 0;
};

struct decoded
{
	instruction ins;
	operand src, dst;
	int displacement = 0;
};

template <typename Reader>
decoded fetch(Reader &&read)
{
	constexpr unsigned ILLEGAL = 0x10;

	unsigned const op = read();
	unsigned index = op;
	if (op == 0xf4)
	{
		unsigned const extended = read();
		if (extended >= 0xe8 && extended <= 0xef)
			index = 0x100 + extended - 0xe8;
		else if (extended == 0xf8)
			index = 0x108;
		else
			index = ILLEGAL;
	}
	static_assert(std::size(DECODE) == 0x109);
	instruction const &ins = DECODE[index];

	auto const argument = [&read, op] (mode type) -> operand
	{
		switch (type)
		{
		case AM_NONE:
		case AM_ACC:
		case AM_BREG:
		case AM_STATUS:
			return { type };
		case AM_TRAP:
			return { type, 0xef - op };
		case AM_DIRECT:
		case AM_INDEXED:
		case AM_WORD:
		case AM_WORD_B:
			{
				unsigned const high = read();
				return { type, (high << 8) | read() };
			}
		case AM_OFFSET:
			{
				unsigned const displacement = read();
				return { type, displacement, read() };
			}
		default:
			return { type, read() };
		}
	};

	decoded result{ ins, argument(ins.src), argument(ins.dst) };
	if (op == 0x71 || op == 0xa2) // the assembler reverses the operands of MOV Rs,Pd and MOV Ps,Rd
		std::swap(result.src.value, result.dst.value);
	if (op < 0x10 || ins.op == OP_BTJO || ins.op == OP_BTJZ || ins.op == OP_DJNZ)
		result.displacement = int8_t(uint8_t(read()));
	return result;
}

} // namespace tms370

#endif // MAME_CPU_TMS370_370OPS_H
