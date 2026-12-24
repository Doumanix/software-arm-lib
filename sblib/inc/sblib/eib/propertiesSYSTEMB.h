/*
 *  properties.h - BCU 2 properties of EIB objects.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_PROPERTIES_SYSTEMB_H_
#define SBLIB_KNX_PROPERTIES_SYSTEMB_H_

#include <sblib/eib/propertiesMASK0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/systemb/properties.h>
#include <sblib/eib/systemb/property_object_list.h>

class MASK0701;
class SYSTEMB;

/**
 * Value address of a PropertyDef that points to the offset in the userEeprom of SYSTEMB.
 *
 * @param offset  offset in the userEeprom, e.g. UserEepromSYSTEMB::addrTabAddrOffset
 * @return the address with the pointer flag PPT_USER_EEPROM
 */
constexpr uint16_t userEepromSystembOffset(const uint32_t offset)
{
    return static_cast<uint16_t>(offset + PPT_USER_EEPROM);
}

/**
 * The properties of SYSTEM B in the BCU hierarchy: the interface objects 0 to 5 are those of the System B core
 * (@ref SystemBProperties), the property services go to its list (SYSTEMB::propertyObjects()).
 */
class PropertiesSYSTEMB : public PropertiesMASK0701
{
public:
    explicit PropertiesSYSTEMB(SYSTEMB* bcuInstance) : PropertiesMASK0701((MASK0701*)bcuInstance), bcu(bcuInstance) {}

    /**
     * A load event of DMP_LoadStateMachineWrite_RCo_IO or _RCo_Mem (KNX 03_05_02 v02.01.02 3.31.3, 3.31.2), see
     * SystemBProperties::loadEvent().
     */
    int loadProperty(int objectIdx, const uint8_t* data, int len) override;

    /// CRC16-CCITT (KNX 03_05_01 v01.10.01 4.2.27.1.2), see SystemBProperties::crc16()
    virtual uint16_t crc16(const uint8_t* ptr, int len);

    /// A_PropertyDescription_Read through the list of the core, see PropertyObjectList::descriptionRead()
    bool propertyDescReadTelegram(int objectIdx, PropertyID propertyId, int index, uint8_t* sendBuffer) override;

    /// A_PropertyValue_Read through the list of the core, see PropertyObjectList::valueRead()
    bool propertyValueReadTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer) override;

    /**
     * Not used by SYSTEMB: SYSTEMB::processApci() serves A_PropertyValue_Write with the value of the request in
     * SystemBServices. This path of the BCU has no request and so no value, it answers with no elements (false).
     */
    bool propertyValueWriteTelegram(int objectIdx, PropertyID propertyId, int count, int start, uint8_t* sendBuffer) override;

    /**
     * @brief SYSTEM B has no PropertyDef: the interface objects 0 to 5 and their values are those of the core
     *        (SystemBProperties), the property services of this class go to its list.
     * @return nullptr; overridden because propertiesTab() has no tables
     */
    const PropertyDef* propertyDef(int objectIdx, PropertyID propertyId) override;

    /// Places of the values of the interface objects 0 to 5 in the user EEPROM, for SystemBProperties
    static constexpr SystemBValueOffsets VALUE_OFFSETS = {{
        UserEepromBCU2::manufacturerHOffset,
        UserEepromBCU2::portADDROffset,
        UserEepromSYSTEMB::routeCntOffset,
        UserEepromSYSTEMB::maxRetransmitOffset,
        UserEepromBCU2::serviceControlOffset,
        UserEepromBCU2::serialOffset,
        UserEepromBCU2::orderOffset,
        UserEepromBCU2::orderInfoOffset,
        UserEepromSYSTEMB::eibObjVerOffset,
        UserEepromBCU2::appPeiTypeOffset,
        UserEepromSYSTEMB::commsSeg0VerOffset,
        UserEepromSYSTEMB::COMMS_SEG0_PEI_TYPE_OFFSET,
    }};

protected:
    /// SYSTEM B has no PropertyDef tables, see propertyDef(); the property services of the BCU that read them are
    /// overridden
    const PropertyDef* const* propertiesTab() const override { return nullptr; }

private:
    SYSTEMB* bcu;

    // max_nr_of_elem of PID_TABLE has 12 bit (KNX 03_03_07 v02.01.01 3.4.3.1)
    static constexpr uint32_t MAX_NR_OF_ELEM_LIMIT = 0xFFF;
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, ADDRESS_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, ASSOCIATION_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");
    static_assert(SystemBProperties::tableMaxElements(UserEepromSYSTEMB::LAYOUT, GROUP_OBJECT_TABLE_ENTRY_SIZE) <=
                          MAX_NR_OF_ELEM_LIMIT,
                  "max_nr_of_elem of PID_TABLE has 12 bit");
};
#endif /* SBLIB_KNX_PROPERTIES_SYSTEMB_H_ */
