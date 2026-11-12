/*
 *  systemb.h - BCU specific stuff.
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
#ifndef SBLIB_KNX_SYSTEMB_H_
#define SBLIB_KNX_SYSTEMB_H_

#include <sblib/eib/mask0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userRamSYSTEMB.h>
#include <sblib/eib/com_objectsSYSTEMB.h>
#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/eib/propertiesSYSTEMB.h>

/**
 * Class for controlling all BCU related things.
 *
 * In order to use the EIB bus, you need to call bcu.begin() once in your application's
 * setup() function.
 */
class SYSTEMB : public MASK0701
{
public:
    SYSTEMB();
    SYSTEMB(UserRamSYSTEMB* userRam, UserEepromSYSTEMB* userEeprom, ComObjectsSYSTEMB* comObjects, AddrTablesSYSTEMB* addrTables,
            PropertiesSYSTEMB* properties);

    uint16_t getMaskVersion() const override { return 0x7B0; }

    /**
     * The application runs if it is enabled, the run state is "running" and the address table, the association table,
     * the group object table and the application program 1 (interface objects 1 to 4) are loaded.
     */
    bool applicationRunning() const override;

    using MASK0701::begin;

    /**
     * Start of the application, BCU2::begin() does not call the virtual _begin(), so the reset of the application
     * is marked here for the reads of "Value Read on initialisation".
     */
    void begin(int manufacturer, int deviceType, int version, uint16_t readOnlyCommObjectTableAddress) override;

    /**
     * Requests the reads of the group objects with "Value Read on initialisation" once after the start of the
     * application (Spec: 03_05_01 Resources 4.18.6.2.4.1.3), then runs the BCU loop.
     */
    void loop() override;

    /** Needed by PropertiesSYSTEMB to set the programming mode with PID_PROGMODE (KNX Spec 03_05_01 4.3.5) */
    using BcuBase::setProgrammingMode;

protected:
    /** The SYSTEMB address table holds only group addresses, see AddrTablesSYSTEMB. */
    bool ownAddressInAddrTable() const override { return false; }

private:
    /** Set by begin(), the reads of "Value Read on initialisation" are requested once in the next loop() */
    bool valueReadInitPending = false;
};

#endif /* SBLIB_KNX_SYSTEMB_H_ */
