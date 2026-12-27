// license:BSD-3-Clause
// copyright-holders:OpenAI

#include "emu.h"
#include "370dasm.h"
#include "370ops.h"

using namespace tms370;

offs_t tms370_disassembler::disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params)
{
	offs_t pos = pc;
	auto const code = fetch([&]() { return opcodes.r8(pos++); });
	auto const op = code.ins.op;
	u32 flags = SUPPORTED;
	if (op == OP_CALL || op == OP_CALLR || op == OP_TRAP)
		flags |= STEP_OVER;
	if (op == OP_RTS || op == OP_RTI)
		flags |= STEP_OUT;

	stream << code.ins.name;
	bool first = true;
	for (auto const &arg : { code.src, code.dst })
	{
		if (arg.type == none)
			break;
		stream << (first ? " " : ", ");
		first = false;
		switch (arg.type)
		{
		case acc: stream << "A"; break;
		case breg: stream << "B"; break;
		case status: stream << "ST"; break;
		case reg: case pair: util::stream_format(stream, "R%02X", arg.value); break;
		case port: util::stream_format(stream, "P%02X", arg.value); break;
		case imm: case trap: util::stream_format(stream, "#$%02X", arg.value); break;
		case word: util::stream_format(stream, "#$%04X", arg.value); break;
		case word_b: util::stream_format(stream, "#$%04X[B]", arg.value); break;
		case direct: util::stream_format(stream, "$%04X", u16(arg.value + ((op == OP_JMPL || op == OP_CALLR) ? pos : 0))); break;
		case indexed: util::stream_format(stream, "*$%04X[B]", arg.value); break;
		case indirect: util::stream_format(stream, "*R%02X", arg.value); break;
		case offset: util::stream_format(stream, "$%02X[R%02X]", arg.value, arg.base); break;
		case stack: util::stream_format(stream, "$%02X[SP]", arg.value); break;
		default: break;
		}
	}
	if (opcodes.r8(pc) < 16 || op == OP_BTJO || op == OP_BTJZ || op == OP_DJNZ)
	{
		if (op != OP_JMP)
			flags |= STEP_COND;
		util::stream_format(stream, "%s$%04X", code.src.type == none ? " " : ", ", u16(pos + code.displacement));
	}
	return (pos - pc) | flags;
}
