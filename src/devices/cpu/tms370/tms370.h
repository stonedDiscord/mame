// license:BSD-3-Clause
// copyright-holders:OpenAI

#pragma once

class tms370_device : public cpu_device
{
public:
	tms370_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto port_e_in() { return m_port_e_in.bind(); }
	auto adc_in() { return m_adc_in.bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void execute_run() override;
	virtual u32 execute_min_cycles() const noexcept override { return 4; }
	virtual u32 execute_max_cycles() const noexcept override { return 63; }
	virtual space_config_vector memory_space_config() const override;
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

private:
	void internal_map(address_map &map) ATTR_COLD;
	void execute_one();
	TIMER_CALLBACK_MEMBER(adc_complete);
	u16 read16(u16 address);
	void push(u8 value);
	u8 pop();

	address_space_config const m_config;
	devcb_read8 m_port_e_in;
	devcb_read8 m_adc_in;
	emu_timer *m_adc_timer = nullptr;
	u8 m_adctl = 0;
	u8 m_adstat = 0;
	u8 m_addata = 0;
	u8 m_adena = 0;
	address_space *m_mem = nullptr;
	int m_icount = 0;
	u16 m_pc = 0;
	u8 m_sp = 1;
	u8 m_st = 0;
	bool m_idle = false;
	u8 m_sccr0 = 0;
	u8 m_txctl = 0;
};

DECLARE_DEVICE_TYPE(TMS370, tms370_device)
