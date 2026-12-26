/*
 * Protocol tests of the ETS load procedure "par" (Partial Download of the parameters) of SYSTEM B (mask version 07B0h).
 * The telegram sequence follows the procedures "ap1" and "par" of the mask version in the knx_master.xml of the
 * product database and the load procedures of the application program of the product.
 * See KNX 03_05_03 3.9.3.6 for "par" and 3.5.1.2 for the data relative allocation.
 *
 * The application program of the product allocates the application program 1 (object 4) with 295 390 octets, which
 * does not fit into the allocation range of SYSTEM B (from 0x3700 up to UserEepromSYSTEMB::ALLOCATION_END). The test
 * uses 0x400 octets like the ETS on the bus (see loadAp1BusSegmentTelegrams): the subsegments of the three MCB
 * elements (0x0A, 0x200 and 0x100 octets) lie within the segment and each element has the CRC of its octets.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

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
static Telegrams telAppMcbWrites(const int s)
{
    return telegrams(
        telMcbWriteEcho((s) + 0, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x00, 0x00),
        telMcbWriteEcho((s) + 1, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, 0x00, 0x00),
        telMcbWriteEcho((s) + 2, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x00, 0x00));
}

// The ETS reads the three elements of PID_MCB_TABLE of the object 4 one by one with count 1 (merge 7). In Loaded each
// element has the CRC16 of its subsegment (03_05_01 4.2.27.1.2, start value 1D0Fh, see test_prot_apci.cpp); the
// subsegments lie within the segment of 0x400 octets. The element 3 covers 0x100 octets of the fill FFh after "ap1"
// and after "par": 581Ch (the value of the device on the bus). The element 1 (c0, c1) and the element 2 (c2, c3)
// depend on the application program: after "ap1" (octets 40h..5Fh, then FFh) EC3Fh over 40h..49h and 52A5h over the
// octets 4Ah..5Fh and 490 x FFh, after "par" (octets 60h..7Fh, then FFh) C9E0h over 60h..69h and 8C27h over the octets
// 6Ah..7Fh and 490 x FFh.
#define TEL_APP_MCB_READS_N 3
static Telegrams telAppMcbReads(const int s, const int c0, const int c1, const int c2, const int c3)
{
    return telegrams(
        telMcbRead((s) + 0, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, c0, c1),
        telMcbRead((s) + 1, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, c2, c3),
        telMcbRead((s) + 2, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x58, 0x1C));
}

// Load ap1 for the part "full" of the application, uses TEL_LOAD_AP1_FULL_N sequence numbers, with @p mcbWrites
// TEL_LOAD_AP1_FULL_MCB_N. Procedure "ap1": unload the objects 5 to 1, load the object 4 (merge 2: allocation with
// mode 1 and fill FFh, with @p mcbWrites followed by the three PID_MCB_TABLE writes of merge 2, app_LoadProcedures),
// load and allocate the objects 3, 1 and 2, write the application program 1 (merge 4), write the tables 3, 2 and 1,
// write the version of the application program 1 (the ETS replaces the placeholder 0000000000 by manufacturer 0004h,
// application 2060h, version 01, like in test_prot_load_procedure_systemb.cpp), load completed 4 to 1.
constexpr int APP_MCB_WRITES_N = 3; // the sequence numbers of telAppMcbWrites()
#define TEL_LOAD_AP1_FULL_N 26
#define TEL_LOAD_AP1_FULL_MCB_N (TEL_LOAD_AP1_FULL_N + APP_MCB_WRITES_N)
static Telegrams telLoadAp1Full(const int s, const bool mcbWrites)
{
    Telegrams sequence =
            telegrams(telUnload(s + 0, 5), telUnload(s + 1, 4), telUnload(s + 2, 3), telUnload(s + 3, 2),
                      telUnload(s + 4, 1), telStartLoading(s + 5, 4), telAlloc(s + 6, 4, 0x04, 0x00, 0x01, 0xFF, 0x02));
    int next = s + 7; // the sequence number of the next step
    if (mcbWrites)
    {
        sequence = telegrams(sequence, telAppMcbWrites(next));
        next += APP_MCB_WRITES_N;
    }
    return telegrams(sequence,
        telStartLoading(next + 0, 3), telAlloc(next + 1, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
        telStartLoading(next + 2, 1), telAlloc(next + 3, 1, 0x00, 0x08, 0x00, 0x00, 0x02),
        telStartLoading(next + 4, 2), telAlloc(next + 5, 2, 0x00, 0x08, 0x00, 0x00, 0x02),
        telMemoryWrite8(next + 6, 0x05, 0x00, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47),
        telMemoryWrite8(next + 7, 0x05, 0x08, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F),
        telMemoryWrite8(next + 8, 0x05, 0x10, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57),
        telMemoryWrite8(next + 9, 0x05, 0x18, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F),
        telMemoryWrite8(next + 10, 0x09, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37),
        telMemoryWrite8(next + 11, 0x09, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F),
        telMemoryWrite8(next + 12, 0x09, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27),
        telMemoryWrite8(next + 13, 0x09, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17),
        telValueWrite5(next + 14, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telValueResponse5(next + 14, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telLoadCompleted(next + 15, 4), telLoadCompleted(next + 16, 3), telLoadCompleted(next + 17, 2),
        telLoadCompleted(next + 18, 1));
}

// State of the tables after Load ap1 for "full", uses 12 sequence numbers
#define TEL_LOADED_AP1_TABLES_N 12
static Telegrams telCheckLoadedAp1Tables(const int s)
{
    return telegrams(
        telLoadState((s) + 0, 1, 0x01), telLoadState((s) + 1, 2, 0x01), telLoadState((s) + 2, 3, 0x01),
        telLoadState((s) + 3, 4, 0x01), telLoadState((s) + 4, 5, 0x00),
        telTableReference((s) + 5, 4, 0x37, 0x00), telTableReference((s) + 6, 3, 0x3B, 0x00),
        telTableReference((s) + 7, 1, 0x3B, 0x10), telTableReference((s) + 8, 2, 0x3B, 0x18),
        telTableMcbSizeCrc((s) + 9, 1, 0x00, 0x08, 0x9A, 0x1D),
        telTableMcbSizeCrc((s) + 10, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc((s) + 11, 3, 0x00, 0x10, 0xDB, 0x65));
}

// State after Load ap1 for "full" without the PID_MCB_TABLE writes, uses 13 sequence numbers: the element 1 of the
// object 4 holds the segment of 0x400 octets (without writes the element 1 is the whole segment, CRC 3027h)
#define TEL_LOADED_AP1_FULL_N 13
static Telegrams telCheckLoadedAp1Full(const int s)
{
    return telegrams(
        telCheckLoadedAp1Tables(s),
        telMcbSizeCrc((s) + 12, 4, 0x04, 0x00, 0x30, 0x27),
        telCheckApplicationRunning(1));
}

// A new connection, the sequence numbers start at 0 again
static Telegrams telReconnect()
{
    return telegrams(
        telDisconnect(), telConnect());
}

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
static Telegrams telPar(const int s)
{
    return telegrams(
        telTableReference((s) + 0, 4, 0x37, 0x00), telTableReference((s) + 1, 5, 0x00, 0x00),
        telUnload((s) + 2, 5), telUnload((s) + 3, 4),
        telStartLoading((s) + 4, 5),
        telTableReference((s) + 5, 5, 0x00, 0x00),
        telStartLoading((s) + 6, 4), telAlloc((s) + 7, 4, 0x04, 0x00, 0x00, 0x00, 0x02),
        telAppMcbWrites((s) + 8),
        telTableReference((s) + 11, 4, 0x37, 0x00),
        telMemoryRead8((s) + 12, 0x05, 0x00, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47),
        telMemoryRead8((s) + 13, 0x05, 0x08, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F),
        telMemoryRead8((s) + 14, 0x05, 0x10, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57),
        telMemoryRead8((s) + 15, 0x05, 0x18, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F),
        telMemoryWrite8((s) + 16, 0x05, 0x00, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67),
        telMemoryWrite8((s) + 17, 0x05, 0x08, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F),
        telMemoryWrite8((s) + 18, 0x05, 0x10, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77),
        telMemoryWrite8((s) + 19, 0x05, 0x18, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F),
        telValueWrite5((s) + 20, 5, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telValueResponse5((s) + 20, 5, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telValueWrite5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telValueResponse5((s) + 21, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01),
        telLoadCompleted((s) + 22, 5), telLoadCompleted((s) + 23, 4),
        telTableMcbSizeCrc((s) + 24, 1, 0x00, 0x08, 0x9A, 0x1D),
        telTableMcbSizeCrc((s) + 25, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc((s) + 26, 3, 0x00, 0x10, 0xDB, 0x65),
        telAppMcbReads((s) + 27, 0xC9, 0xE0, 0x8C, 0x27));
}

// State after "par", uses 25 sequence numbers.
// The segments of the tables 1 to 3 are unchanged, the application program
// 1 holds the octets 60h..7Fh at the same base pointer, the object 5 is loaded without a segment.
// The MCB of the object 4 holds the three elements of TEL_APP_MCB_WRITES with the CRC of their subsegments: the
// elements 1 and 2 with the CRC of the new octets 60h..69h and 6Ah..7Fh (followed by FFh), the element 3 unchanged.
#define TEL_PARTIAL_N 25
static Telegrams telCheckPartial(const int s)
{
    return telegrams(
        telLoadState((s) + 0, 1, 0x01), telLoadState((s) + 1, 2, 0x01), telLoadState((s) + 2, 3, 0x01),
        telLoadState((s) + 3, 4, 0x01), telLoadState((s) + 4, 5, 0x01),
        telTableReference((s) + 5, 1, 0x3B, 0x10), telTableReference((s) + 6, 2, 0x3B, 0x18),
        telTableReference((s) + 7, 3, 0x3B, 0x00), telTableReference((s) + 8, 4, 0x37, 0x00),
        telTableReference((s) + 9, 5, 0x00, 0x00),
        telTableMcbSizeCrc((s) + 10, 1, 0x00, 0x08, 0x9A, 0x1D),
        telTableMcbSizeCrc((s) + 11, 2, 0x00, 0x08, 0x7C, 0xA4),
        telTableMcbSizeCrc((s) + 12, 3, 0x00, 0x10, 0xDB, 0x65),
        telAppMcbReads((s) + 13, 0xC9, 0xE0, 0x8C, 0x27),
        telMcbSizeCrc((s) + 16, 5, 0x00, 0x00, 0x00, 0x00),
        telMemoryRead8((s) + 17, 0x09, 0x00, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37),
        telMemoryRead8((s) + 18, 0x09, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F),
        telMemoryRead8((s) + 19, 0x09, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27),
        telMemoryRead8((s) + 20, 0x09, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17),
        telMemoryRead8((s) + 21, 0x05, 0x00, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67),
        telMemoryRead8((s) + 22, 0x05, 0x08, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F),
        telMemoryRead8((s) + 23, 0x05, 0x10, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77),
        telMemoryRead8((s) + 24, 0x05, 0x18, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F),
        telCheckApplicationRunning(1));
}

// The ETS gives up at a failed allocation (03_05_03 3.9.3.6 page 81: it expects the load state Error after an
// unsuccessful allocation). The complete ap1 of the application: after the allocation of the object 4 the three
// PID_MCB_TABLE writes follow (TEL_APP_MCB_WRITES). The allocation size of the object 4 stays, so the segments of the
// objects 3, 1 and 2 are allocated behind it and all tables reach Loaded with their CRC. Merge 7 reads PID_MCB_TABLE
// of the objects 1 to 3 and the three elements of the object 4 (TEL_APP_MCB_READS).
static Telegrams loadAp1McbWritesTelegrams = telegrams(
    telConnect(),
    telLoadAp1Full(0, true),
    telCheckLoadedAp1Tables(TEL_LOAD_AP1_FULL_MCB_N),
    telCheckApplicationRunning(1),
    telTableMcbSizeCrc(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 0, 1, 0x00, 0x08, 0x9A, 0x1D),
    telTableMcbSizeCrc(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 1, 2, 0x00, 0x08, 0x7C, 0xA4),
    telTableMcbSizeCrc(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 2, 3, 0x00, 0x10, 0xDB, 0x65),
    telAppMcbReads(TEL_LOAD_AP1_FULL_MCB_N + TEL_LOADED_AP1_TABLES_N + 3, 0xEC, 0x3F, 0x52, 0xA5),
    tel(END, 0, 0, 0, nullptr, {0}));

// Load ap1 ("full"), then the partial download of the parameters. The ETS ends "ap1" with a restart and connects
// again for "par".
static Telegrams partialDownloadTelegrams = telegrams(
    telConnect(),
    telLoadAp1Full(0, false),
    telCheckLoadedAp1Full(TEL_LOAD_AP1_FULL_N),
    telReconnect(),
    telPar(0),
    telCheckPartial(TEL_PAR_N),
    // The procedure ends with a confirmed restart (Master Reset, Erase Code 01h, 03_05_03 3.9.3.6 page 81). The test
    // simplifies this to the plain A_Restart like test_prot_load_procedure_systemb.cpp (the host test
    // cannot run the reset).
    tel(TEL_RX, 8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, tpciData(TEL_PAR_N + TEL_PARTIAL_N), 0x80}),
    telAckTx(TEL_PAR_N + TEL_PARTIAL_N),
    telCheckApplicationRunning(1),
    tel(END, 0, 0, 0, nullptr, {0}));

// The new segment of the application program does not fit into the gap of the old one (0x400 octets, requested at least
// 0x408) and not behind the tables (0x3B20) up to the end of the range, so the allocation does not move the segment but
// fails: the load state is Error and the base pointer is 0, not the old one (0x3700). The compare step of the ETS
// cannot succeed and the ETS aborts (03_05_03 3.9.3.6 page 81: it expects the load state Error after an unsuccessful
// allocation). The case of a new base pointer behind the tables is testCaseAllocBehindTables
// (allocBehindTablesTelegrams.data()).
// more than the gap of the old segment (0x400 octets)
constexpr uint32_t GAP_REQUEST = 0x408;
// behind the tables of the test
constexpr uint32_t TABLES_END = 0x3B20;
constexpr int OCTET_VALUES = 256;
constexpr uint32_t NOT_FITTING_REQUEST = std::max(GAP_REQUEST, UserEepromSYSTEMB::ALLOCATION_END - TABLES_END + 1);
static Telegrams partialDownloadTooLargeTelegrams = telegrams(
    telConnect(),
    telLoadAp1Full(0, false),
    telCheckLoadedAp1Full(TEL_LOAD_AP1_FULL_N),
    telReconnect(),
    telTableReference(0, 4, 0x37, 0x00), telTableReference(1, 5, 0x00, 0x00),
    telUnload(2, 5), telUnload(3, 4),
    telStartLoading(4, 5), telTableReference(5, 5, 0x00, 0x00),
    telStartLoading(6, 4),
    telAlloc(7, 4, NOT_FITTING_REQUEST / OCTET_VALUES, NOT_FITTING_REQUEST % OCTET_VALUES, 0x00, 0x00,
             LOAD_STATE_ERROR),
    telLoadState(8, 4, LOAD_STATE_ERROR),
    telTableReference(9, 4, 0x00, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// A_Memory_Write of 4 octets, same addressing and verify mode as telMemoryWrite8()
static Telegrams telMemoryWrite4(const int seq, const int hi, const int lo, const int d0, const int d1, const int d2,
                                 const int d3)
{
    return telegrams(
        tel(TEL_RX, 14, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x67, tpciData(seq) - 1, 0x84, hi, lo, d0, d1, d2, d3}),
        telAckTx(seq),
        tel(TEL_TX, 14, 0, 0, nullptr,
        {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, tpciData(seq) - 1, 0x44, hi, lo, d0, d1, d2, d3}),
        telAckRx(seq));
}

// Load ap1 with the segment that the ETS allocates on the bus for the application program 1 of the product: 0x400
// octets with mode 1 and fill FFh at 0x3700, so the subsegments of the three MCB elements (0x0A, 0x200 and 0x100
// octets, 0x30A in total) lie within the segment. The ETS writes 8 octets "SBT07B0" with a terminating 0 at 0x3700
// and the octets A1h B2h C3h D4h at 0x3710, the rest of the segment keeps the fill. On Loaded each element has the
// CRC16 of its subsegment (03_05_01 4.2.27.1.2, start value 1D0Fh as in test_prot_apci.cpp): 5440h over 0x3700..0x3709,
// 2EE0h over 0x370A..0x3909 and 581Ch over 0x390A..0x3A09, the values that the device returned on the bus. The group
// object table is allocated behind the segment at 0x3B00.
static Telegrams loadAp1BusSegmentTelegrams = telegrams(
    telConnect(),
    telUnload(0, 5), telUnload(1, 4), telUnload(2, 3), telUnload(3, 2), telUnload(4, 1),
    telStartLoading(5, 4), telAlloc(6, 4, 0x04, 0x00, 0x01, 0xFF, 0x02),
    telAppMcbWrites(7),
    telStartLoading(10, 3), telAlloc(11, 3, 0x00, 0x0A, 0x00, 0x00, 0x02),
    telTableReference(12, 4, 0x37, 0x00),
    telMemoryWrite8(13, 0x05, 0x00, 0x53, 0x42, 0x54, 0x30, 0x37, 0x42, 0x30, 0x00),
    telMemoryWrite4(14, 0x05, 0x10, 0xA1, 0xB2, 0xC3, 0xD4),
    telLoadCompleted(15, 4),
    telMcbRead(16, 4, 0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x32, 0x54, 0x40),
    telMcbRead(17, 4, 0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x32, 0x2E, 0xE0),
    telMcbRead(18, 4, 0x03, 0x00, 0x00, 0x01, 0x00, 0x01, 0x32, 0x58, 0x1C),
    telTableReference(19, 3, 0x3B, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// Prepared head of the user EEPROM: the segments of the tables are set directly, like after inconsistent writes
static void tc_setupTable1Overlaps(Telegram* tel, uint16_t telCount)
{
    systemBSetupVerifyMode(tel, telCount);
    auto* userEeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    userEeprom->store().setTableAddr(0, 0x36F0); // address table 0x36F0..0x370F reaches into the allocation range
    userEeprom->store().setAllocationSize(0, 0x20);
}

static void tc_setupTable1BelowRange(Telegram* tel, uint16_t telCount)
{
    systemBSetupVerifyMode(tel, telCount);
    auto* userEeprom = static_cast<UserEepromSYSTEMB*>(bcuUnderTest->userEeprom);
    userEeprom->store().setTableAddr(0, 0x3400); // address table below the allocation range
    userEeprom->store().setAllocationSize(0, 0x08);
    userEeprom->store().setTableAddr(2, 0x3700); // group object table at the start of the range
    userEeprom->store().setAllocationSize(2, 0x10);
}

// A segment that covers 0x3700 excludes the start of the range: the new segment goes behind it (0x3710)
static Telegrams allocOverlapsStartTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(2, 4, 0x37, 0x10),
    tel(END, 0, 0, 0, nullptr, {0}));

// A segment below the range is not a candidate: the result is never below 0x3700 (here behind the table at 0x3700)
static Telegrams allocBelowRangeTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telTableReference(2, 4, 0x37, 0x10),
    tel(END, 0, 0, 0, nullptr, {0}));

// An allocation of 0 octets ends in the load state Error with the error code 8 "memory allocation command with size 0
// received" (KNX 03_07_02 20.011, 03_05_01 4.2.28). No memory is allocated, the table reference is 0 (03_05_03
// 3.5.1.2: "In any other case the reference pointer shall be set to zero") and the MCB size is 0. The next segment gets
// the start of the range 0x3700. The Unload leads out of Error to Unloaded with the error code 0 (4.2.28).
static Telegrams allocSizeZeroTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 1), telAlloc(1, 1, 0x00, 0x00, 0x00, 0x00, LOAD_STATE_ERROR),
    telValueRead(2, 1, PID_ERROR_CODE_TEST),
    telValueResponse1(2, 1, PID_ERROR_CODE_TEST, ERROR_CODE_ALLOCATION_SIZE_ZERO),
    telTableReference(3, 1, 0x00, 0x00),
    telTableMcbSize(4, 1, 0x00, 0x00),
    telStartLoading(5, 3), telAlloc(6, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(7, 3, 0x37, 0x00),
    telTableReference(8, 1, 0x00, 0x00),
    telLoadState(9, 1, LOAD_STATE_ERROR),
    telUnload(10, 1),
    telLoadState(11, 1, 0x00),
    telValueRead(12, 1, PID_ERROR_CODE_TEST), telValueResponse1(12, 1, PID_ERROR_CODE_TEST, 0x00),
    tel(END, 0, 0, 0, nullptr, {0}));

// A segment that does not fit into the gap of the old one is allocated behind the other segments (KNX 03_05_03 3.5.1.2,
// data relative allocation ascending): the application program 1 (0x20 octets at 0x3700) is followed by the group
// object table (0x10 octets at 0x3720). After the Unload of the object 4 a request of 0x28 octets does not fit into the
// gap of 0x20 octets and gets the base pointer 0x3730 behind the table. Complements the failed allocation of
// partialDownloadTooLargeTelegrams.data(), where no room is left behind the tables.
static Telegrams allocBehindTablesTelegrams = telegrams(
    telConnect(),
    telStartLoading(0, 4), telAlloc(1, 4, 0x00, 0x20, 0x00, 0x00, 0x02),
    telStartLoading(2, 3), telAlloc(3, 3, 0x00, 0x10, 0x00, 0x00, 0x02),
    telTableReference(4, 4, 0x37, 0x00), telTableReference(5, 3, 0x37, 0x20),
    telUnload(6, 4),
    telStartLoading(7, 4), telAlloc(8, 4, 0x00, 0x28, 0x00, 0x00, 0x02),
    telTableReference(9, 4, 0x37, 0x30),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseLoadAp1McbWrites =
    makeSystemBTestCase("SYSTEM B procedure Load ap1 with MCB writes",
                        loadAp1McbWritesTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseLoadAp1BusSegment =
    makeSystemBTestCase("SYSTEM B procedure Load ap1 with the segment of the ETS",
                        loadAp1BusSegmentTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCasePartialDownload =
    makeSystemBTestCase("SYSTEM B procedure par", partialDownloadTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCasePartialDownloadTooLarge =
    makeSystemBTestCase("SYSTEM B procedure par, segment too large",
                        partialDownloadTooLargeTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseAllocOverlapsStart = {"SYSTEM B allocation, segment covers the range start",
    SYSTEMB_MANUFACTURER, SYSTEMB_DEVICE, SYSTEMB_VERSION, 0, nullptr, tc_setupTable1Overlaps, nullptr, nullptr,
    nullptr, allocOverlapsStartTelegrams.data()};
static Test_Case testCaseAllocBelowRange = {"SYSTEM B allocation, segment below the range", SYSTEMB_MANUFACTURER,
    SYSTEMB_DEVICE, SYSTEMB_VERSION, 0, nullptr, tc_setupTable1BelowRange, nullptr, nullptr, nullptr,
    allocBelowRangeTelegrams.data()};
static Test_Case testCaseAllocSizeZero =
    makeSystemBTestCase("SYSTEM B allocation of 0 octets",
                        allocSizeZeroTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseAllocBehindTables =
    makeSystemBTestCase("SYSTEM B allocation, segment behind the tables",
                        allocBehindTablesTelegrams.data(), systemBSetupVerifyMode, nullptr);

TEST_CASE("SYSTEM B partial download", "[protocol][partial-download][systemb]")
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
TEST_CASE("SYSTEM B procedure Load ap1 with the segment of the ETS", "[protocol][partial-download][systemb]")
{
    executeTest(BCU_07B0, &testCaseLoadAp1BusSegment);
}
