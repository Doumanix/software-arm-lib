#ifndef SBLIB_KNX_USEREEPROM_BCU2_H_
#define SBLIB_KNX_USEREEPROM_BCU2_H_

#include "sblib/eib/userEepromBCU1.h"
#include "sblib/eib/serial_number.h"

/**
 * The BCU 2 user EEPROM
 * @details Can be accessed by name, like userEeprom.manuDataH() and as an array, like
 *          userEeprom[addr]. Please note that the @ref startAddress is subtracted.
 *          E.g. userEeprom[0x107] is the correct address for userEeprom.version() not userEeprom[0x07].
 *
 * @note KNX Spec. 3.0 9/4/1 Basic and System Components 5.1.2.12 Memory Map p.43ff
 *       - EEPROM: 0x100 - 0x4df (992 bytes)
 *       - single chip protected EEPROM: 0x4e0 - 0x4ff (32 bytes)
 *       - total: 0x100 - 0x4ff (1024 bytes)
 * @note KNX Spec. 3.0 06 Profiles 4.2.10 User EEPROM p. 41
 *       - User EEPROM: 0x119 - 0x46f (855 bytes)
 */
class UserEepromBCU2 : public UserEepromBCU1
{
public:
    /// The total BCU2 EEPROM range is 0x100-0x4ff (System EEPROM, single chip protected EEPROM, User EEPROM combined).
    /// UserEepromBCU2 is implemented with this total BCU2 EEPROM range, which is fine,
    /// but exposes BCU2 system EEPROM to the user, which is not great.

    explicit UserEepromBCU2() : UserEepromBCU2(0x100, 1024, 1024) {}

    [[nodiscard]] virtual uint32_t serialSize() const { return KNX_SERIAL_NUMBER_LENGTH; };
    [[nodiscard]] virtual uint32_t orderSize() const { return 10; };
    [[nodiscard]] virtual uint32_t orderInfoSize() const { return 10; };

    [[nodiscard]] virtual uint8_t appType() const { return field8(appTypeOffset); }
    /**
     * @brief Load state of an interface object.
     * @details With a backend from a copy of all load states in RAM, so the loop doesn't access the backend. The
     *          copy is read from the backend at the first call and again after it was marked as outdated: by every
     *          write (@ref writeBlock, also those of @ref BCU2::begin after @ref UserEepromBackend::begin) and by
     *          @ref readUserEeprom. So it holds what the backend reads. A failed backend
     *          (@ref UserEepromBackend::failed) is read directly, like before the copy: a @ref UserEepromSpi reads 0
     *          then, without a transfer. Without a backend the RAM mirror is read. Error that couldn't be written is
     *          read from RAM, see @ref setLoadState.
     * @param objectIdx  The index of the interface object.
     * @return The load state.
     */
    [[nodiscard]] virtual uint8_t loadState(const uint32_t objectIdx) const
    {
        if (errorInRam(objectIdx))
        {
            return LOAD_STATE_ERROR;
        }
        const uint32_t first = fieldOffset(loadStateOffset);
        const UserEepromBackend* const source = backend();
        if ((source == nullptr) || (objectIdx >= LOAD_STATE_COUNT) || source->failed())
        {
            return field8(first + objectIdx);
        }
        if (loadStatesCopied == 0)
        {
            source->read(first, loadStates, LOAD_STATE_COUNT);
            loadStatesCopied = 1;
        }
        return loadStates[objectIdx];
    }

    /**
     * @brief Read the user EEPROM from its persistent copy again, like @ref UserEeprom::readUserEeprom; the copy of
     *        the load states is read again at the next @ref loadState.
     */
    void readUserEeprom()
    {
        UserEeprom::readUserEeprom();
        loadStatesCopied = 0;
    }

    /**
     * @brief Read the load states from the one of an interface object on.
     * @details More bytes than there are load states read on into the table addresses behind them, like
     *          DMP_LoadStateMachineRead_RCo_Mem did through the pointer. The length comes from the telegram.
     * @param objectIdx  The index of the first interface object.
     * @param dst        Destination buffer of at least @p count bytes.
     * @param count      Number of bytes to read.
     * @return True if the bytes were read, false if they reach behind the user EEPROM; then nothing is copied.
     */
    [[nodiscard]] bool readLoadStates(const uint32_t objectIdx, uint8_t* dst, const uint32_t count) const
    {
        return read(startAddr() + fieldOffset(loadStateOffset) + objectIdx, dst, count);
    }
    [[nodiscard]] virtual uint16_t commsTabAddr() const { return field16(fieldOffset(commsTabAddrOffset)); }
    [[nodiscard]] virtual uint16_t commsSeg0Addr() const { return field16(fieldOffset(commsSeg0AddrOffset)); }
    [[nodiscard]] virtual uint16_t commsSeg1Addr() const { return field16(fieldOffset(commsSeg1AddrOffset)); }
    [[nodiscard]] virtual uint16_t eibObjAddr() const { return field16(fieldOffset(eibObjAddrOffset)); }
    [[nodiscard]] virtual uint8_t eibObjCount() const { return field8(fieldOffset(eibObjCountOffset)); }
    [[nodiscard]] virtual uint16_t addrTabAddr() const { return field16(fieldOffset(addrTabAddrOffset)); }
    [[nodiscard]] virtual uint16_t assocTabAddr() const { return field16(fieldOffset(assocTabAddrOffset)); }

