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
#ifndef SBLIB_KNX_COM_OBJECTS_BCU1_H_
#define SBLIB_KNX_COM_OBJECTS_BCU1_H_

#include <sblib/eib/com_objects.h>
#include <sblib/eib/typesBCU1.h>

class BcuDefault;

/**
 * Group Object Table - Realisation Type 1
 * @details KNX Spec. 2.1 3/5/1 4.12.2 p. 168ff
 *
 */
class ComObjectsBCU1 : public ComObjects
{
public:
    ComObjectsBCU1() = delete;
    explicit ComObjectsBCU1(BcuDefault* bcuInstance) : ComObjects((BcuBase*)bcuInstance) {}

    void printObjectConfigTable();
    ComConfig objectConfig(int objno) override;
    int objectSize(int objno) override;
    uint8_t* objectValuePtr(int objno) override;
    void processGroupTelegram(uint16_t addr, int apci, uint8_t* tel, int trg_objno) override;
    uint8_t* objectConfigTable() override;
    [[nodiscard]] bool readObjectConfigTable(uint32_t offset, uint8_t* buffer, uint32_t length) override;
    uint8_t* objectFlagsTable() override;
    const ComConfigBCU1* objectConfigBCU1(int objno); ///\todo make protected again after ramLocation fix, see setup.cpp fixRamLoc(.) of 4sense-bcu1

protected:
    /**
     * @brief Pointer to a value of a group object that lies completely in the user EEPROM or in the user RAM.
     *
     * @param type         Type octet of the group object (@ref ComType), it gives the size like @ref objectSize
     * @param valueAddress Virtual address of the first octet of the value
     * @return The pointer, nullptr if the type has no size or the value does not lie completely in the memory of its
     *         first octet
     */
    [[nodiscard]] uint8_t* valuePtr(uint8_t type, uint32_t valueAddress) const;
};

#endif /* SBLIB_KNX_COM_OBJECTS_BCU1_H_ */
