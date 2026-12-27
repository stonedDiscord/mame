// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Texas Instruments TMS370 disassembler
*/
#ifndef MAME_CPU_TMS370_370DASM_H
#define MAME_CPU_TMS370_370DASM_H

#pragma once

class tms370_disassembler : public util::disasm_interface
{
public:
	virtual u32 opcode_alignment() const override { return 1; }
	virtual offs_t disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params) override;
};

#endif // MAME_CPU_TMS370_370DASM_H