    /**
     * @return Address of the address table, low byte first in the user EEPROM. With the mirror through
     *         @ref addrTabAddr (System B has its own offset); a backend instead of the mirror only BCU2 and MASK0701
     *         can have, they read the field.
     */
    [[nodiscard]] uint16_t addrTabAddress() const
    {
        if (userEepromData != nullptr)
        {
            return addrTabAddr();
        }
        return field16(fieldOffset(addrTabAddrOffset));
    }

    /** @return Address of the association table, like @ref addrTabAddress. */
    [[nodiscard]] uint16_t assocTabAddress() const
    {
        if (userEepromData != nullptr)
        {
            return assocTabAddr();
        }
        return field16(fieldOffset(assocTabAddrOffset));
    }

    /**
     * @brief Read the serial number.
     * @param dst  Destination buffer of at least @ref serialSize bytes.
     * @return True if the bytes were read, otherwise false.
     */
    [[nodiscard]] bool readSerial(uint8_t* dst) const { return read(startAddr() + fieldOffset(serialOffset), dst, serialSize()); }

    [[nodiscard]] virtual uint8_t padding1() const { return field8(fieldOffset(padding1Offset)); }
    [[nodiscard]] virtual uint8_t serviceControl() const { return field8(fieldOffset(serviceControlOffset)); }
    [[nodiscard]] virtual uint8_t padding2() const { return field8(fieldOffset(padding2Offset)); }

    /**
     * @brief Read the ordering information.
     * @param dst  Destination buffer of at least @ref orderInfoSize bytes.
     * @return True if the bytes were read, otherwise false.
     */
    [[nodiscard]] bool readOrderInfo(uint8_t* dst) const
    {
        return read(startAddr() + fieldOffset(orderInfoOffset), dst, orderInfoSize());
    }

    /// Setters for the fields that are written by the load state machine, they write through the Memory API.
    /// The 16 bit fields keep the byte order of the getters (low byte first), so the content is unchanged.
    bool setCommsTabAddr(const uint16_t value) { return setShadow16(fieldOffset(commsTabAddrOffset), value); }
    bool setCommsSeg0Addr(const uint16_t value) { return setShadow16(fieldOffset(commsSeg0AddrOffset), value); }
    bool setCommsSeg1Addr(const uint16_t value) { return setShadow16(fieldOffset(commsSeg1AddrOffset), value); }
    bool setEibObjAddr(const uint16_t value) { return setShadow16(fieldOffset(eibObjAddrOffset), value); }
    bool setAppType(const uint8_t value) { return setUInt8(startAddr() + appTypeOffset, value); }
    bool setSerial(const uint8_t* src, const uint32_t count)
    {
        return write(startAddr() + fieldOffset(serialOffset), src, count);
    }
    bool setOrder(const uint8_t* src, const uint32_t count)
    {
        return write(startAddr() + fieldOffset(orderOffset), src, count);
    }
    bool setOrderInfo(const uint32_t index, const uint8_t value)
    {
        return setUInt8(startAddr() + fieldOffset(orderInfoOffset) + index, value);
    }
    bool setEibObjCount(const uint8_t value) { return setUInt8(startAddr() + fieldOffset(eibObjCountOffset), value); }
    bool setPadding1(const uint8_t value) { return setUInt8(startAddr() + fieldOffset(padding1Offset), value); }
    bool setServiceControl(const uint8_t value) { return setUInt8(startAddr() + fieldOffset(serviceControlOffset), value); }
    bool setPadding2(const uint8_t value) { return setUInt8(startAddr() + fieldOffset(padding2Offset), value); }
    virtual bool setAddrTabAddr(const uint16_t value) { return setShadow16(fieldOffset(addrTabAddrOffset), value); }
    virtual bool setAssocTabAddr(const uint16_t value) { return setShadow16(fieldOffset(assocTabAddrOffset), value); }
    /**
     * @brief Sets the load state of an interface object.
     * @details The load state is kept in non-volatile memory (KNX 03_05_01 4.23.1), also Error. Error that can't be
     *          written (@ref UserEepromBackend::failed) is kept in RAM until a restart, @ref loadState and every read
     *          of the user EEPROM return it; a load state written later ends it.
     * @return true if the load state was written or Error is kept in RAM
     */
    bool setLoadState(const uint32_t objectIdx, const uint8_t value)
    {
        const bool written = setUInt8(startAddr() + fieldOffset(loadStateOffset) + objectIdx, value);
        if (objectIdx >= LOAD_STATE_COUNT)
        {
            return written;
        }
        const auto bit = static_cast<uint8_t>(1u << objectIdx);
        if (written)
        {
            errorsInRam &= static_cast<uint8_t>(~bit);
            return true;
        }
        if (value != LOAD_STATE_ERROR)
        {
            return false;
        }
        errorsInRam |= bit;
        return true;
    }

