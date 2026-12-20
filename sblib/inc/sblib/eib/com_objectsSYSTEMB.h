/*
 *  com_objects.h - EIB Communication objects.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *
 **  last update: Jan. 2021 Horst Rauch
 *               - added some explanation on the functions of this interface between
 *                 the user application and the communication functions of the knx bus.
 *               - changed some function for the transmission of object from
 *               user appl. to knx bus and vice versa as there was an endless loop in some cases
 *
 *  This program is the main interface for the communication of the user application of the knx bus device,
 *  based on the functions of a BCUx or BIMx provided by the complete library.
 *  The basic interface as describe in knx spec 3.3.7, 3.4.1, 3.5.1 is hidden by some functions to write and read
 *  certain object types. We include some parts of these specs for a better understanding of the interface functions.
 *
 *  The interface between the user application and the knx system is based on so called GroupObjects
 *  (GO, also communication objects). The GroupObject Server act as an interface between the user application and
 *  the application layer of the knx stack. As the (communication) stack layers and the knx bus system has no information
 *  on the type and characteristics of a GO from the user application, data is provided by the
 *  user appl. and partly configured by the ETS.
 *
 *  The detailed handling of the GO flags and configuration is hidden within the module from user application.
 *  Only ObjectRead, ObjectWrite and ObjectUpdate are mainly used by the user application.
 *
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_COM_OBJECTS_SYSTEMB_H_
#define SBLIB_KNX_COM_OBJECTS_SYSTEMB_H_

#include <sblib/eib/com_objectsMASK0701.h>

class BcuDefault;

class ComObjectsSYSTEMB : public ComObjectsMASK0701
{
public:
    explicit ComObjectsSYSTEMB(BcuDefault* bcuInstance) : ComObjectsMASK0701(bcuInstance) {}

    /// Number of group object descriptors that objectValueAddr() reads at once, 2 octets each on the stack
    static constexpr int DESCRIPTOR_READ_CHUNK = 16;

    ComConfig objectConfig(int objno) override;

    /**
     * @param objno Number of the group object, the first object is 0
     * @return true if the descriptor of the group object has "Value Read on initialisation" enabled
     *         (Spec: 03_05_01 Resources 4.18.6.2.4.1.3)
     */
    bool valueReadOnInitialisation(int objno);

    /**
     * Request an A_GroupValue_Read for every group object with "Value Read on initialisation" enabled
     * (Spec: 03_05_01 Resources 4.18.6.2.4.1.3). The RAM flags are set like in requestObjectRead(), the reads
     * are sent one by one by sendNextGroupTelegram() under the usual conditions (communication and transmit
     * enabled, group address associated).
     */
    void requestValueReadOnInit();

protected:
    int objectCount() override;

    /**
     * @brief Address of the value of a group object in the user RAM.
     * @details The group object table of SYSTEM B has no value pointers, the values of the group objects follow each
     *          other in the user RAM behind its first two octets, each with objectSize() octets. The RAM flags lie
     *          behind the value of the last object (objectFlagsTable()). The descriptors are read in chunks of
     *          DESCRIPTOR_READ_CHUNK; a chunk that can't be read is read per object like in objectSize().
     *
     * @param objno Number of the group object, the first object is 0; the number of objects gives the address
     *              behind the last value
     * @return the address of the first octet of the value
     */
    uint32_t objectValueAddr(int objno);

    int objectSize(int objno) override;
    /// @return the value of the group object, nullptr if it is not completely in the user RAM
    uint8_t* objectValuePtr(int objno) override;
    void processGroupTelegram(uint16_t addr, int apci, uint8_t* tel, int trg_objno) override;
    int firstObjectAddr(int objno) const override;
    uint8_t* objectConfigTable() override;
    [[nodiscard]] bool readObjectConfigTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;
    uint8_t* objectFlagsTable() override;
};

#endif /* SBLIB_KNX_COM_OBJECTS_SYSTEMB_H_ */
