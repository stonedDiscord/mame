// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Texas Instruments TMS370 8-bit microcontrollers
*/
#ifndef MAME_CPU_TMS370_TMS370_H
#define MAME_CPU_TMS370_TMS370_H

#pragma once

#include "diserial.h"

class tms370_device : public cpu_device, public device_serial_interface
{
public:
	auto txd_handler() { return m_txd.bind(); }
	auto spi_tx() { return m_spi_tx.bind(); } // transmitted SPI bytes
	auto port_e_in() { return m_port_e_in.bind(); }
	auto adc_in() { return m_adc_in.bind(); }
	auto int1_in() { return m_int1_in.bind(); }

	void rxd_w(int state) { rx_w(state); }

protected:
	tms370_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, unsigned divider, address_map_constructor internal);

	void peripheral_map(address_map &map) ATTR_COLD;

	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_execute_interface implementation
	virtual u64 execute_clocks_to_cycles(u64 clocks) const noexcept override { return (clocks + m_divider - 1) / m_divider; }
	virtual u64 execute_cycles_to_clocks(u64 cycles) const noexcept override { return cycles * m_divider; }
	virtual u32 execute_min_cycles() const noexcept override { return 4; }
	virtual u32 execute_max_cycles() const noexcept override { return 63; }
	virtual void execute_run() override;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override ATTR_COLD;

	// device_disasm_interface implementation
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	// device_serial_interface implementation
	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

private:
	// status register
	static constexpr u8 FLAG_C = 0x80;
	static constexpr u8 FLAG_N = 0x40;
	static constexpr u8 FLAG_Z = 0x20;
	static constexpr u8 FLAG_V = 0x10;
	static constexpr u8 FLAG_IE2 = 0x08;
	static constexpr u8 FLAG_IE1 = 0x04;

	// ADC timing in system clock cycles from the start of a conversion
	static constexpr unsigned ADC_SAMPLE_CYCLES = 18;
	static constexpr unsigned ADC_TOTAL_CYCLES = 164;

	void execute_one();
	u16 read16(u16 address);
	u16 read_pair(u8 low);
	void push(u8 value);
	u8 pop();

	u8 sccr0_r();
	void sccr0_w(u8 data);
	void spidat_w(u8 data);
	u8 int1_r();
	void int1_w(u8 data);

	void check_interrupts();

	TIMER_CALLBACK_MEMBER(wd_overflow);
	unsigned wd_prescale() const;
	u16 wd_count() const;
	void wd_restart(u16 count);
	void wd_expired();
	u8 wdcntr_r(offs_t offset);
	void wdrst_w(u8 data);
	u8 t1ctl1_r();
	void t1ctl1_w(u8 data);
	u8 t1ctl2_r();
	void t1ctl2_w(u8 data);
	u8 t1pri_r();
	void t1pri_w(u8 data);

	void sci_configure();
	void sci_load();
	u8 sciccr_r();
	void sciccr_w(u8 data);
	u8 scictl_r();
	void scictl_w(u8 data);
	u8 baud_r(offs_t offset);
	void baud_w(offs_t offset, u8 data);
	u8 txctl_r();
	void txctl_w(u8 data);
	u8 rxctl_r();
	void rxctl_w(u8 data);
	u8 rxbuf_r();
	u8 txbuf_r();
	void txbuf_w(u8 data);
	u8 scipc_r(offs_t offset);
	void scipc_w(offs_t offset, u8 data);
	u8 scipri_r();
	void scipri_w(u8 data);

	TIMER_CALLBACK_MEMBER(adc_step);
	u8 adctl_r();
	void adctl_w(u8 data);
	u8 adstat_r();
	void adstat_w(u8 data);
	u8 addata_r();
	u8 adin_r();
	u8 adena_r();
	void adena_w(u8 data);
	u8 adpri_r();
	void adpri_w(u8 data);

	address_space_config const m_program_config;
	unsigned const m_divider;
	devcb_read8 m_port_e_in;
	devcb_read8 m_adc_in;
	devcb_read_line m_int1_in;
	devcb_write8 m_spi_tx;
	devcb_write_line m_txd;

	memory_access<16, 0, 0, ENDIANNESS_BIG>::cache m_cache;
	memory_access<16, 0, 0, ENDIANNESS_BIG>::specific m_program;
	emu_timer *m_adc_timer;
	emu_timer *m_wd_timer;

	// CPU
	int m_icount;
	u16 m_pc;
	u16 m_ppc;
	u8 m_sp;
	u8 m_st;
	bool m_idle;
	u8 m_sccr0;
	u8 m_int1;

	// serial communications interface 1
	u8 m_sciccr;
	u8 m_scictl;
	u8 m_baud[2];
	u8 m_txctl;
	u8 m_rxctl;
	u8 m_rxbuf;
	u8 m_txbuf;
	u8 m_scipc[2];
	u8 m_scipri;
	bool m_tx_pending;

	// timer 1
	u64 m_wd_start;
	u16 m_wd_base;
	u8 m_wd_latch;
	u8 m_wd_key;
	bool m_wd_reset;
	u8 m_t1ctl1;
	u8 m_t1ctl2;
	u8 m_t1pri;

	// analog-to-digital converter 1
	u8 m_adctl;
	u8 m_adstat;
	u8 m_addata;
	u8 m_adena;
	u8 m_adpri;
	u8 m_adc_sample;
	bool m_adc_busy;
};

class tms370c256a_device : public tms370_device
{
public:
	tms370c256a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	void internal_map(address_map &map) ATTR_COLD;
};

DECLARE_DEVICE_TYPE(TMS370C256A, tms370c256a_device)

#endif // MAME_CPU_TMS370_TMS370_H
