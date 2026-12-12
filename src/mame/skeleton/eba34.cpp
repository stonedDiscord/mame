// license:BSD-3-Clause
// copyright-holders:stonedDiscord
/*
    Japan Cash Machine Co., Ltd. EBA-34 bill acceptor.

    CPU: Renesas M32C/40 (24-bit address space, little-endian).
    Flash: 1 MiB, at CPU address 0xC00000–0xCFFFFF.
*/

#include "emu.h"

namespace {

class eba34_state : public driver_device
{
public:
	eba34_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag)
	{
	}

	void eba34(machine_config &config) ATTR_COLD;
};

void eba34_state::eba34(machine_config &config)
{
	// M32C/40 CPU not emulated yet.
}

static INPUT_PORTS_START( eba34 )
INPUT_PORTS_END

// v690-32, 27 AUG 2020 — newest known firmware, EUR5, ID003 GD-04
ROM_START( eba34 )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_69032_id063_eur5_gd.bin", 0x000000, 0x100000, CRC(2b3ba580) SHA1(412faf4020d22bfe41352fed6d89352164289d20) )
ROM_END

// v537-23, 17 JUN 2019 — EBA-34 SD3, EUR5, ID003 GD-04
ROM_START( eba34a )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_53723_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(ffe6912e) SHA1(a119cb4d715f4ac91ea6f89300a55d6a74f40edc) )
ROM_END

// v538-23, 28 AUG 2020 — EBA-34 SD3, EUR5, ID003 GD-04
ROM_START( eba34b )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_53823_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(d3dba364) SHA1(2b748bd0afe1a9ee9f7647f80a73f22e76995bda) )
ROM_END

// v535-23, 20 DEC 2018 — EBA-34 SD3, EUR5, ID003 GD-04
ROM_START( eba34c )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_53523_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(b188d5ae) SHA1(a6bcdf4dd010b32e5ec4e5657fc988ead2c83bb5) )
ROM_END

// v532-21, 09 DEC 2017 — EBA-34 SD3, EUR5, ID003 GD-04
ROM_START( eba34d )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_53221_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(55942a29) SHA1(8f2253b415f66ba504f806e0390a4c8b3437fd30) )
ROM_END

// v531-20, 26 MAY 2017 — EBA-34 SD3, EUR5, ID003 GD-04
ROM_START( eba34e )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_53120_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(aa4addb0) SHA1(d347eac823e361ac74bfa2605eaaf44dfb4a91d9) )
ROM_END

// v528-18, 02 FEB 2017 — EBA-34, EUR5, ID003 GD-04
ROM_START( eba34f )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_52818_id003_eur5_gd.bin", 0x000000, 0x100000, CRC(340202a4) SHA1(bc49147d1b0e38ec7ff8d2d29880993b2b17a1d3) )
ROM_END

// v527-19, 2019 — EBA-34 SD3, EUR2, ID062E
ROM_START( eba34g )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_52719_id062e_eur2.bin", 0x000000, 0x100000, CRC(ab039f74) SHA1(c4103d411f307aecb1fbd20eb312b120a7c8351b) )
ROM_END

// v527-19, 2019 — EBA-34 SD3, EUR2, ID063
ROM_START( eba34h )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "eba-34_sd3_52719_id063_eur2.bin", 0x000000, 0x100000, CRC(22c71415) SHA1(430465547a9688365fcff668ea77c221d9544428) )
ROM_END

// E30EUR2SD36352213 — EBA-30/34 INTERN R2.5 (EUR2)
ROM_START( eba34i )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "e30eur2sd36352213.bin", 0x000000, 0x100000, CRC(eeecc33d) SHA1(5a0e758a5cf4c7aac6d68f01970bc8057dcb7012) )
ROM_END

// E30EUR2SD3062E52213 — EBA-30/34 EXTERN R2.5 (EUR2, ID062E)
ROM_START( eba34j )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "e30eur2sd362e52213.bin", 0x000000, 0x100000, CRC(f4c36605) SHA1(0f1d8a250a5746037807192041e846ed242dd323) )
ROM_END

// E30EUR2SD36352415 — EBA-30/34 INTERN R3.0 (EUR2)
ROM_START( eba34k )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "e30eur2sd36352415.bin", 0x000000, 0x100000, CRC(722027da) SHA1(a78736e03ebbe8b1332c1d3b802cdff8291ef8e5) )
ROM_END

// E30EUR2SD36351812 — EBA-30/34 INTERN V5.18.12
ROM_START( eba34l )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "e30eur2sd36351812.bin", 0x000000, 0x100000, CRC(ab63aed0) SHA1(9a1dd5532984e5dcba4f91afa91b71ae3a701b02) )
ROM_END

// E30EUR2SD3062E51712 — EBA-30/34 EXTERN V5.17.12 (ID062E)
ROM_START( eba34m )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD( "e30eur2sd3062e51712.bin", 0x000000, 0x100000, CRC(c40c01e0) SHA1(6479ef3dddf3fe3f9788d0241b692eb553f400ae) )
ROM_END

} // anonymous namespace

SYST( 201?, eba34,  0,      0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 (v690-32, EUR5 ID003GD-04)",              MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34a, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v537-23, EUR5 ID003GD-04)",           MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 202?, eba34b, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v538-23, EUR5 ID003GD-04)",           MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34c, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v535-23, EUR5 ID003GD-04)",           MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34d, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v532-21, EUR5 ID003GD-04)",           MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34e, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v531-20, EUR5 ID003GD-04)",           MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34f, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 (v528-18, EUR5 ID003GD-04)",               MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34g, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v527-19, EUR2 ID062E)",               MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34h, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-34 SD3 (v527-19, EUR2 ID063)",                MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34i, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-30/34 INTERN R2.5 (EUR2)",                    MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34j, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-30/34 EXTERN R2.5 (EUR2 ID062E)",             MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34k, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-30/34 INTERN R3.0 (EUR2)",                    MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34l, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-30/34 INTERN V5.18.12 (EUR2)",                MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
SYST( 201?, eba34m, eba34,  0, eba34, eba34, eba34_state,  empty_init, "Japan Cash Machine", "EBA-30/34 EXTERN V5.17.12 (EUR2 ID062E)",         MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
