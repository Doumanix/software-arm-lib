/*
 * Telegram building blocks for the protocol tests of SYSTEM B (interface objects 1 to 5, connected property services).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#ifndef PROT_SYSTEMB_TELEGRAMS_H_
#define PROT_SYSTEMB_TELEGRAMS_H_

// The device of the protocol tests of SYSTEM B: manufacturer, device type and version of the application (Test_Case,
// BcuDefault::begin()) and the own address 10.0.0
constexpr int SYSTEMB_MANUFACTURER = 0x0004;
constexpr int SYSTEMB_DEVICE = 0x2060;
constexpr int SYSTEMB_VERSION = 0x01;
constexpr uint16_t SYSTEMB_OWN_ADDRESS = 0xA000;

/** Setup of a protocol test case of SYSTEM B: the own address and the telegram preparation */
inline void systemBSetup(Telegram* tel, const uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(SYSTEMB_OWN_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

/**
 * systemBSetup() with the verify mode: the ETS writes the tables with it, a write is answered with the written data
 * (DEVCTRL_MEM_AUTO_RESPONSE)
 */
inline void systemBSetupVerifyMode(Telegram* tel, const uint16_t telCount)
{
    systemBSetup(tel, telCount);
    bcuUnderTest->userRam->deviceControl() |= DEVCTRL_MEM_AUTO_RESPONSE;
}

// SYSTEM B: building blocks for one connected property exchange (request, T_ACK, response, T_ACK) with
// sequence number seq
// the sequence number has 4 bit
#define TPCI_DATA(seq) (0x43 + 4 * ((seq) & 0x0F))
#define TPCI_ACK(seq) (0xC2 + 4 * ((seq) & 0x0F))
#define TEL_ACK_TX(seq) {TEL_TX, 7, 1, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x60, TPCI_ACK(seq)}}
#define TEL_ACK_RX(seq) {TEL_RX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, TPCI_ACK(seq)}}
#define TEL_CONNECT {TEL_RX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x80}}
#define TEL_DISCONNECT {TEL_RX, 7, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x60, 0x81}}

#define TEL_DESC_READ(seq, obj, pid) \
    {TEL_RX, 11, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD8, obj, pid, 0x00}}, \
    TEL_ACK_TX(seq)
#define TEL_DESC_RESPONSE(seq, obj, pid, type, elems, access) \
    {TEL_TX, 15, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x68, TPCI_DATA(seq), 0xD9, obj, pid, 0x00, type, 0x00, elems, access}}, \
    TEL_ACK_RX(seq)

#define TEL_VALUE_READ(seq, obj, pid) \
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD5, obj, pid, 0x10, 0x01}}, \
    TEL_ACK_TX(seq)
#define TEL_VALUE_WRITE_1(seq, obj, pid, d0) \
    {TEL_RX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x10, 0x01, d0}}, \
    TEL_ACK_TX(seq)
#define TEL_VALUE_WRITE_5(seq, obj, pid, d0, d1, d2, d3, d4) \
    {TEL_RX, 17, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x10, 0x01, d0, d1, d2, d3, d4}}, \
    TEL_ACK_TX(seq)
#define TEL_VALUE_WRITE_10(seq, obj, pid, d0, d1, d2, d3, d4, d5, d6, d7, d8, d9) \
    {TEL_RX, 22, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, pid, 0x10, 0x01, \
      d0, d1, d2, d3, d4, d5, d6, d7, d8, d9}}, \
    TEL_ACK_TX(seq)
#define TEL_VALUE_RESPONSE_1(seq, obj, pid, d0) \
    {TEL_TX, 13, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x66, TPCI_DATA(seq), 0xD6, obj, pid, 0x10, 0x01, d0}}, \
    TEL_ACK_RX(seq)
#define TEL_VALUE_RESPONSE_2(seq, obj, pid, d0, d1) \
    {TEL_TX, 14, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x67, TPCI_DATA(seq), 0xD6, obj, pid, 0x10, 0x01, d0, d1}}, \
    TEL_ACK_RX(seq)
#define TEL_VALUE_RESPONSE_4(seq, obj, pid, d0, d1, d2, d3) \
    {TEL_TX, 16, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x69, TPCI_DATA(seq), 0xD6, obj, pid, 0x10, 0x01, d0, d1, d2, d3}}, \
    TEL_ACK_RX(seq)
#define TEL_VALUE_RESPONSE_5(seq, obj, pid, d0, d1, d2, d3, d4) \
    {TEL_TX, 17, 0, 0, nullptr, \
     {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6A, TPCI_DATA(seq), 0xD6, obj, pid, 0x10, 0x01, d0, d1, d2, d3, d4}}, \
    TEL_ACK_RX(seq)

// Property access with count and start index: the count is the upper nibble of the octet behind the property id. A
// rejected request is answered with count 0 and the unchanged start index (negative response).
#define TEL_VALUE_READ_AT(seq, obj, pid, count, start) \
    {TEL_RX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD5, obj, pid, \
                              (count) << 4, start}}, \
    TEL_ACK_TX(seq)
