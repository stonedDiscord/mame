// license:BSD-3-Clause
// copyright-holders:stonedDiscord
#ifndef MAME_CPU_M6502_M3886_H
#define MAME_CPU_M6502_M3886_H

#pragma once

#include "m740.h"
#include "diserial.h"

// M38867 memory expansion mode (ROM supplied by the host).
class m38867_device : public m740_device, public device_serial_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::TIMING | feature::COMMS; }

	m38867_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	template <unsigned Port> auto read_port() { return m_read_port[Port].bind(); }
	template <unsigned Port> auto write_port() { return m_write_port[Port].bind(); }
	template <unsigned Channel> auto read_analog() { return m_read_analog[Channel].bind(); }
	auto txd_cb() { return m_txd.bind(); }
	auto sclk2_cb() { return m_sclk2.bind(); }
	auto sout2_cb() { return m_sout2.bind(); }
	void rxd_w(int state) { device_serial_interface::rx_w(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// m740_device implementation
	virtual u16 reset_vector() const override { return 0xfffc; }
	virtual u16 interrupt_vector() override;
	virtual u64 execute_clocks_to_cycles(u64 clocks) const noexcept override { return (clocks + 1) / 2; }
	virtual u64 execute_cycles_to_clocks(u64 cycles) const noexcept override { return cycles * 2; }

	// device_serial_interface implementation
	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

private:
	void internal_map(address_map &map) ATTR_COLD;
	u8 port_r(offs_t offset);
	void port_w(offs_t offset, u8 data);
	u8 interrupt_r(offs_t offset);
	void interrupt_w(offs_t offset, u8 data);
	void update_irqs();
	void cpu_mode_w(u8 data);
	u8 timer_r(offs_t offset);
	void timer_w(offs_t offset, u8 data);
	void timer_mode_w(u8 data);
	void restart_timer(unsigned timer);
	TIMER_CALLBACK_MEMBER(timer_expired);
	u8 adc_r(offs_t offset);
	void adc_w(offs_t offset, u8 data);
	TIMER_CALLBACK_MEMBER(adc_complete);
	u8 serial_r(offs_t offset);
	void serial_w(offs_t offset, u8 data);
	void update_serial();
	void transmit(u8 data);
	void sio2_w(u8 data);
	void sio2_control_w(u8 data);
	TIMER_CALLBACK_MEMBER(sio2_clock);

	devcb_read8::array<9> m_read_port;
	devcb_write8::array<9> m_write_port;
	devcb_read16::array<8> m_read_analog;
	emu_timer *m_adc_timer;
	u16 m_adc_result;
	u8 m_adc_control;
	u8 m_adc_mode;
	bool m_adc_low;
	devcb_write_line m_txd;
	u8 m_serial_control;
	u8 m_uart_control;
	u8 m_brg;
	u8 m_serial_status;
	u8 m_receive_data;
	u8 m_transmit_data;
	devcb_write_line m_sclk2;
	devcb_write_line m_sout2;
	emu_timer *m_sio2_timer;
	u8 m_sio2_control;
	u8 m_sio2_data;
	u8 m_sio2_bits;
	bool m_sio2_clock;
	u8 m_port[9];
	u8 m_direction[9];
	u8 m_interrupt[4];
	u8 m_cpu_mode;
	u8 m_timer_mode;
	u8 m_reload[8];
	emu_timer *m_timer[4];
};

DECLARE_DEVICE_TYPE(M38867, m38867_device)

#endif // MAME_CPU_M6502_M3886_H
