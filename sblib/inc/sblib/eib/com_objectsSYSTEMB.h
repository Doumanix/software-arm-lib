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

private:
    /**
     * @brief Tells whether an association table of length 0 stands for the standard association table.
     * @details A loaded association table with the length 0 is the standard association table, the ASAP is the TSAP
     *          (KNX 03_05_01 4.17.5.2.5). The content of PID_TABLE is valid in the load state Loaded only.
     * @return true if the association table is loaded
     */
    [[nodiscard]] bool isStandardAssociationTable() const;

    /**
     * @brief Handles a group telegram for the group object of one association.
     * @details A write or a response updates the object if write and communication are enabled. A read request is
     *          answered if sendReadResponse() sends a response.
     * @param objno     Number of the group object, the first object is 0; an object that is not in the group object
     *                  table is ignored
     * @param numObjs   Number of group objects
     * @param apci      APCI of the telegram
     * @param tel       The telegram
     * @param trg_objno Number of the object that triggered the telegram, which is not updated; -1 for a telegram
     *                  from the bus
     * @return true if a response to a read request was sent, the other objects of the address are not asked
     */
    bool processAssociation(int objno, int numObjs, int apci, uint8_t* tel, int trg_objno);

    /**
     * @brief Answers a read request with the value of a group object, if it can.
     * @details The one place that decides whether a response counts as sent. The object answers if read and
     *          communication are enabled ("transmit" is not needed, 08_03_07 1.4.1.2), if it has a sending address, a
     *          value in the user RAM and a value that fits into the frame, the conditions of
     *          sendGroupWriteTelegram(). The response goes to the sending address of the object, firstObjectAddr(), not
     *          to the address of the request (KNX 03_03_07 v02.01.01 3.1.1 p. 12). The other objects with write
     *          enabled on that address are updated like for a write of the object.
     * @param objno   Number of the group object, the first object is 0
     * @param objConf Configuration octet of the descriptor of the object
     * @return true if the response was sent
     */
    bool sendReadResponse(int objno, int objConf);

    /**
     * @brief Group address of an object for the standard association table, see isStandardAssociationTable().
     * @param objno        Number of the group object, the first object is 0
     * @param addressCount Number of group addresses in the group address table
     * @return the group address with the index objno + 1 in the group address table, 0 if the standard association
     *         table does not apply or the address table has no such index
     */
    [[nodiscard]] int standardGroupAddress(int objno, uint16_t addressCount) const;

    /**
     * @param addressTablePos Index in the group address table, the first group address is 1
     * @return the group address, 0 if it can't be read
     */
    [[nodiscard]] int readGroupAddress(int addressTablePos) const;
};

#endif /* SBLIB_KNX_COM_OBJECTS_SYSTEMB_H_ */