#define TEL_VALUE_RESPONSE_NEG(seq, obj, pid, start) \
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq), 0xD6, obj, pid, 0x00, start}}, \
    TEL_ACK_RX(seq)

// PID_LOAD_STATE_CONTROL (05h): write the load event, the response holds the new load state
#define TEL_LOAD_EVENT(seq, obj, event, state) \
    TEL_VALUE_WRITE_10(seq, obj, 0x05, event, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00), \
    TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)
// Additional Load Controls with the segment type 0Bh (data relative allocation), requested size 0x10
#define TEL_LOAD_ADDITIONAL(seq, obj, state) \
    TEL_VALUE_WRITE_10(seq, obj, 0x05, 0x03, 0x0B, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00), \
    TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)

// Data relative allocation (segment type 0Bh), the size is 16 bit here: size 4 octets, mode, fill, 2 reserved
#define TEL_START_LOADING(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x01, 0x02)
#define TEL_ALLOC(seq, obj, sizeH, sizeL, mode, fill, state) \
    TEL_VALUE_WRITE_10(seq, obj, 0x05, 0x03, 0x0B, 0x00, 0x00, sizeH, sizeL, mode, fill, 0x00, 0x00), \
    TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)
#define TEL_TABLE_REFERENCE(seq, obj, a0, a1) \
    TEL_VALUE_READ(seq, obj, 0x07), TEL_VALUE_RESPONSE_4(seq, obj, 0x07, 0x00, 0x00, a0, a1)
#define TEL_LOAD_STATE(seq, obj, state) TEL_VALUE_READ(seq, obj, 0x05), TEL_VALUE_RESPONSE_1(seq, obj, 0x05, state)
// PID_MCB_TABLE element 1 (KNX 03_05_01 Table 12): the size in the octets 0..3, CRC control byte and access 0, the
// CRC in the octets 6..7 is still 0
#define TEL_MCB_SIZE(seq, obj, s0, s1) \
    TEL_VALUE_READ(seq, obj, 0x1B), \
    {TEL_TX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(seq), 0xD6, obj, 0x1B, 0x10, 0x01, \
                              0x00, 0x00, s0, s1, 0x00, 0x00, 0x00, 0x00}}, \
    TEL_ACK_RX(seq)
// PID_MCB_TABLE element 1 with the size in the octets 0..3 and the CRC16 of the segment in the octets 6..7
#define TEL_MCB_SIZE_CRC(seq, obj, s0, s1, c0, c1) \
    TEL_VALUE_READ(seq, obj, 0x1B), \
    {TEL_TX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(seq), 0xD6, obj, 0x1B, 0x10, 0x01, \
                              0x00, 0x00, s0, s1, 0x00, 0x00, c0, c1}}, \
    TEL_ACK_RX(seq)
// PID_MCB_TABLE: one element of 8 octets with start index start, the request and the response with the element read
// back
#define TEL_MCB_WRITE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7) \
    {TEL_RX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, TPCI_DATA(seq), 0xD7, obj, 0x1B, 0x10, start, \
                              d0, d1, d2, d3, d4, d5, d6, d7}}, \
    TEL_ACK_TX(seq)
#define TEL_MCB_RESPONSE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7) \
    {TEL_TX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(seq), 0xD6, obj, 0x1B, 0x10, start, \
                              d0, d1, d2, d3, d4, d5, d6, d7}}, \
    TEL_ACK_RX(seq)
#define TEL_MCB_WRITE_ECHO(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7) \
    TEL_MCB_WRITE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7), \
    TEL_MCB_RESPONSE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7)
#define TEL_MCB_READ(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7) \
    TEL_VALUE_READ_AT(seq, obj, 0x1B, 1, start), TEL_MCB_RESPONSE(seq, obj, start, d0, d1, d2, d3, d4, d5, d6, d7)
// The same for the objects 1 to 3: the read and write access of their MCB is the lowest access level 3 (33h, KNX
// 03_05_01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5), set by the allocation, the Unload and the Master Reset
#define TEL_TABLE_MCB_SIZE(seq, obj, s0, s1) \
    TEL_VALUE_READ(seq, obj, 0x1B), \
    {TEL_TX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(seq), 0xD6, obj, 0x1B, 0x10, 0x01, \
                              0x00, 0x00, s0, s1, 0x00, 0x33, 0x00, 0x00}}, \
    TEL_ACK_RX(seq)
#define TEL_TABLE_MCB_SIZE_CRC(seq, obj, s0, s1, c0, c1) \
    TEL_VALUE_READ(seq, obj, 0x1B), \
    {TEL_TX, 20, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6D, TPCI_DATA(seq), 0xD6, obj, 0x1B, 0x10, 0x01, \
                              0x00, 0x00, s0, s1, 0x00, 0x33, c0, c1}}, \
    TEL_ACK_RX(seq)
