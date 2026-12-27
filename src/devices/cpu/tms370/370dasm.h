// license:BSD-3-Clause
// copyright-holders:OpenAI

#pragma once

class tms370_disassembler : public util::disasm_interface
{
public:
	virtual u32 opcode_alignment() const override { return 1; }
	virtual offs_t disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params) override;
};
