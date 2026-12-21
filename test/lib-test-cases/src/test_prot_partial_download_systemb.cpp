/*
 * Protocol tests of the ETS load procedure "par" (Partial Download of the parameters) of SYSTEM B (mask version 07B0h).
 * The telegram sequence follows the procedures "ap1" and "par" of the mask version in the knx_master.xml of the
 * product database and the load procedures (merge parts 2, 4 and 7) of the application program of the product.
 * See KNX 03_05_03 3.9.3.6 for "par" and 3.5.1.2 for the data relative allocation.
 *
 * The application program of the product allocates the application program 1 (object 4) with 295 390 octets, which
 * does not fit into the allocation range of SYSTEM B (0x3700 to 0x3EFF, 0x800 = 2048 octets). The test uses 0x400
 * octets like the ETS on the bus (see loadAp1BusSegmentTelegrams): the subsegments of the three MCB elements (0x0A,
 * 0x200 and 0x100 octets) lie within the segment and each element has the CRC of its octets.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

#define LoadStateError (0x03)

// the ETS writes the tables with the verify mode, a write is answered with the written data
static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

#define TEL_UNLOAD(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x04, 0x00)
#define TEL_LOAD_COMPLETED(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x02, 0x01)

// Memory layout of the test: the segments are allocated ascending from 0x3700 (A_Memory_Write address 0x0500, relative
// to the start of the allocation range). The object 4 (application program 1) gets 0x400 octets at 0x3700, the object
// 3 (group object table) 0x10 octets at 0x3B00 (address 0x0900), the object 1 (address table) 8 octets at 0x3B10
// (0x0910) and the object 2 (association table) 8 octets at 0x3B18 (0x0918).
// The tables hold the octets 30h..3Fh (object 3), 20h..27h (object 2) and 10h..17h (object 1), the application
// program 1 the octets 40h..5Fh at 0x3700..0x371F and the fill FFh behind them (allocation with mode 1, fill FFh).
// The CRC16 of the segments (start value 1D0Fh, see test_prot_apci.cpp, recalculated from the memory content): octets
// 10h..17h 9A1Dh, 20h..27h 7CA4h, 30h..3Fh DB65h; the segment of 0x400 octets (40h..5Fh, then 992 x FFh) 3027h.
// The subsegments of the MCB elements are 0x3700..0x3709 (element 1), 0x370A..0x3909 (element 2) and 0x390A..0x3A09
// (element 3), see TEL_APP_MCB_READS.

// The three PID_MCB_TABLE writes of the merge part 2 of the application program, as the ETS sends them on the bus:
// the elements 1 to 3 with count 1 and 8 octets each (KNX 03_05_01 4.2.27 Table 12: size 4 octets, CRC control byte,
// access, CRC). The device answers with the written element. The element 1 divides the segment of 0x400 octets into
// subsegments of 0x0A, 0x200 (element 2) and 0x100 octets (element 3), together 0x30A octets within the segment. The
// allocation size of the object 4 stays 0x400, so the next table is allocated behind it.
#define TEL_APP_MCB_WRITES(s) \
    TEL_MCB_WRITE_ECHO((s) + 0, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00), \
    TEL_MCB_WRITE_ECHO((s) + 1, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, 0x00, 0x00), \
    TEL_MCB_WRITE_ECHO((s) + 2, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x00, 0x00)

// The ETS reads the three elements of PID_MCB_TABLE of the object 4 one by one with count 1 (merge 7). In Loaded each
// element has the CRC16 of its subsegment (03_05_01 4.2.27.1.2, start value 1D0Fh, see test_prot_apci.cpp); the
// subsegments lie within the segment of 0x400 octets. The element 3 covers 0x100 octets of the fill FFh after "ap1"
// and after "par": 581Ch (the value of the device on the bus). The element 1 (c0, c1) and the element 2 (c2, c3)
// depend on the application program: after "ap1" (octets 40h..5Fh, then FFh) EC3Fh over 40h..49h and 52A5h over the
// octets 4Ah..5Fh and 490 x FFh, after "par" (octets 60h..7Fh, then FFh) C9E0h over 60h..69h and 8C27h over the octets
// 6Ah..7Fh and 490 x FFh.
#define TEL_APP_MCB_READS_N 3
#define TEL_APP_MCB_READS(s, c0, c1, c2, c3) \
    TEL_MCB_READ((s) + 0, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, c0, c1), \
    TEL_MCB_READ((s) + 1, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, c2, c3), \
    TEL_MCB_READ((s) + 2, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x58, 0x1C)

// Load ap1 for the part "full" without the PID_MCB_TABLE writes of the application program, uses 26 sequence numbers.
// Procedure "ap1": unload the objects 5 to 1, load the object 4 (merge 2: allocation with mode 1 and fill FFh),
// load and allocate the objects 3, 1 and 2, write the application program 1 (merge 4), write the tables 3, 2 and 1,
// write the version of the application program 1 (the ETS replaces the placeholder 0000000000 by manufacturer 0004h,
// application 2060h, version 01, like in test_prot_load_procedure_systemb.cpp), load completed 4 to 1.
#define TEL_LOAD_AP1_FULL_N 26
#define TEL_LOAD_AP1_FULL(s) \
    TEL_UNLOAD((s) + 0, 5), TEL_UNLOAD((s) + 1, 4), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 2), \
    TEL_UNLOAD((s) + 4, 1), \
    TEL_START_LOADING((s) + 5, 4), TEL_ALLOC((s) + 6, 4, 0x04, 0x00, 0x01, 0xFF, 0x02), \
    TEL_START_LOADING((s) + 7, 3), TEL_ALLOC((s) + 8, 3, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 9, 1), TEL_ALLOC((s) + 10, 1, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 11, 2), TEL_ALLOC((s) + 12, 2, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 13, 0x05, 0x00, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47), \
    TEL_MEMORY_WRITE_8((s) + 14, 0x05, 0x08, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F), \
    TEL_MEMORY_WRITE_8((s) + 15, 0x05, 0x10, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57), \
    TEL_MEMORY_WRITE_8((s) + 16, 0x05, 0x18, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F), \
    TEL_MEMORY_WRITE_8((s) + 17, 0x09, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_WRITE_8((s) + 18, 0x09, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_WRITE_8((s) + 19, 0x09, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_WRITE_8((s) + 20, 0x09, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_VALUE_WRITE_5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 22, 4), TEL_LOAD_COMPLETED((s) + 23, 3), TEL_LOAD_COMPLETED((s) + 24, 2), \
    TEL_LOAD_COMPLETED((s) + 25, 1)

// Load ap1 for the part "full" of the application with the PID_MCB_TABLE writes, uses 29 sequence numbers: the
// steps of TEL_LOAD_AP1_FULL, the three writes of merge 2 follow the allocation of the object 4 (app_LoadProcedures).
#define TEL_LOAD_AP1_FULL_MCB_N 29
#define TEL_LOAD_AP1_FULL_MCB(s) \
    TEL_UNLOAD((s) + 0, 5), TEL_UNLOAD((s) + 1, 4), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 2), \
    TEL_UNLOAD((s) + 4, 1), \
    TEL_START_LOADING((s) + 5, 4), TEL_ALLOC((s) + 6, 4, 0x04, 0x00, 0x01, 0xFF, 0x02), \
    TEL_APP_MCB_WRITES((s) + 7), \
    TEL_START_LOADING((s) + 10, 3), TEL_ALLOC((s) + 11, 3, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 12, 1), TEL_ALLOC((s) + 13, 1, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 14, 2), TEL_ALLOC((s) + 15, 2, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 16, 0x05, 0x00, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47), \
    TEL_MEMORY_WRITE_8((s) + 17, 0x05, 0x08, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F), \
    TEL_MEMORY_WRITE_8((s) + 18, 0x05, 0x10, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57), \
    TEL_MEMORY_WRITE_8((s) + 19, 0x05, 0x18, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F), \
    TEL_MEMORY_WRITE_8((s) + 20, 0x09, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_WRITE_8((s) + 21, 0x09, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_WRITE_8((s) + 22, 0x09, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_WRITE_8((s) + 23, 0x09, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_VALUE_WRITE_5((s) + 24, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 24, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 25, 4), TEL_LOAD_COMPLETED((s) + 26, 3), TEL_LOAD_COMPLETED((s) + 27, 2), \
    TEL_LOAD_COMPLETED((s) + 28, 1)

// State of the tables after Load ap1 for "full", uses 12 sequence numbers
#define TEL_LOADED_AP1_TABLES_N 12
#define TEL_CHECK_LOADED_AP1_TABLES(s) \
    TEL_LOAD_STATE((s) + 0, 1, 0x01), TEL_LOAD_STATE((s) + 1, 2, 0x01), TEL_LOAD_STATE((s) + 2, 3, 0x01), \
    TEL_LOAD_STATE((s) + 3, 4, 0x01), TEL_LOAD_STATE((s) + 4, 5, 0x00), \
    TEL_TABLE_REFERENCE((s) + 5, 4, 0x37, 0x00), TEL_TABLE_REFERENCE((s) + 6, 3, 0x3B, 0x00), \
    TEL_TABLE_REFERENCE((s) + 7, 1, 0x3B, 0x10), TEL_TABLE_REFERENCE((s) + 8, 2, 0x3B, 0x18), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 9, 1, 0x00, 0x08, 0x9A, 0x1D), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 10, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 11, 3, 0x00, 0x10, 0xDB, 0x65)

// State after Load ap1 for "full" without the PID_MCB_TABLE writes, uses 13 sequence numbers: the element 1 of the
// object 4 holds the segment of 0x400 octets (without writes the element 1 is the whole segment, CRC 3027h)
#define TEL_LOADED_AP1_FULL_N 13
#define TEL_CHECK_LOADED_AP1_FULL(s) \
    TEL_CHECK_LOADED_AP1_TABLES(s), \
    TEL_MCB_SIZE_CRC((s) + 12, 4, 0x04, 0x00, 0x30, 0x27), \
    TEL_CHECK_APPLICATION_RUNNING(1)

// A new connection, the sequence numbers start at 0 again
#define TEL_RECONNECT TEL_DISCONNECT, TEL_CONNECT

// Partial Download "par" (load procedure "par"), uses 30 sequence numbers (TEL_PAR_N).
// Steps in the order of the procedure: read the base pointers of the objects 4 and 5 (LoadImageProp), unload 5 and 4,
// load 5 (merge 3 of the application is empty), compare the base pointer of the object 5, load 4, merge 2 of the
// application ("par": allocation with mode 0, the PID_MCB_TABLE writes), compare the base pointer of the object 4,
// then (not a step of the ETS, the test shows that unload and allocation with mode 0 keep the data: 03_05_03 p. 81
// "the same memory range with unchanged data") read the old octets 40h..5Fh at the base pointer,
// merge 5 (empty), merge 4 (write the application program 1, here with the octets 60h..7Fh), write the versions of the
// objects 5 and 4, load completed 5 and 4, merge 6 (empty), merge 7 (read PID_MCB_TABLE of the objects 1 to 3 and the
// three elements of the object 4, see TEL_APP_MCB_READS).
// The compare steps expect the value read before (03_05_03 3.9.3.6: "InlineData = *: data read in step 02/03", the ETS
// replaces the placeholder 00000000 of knx_master.xml). Page 81 of 03_05_03 requires for the partial download: after
// unloading and allocating again the same memory with mode "do not fill" the same base pointers are returned.
// The application program has no interface program, the segment of the object 5 is not allocated (base pointer 0).
#define TEL_PAR_N 30
#define TEL_PAR(s) \
    TEL_TABLE_REFERENCE((s) + 0, 4, 0x37, 0x00), TEL_TABLE_REFERENCE((s) + 1, 5, 0x00, 0x00), \
    TEL_UNLOAD((s) + 2, 5), TEL_UNLOAD((s) + 3, 4), \
    TEL_START_LOADING((s) + 4, 5), \
    TEL_TABLE_REFERENCE((s) + 5, 5, 0x00, 0x00), \
    TEL_START_LOADING((s) + 6, 4), TEL_ALLOC((s) + 7, 4, 0x04, 0x00, 0x00, 0x00, 0x02), \
    TEL_APP_MCB_WRITES((s) + 8), \
    TEL_TABLE_REFERENCE((s) + 11, 4, 0x37, 0x00), \
    TEL_MEMORY_READ_8((s) + 12, 0x05, 0x00, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47), \
    TEL_MEMORY_READ_8((s) + 13, 0x05, 0x08, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F), \
    TEL_MEMORY_READ_8((s) + 14, 0x05, 0x10, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57), \
    TEL_MEMORY_READ_8((s) + 15, 0x05, 0x18, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F), \
    TEL_MEMORY_WRITE_8((s) + 16, 0x05, 0x00, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67), \
    TEL_MEMORY_WRITE_8((s) + 17, 0x05, 0x08, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F), \
    TEL_MEMORY_WRITE_8((s) + 18, 0x05, 0x10, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77), \
    TEL_MEMORY_WRITE_8((s) + 19, 0x05, 0x18, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F), \
    TEL_VALUE_WRITE_5((s) + 20, 5, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 20, 5, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_WRITE_5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 22, 5), TEL_LOAD_COMPLETED((s) + 23, 4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 24, 1, 0x00, 0x08, 0x9A, 0x1D), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 25, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 26, 3, 0x00, 0x10, 0xDB, 0x65), \
    TEL_APP_MCB_READS((s) + 27, 0xC9, 0xE0, 0x8C, 0x27)

// State after "par", uses 25 sequence numbers.
// The segments of the tables 1 to 3 are unchanged, the application program
// 1 holds the octets 60h..7Fh at the same base pointer, the object 5 is loaded without a segment.
// The MCB of the object 4 holds the three elements of TEL_APP_MCB_WRITES with the CRC of their subsegments: the
// elements 1 and 2 with the CRC of the new octets 60h..69h and 6Ah..7Fh (followed by FFh), the element 3 unchanged.
#define TEL_PARTIAL_N 25
#define TEL_CHECK_PARTIAL(s) \
    TEL_LOAD_STATE((s) + 0, 1, 0x01), TEL_LOAD_STATE((s) + 1, 2, 0x01), TEL_LOAD_STATE((s) + 2, 3, 0x01), \
    TEL_LOAD_STATE((s) + 3, 4, 0x01), TEL_LOAD_STATE((s) + 4, 5, 0x01), \
    TEL_TABLE_REFERENCE((s) + 5, 1, 0x3B, 0x10), TEL_TABLE_REFERENCE((s) + 6, 2, 0x3B, 0x18), \
    TEL_TABLE_REFERENCE((s) + 7, 3, 0x3B, 0x00), TEL_TABLE_REFERENCE((s) + 8, 4, 0x37, 0x00), \
    TEL_TABLE_REFERENCE((s) + 9, 5, 0x00, 0x00), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 10, 1, 0x00, 0x08, 0x9A, 0x1D), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 11, 2, 0x00, 0x08, 0x7C, 0xA4), \
    TEL_TABLE_MCB_SIZE_CRC((s) + 12, 3, 0x00, 0x10, 0xDB, 0x65), \
    TEL_APP_MCB_READS((s) + 13, 0xC9, 0xE0, 0x8C, 0x27), \
    TEL_MCB_SIZE_CRC((s) + 16, 5, 0x00, 0x00, 0x00, 0x00), \
    TEL_MEMORY_READ_8((s) + 17, 0x09, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_READ_8((s) + 18, 0x09, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_READ_8((s) + 19, 0x09, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_READ_8((s) + 20, 0x09, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8((s) + 21, 0x05, 0x00, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67), \
    TEL_MEMORY_READ_8((s) + 22, 0x05, 0x08, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F), \
    TEL_MEMORY_READ_8((s) + 23, 0x05, 0x10, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77), \
    TEL_MEMORY_READ_8((s) + 24, 0x05, 0x18, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F), \
    TEL_CHECK_APPLICATION_RUNNING(1)

// The ETS gives up at a failed allocation (03_05_03 3.9.3.6 page 81: it expects the load state Error after an
// unsuccessful allocation). The complete ap1 of the application: after the allocation of the object 4 the three
// PID_MCB_TABLE writes follow (TEL_APP_MCB_WRITES). The allocation size of the object 4 stays, so the segments of the
// objects 3, 1 and 2 are allocated behind it and all tables reach Loaded with their CRC. Merge 7 reads PID_MCB_TABLE
// of the objects 1 to 3 and the three elements of the object 4 (TEL_APP_MCB_READS).
static Telegram loadAp1McbWritesTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1_FULL_MCB(0),
    TEL_CHECK_LOADED_AP1_TABLES(TEL_LOAD_AP1_FULL_MCB_N),
    TEL_CHECK_APPLICATION_RUNNING(1),
    TEL_TABLE_MCB_SIZE_CRC(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 0, 1, 0x00, 0x08, 0x9A, 0x1D),
    TEL_TABLE_MCB_SIZE_CRC(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 1, 2, 0x00, 0x08, 0x7C, 0xA4),
    TEL_TABLE_MCB_SIZE_CRC(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 2, 3, 0x00, 0x10, 0xDB, 0x65),
    TEL_APP_MCB_READS(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 3, 0xEC, 0x3F, 0x52, 0xA5),
    {END, 0, 0, 0, nullptr, {0}}
};

// Load ap1 ("full"), then the partial download of the parameters. The ETS ends "ap1" with a restart and connects
// again for "par".
static Telegram partialDownloadTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1_FULL(0),
    TEL_CHECK_LOADED_AP1_FULL(TEL_LOAD_AP1_FULL_N),
    TEL_RECONNECT,
    TEL_PAR(0),
    TEL_CHECK_PARTIAL(TEL_PAR_N),
    // The procedure ends with a confirmed restart (Master Reset, Erase Code 01h, 03_05_03 3.9.3.6 page 81). The test
    // simplifies this to the plain A_Restart like test_prot_load_procedure_systemb.cpp (the host test
    // cannot run the reset).
    {TEL_RX, 8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(TEL_PAR_N + TEL_PARTIAL_N), 0x80}},
    TEL_ACK_TX(TEL_PAR_N + TEL_PARTIAL_N),
    TEL_CHECK_APPLICATION_RUNNING(1),
    {END, 0, 0, 0, nullptr, {0}}
};

// The new segment of the application program does not fit into the gap of the old one (0x400 octets, requested 0x408).
// Behind the tables (0x3B20) only 0x3E0 octets are left of the range, so the allocation does not move the segment but
// fails: the load state is Error and the base pointer is 0, not the old one (0x3700). The compare step of the ETS
// cannot succeed and the ETS aborts (03_05_03 3.9.3.6 page 81: it expects the load state Error after an unsuccessful
// allocation). The case of a new base pointer behind the tables is testCaseAllocBehindTables
// (allocBehindTablesTelegrams).
static Telegram partialDownloadTooLargeTelegrams[] =
{
    TEL_CONNECT,
    TEL_LOAD_AP1_FULL(0),
    TEL_CHECK_LOADED_AP1_FULL(TEL_LOAD_AP1_FULL_N),
    TEL_RECONNECT,
    TEL_TABLE_REFERENCE(0, 4, 0x37, 0x00), TEL_TABLE_REFERENCE(1, 5, 0x00, 0x00),
    TEL_UNLOAD(2, 5), TEL_UNLOAD(3, 4),
    TEL_START_LOADING(4, 5), TEL_TABLE_REFERENCE(5, 5, 0x00, 0x00),
    TEL_START_LOADING(6, 4), TEL_ALLOC(7, 4, 0x04, 0x08, 0x00, 0x00, LoadStateError),
    TEL_LOAD_STATE(8, 4, LoadStateError),
    TEL_TABLE_REFERENCE(9, 4, 0x00, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// A_Memory_Write of 4 octets, same addressing and verify mode as TEL_MEMORY_WRITE_8
#define TEL_MEMORY_WRITE_4(seq, hi, lo, d0, d1, d2, d3) \
    {TEL_RX, 14, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x67, TPCI_DATA(seq) - 1, 0x84, hi, lo, d0, d1, d2, d3}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 14, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(seq) - 1, 0x44, hi, lo, d0, d1, d2, d3}}, \
    TEL_ACK_RX(seq)

// Load ap1 with the segment that the ETS allocates on the bus for the application program 1 of the product: 0x400
// octets with mode 1 and fill FFh at 0x3700, so the subsegments of the three MCB elements (0x0A, 0x200 and 0x100
// octets, 0x30A in total) lie within the segment. The ETS writes 8 octets "SBT07B0" with a terminating 0 at 0x3700
// and the octets A1h B2h C3h D4h at 0x3710, the rest of the segment keeps the fill. On Loaded each element has the
// CRC16 of its subsegment (03_05_01 4.2.27.1.2, start value 1D0Fh as in test_prot_apci.cpp): 5440h over 0x3700..0x3709,
// 2EE0h over 0x370A..0x3909 and 581Ch over 0x390A..0x3A09, the values that the device returned on the bus. The group
// object table is allocated behind the segment at 0x3B00.
static Telegram loadAp1BusSegmentTelegrams[] =
{
    TEL_CONNECT,
    TEL_UNLOAD(0, 5), TEL_UNLOAD(1, 4), TEL_UNLOAD(2, 3), TEL_UNLOAD(3, 2), TEL_UNLOAD(4, 1),
    TEL_START_LOADING(5, 4), TEL_ALLOC(6, 4, 0x04, 0x00, 0x01, 0xFF, 0x02),
    TEL_APP_MCB_WRITES(7),
    TEL_START_LOADING(10, 3), TEL_ALLOC(11, 3, 0x00, 0x0A, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(12, 4, 0x37, 0x00),
    TEL_MEMORY_WRITE_8(13, 0x05, 0x00, 0x53, 0x42, 0x54, 0x30, 0x37, 0x42, 0x30, 0x00),
    TEL_MEMORY_WRITE_4(14, 0x05, 0x10, 0xA1, 0xB2, 0xC3, 0xD4),
    TEL_LOAD_COMPLETED(15, 4),
    TEL_MCB_READ(16, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x54, 0x40),
    TEL_MCB_READ(17, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, 0x2E, 0xE0),
    TEL_MCB_READ(18, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x58, 0x1C),
    TEL_TABLE_REFERENCE(19, 3, 0x3B, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// Prepared head of the user EEPROM: the segments of the tables are set directly, like after inconsistent writes
static void tc_setupTable1Overlaps(Telegram* tel, uint16_t telCount)
{
    tc_setup(tel, telCount);
    auto* userEeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    userEeprom->setTableAddr(0, 0x36F0); // address table 0x36F0..0x370F reaches into the allocation range
    userEeprom->setAllocationSize(0, 0x20);
}

static void tc_setupTable1BelowRange(Telegram* tel, uint16_t telCount)
{
    tc_setup(tel, telCount);
    auto* userEeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    userEeprom->setTableAddr(0, 0x3400); // address table below the allocation range
    userEeprom->setAllocationSize(0, 0x08);
    userEeprom->setTableAddr(2, 0x3700); // group object table at the start of the range
    userEeprom->setAllocationSize(2, 0x10);
}

// A segment that covers 0x3700 excludes the start of the range: the new segment goes behind it (0x3710)
static Telegram allocOverlapsStartTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(2, 4, 0x37, 0x10),
    {END, 0, 0, 0, nullptr, {0}}
};

// A segment below the range is not a candidate: the result is never below 0x3700 (here behind the table at 0x3700)
static Telegram allocBelowRangeTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(2, 4, 0x37, 0x10),
    {END, 0, 0, 0, nullptr, {0}}
};

// An allocation of 0 octets ends in the load state Error with the error code 8 "memory allocation command with size 0
// received" (KNX 03_07_02 20.011, 03_05_01 4.2.28). No memory is allocated, the table reference is 0 (03_05_03
// 3.5.1.2: "In any other case the reference pointer shall be set to zero") and the MCB size is 0. The next segment gets
// the start of the range 0x3700. The Unload leads out of Error to Unloaded with the error code 0 (4.2.28).
#define PID_ERROR_CODE_TEST (0x1C)
#define ERROR_CODE_ALLOCATION_SIZE_ZERO (0x08)
static Telegram allocSizeZeroTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 1), TEL_ALLOC(1, 1, 0x00, 0x00, 0x00, 0x00, LoadStateError),
    TEL_VALUE_READ(2, 1, PID_ERROR_CODE_TEST),
    TEL_VALUE_RESPONSE_1(2, 1, PID_ERROR_CODE_TEST, ERROR_CODE_ALLOCATION_SIZE_ZERO),
    TEL_TABLE_REFERENCE(3, 1, 0x00, 0x00),
    TEL_TABLE_MCB_SIZE(4, 1, 0x00, 0x00),
    TEL_START_LOADING(5, 3), TEL_ALLOC(6, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(7, 3, 0x37, 0x00),
    TEL_TABLE_REFERENCE(8, 1, 0x00, 0x00),
    TEL_LOAD_STATE(9, 1, LoadStateError),
    TEL_UNLOAD(10, 1),
    TEL_LOAD_STATE(11, 1, 0x00),
    TEL_VALUE_READ(12, 1, PID_ERROR_CODE_TEST), TEL_VALUE_RESPONSE_1(12, 1, PID_ERROR_CODE_TEST, 0x00),
    {END, 0, 0, 0, nullptr, {0}}
};

// A segment that does not fit into the gap of the old one is allocated behind the other segments (KNX 03_05_03 3.5.1.2,
// data relative allocation ascending): the application program 1 (0x20 octets at 0x3700) is followed by the group
// object table (0x10 octets at 0x3720). After the Unload of the object 4 a request of 0x28 octets does not fit into the
// gap of 0x20 octets and gets the base pointer 0x3730 behind the table. Complements the failed allocation of
// partialDownloadTooLargeTelegrams, where no room is left behind the tables.
static Telegram allocBehindTablesTelegrams[] =
{
    TEL_CONNECT,
    TEL_START_LOADING(0, 4), TEL_ALLOC(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    TEL_START_LOADING(2, 3), TEL_ALLOC(3, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(4, 4, 0x37, 0x00), TEL_TABLE_REFERENCE(5, 3, 0x37, 0x20),
    TEL_UNLOAD(6, 4),
    TEL_START_LOADING(7, 4), TEL_ALLOC(8, 4, 0x00, 0x28, 0x00, 0x00, 0x02),
    TEL_TABLE_REFERENCE(9, 4, 0x37, 0x30),
    {END, 0, 0, 0, nullptr, {0}}
};

#define PROCEDURE_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = {TITLE, MANUFACTURER, DEVICE, VERSION, 0, nullptr, tc_setup, nullptr, nullptr, nullptr, \
                             TELEGRAMS}
PROCEDURE_TEST_CASE(testCaseLoadAp1McbWrites, "SYSTEM B procedure Load ap1 with MCB writes",
                    loadAp1McbWritesTelegrams);
PROCEDURE_TEST_CASE(testCaseLoadAp1BusSegment, "SYSTEM B procedure Load ap1 with the segment of the ETS",
                    loadAp1BusSegmentTelegrams);
PROCEDURE_TEST_CASE(testCasePartialDownload, "SYSTEM B procedure par", partialDownloadTelegrams);
PROCEDURE_TEST_CASE(testCasePartialDownloadTooLarge, "SYSTEM B procedure par, segment too large",
                    partialDownloadTooLargeTelegrams);
static Test_Case testCaseAllocOverlapsStart = {"SYSTEM B allocation, segment covers the range start", MANUFACTURER,
    DEVICE, VERSION, 0, nullptr, tc_setupTable1Overlaps, nullptr, nullptr, nullptr, allocOverlapsStartTelegrams};
static Test_Case testCaseAllocBelowRange = {"SYSTEM B allocation, segment below the range", MANUFACTURER,
    DEVICE, VERSION, 0, nullptr, tc_setupTable1BelowRange, nullptr, nullptr, nullptr, allocBelowRangeTelegrams};
PROCEDURE_TEST_CASE(testCaseAllocSizeZero, "SYSTEM B allocation of 0 octets", allocSizeZeroTelegrams);
PROCEDURE_TEST_CASE(testCaseAllocBehindTables, "SYSTEM B allocation, segment behind the tables",
                    allocBehindTablesTelegrams);

TEST_CASE("SYSTEM B partial download", "[protocol][partial-download][systemB]")
{
    executeTest(BCU_07B0, &testCaseLoadAp1McbWrites);
    executeTest(BCU_07B0, &testCasePartialDownload);
    executeTest(BCU_07B0, &testCasePartialDownloadTooLarge);
    executeTest(BCU_07B0, &testCaseAllocOverlapsStart);
    executeTest(BCU_07B0, &testCaseAllocBelowRange);
    executeTest(BCU_07B0, &testCaseAllocSizeZero);
    executeTest(BCU_07B0, &testCaseAllocBehindTables);
}

// The MCB elements 2 and 3 get the CRC of their subsegments when the segment is as large as the ETS allocates it
TEST_CASE("SYSTEM B procedure Load ap1 with the segment of the ETS", "[protocol][partial-download][systemB]")
{
    executeTest(BCU_07B0, &testCaseLoadAp1BusSegment);
}