// A_Memory_Read of 2 octets, the address is relative to the EEPROM start + 0x100 like for BCU1 (telegramPreparation())
#define TEL_MEMORY_READ_2(seq, hi, lo, d0, d1) \
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x63, TPCI_DATA(seq) - 1, 0x02, hi, lo}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 12, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x65, TPCI_DATA(seq) - 1, 0x42, hi, lo, d0, d1}}, \
    TEL_ACK_RX(seq)
// A_Memory_Write and A_Memory_Read of 8 octets, same addressing as TEL_MEMORY_READ_2. The device is in verify mode
// (DEVCTRL_MEM_AUTO_RESPONSE, see tc_setupVerifyMode()), so a write is answered with the written data.
#define TEL_MEMORY_WRITE_8(seq, hi, lo, d0, d1, d2, d3, d4, d5, d6, d7) \
    {TEL_RX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x6B, TPCI_DATA(seq) - 1, 0x88, hi, lo, \
                              d0, d1, d2, d3, d4, d5, d6, d7}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, TPCI_DATA(seq) - 1, 0x48, hi, lo, \
                              d0, d1, d2, d3, d4, d5, d6, d7}}, \
    TEL_ACK_RX(seq)
#define TEL_MEMORY_READ_8(seq, hi, lo, d0, d1, d2, d3, d4, d5, d6, d7) \
    {TEL_RX, 10, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x63, TPCI_DATA(seq) - 1, 0x08, hi, lo}}, \
    TEL_ACK_TX(seq), \
    {TEL_TX, 18, 0, 0, nullptr, {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x6B, TPCI_DATA(seq) - 1, 0x48, hi, lo, \
                              d0, d1, d2, d3, d4, d5, d6, d7}}, \
    TEL_ACK_RX(seq)

// Load event Unload (04h) and Load Completed (02h) with the new load state in the response
#define TEL_UNLOAD(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x04, 0x00)
#define TEL_LOAD_COMPLETED(seq, obj) TEL_LOAD_EVENT(seq, obj, 0x02, 0x01)

// Load ap1 (load procedure "ap1" of mask 07B0h), s is the sequence number of the first telegram, the procedure uses
// 25 numbers: unload the objects 5 to 1, start loading object 4, the objects 3, 1 and 2 with their data relative
// segments (sizes 16, 8 and 8 octets, allocated ascending from 0x3700), write the tables 3, 2 and 1 (the memory
// addresses 0x0500, 0x0518 and 0x0510 are 0x3700, 0x3718 and 0x3710) and read them back, write the version of the
// application program, load completed 4 to 1. The tables hold the octets 00h, 00h, 32h..3Fh (object 3), 20h..27h
// (object 2) and 10h..17h (object 1). The group object table starts with the number of group objects 0000h, so the
// running application does not evaluate it. The CRC16 of the segments (start value 1D0Fh, see test_prot_apci.cpp) are
// 9A1Dh (object 1), 7CA4h (object 2) and C319h (object 3). Object 4 has no segment.
#define TEL_LOAD_AP1_N 25
#define TEL_LOAD_AP1(s) \
    TEL_UNLOAD((s) + 0, 5), TEL_UNLOAD((s) + 1, 4), TEL_UNLOAD((s) + 2, 3), TEL_UNLOAD((s) + 3, 2), \
    TEL_UNLOAD((s) + 4, 1), \
    TEL_START_LOADING((s) + 5, 4), \
    TEL_START_LOADING((s) + 6, 3), TEL_ALLOC((s) + 7, 3, 0x00, 0x10, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 8, 1), TEL_ALLOC((s) + 9, 1, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_START_LOADING((s) + 10, 2), TEL_ALLOC((s) + 11, 2, 0x00, 0x08, 0x00, 0x00, 0x02), \
    TEL_MEMORY_WRITE_8((s) + 12, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_WRITE_8((s) + 13, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_WRITE_8((s) + 14, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_WRITE_8((s) + 15, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_MEMORY_READ_8((s) + 16, 0x05, 0x00, 0x00, 0x00, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37), \
    TEL_MEMORY_READ_8((s) + 17, 0x05, 0x08, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F), \
    TEL_MEMORY_READ_8((s) + 18, 0x05, 0x18, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27), \
    TEL_MEMORY_READ_8((s) + 19, 0x05, 0x10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17), \
    TEL_VALUE_WRITE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_VALUE_RESPONSE_5((s) + 20, 4, 0x0D, 0x00, 0x04, 0x20, 0x60, 0x01), \
    TEL_LOAD_COMPLETED((s) + 21, 4), TEL_LOAD_COMPLETED((s) + 22, 3), TEL_LOAD_COMPLETED((s) + 23, 2), \
    TEL_LOAD_COMPLETED((s) + 24, 1)

// step function to check applicationRunning() of the SYSTEM B under test
inline void checkSystemBApplicationRunning([[maybe_unused]] void* state, unsigned int running)
{
    CHECK(bcuUnderTest->applicationRunning() == (running != 0));
}

#define TEL_CHECK_APPLICATION_RUNNING(running) {LOOP, 0, 0, running, checkSystemBApplicationRunning, {0}}

#endif /* PROT_SYSTEMB_TELEGRAMS_H_ */
