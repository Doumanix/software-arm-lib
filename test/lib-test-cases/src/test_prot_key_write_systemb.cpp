/*
 * Protocol tests of A_Key_Write (KNX 03_03_07 3.5.8) at SYSTEM B (mask version 07B0h). The response holds the access
 * level of the request. SYSTEM B has no access protected areas, so A_Authorize_Request gets the level 0 for any key,
 * also after a key was written: "a device shall always allow - regardless of the attributed keys - access to the
 * highest level (0), including when receiving an illegal key" (06 Profiles 4.2, note 10 of the table of the features).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // the second octet of the APCI (03_03_07 Table 1): A_Authorize_Request, A_Authorize_Response, A_Key_Write and
    // A_Key_Response
    constexpr uint8_t AUTHORIZE_REQUEST_APCI = 0xD1;
    constexpr uint8_t AUTHORIZE_RESPONSE_APCI = 0xD2;
    constexpr uint8_t KEY_WRITE_APCI = 0xD3;
    constexpr uint8_t KEY_RESPONSE_APCI = 0xD4;
    constexpr uint8_t KEY_RESPONSE_FAILED = 0xFF; //!< the key is not written (03_03_07 3.5.8)
    constexpr uint32_t KEY = 0x12345678;
    constexpr uint32_t KEY_INVALID = 0xFFFFFFFF; //!< sets the key entry of the level invalid (03_03_07 3.5.8)
    constexpr uint8_t ACCESS_LEVEL_HIGHEST = 0;

    /** A_Key_Write or A_Authorize_Request with the sequence number @p seq: level and the 4 octets of the key */
    constexpr Telegram keyRequest(const int seq, const uint8_t apci, const uint8_t level, const uint32_t key)
    {
        return {TEL_RX, 13, 0, 0, nullptr,
                {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x66, static_cast<uint8_t>(TPCI_DATA(seq)), apci, level,
                 static_cast<uint8_t>(key >> 24), static_cast<uint8_t>(key >> 16), static_cast<uint8_t>(key >> 8),
                 static_cast<uint8_t>(key)}};
    }

    /** A_Key_Response or A_Authorize_Response with the sequence number @p seq and the access level @p level */
    constexpr Telegram keyResponse(const int seq, const uint8_t apci, const uint8_t level)
    {
        return {TEL_TX, 9, 0, 0, nullptr,
                {0xB0, 0xA0, 0x00, 0xA0, 0x01, 0x62, static_cast<uint8_t>(TPCI_DATA(seq)), apci, level}};
    }
} // namespace

// The keys of the levels 0 to 2 are written and the response holds their level, the key FFFFFFFFh sets the entry of
// the level 2 invalid. A_Authorize_Request gets the level 0 with the written key and with another one.
static Telegram keyWriteTelegrams[] =
{
    TEL_CONNECT,
    keyRequest(0, KEY_WRITE_APCI, 0, KEY), TEL_ACK_TX(0), keyResponse(0, KEY_RESPONSE_APCI, 0), TEL_ACK_RX(0),
    keyRequest(1, KEY_WRITE_APCI, 1, KEY), TEL_ACK_TX(1), keyResponse(1, KEY_RESPONSE_APCI, 1), TEL_ACK_RX(1),
    keyRequest(2, KEY_WRITE_APCI, 2, KEY), TEL_ACK_TX(2), keyResponse(2, KEY_RESPONSE_APCI, 2), TEL_ACK_RX(2),
    keyRequest(3, KEY_WRITE_APCI, 2, KEY_INVALID), TEL_ACK_TX(3), keyResponse(3, KEY_RESPONSE_APCI, 2), TEL_ACK_RX(3),
    keyRequest(4, AUTHORIZE_REQUEST_APCI, 0, KEY), TEL_ACK_TX(4),
    keyResponse(4, AUTHORIZE_RESPONSE_APCI, ACCESS_LEVEL_HIGHEST), TEL_ACK_RX(4),
    keyRequest(5, AUTHORIZE_REQUEST_APCI, 0, KEY_INVALID), TEL_ACK_TX(5),
    keyResponse(5, AUTHORIZE_RESPONSE_APCI, ACCESS_LEVEL_HIGHEST), TEL_ACK_RX(5),
    {END, 0, 0, 0, nullptr, {0}}
};

// Current behaviour, the spec leaves it open: SYSTEM B has 4 access levels (06 Profiles 4.2), 03_03_07 3.5.8 names
// FFh only for a current access level above the requested one. The library answers the level 3 with 3, the levels 4
// and 0Fh beyond the 4 levels with FFh.
static Telegram keyWriteOtherLevelsTelegrams[] =
{
    TEL_CONNECT,
    keyRequest(0, KEY_WRITE_APCI, 3, KEY), TEL_ACK_TX(0), keyResponse(0, KEY_RESPONSE_APCI, 3), TEL_ACK_RX(0),
    keyRequest(1, KEY_WRITE_APCI, 3, KEY_INVALID), TEL_ACK_TX(1), keyResponse(1, KEY_RESPONSE_APCI, 3), TEL_ACK_RX(1),
    keyRequest(2, KEY_WRITE_APCI, 4, KEY), TEL_ACK_TX(2), keyResponse(2, KEY_RESPONSE_APCI, KEY_RESPONSE_FAILED),
    TEL_ACK_RX(2),
    keyRequest(3, KEY_WRITE_APCI, 0x0F, KEY), TEL_ACK_TX(3), keyResponse(3, KEY_RESPONSE_APCI, KEY_RESPONSE_FAILED),
    TEL_ACK_RX(3),
    {END, 0, 0, 0, nullptr, {0}}
};

static Test_Case testCaseKeyWrite = {"SYSTEM B A_Key_Write", SYSTEMB_MANUFACTURER, SYSTEMB_DEVICE, SYSTEMB_VERSION, 0,
                                     nullptr, systemBSetup, nullptr, nullptr, nullptr, keyWriteTelegrams};
static Test_Case testCaseKeyWriteOtherLevels = {"SYSTEM B A_Key_Write level 3 and beyond", SYSTEMB_MANUFACTURER,
                                                SYSTEMB_DEVICE, SYSTEMB_VERSION, 0, nullptr, systemBSetup, nullptr,
                                                nullptr, nullptr, keyWriteOtherLevelsTelegrams};

// KNX 03_03_07 3.5.8 and 06 Profiles 4.2 note 10
TEST_CASE("SYSTEM B A_Key_Write", "[protocol][key-write][systemB]")
{
    executeTest(BCU_07B0, &testCaseKeyWrite);
}

TEST_CASE("SYSTEM B A_Key_Write current behaviour: level 3 and beyond",
          "[protocol][key-write][systemB][interpretation]")
{
    executeTest(BCU_07B0, &testCaseKeyWriteOtherLevels);
}
