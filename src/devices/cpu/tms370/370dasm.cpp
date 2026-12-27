// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Texas Instruments TMS370 disassembler
*/

#include "emu.h"
#include "370dasm.h"

#include "370ops.h"

offs_t tms370_disassembler::disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params)
{
	using namespace tms370;

	offs_t pos = pc;
	auto const code = fetch([&pos, &opcodes] () { return opcodes.r8(pos++); });
	auto const op = code.ins.op;
	u32 flags = SUPPORTED;
	if (op == OP_CALL || op == OP_CALLR || op == OP_TRAP)
		flags |= STEP_OVER;
	if (op == OP_RTS || op == OP_RTI)
		flags |= STEP_OUT;

	auto const signed_offset = [&stream] (unsigned value)
	{
		int const offset = s8(value);
		util::stream_format(stream, "%s$%02X", (offset < 0) ? "-" : "", (offset < 0) ? -offset : offset);
	};

	stream << code.ins.name;
	bool first = true;
	for (auto const &arg : { code.src, code.dst })
	{
		if (arg.type == AM_NONE)
			break;
		stream << (first ? " " : ", ");
		first = false;
		switch (arg.type)
		{
		case AM_ACC:
			stream << "A";
			break;
		case AM_BREG:
			stream << "B";
			break;
		case AM_STATUS:
			stream << "ST";
			break;
		case AM_REG:
		case AM_PAIR:
			util::stream_format(stream, "R%02X", arg.value);
			break;
		case AM_PORT:
			util::stream_format(stream, "P%02X", arg.value);
			break;
		case AM_IMM:
			util::stream_format(stream, "#$%02X", arg.value);
			break;
		case AM_TRAP:
			util::stream_format(stream, "#%u", arg.value);
			break;
		case AM_WORD:
			util::stream_format(stream, "#$%04X", arg.value);
			break;
		case AM_WORD_B:
			util::stream_format(stream, "#$%04X[B]", arg.value);
			break;
		case AM_DIRECT:
			if (op == OP_JMPL || op == OP_CALLR)
				util::stream_format(stream, "$%04X", u16(arg.value + pos));
			else if (op == OP_MOV || op == OP_CMP)
				util::stream_format(stream, "&$%04X", arg.value);
			else
				util::stream_format(stream, "$%04X", arg.value);
			break;
		case AM_INDEXED:
			util::stream_format(stream, "*$%04X[B]", arg.value);
			break;
		case AM_INDIRECT:
			util::stream_format(stream, "*R%02X", arg.value);
			break;
		case AM_OFFSET:
			stream << ((op == OP_MOVW) ? "#" : "*");
			signed_offset(arg.value);
			util::stream_format(stream, "[R%02X]", arg.base);
			break;
		case AM_STACK:
			stream << "*";
			signed_offset(arg.value);
			stream << "[SP]";
			break;
		default:
			break;
		}
	}

	if (opcodes.r8(pc) < 0x10 || op == OP_BTJO || op == OP_BTJZ || op == OP_DJNZ)
	{
		if (op != OP_JMP)
			flags |= STEP_COND;
		util::stream_format(stream, "%s$%04X", (code.src.type == AM_NONE) ? " " : ", ", u16(pos + code.displacement));
	}
	return (pos - pc) | flags;
}
