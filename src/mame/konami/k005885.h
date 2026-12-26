// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Acho A. Tang, R. Belmont, hap
#ifndef MAME_KONAMI_K005885_H
#define MAME_KONAMI_K005885_H

#pragma once

#include "tilemap.h"


class k005885_device : public device_t, public device_gfx_interface, public device_video_interface
{
public:
	using tile_delegate = device_delegate<void (int attr, int &code, int &color)>;
	using sprite_delegate = device_delegate<void (int &code, int &color)>;

	// gfxinfo entry 0 is for tiles, entry 1 is for sprites (both 8x8)
	// the palette must have indirect entries, with the lookup PROM output in the low 4 bits of the index
	template <typename T, typename U>
	k005885_device(const machine_config &mconfig, const char *tag, device_t *owner, const gfx_decode_entry *gfxinfo, T &&palette_tag, U &&screen_tag)
		: k005885_device(mconfig, tag, owner, 0)
	{
		set_info(gfxinfo);
		set_palette(std::forward<T>(palette_tag));
		set_screen(std::forward<U>(screen_tag));
	}
	k005885_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// configuration
	auto set_irq_cb() { return m_irq_cb.bind(); }
	auto set_firq_cb() { return m_firq_cb.bind(); }
	auto set_nmi_cb() { return m_nmi_cb.bind(); }
	template <typename... T> void set_tile_callback(T &&... args) { m_tile_cb.set(std::forward<T>(args)...); }
	template <typename... T> void set_sprite_callback(T &&... args) { m_sprite_cb.set(std::forward<T>(args)...); }
	// sprite x adjustment, determined empirically (finalizr needs 1 pixel)
	void set_sprite_dx(int dx) { m_sprite_dx = dx; }

	void regs_map(address_map &map) ATTR_COLD;
	void videoram_map(address_map &map) ATTR_COLD;
	void spriteram_map(address_map &map) ATTR_COLD;

	uint8_t ctrl_r(offs_t offset) { return m_ctrlram[offset]; }
	void ctrl_w(offs_t offset, uint8_t data);
	uint8_t scroll_r(offs_t offset) { return m_scrollram[offset]; }
	void scroll_w(offs_t offset, uint8_t data) { m_scrollram[offset] = data; }

	void tilemap_draw(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, uint32_t flags = TILEMAP_DRAW_OPAQUE);
	void sprites_draw(bitmap_ind16 &bitmap, const rectangle &cliprect);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr int OVERLAY_WIDTH = 5 * 8;

	required_shared_ptr<uint8_t> m_videoram;
	required_shared_ptr<uint8_t> m_spriteram;

	devcb_write_line m_irq_cb;
	devcb_write_line m_firq_cb;
	devcb_write_line m_nmi_cb;
	tile_delegate m_tile_cb;
	sprite_delegate m_sprite_cb;
	int m_sprite_dx;

	// internal state
	uint8_t m_ctrlram[5];
	uint8_t m_scrollram[0x40];
	tilemap_t *m_tilemap;
	tilemap_t *m_overlay_tilemap;
	emu_timer *m_scanline_timer;

	bool flipscreen() const { return BIT(m_ctrlram[4], 3); }
	bool overlay_enabled() const { return BIT(m_ctrlram[3], 2); }
	bool single_tilemap() const { return BIT(m_ctrlram[2], 3) || overlay_enabled(); }

	void videoram_w(offs_t offset, uint8_t data);

	TILEMAP_MAPPER_MEMBER(tilemap_scan);
	TILE_GET_INFO_MEMBER(get_tile_info);
	TILE_GET_INFO_MEMBER(get_overlay_tile_info);
	void set_tile_info(tile_data &tileinfo, offs_t offset);
	rectangle main_area(const rectangle &cliprect) const;

	TIMER_CALLBACK_MEMBER(scanline);
};

DECLARE_DEVICE_TYPE(K005885, k005885_device)

#endif // MAME_KONAMI_K005885_H
