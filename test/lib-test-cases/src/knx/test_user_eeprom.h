/*
 * Test class for the userEeprom.h
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#ifndef TEST_SBLIB_KNX_USEREEPROM_H_
#define TEST_SBLIB_KNX_USEREEPROM_H_

#include <sblib/eib/userEeprom.h>
#include <sblib/eib/userEepromMirror.h>


class TestUserEeprom final : public UserEeprom
{
public:
    TestUserEeprom() = delete;
    using UserEeprom::UserEeprom;
    //TestUserEeprom(unsigned int start, unsigned int size, unsigned int flashSize);
    /** The flash page search of the default backend, the RAM mirror. */
    [[nodiscard]] uint8_t* findValidPage() const { return static_cast<UserEepromMirror*>(backend())->findValidPage(); }

    [[nodiscard]] uint8_t optionReg() const override { return userEepromData[0]; }
    [[nodiscard]] uint8_t manuDataH() const override { return userEepromData[1]; }
    [[nodiscard]] uint8_t manuDataL() const override { return userEepromData[2]; }
    [[nodiscard]] uint8_t manufacturerH() const override { return userEepromData[3]; }
    [[nodiscard]] uint8_t manufacturerL() const override { return userEepromData[4]; }
    [[nodiscard]] uint8_t deviceTypeH() const override { return userEepromData[5]; }
    [[nodiscard]] uint8_t deviceTypeL() const override { return userEepromData[6]; }
    [[nodiscard]] uint8_t version() const override { return userEepromData[7]; }
    [[nodiscard]] uint8_t checkLimit() const override { return userEepromData[8]; }
    [[nodiscard]] uint8_t appPeiType() const override { return userEepromData[9]; }
    [[nodiscard]] uint8_t syncRate() const override { return userEepromData[10]; }
    [[nodiscard]] uint8_t portCDDR() const override { return userEepromData[11]; }
    [[nodiscard]] uint8_t portADDR() const override { return userEepromData[12]; }
    [[nodiscard]] uint8_t runError() const override { return userEepromData[13]; }
    [[nodiscard]] uint8_t routeCnt() const override { return userEepromData[14]; }
    [[nodiscard]] uint8_t maxRetransmit() const override { return userEepromData[15]; }
    [[nodiscard]] uint8_t confDesc() const override { return userEepromData[16]; }
    [[nodiscard]] uint8_t assocTabPtr() const override { return userEepromData[17]; }
    [[nodiscard]] uint8_t commsTabPtr() const override { return userEepromData[18]; }
    [[nodiscard]] uint8_t usrInitPtr() const override { return userEepromData[19]; }
    [[nodiscard]] uint8_t usrProgPtr() const override { return userEepromData[20]; }

    [[nodiscard]] uint8_t addrTabSize() const override { return userEepromData[21]; }
    [[nodiscard]] uint8_t* addrTab() const override { return &userEepromData[22]; }
    [[nodiscard]] uint16_t physicalAddress() const override
    {
        return static_cast<uint16_t>((userEepromData[22] << 8) | userEepromData[23]);
    }

    bool setAppPeiType(const uint8_t value) override { return setUInt8(startAddr() + 9, value); }
    bool setManufacturerH(const uint8_t value) override { return setUInt8(startAddr() + 3, value); }
    bool setManufacturerL(const uint8_t value) override { return setUInt8(startAddr() + 4, value); }
    bool setDeviceTypeH(const uint8_t value) override { return setUInt8(startAddr() + 5, value); }
    bool setDeviceTypeL(const uint8_t value) override { return setUInt8(startAddr() + 6, value); }
    bool setVersion(const uint8_t value) override { return setUInt8(startAddr() + 7, value); }
    bool setPortADDR(const uint8_t value) override { return setUInt8(startAddr() + 12, value); }
    bool setRunError(const uint8_t value) override { return setUInt8(startAddr() + 13, value); }
    bool setOwnAddressInAddrTable(const uint16_t value) override
    {
        const uint8_t bytes[2] = {static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value & 0xff)};
        return write(startAddr() + 22, bytes, 2);
    }
};



#endif /* TEST_SBLIB_KNX_USEREEPROM_H_ */
