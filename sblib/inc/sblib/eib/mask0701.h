/*
 *  mask0701.h - BCU specific stuff.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *
 *
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_MASK0701_H_
#define SBLIB_KNX_MASK0701_H_

#include <sblib/eib/bcu2.h>
#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/eib/addr_tablesMASK0701.h>
#include <sblib/eib/propertiesMASK0701.h>

/**
 * Class for controlling all BCU related things.
 *
 * In order to use the EIB bus, you need to call bcu.begin() once in your application's
 * setup() function.
 */
class MASK0701 : public BCU2
{
public:
    MASK0701();

    /**
     * MASK0701 with the given backend of the user EEPROM, e.g. @ref UserEepromFlash to save the RAM mirror.
     *
     * @param userEepromBackend Keeps the bytes of the user EEPROM, its size must be @ref UserEepromMASK0701::SIZE
     * @warning Without the RAM mirror there is no pointer into the user EEPROM. These calls end in @ref fatalError()
     *          (or give an invalid pointer) and must not be used by the application then:
     *          - @ref UserEeprom::operator[], @ref UserEeprom::userEepromData (@c nullptr), the references of
     *            @ref UserEepromBCU2::addrTabAddr and @ref UserEepromBCU2::assocTabAddr (use @ref
     *            UserEepromBCU2::addrTabAddress and @ref UserEepromBCU2::assocTabAddress)
     *          - @ref AddrTablesBCU2::addrTable and @ref AddrTablesBCU2::assocTable
     *          - @ref ComObjectsBCU2::objectValuePtr and @ref ComObjectsBCU2::objectFlagsTable if the values or flags
     *            lie in the user EEPROM, @ref ComObjectsBCU2::objectConfigTable
     *          - @ref BcuDefault::userMemoryPtr for addresses of the user EEPROM
     *          - property values in the user EEPROM over @ref PropertyDef::valuePointer
     */
    explicit MASK0701(UserEepromBackend* userEepromBackend);

    MASK0701(UserRamMASK0701* userRam, UserEepromMASK0701* userEeprom, ComObjectsBCU2* comObjects, AddrTablesMASK0701* addrTables,
             PropertiesMASK0701* properties);

    uint16_t getMaskVersion() const override { return 0x701; }

    bool processApciMemoryReadPDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;
    /**
     * A Memory_Write to @ref LOAD_CONTROL_ADDR is a load event of DMP_LoadStateMachineWrite_RCo_Mem (KNX 03_05_02
     * 3.31.2, deprecated), other addresses go to BCU2::processApciMemoryWritePDU.
     * @details After the flush gave up (@ref BcuDefault::flushGivenUp) the load event fails like a Memory_Write to
     *          the user EEPROM and changes nothing. The management client reads the stored load state at
     *          @ref LOAD_STATE_ADDR afterwards and sees the wrong state.
     */
    bool processApciMemoryWritePDU(int addressStart, uint8_t* payLoad, int lengthPayLoad) override;

    /** Start address of the user RAM when ETS talks with us. */
    const int userRamStartDefault = 0x5FC;

    const int extraUserRamSize = 0;

    /** The size of the user RAM in bytes. */
    const int userRamSize = (0x304 + extraUserRamSize);
    /** How many bytes have to be allocated at the end of the RAM for shadowed values */
    const int userRamShadowSize = 3;

private:
    static constexpr uint16_t LOAD_CONTROL_ADDR = 0x104; /** Address for load control */
    static constexpr uint16_t LOAD_STATE_ADDR = 0xb6e9;  /** Address for load state */
};

#endif /* SBLIB_KNX_MASK0701_H_ */