    /// Load states of the field 0x470-0x477: BCU2 and System B use 0-5, MASK0701 and MASK0705
    /// @ref INTERFACE_OBJECT_COUNT (8)
    static constexpr uint32_t LOAD_STATE_COUNT = 8;
    /// The load state Error (LS_ERROR, KNX 03_05_01 4.23.2.3.1 Table 92)
    static constexpr uint8_t LOAD_STATE_ERROR = 3;

    /**
     * Offset of a field of the system interface objects (load states, table addresses, service control, serial
     * number, order info, MCBs, versions) within the EEPROM array.
     *
     * @param bcu2Offset  Offset of the field in the BCU2 layout, e.g. loadStateOffset
     * @return the offset in this EEPROM, the BCU2 layout moved down by the fieldsShift of the class
     */
    [[nodiscard]] uint32_t fieldOffset(const uint32_t bcu2Offset) const { return bcu2Offset - fieldsShift; }

protected:
    // BCU2 has no variable EEPROM start or size, so make this constructor protected
    /// @param shift  Bytes the fields of the system interface objects are moved down from the BCU2 layout
    UserEepromBCU2(const uint32_t start, const uint32_t size, const uint32_t flashSize, const uint16_t shift = 0)
       :
        UserEepromBCU1(start, size, flashSize), fieldsShift(shift) {}

    /// Writes a 16 bit field at the given offset from the start address, low byte first like the getters
    bool setShadow16(const uint32_t offset, const uint16_t value)
    {
        const uint8_t bytes[2] = {static_cast<uint8_t>(value & 0xff), static_cast<uint8_t>(value >> 8)};
        return write(startAddr() + offset, bytes, 2);
    }

    /**
     * @copydoc UserEeprom::writeBlock
     * @note Marks the copy of the load states as outdated (see @ref loadState), every block: checking whether it
     *       touches a load state would cost a larger stack frame in the write path on the Cortex-M0. Writes are
     *       rare outside of a download, the next @ref loadState reads the load states once.
     */
    [[nodiscard]] bool writeBlock(const uint32_t address, const uint8_t* src, const uint32_t count) override
    {
        loadStatesCopied = 0;
        return UserEeprom::writeBlock(address, src, count);
    }

    /**
     * @copydoc UserEeprom::readBlock
     * @note Reads Error for a load state kept in RAM (@ref setLoadState).
     */
    [[nodiscard]] bool readBlock(const uint32_t address, uint8_t* dst, const uint32_t count) const override
    {
        if (!UserEeprom::readBlock(address, dst, count))
        {
            return false;
        }
        const uint32_t first = startAddr() + fieldOffset(loadStateOffset);
        for (uint32_t objectIdx = 0; (errorsInRam >> objectIdx) != 0; objectIdx++)
        {
            const uint32_t loadStateAddress = first + objectIdx;
            if (errorInRam(objectIdx) && (loadStateAddress >= address) && (loadStateAddress - address < count))
            {
                dst[loadStateAddress - address] = LOAD_STATE_ERROR;
            }
        }
        return true;
    }

    /// @param shift  Bytes the fields of the system interface objects are moved down from the BCU2 layout
    UserEepromBCU2(const uint32_t start, const uint32_t size, UserEepromBackend* backend, const uint16_t shift = 0)
       :
        UserEepromBCU1(start, size, backend), fieldsShift(shift) {}

private:
    ///\todo refactor PropertiesBCU2, so that it doesn't need to access private members of UserEepromBCU2,
    ///      then remove this friend declaration
    friend class PropertiesBCU2;
    friend class PropertiesSYSTEMB;

    const uint16_t fieldsShift; //!< Moves the fields of the system interface objects, 0 is the BCU2 layout

    /// 0 while the copy is outdated. 16 bits right behind fieldsShift: Thumb stores it with an immediate offset,
    /// so @ref writeBlock needs no further register (smallest stack frame)
    mutable uint16_t loadStatesCopied = 0;
    mutable uint8_t loadStates[LOAD_STATE_COUNT]; //!< copy of the load states, valid if loadStatesCopied isn't 0
    uint8_t errorsInRam = 0; //!< bit n: the load state of interface object n is Error, kept in RAM (@ref setLoadState)

