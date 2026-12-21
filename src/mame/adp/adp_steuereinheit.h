// license:BSD-3-Clause
// copyright-holders:Tomasz Slanina,David Haywood,stonedDiscord
#ifndef MAME_ADP_ADP_STEUEREINHEIT_H
#define MAME_ADP_ADP_STEUEREINHEIT_H

#pragma once

#include "machine/mc68681.h"
#include "sound/ay8910.h"
#include "sound/dac.h"
#include "bus/adp/bus.h"

class adp_steuereinheit_device : public device_t
{
public:
	enum port_input : unsigned
	{
		PORT_I_SDA,
		PORT_I_COIN,
		PORT_I_IP2,
		PORT_I_MISO,
		PORT_I_DOOR,
		PORT_I_IP5
	};

	enum port_output : unsigned
	{
		PORT_O_ALARM,
		PORT_O_EN_COIN,
		PORT_O_EN_SPK,
		PORT_O_PROT_OD,
		PORT_O_SCL,
		PORT_O_LED0,
		PORT_O_SDA,
		PORT_O_SPZ
	};

	enum port_a : unsigned
	{
		PORT_A_IO0,
		PORT_A_IO1,
		PORT_A_IO2,
		PORT_A_IO3,
		PORT_A_IO4,
		PORT_A_IO5,
		PORT_A_RESET,
		PORT_A_DOOR_SIN
	};

	enum port_b : unsigned
	{
		PORT_B_IO0,
		PORT_B_IO1,
		PORT_B_DAC,
		PORT_B_COIN_AW,
		PORT_B_RS485_OUT_EN,
		PORT_B_RS485_IN_EN,
		PORT_B_DOOR_SCK,
		PORT_B_DOOR_SOUT
	};

	enum port_u1 : unsigned
	{
		U1_1MA,
		U1_2MA,
		U1_ME,
		U1_D3OUT,
		U1_ANZ1,
		U1_MUX1,
		U1_ANZ2,
		U1_MUX2
	};

	enum port_u5 : unsigned
	{
		U5_EN1ME,
		U5_EN2ME,
		U5_EN1MA = U5_EN1ME,
		U5_EN2MA = U5_EN2ME,
		U5_AW1,
		U5_AW2,
		U5_ENANZ1,
		U5_ENMUX1,
		U5_ENANZ2,
		U5_ENMUX2
	};

	enum port_u10 : unsigned
	{
		U10_OUTLI,
		U10_OUTEMP,
		U10_OUTMA,
		U10_OUTST,
		U10_OUTT,
		U10_OUTT2,
		U10_EMP2,
		U10_LI2
	};

	static constexpr unsigned U10_OUTLI1 = port_u10::U10_OUTLI;
	static constexpr unsigned U10_OUTEMP1 = port_u10::U10_OUTEMP;
	static constexpr unsigned U10_OUTT1 = port_u10::U10_OUTT;
	adp_steuereinheit_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto video_read_callback() { return m_video_read_cb.bind(); }
	auto video_write_callback() { return m_video_write_cb.bind(); }
	auto input_callback() { return m_input_cb.bind(); }
	auto output_callback() { return m_output_cb.bind(); }
	auto shift_callback() { return m_shift_cb.bind(); }
	auto duart_output_callback() { return m_duart_output_cb.bind(); }
	auto duart_input_callback() { return m_duart_input_cb.bind(); }
	auto psg_port_a_callback() { return m_psg_port_a_cb.bind(); }
	auto serienplan_callback(unsigned slot) { return m_serienplan_cb[slot].bind(); }
	auto irq_callback() { return m_irq_cb.bind(); }
	void set_maschine(const char *option) ATTR_COLD;
	void set_microtouch();
	void set_serial_a_option(const char *option);
	void set_psg_output(const XTAL &clock, double gain);
	void disable_dac_audio();
	auto serial_b_tx_callback() { return m_serial_b_tx_cb.bind(); }

	void serial_b_rx_w(int state) { m_duart->rx_b_w(state); }
	u16 read(offs_t offset, u16 mem_mask = ~0);
	void write(offs_t offset, u16 data, u16 mem_mask = ~0);

	u16 serial_inputs(u16 data);
	void serial_strobe_w(u8 data);
	void serial_data_w(u8 data);
	void coin_tx_w(u8 data);

	u8 irq_vector_r();
	mc68681_device &duart() const { return *m_duart; }

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

private:
	void coin_rx_w(u16 data);
	void duart_output_w(u8 data);
	u8 duart_input_r();
	u8 psg_port_a_r() { return m_psg_port_a_cb(); }
	template <unsigned Slot> void serienplan_w(u8 data) { m_serienplan_cb[Slot](data); }
	void serial_b_tx_w(int state) { m_serial_b_tx_cb(state); }
	void irq_w(int state);

	required_device<mc68681_device> m_duart;
	required_device<duart_channel> m_channel_b;
	required_device<ay8910_device> m_psg;
	required_device<ad7224_device> m_dac;
	required_device_array<adp_bus_device, 2> m_serienplan;
	required_device<adp_bus_device> m_servicet;
	required_device<adp_bus_device> m_maschine;
	required_device<adp_bus_device> m_muenzeinheit;
	devcb_read16 m_video_read_cb;
	devcb_write16 m_video_write_cb;
	devcb_read16 m_input_cb;
	devcb_write16 m_output_cb;
	devcb_write8 m_shift_cb;
	devcb_write8 m_duart_output_cb;
	devcb_read8 m_duart_input_cb;
	devcb_read8 m_psg_port_a_cb;
	devcb_write8 m_serienplan_cb[2];
	devcb_write_line m_serial_b_tx_cb;
	devcb_write_line m_irq_cb;
};

DECLARE_DEVICE_TYPE(ADP_STEUEREINHEIT, adp_steuereinheit_device)
INPUT_PORTS_EXTERN(adp_service_door);

#endif // MAME_ADP_ADP_STEUEREINHEIT_H
