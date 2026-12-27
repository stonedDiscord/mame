// license:BSD-3-Clause
// copyright-holders:OpenAI

#pragma once

namespace tms370 {

// SPNU127, Appendix F. The last nine entries follow the F4 prefix.
enum mode { none, acc, breg, reg, port, imm, rel, direct, indexed, indirect, stack, status, pair, word, word_b, offset, trap };
enum operation { OP_ADC, OP_ADD, OP_AND, OP_BR, OP_BTJO, OP_BTJZ, OP_CALL, OP_CALLR, OP_CLR, OP_CMP, OP_COMPL, OP_DAC, OP_DEC, OP_LDST, OP_DIV, OP_DJNZ, OP_DSB, OP_IDLE, OP_ILLEGAL, OP_INC, OP_INCW, OP_INV, OP_JC, OP_JG, OP_JGE, OP_JHS, OP_JL, OP_JLE, OP_JLO, OP_JMP, OP_JMPL, OP_JN, OP_JNC, OP_JNV, OP_JNZ, OP_JP, OP_JPZ, OP_JV, OP_JZ, OP_LDSP, OP_MOV, OP_MOVW, OP_MPY, OP_NOP, OP_OR, OP_POP, OP_PUSH, OP_RL, OP_RLC, OP_RR, OP_RRC, OP_RTI, OP_RTS, OP_SBB, OP_SETC, OP_STSP, OP_SUB, OP_SWAP, OP_TRAP, OP_TST, OP_XCHB, OP_XOR };

struct instruction
{
 operation op;
 const char *name;
 mode src;
 mode dst;
 int cycles;
};

inline constexpr instruction decode[] = {

	// 00
	{ OP_JMP,    "jmp",    none, none, 5 },
	{ OP_JN,     "jn",     none, none, 5 },
	{ OP_JZ,     "jz",     none, none, 5 },
	{ OP_JC,     "jc",     none, none, 5 },
	{ OP_JP,     "jp",     none, none, 5 },
	{ OP_JPZ,    "jpz",    none, none, 5 },
	{ OP_JNZ,    "jnz",    none, none, 5 },
	{ OP_JNC,    "jnc",    none, none, 5 },
	{ OP_JV,     "jv",     none, none, 5 },
	{ OP_JL,     "jl",     none, none, 5 },
	{ OP_JLE,    "jle",    none, none, 5 },
	{ OP_JHS,    "jhs",    none, none, 5 },
	{ OP_JNV,    "jnv",    none, none, 5 },
	{ OP_JGE,    "jge",    none, none, 5 },
	{ OP_JG,     "jg",     none, none, 5 },
	{ OP_JLO,    "jlo",    none, none, 5 },
	// 10
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    reg, acc, 7 },
	{ OP_AND,    "and",    reg, acc, 7 },
	{ OP_OR,     "or",     reg, acc, 7 },
	{ OP_XOR,    "xor",    reg, acc, 7 },
	{ OP_BTJO,   "btjo",   reg, acc, 9 },
	{ OP_BTJZ,   "btjz",   reg, acc, 9 },
	{ OP_ADD,    "add",    reg, acc, 7 },
	{ OP_ADC,    "adc",    reg, acc, 7 },
	{ OP_SUB,    "sub",    reg, acc, 7 },
	{ OP_SBB,    "sbb",    reg, acc, 7 },
	{ OP_MPY,    "mpy",    reg, acc, 46 },
	{ OP_CMP,    "cmp",    reg, acc, 7 },
	{ OP_DAC,    "dac",    reg, acc, 9 },
	{ OP_DSB,    "dsb",    reg, acc, 9 },
	// 20
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    acc, port, 8 },
	{ OP_MOV,    "mov",    imm, acc, 6 },
	{ OP_AND,    "and",    imm, acc, 6 },
	{ OP_OR,     "or",     imm, acc, 6 },
	{ OP_XOR,    "xor",    imm, acc, 6 },
	{ OP_BTJO,   "btjo",   imm, acc, 8 },
	{ OP_BTJZ,   "btjz",   imm, acc, 8 },
	{ OP_ADD,    "add",    imm, acc, 6 },
	{ OP_ADC,    "adc",    imm, acc, 6 },
	{ OP_SUB,    "sub",    imm, acc, 6 },
	{ OP_SBB,    "sbb",    imm, acc, 6 },
	{ OP_MPY,    "mpy",    imm, acc, 45 },
	{ OP_CMP,    "cmp",    imm, acc, 6 },
	{ OP_DAC,    "dac",    imm, acc, 8 },
	{ OP_DSB,    "dsb",    imm, acc, 8 },
	// 30
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    reg, breg, 7 },
	{ OP_AND,    "and",    reg, breg, 7 },
	{ OP_OR,     "or",     reg, breg, 7 },
	{ OP_XOR,    "xor",    reg, breg, 7 },
	{ OP_BTJO,   "btjo",   reg, breg, 9 },
	{ OP_BTJZ,   "btjz",   reg, breg, 9 },
	{ OP_ADD,    "add",    reg, breg, 7 },
	{ OP_ADC,    "adc",    reg, breg, 7 },
	{ OP_SUB,    "sub",    reg, breg, 7 },
	{ OP_SBB,    "sbb",    reg, breg, 7 },
	{ OP_MPY,    "mpy",    reg, breg, 46 },
	{ OP_CMP,    "cmp",    reg, breg, 7 },
	{ OP_DAC,    "dac",    reg, breg, 9 },
	{ OP_DSB,    "dsb",    reg, breg, 9 },
	// 40
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    reg, reg, 9 },
	{ OP_AND,    "and",    reg, reg, 9 },
	{ OP_OR,     "or",     reg, reg, 9 },
	{ OP_XOR,    "xor",    reg, reg, 9 },
	{ OP_BTJO,   "btjo",   reg, reg, 11 },
	{ OP_BTJZ,   "btjz",   reg, reg, 11 },
	{ OP_ADD,    "add",    reg, reg, 9 },
	{ OP_ADC,    "adc",    reg, reg, 9 },
	{ OP_SUB,    "sub",    reg, reg, 9 },
	{ OP_SBB,    "sbb",    reg, reg, 9 },
	{ OP_MPY,    "mpy",    reg, reg, 48 },
	{ OP_CMP,    "cmp",    reg, reg, 9 },
	{ OP_DAC,    "dac",    reg, reg, 11 },
	{ OP_DSB,    "dsb",    reg, reg, 11 },
	// 50
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    breg, port, 8 },
	{ OP_MOV,    "mov",    imm, breg, 6 },
	{ OP_AND,    "and",    imm, breg, 6 },
	{ OP_OR,     "or",     imm, breg, 6 },
	{ OP_XOR,    "xor",    imm, breg, 6 },
	{ OP_BTJO,   "btjo",   imm, breg, 8 },
	{ OP_BTJZ,   "btjz",   imm, breg, 8 },
	{ OP_ADD,    "add",    imm, breg, 6 },
	{ OP_ADC,    "adc",    imm, breg, 6 },
	{ OP_SUB,    "sub",    imm, breg, 6 },
	{ OP_SBB,    "sbb",    imm, breg, 6 },
	{ OP_MPY,    "mpy",    imm, breg, 45 },
	{ OP_CMP,    "cmp",    imm, breg, 6 },
	{ OP_DAC,    "dac",    imm, breg, 8 },
	{ OP_DSB,    "dsb",    imm, breg, 8 },
	// 60
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    breg, acc, 8 },
	{ OP_AND,    "and",    breg, acc, 8 },
	{ OP_OR,     "or",     breg, acc, 8 },
	{ OP_XOR,    "xor",    breg, acc, 8 },
	{ OP_BTJO,   "btjo",   breg, acc, 10 },
	{ OP_BTJZ,   "btjz",   breg, acc, 10 },
	{ OP_ADD,    "add",    breg, acc, 8 },
	{ OP_ADC,    "adc",    breg, acc, 8 },
	{ OP_SUB,    "sub",    breg, acc, 8 },
	{ OP_SBB,    "sbb",    breg, acc, 8 },
	{ OP_MPY,    "mpy",    breg, acc, 47 },
	{ OP_CMP,    "cmp",    breg, acc, 8 },
	{ OP_DAC,    "dac",    breg, acc, 10 },
	{ OP_DSB,    "dsb",    breg, acc, 10 },
	// 70
	{ OP_INCW,   "incw",   imm, pair, 11 },
	{ OP_MOV,    "mov",    reg, port, 16 },
	{ OP_MOV,    "mov",    imm, reg, 8 },
	{ OP_AND,    "and",    imm, reg, 8 },
	{ OP_OR,     "or",     imm, reg, 8 },
	{ OP_XOR,    "xor",    imm, reg, 8 },
	{ OP_BTJO,   "btjo",   imm, reg, 10 },
	{ OP_BTJZ,   "btjz",   imm, reg, 10 },
	{ OP_ADD,    "add",    imm, reg, 8 },
	{ OP_ADC,    "adc",    imm, reg, 8 },
	{ OP_SUB,    "sub",    imm, reg, 8 },
	{ OP_SBB,    "sbb",    imm, reg, 8 },
	{ OP_MPY,    "mpy",    imm, reg, 47 },
	{ OP_CMP,    "cmp",    imm, reg, 8 },
	{ OP_DAC,    "dac",    imm, reg, 10 },
	{ OP_DSB,    "dsb",    imm, reg, 10 },
	// 80
	{ OP_MOV,    "mov",    port, acc, 8 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_AND,    "and",    acc, port, 9 },
	{ OP_OR,     "or",     acc, port, 9 },
	{ OP_XOR,    "xor",    acc, port, 9 },
	{ OP_BTJO,   "btjo",   acc, port, 10 },
	{ OP_BTJZ,   "btjz",   acc, port, 10 },
	{ OP_MOVW,   "movw",   word, pair, 13 },
	{ OP_JMPL,   "jmpl",   direct, none, 9 },
	{ OP_MOV,    "mov",    direct, acc, 10 },
	{ OP_MOV,    "mov",    acc, direct, 10 },
	{ OP_BR,     "br",     direct, none, 9 },
	{ OP_CMP,    "cmp",    direct, acc, 11 },
	{ OP_CALL,   "call",   direct, none, 13 },
	{ OP_CALLR,  "callr",  direct, none, 15 },
	// 90
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    port, breg, 8 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_AND,    "and",    breg, port, 9 },
	{ OP_OR,     "or",     breg, port, 9 },
	{ OP_XOR,    "xor",    breg, port, 9 },
	{ OP_BTJO,   "btjo",   breg, port, 10 },
	{ OP_BTJZ,   "btjz",   breg, port, 10 },
	{ OP_MOVW,   "movw",   pair, pair, 12 },
	{ OP_JMPL,   "jmpl",   indirect, none, 8 },
	{ OP_MOV,    "mov",    indirect, acc, 9 },
	{ OP_MOV,    "mov",    acc, indirect, 9 },
	{ OP_BR,     "br",     indirect, none, 8 },
	{ OP_CMP,    "cmp",    indirect, acc, 10 },
	{ OP_CALL,   "call",   indirect, none, 12 },
	{ OP_CALLR,  "callr",  indirect, none, 14 },
	// A0
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_MOV,    "mov",    port, reg, 16 },
	{ OP_AND,    "and",    imm, port, 10 },
	{ OP_OR,     "or",     imm, port, 10 },
	{ OP_XOR,    "xor",    imm, port, 10 },
	{ OP_BTJO,   "btjo",   imm, port, 11 },
	{ OP_BTJZ,   "btjz",   imm, port, 11 },
	{ OP_MOVW,   "movw",   word_b, pair, 15 },
	{ OP_JMPL,   "jmpl",   indexed, none, 11 },
	{ OP_MOV,    "mov",    indexed, acc, 12 },
	{ OP_MOV,    "mov",    acc, indexed, 12 },
	{ OP_BR,     "br",     indexed, none, 11 },
	{ OP_CMP,    "cmp",    indexed, acc, 13 },
	{ OP_CALL,   "call",   indexed, none, 15 },
	{ OP_CALLR,  "callr",  indexed, none, 17 },
	// B0
	{ OP_TST,    "tst",    acc, none, 9 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_DEC,    "dec",    acc, none, 8 },
	{ OP_INC,    "inc",    acc, none, 8 },
	{ OP_INV,    "inv",    acc, none, 8 },
	{ OP_CLR,    "clr",    acc, none, 8 },
	{ OP_XCHB,   "xchb",   acc, none, 10 },
	{ OP_SWAP,   "swap",   acc, none, 11 },
	{ OP_PUSH,   "push",   acc, none, 9 },
	{ OP_POP,    "pop",    acc, none, 9 },
	{ OP_DJNZ,   "djnz",   acc, none, 10 },
	{ OP_COMPL,  "compl",  acc, none, 8 },
	{ OP_RR,     "rr",     acc, none, 8 },
	{ OP_RRC,    "rrc",    acc, none, 8 },
	{ OP_RL,     "rl",     acc, none, 8 },
	{ OP_RLC,    "rlc",    acc, none, 8 },
	// C0
	{ OP_MOV,    "mov",    acc, breg, 9 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_DEC,    "dec",    breg, none, 8 },
	{ OP_INC,    "inc",    breg, none, 8 },
	{ OP_INV,    "inv",    breg, none, 8 },
	{ OP_CLR,    "clr",    breg, none, 8 },
	{ OP_XCHB,   "xchb",   breg, none, 10 },
	{ OP_SWAP,   "swap",   breg, none, 11 },
	{ OP_PUSH,   "push",   breg, none, 9 },
	{ OP_POP,    "pop",    breg, none, 9 },
	{ OP_DJNZ,   "djnz",   breg, none, 10 },
	{ OP_COMPL,  "compl",  breg, none, 8 },
	{ OP_RR,     "rr",     breg, none, 8 },
	{ OP_RRC,    "rrc",    breg, none, 8 },
	{ OP_RL,     "rl",     breg, none, 8 },
	{ OP_RLC,    "rlc",    breg, none, 8 },
	// D0
	{ OP_MOV,    "mov",    acc, reg, 7 },
	{ OP_MOV,    "mov",    breg, reg, 7 },
	{ OP_DEC,    "dec",    reg, none, 6 },
	{ OP_INC,    "inc",    reg, none, 6 },
	{ OP_INV,    "inv",    reg, none, 6 },
	{ OP_CLR,    "clr",    reg, none, 6 },
	{ OP_XCHB,   "xchb",   reg, none, 8 },
	{ OP_SWAP,   "swap",   reg, none, 9 },
	{ OP_PUSH,   "push",   reg, none, 7 },
	{ OP_POP,    "pop",    reg, none, 7 },
	{ OP_DJNZ,   "djnz",   reg, none, 8 },
	{ OP_COMPL,  "compl",  reg, none, 6 },
	{ OP_RR,     "rr",     reg, none, 6 },
	{ OP_RRC,    "rrc",    reg, none, 6 },
	{ OP_RL,     "rl",     reg, none, 6 },
	{ OP_RLC, "rlc", reg, none, 8 },
	// E0
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	{ OP_TRAP, "trap", trap, none, 14 },
	// F0
	{ OP_LDST, "ldst", imm, none, 6 },
	{ OP_MOV,    "mov",    stack, acc, 7 },
	{ OP_MOV,    "mov",    acc, stack, 7 },
	{ OP_CMP,    "cmp",    stack, acc, 8 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_ILLEGAL, "illegal", none, none, 4 },
	{ OP_IDLE, "idle", none, none, 6 },
	{ OP_MOV, "mov", imm, port, 10 },
	{ OP_SETC, "setc", none, none, 7 },
	{ OP_RTS, "rts", none, none, 9 },
	{ OP_RTI, "rti", none, none, 12 },
	{ OP_PUSH, "push", status, none, 8 },
	{ OP_POP, "pop", status, none, 8 },
	{ OP_LDSP, "ldsp", none, none, 7 },
	{ OP_STSP, "stsp", none, none, 8 },
	{ OP_NOP, "nop", none, none, 7 },
	// 100
	{ OP_MOVW, "movw", offset, pair, 18 },
	{ OP_JMPL, "jmpl", offset, none, 16 },
	{ OP_MOV, "mov", offset, acc, 16 },
	{ OP_MOV, "mov", acc, offset, 17 },
	{ OP_BR, "br", offset, none, 14 },
	{ OP_CMP, "cmp", offset, acc, 16 },
	{ OP_CALL, "call", offset, none, 18 },
	{ OP_CALLR, "callr", offset, none, 20 },
	{ OP_DIV, "div", reg, acc, 55 },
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

template<typename Reader>
decoded fetch(Reader read)
{
	unsigned const op = read();
	unsigned const index = op == 0xf4 ? 256U + uint8_t(read() - 0xe8) : op;
	instruction const ins = decode[index < std::size(decode) ? index : 0x10];
	auto argument = [&](mode type) -> operand
	{
		switch (type)
		{
		case none: case acc: case breg: case status:
			return { type };
		case trap:
			return { type, 0xef - op };
		case direct: case indexed: case word: case word_b:
			{
				unsigned const high = read();
				return { type, (high << 8) | read() };
			}
		case offset:
			{
				unsigned const displacement = read();
				return { type, displacement, read() };
			}
		default:
			return { type, read() };
		}
	};

	decoded result{ ins, argument(ins.src), argument(ins.dst) };
	if (op == 0x71 || op == 0xa2)
		std::swap(result.src.value, result.dst.value);
	if (op < 16 || ins.op == OP_BTJO || ins.op == OP_BTJZ || ins.op == OP_DJNZ)
		result.displacement = int8_t(read());
	return result;
}

} // namespace tms370