    /** @return true if the load state of @p objectIdx is Error kept in RAM, see @ref setLoadState */
    [[nodiscard]] bool errorInRam(const uint32_t objectIdx) const
    {
        return (objectIdx < LOAD_STATE_COUNT) && (((errorsInRam >> objectIdx) & 1u) != 0);
    }

    static constexpr uint32_t manufacturerHOffset = 0x03; //!< 0x0103: Software manufacturer high byte
    static constexpr uint32_t portADDROffset = 0x0c; //!< 0x010c: Port A DDR settings

    static constexpr uint32_t appTypeOffset = 0x015; //!< 0x0115: \todo Application program type: 0=BCU2, else BCU1

    static constexpr uint32_t loadStateOffset = 0x370;      //!< 0x0470: Load state of the system interface objects
    static constexpr uint32_t addrTabAddrOffset = 0x378;    //!< 0x0478: Address of the address table
    static constexpr uint32_t assocTabAddrOffset = 0x37A;   //!< 0x047a: Address of the association table
    static constexpr uint32_t commsTabAddrOffset = 0x37C;   //!< 0x047c: Address of the communication object table
    static constexpr uint32_t commsSeg0AddrOffset = 0x37E;  //!< 0x047e: Address of communication object memory segment 0 // TODO needs implementation, see handleTaskCtrl2(...) in properties.cpp
    static constexpr uint32_t commsSeg1AddrOffset = 0x380;  //!< 0x0480: Address of communication object memory segment 1 // TODO needs implementation, see handleTaskCtrl2(...) in properties.cpp
    static constexpr uint32_t eibObjAddrOffset = 0x382;     //!< 0x0482: Address of the application program EIB objects, 0 if unused. // TODO needs implementation, see handleTaskCtrl1(...) in properties.cpp
    static constexpr uint32_t eibObjCountOffset = 0x384;    //!< 0x0484: Number of application program EIB objects. // TODO needs implementation, see handleTaskCtrl1(...) in properties.cpp
    static constexpr uint32_t padding1Offset = 0x385;       //!< 0x0485: Padding 1
    static constexpr uint32_t serviceControlOffset = 0x386; //!< 0x0486: Service control
    static constexpr uint32_t padding2Offset = 0x388;       //!< 0x0488: Padding 2
    static constexpr uint32_t serialOffset = 0x38A;         //!< 0x048A-0x48f: Hardware serial number (4 byte aligned)

    static constexpr uint32_t orderOffset = 0x390;     //!< 0x0490-0x0499: Hardware Type
    static constexpr uint32_t orderInfoOffset = 0x39A; //!< 0x049A-0x04A3: Ordering information

    ///\todo It's here (and maybe invalid offsets) because PropertiesBCU2 needs them, which also needs to be refactored
    static constexpr uint32_t addrTabMcbOffset = 0x3A4;   //!< 0x04A4-0x04AB:
    static constexpr uint32_t assocTabMcbOffset = 0x3AC;  //!< 0x04AC-0x04B3:
    static constexpr uint32_t commsTabMcbOffset = 0x3B4;  //!< 0x04B4-0x04BB:
    static constexpr uint32_t eibObjMcbOffset = 0x3BC;    //!< 0x04BC-0x04C3:
    static constexpr uint32_t commsSeg0McbOffset = 0x3C3; //!< 0x04C4-0x04CB: ///\todo address missmatch?
    static constexpr uint32_t eibObjVerOffset = 0x3CC;    //!< 0x04CC-0x04D0: Application program 1 version
    static constexpr uint32_t commsSeg0VerOffset = 0x3D1; //!< 0x04D1-0x04D5: Application program 2 version
    // end todo

    // Ensure all uint16_t fields are 2-byte aligned within the EEPROM array.
    // The array index is (offset - startAddress); since startAddress=0x100 (even),
    // it is sufficient to check that each offset itself is 2-byte aligned.
    static_assert(addrTabAddrOffset   % 2 == 0, "addrTabAddrOffset must be 2-byte aligned");
    static_assert(assocTabAddrOffset  % 2 == 0, "assocTabAddrOffset must be 2-byte aligned");
    static_assert(commsTabAddrOffset  % 2 == 0, "commsTabAddrOffset must be 2-byte aligned");
    static_assert(commsSeg0AddrOffset % 2 == 0, "commsSeg0AddrOffset must be 2-byte aligned");
    static_assert(commsSeg1AddrOffset % 2 == 0, "commsSeg1AddrOffset must be 2-byte aligned");
    static_assert(eibObjAddrOffset    % 2 == 0, "eibObjAddrOffset must be 2-byte aligned");
};

#endif /* SBLIB_KNX_USEREEPROM_BCU2_H_ */
