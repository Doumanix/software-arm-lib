#ifndef SBLIB_KNX_USEREEPROM_BCU1_H_
#define SBLIB_KNX_USEREEPROM_BCU1_H_

#include <sblib/eib/userEeprom.h>
#include <sblib/bits.h>


/**
 * The BCU 1 user EEPROM
 * @details Can be accessed by name, like userEeprom.manuDataH() and as an array, like
 *          userEeprom[addr]. Please note that the @ref startAddress is subtracted.
 *          E.g. userEeprom[0x107] is the correct address for userEeprom.version() not userEeprom[0x07].
 *
 * @note KNX Spec. 3.0 9/4/1 Basic and System Components 3.1.10.3.1 p.13ff
 *       - EEPROM: 0x100 - 0x1ff (256 bytes)
 * @note KNX Spec. 3.0 06 Profiles 4.2.10 User EEPROM p. 41
 *       - User EEPROM: 0x119 - 0x1fe (230 bytes)
 */
class UserEepromBCU1 : public UserEeprom
{
public:
    // The total BCU1 EEPROM range is 0x100-0x1ff (System EEPROM and User EEPROM combined).
    // UserEepromBCU1 is implemented with this total BCU1 EEPROM range, which is fine,
    // but exposes BCU1 system EEPROM to the user, which is not great.
    explicit UserEepromBCU1() : UserEeprom(0x100, 256, 256) {}

    [[nodiscard]] uint8_t optionReg() const override { return field8(optionRegOffset); }
    [[nodiscard]] uint8_t manuDataH() const override { return field8(manuDataHOffset); }
    [[nodiscard]] uint8_t manuDataL() const override { return field8(manuDataLOffset); }
    [[nodiscard]] uint8_t manufacturerH() const override { return field8(manufacturerHOffset); }
    [[nodiscard]] uint8_t manufacturerL() const override { return field8(manufacturerLOffset); }
    [[nodiscard]] uint8_t deviceTypeH() const override { return field8(deviceTypeHOffset); }
    [[nodiscard]] uint8_t deviceTypeL() const override { return field8(deviceTypeLOffset); }
    [[nodiscard]] uint8_t version() const override { return field8(versionOffset); }
    [[nodiscard]] uint8_t checkLimit() const override { return field8(checkLimitOffset); }
    [[nodiscard]] uint8_t appPeiType() const override { return field8(appPeiTypeOffset); }
    [[nodiscard]] uint8_t syncRate() const override { return field8(syncRateOffset); }
    [[nodiscard]] uint8_t portCDDR() const override { return field8(portCDDROffset); }
    [[nodiscard]] uint8_t portADDR() const override { return field8(portADDROffset); }
    [[nodiscard]] uint8_t runError() const override { return field8(runErrorOffset); }
    [[nodiscard]] uint8_t routeCnt() const override { return field8(routeCntOffset); }
    [[nodiscard]] uint8_t maxRetransmit() const override { return field8(maxRetransmitOffset); }
    [[nodiscard]] uint8_t confDesc() const override { return field8(confDescOffset); }
    [[nodiscard]] uint8_t assocTabPtr() const override { return field8(assocTabPtrOffset); }
    [[nodiscard]] uint8_t commsTabPtr() const override { return field8(commsTabPtrOffset); }
    [[nodiscard]] uint8_t usrInitPtr() const override { return field8(usrInitPtrOffset); }
    [[nodiscard]] uint8_t usrProgPtr() const override { return field8(usrProgPtrOffset); }
    [[nodiscard]] virtual uint8_t usrSavePtr() const { return field8(usrSavePtrOffset); }
    [[nodiscard]] uint8_t addrTabSize() const override { return field8(addrTabSizeOffset); }
    [[nodiscard]] uint8_t* addrTab() const override { return &directAccess_8(addrTabOffset); }
    [[nodiscard]] uint16_t physicalAddress() const override
    {
        return makeWord(field8(addrTabOffset), field8(addrTabOffset + 1));
    }
    [[nodiscard]] virtual uint8_t checksum() const { return field8(checksumOffset); }

    /** @return Offset of the address table in the EEPROM: its size, then the own address and the group addresses. */
    static constexpr uint32_t addrTableOffset() { return addrTabSizeOffset; }

    /** @return Room for the address table in bytes: it ends in front of the checksum, 116 entries fit. */
    static constexpr uint32_t addrTableSize() { return checksumOffset - addrTabSizeOffset; }

    /// Setters for the 8 bit system fields and the own address, they write through the Memory API.
    bool setAppPeiType(const uint8_t value) override { return setUInt8(startAddr() + appPeiTypeOffset, value); }
    bool setManufacturerH(const uint8_t value) override { return setUInt8(startAddr() + manufacturerHOffset, value); }
    bool setManufacturerL(const uint8_t value) override { return setUInt8(startAddr() + manufacturerLOffset, value); }
    bool setDeviceTypeH(const uint8_t value) override { return setUInt8(startAddr() + deviceTypeHOffset, value); }
    bool setDeviceTypeL(const uint8_t value) override { return setUInt8(startAddr() + deviceTypeLOffset, value); }
    bool setVersion(const uint8_t value) override { return setUInt8(startAddr() + versionOffset, value); }
    bool setPortADDR(const uint8_t value) override { return setUInt8(startAddr() + portADDROffset, value); }
    bool setRunError(const uint8_t value) override { return setUInt8(startAddr() + runErrorOffset, value); }
    /// Not virtual: no firmware code calls the following setters, as virtual functions they would stay in every image
    bool setOptionReg(const uint8_t value) { return setUInt8(startAddr() + optionRegOffset, value); }
    bool setManuDataH(const uint8_t value) { return setUInt8(startAddr() + manuDataHOffset, value); }
    bool setManuDataL(const uint8_t value) { return setUInt8(startAddr() + manuDataLOffset, value); }
    bool setCheckLimit(const uint8_t value) { return setUInt8(startAddr() + checkLimitOffset, value); }
    bool setSyncRate(const uint8_t value) { return setUInt8(startAddr() + syncRateOffset, value); }
    bool setPortCDDR(const uint8_t value) { return setUInt8(startAddr() + portCDDROffset, value); }
    bool setRouteCnt(const uint8_t value) { return setUInt8(startAddr() + routeCntOffset, value); }
    bool setMaxRetransmit(const uint8_t value) { return setUInt8(startAddr() + maxRetransmitOffset, value); }
    bool setConfDesc(const uint8_t value) { return setUInt8(startAddr() + confDescOffset, value); }
    bool setAssocTabPtr(const uint8_t value) { return setUInt8(startAddr() + assocTabPtrOffset, value); }
    bool setCommsTabPtr(const uint8_t value) { return setUInt8(startAddr() + commsTabPtrOffset, value); }
    bool setUsrInitPtr(const uint8_t value) { return setUInt8(startAddr() + usrInitPtrOffset, value); }
    bool setUsrProgPtr(const uint8_t value) { return setUInt8(startAddr() + usrProgPtrOffset, value); }
    bool setAddrTabSize(const uint8_t value) { return setUInt8(startAddr() + addrTabSizeOffset, value); }

    /**
     * @brief Set the pointer to the user save function (BCU1 only).
     * @details On BCU2 and MASK07xx the same byte is the application type, see @ref UserEepromBCU2::setAppType.
     * @param value  The new pointer.
     * @return True if the byte was set, otherwise false.
     */
    bool setUsrSavePtr(const uint8_t value) { return setUInt8(startAddr() + usrSavePtrOffset, value); }

    /**
     * @brief Set the EEPROM checksum (BCU1 only).
     * @details On BCU2 and MASK07xx the same byte belongs to the user data.
     * @param value  The new checksum.
     * @return True if the byte was set, otherwise false.
     */
    bool setChecksum(const uint8_t value) { return setUInt8(startAddr() + checksumOffset, value); }

    /// Sets the own individual address, which is stored in the first two bytes of the address table (high byte first).
    bool setOwnAddressInAddrTable(const uint16_t value) override
    {
        const uint8_t bytes[2] = {static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value & 0xff)};
        return write(startAddr() + addrTabOffset, bytes, 2);
    }

protected:
    // BCU1 has no variable EEPROM start or size, so make this constructor protected
    UserEepromBCU1(const uint32_t start, const uint32_t size, const uint32_t flashSize)
       :
        UserEeprom(start, size, flashSize) {}

    UserEepromBCU1(const uint32_t start, const uint32_t size, UserEepromBackend* backend)
       :
        UserEeprom(start, size, backend) {}

private:
    ///\todo remove this friend declaration together with the one in UserEepromBCU2
    friend class PropertiesSYSTEMB;

    static constexpr uint32_t optionRegOffset = 0x00;         //!< 0x0100: EEPROM option register
    static constexpr uint32_t manuDataHOffset = 0x01;         //!< 0x0101: Manufacturing data high byte
    static constexpr uint32_t manuDataLOffset = 0x02;         //!< 0x0102: Manufacturing data low byte
    static constexpr uint32_t manufacturerHOffset = 0x03;     //!< 0x0103: Software manufacturer high byte
    static constexpr uint32_t manufacturerLOffset = 0x04;     //!< 0x0104: Software manufacturer low byte
    static constexpr uint32_t deviceTypeHOffset = 0x05;       //!< 0x0105: Device type high byte
    static constexpr uint32_t deviceTypeLOffset = 0x06;       //!< 0x0106: Device type low byte
    static constexpr uint32_t versionOffset = 0x07;           //!< 0x0107: Software version
    static constexpr uint32_t checkLimitOffset = 0x08;        //!< 0x0108: EEPROM check limit
    static constexpr uint32_t appPeiTypeOffset = 0x09;        //!< 0x0109: PEI type that the application program requires
    static constexpr uint32_t syncRateOffset = 0x0a;          //!< 0x010a: Baud rate for serial synchronous PEI
    static constexpr uint32_t portCDDROffset = 0x0b;          //!< 0x010b: Port C DDR settings (PEI type 17)
    static constexpr uint32_t portADDROffset = 0x0c;          //!< 0x010c: Port A DDR settings
    static constexpr uint32_t runErrorOffset = 0x0d;          //!< 0x010d: Runtime error flags
    static constexpr uint32_t routeCntOffset = 0x0e;          //!< 0x010e: Routing count constant
    static constexpr uint32_t maxRetransmitOffset = 0x0f;     //!< 0x010f: NAK and BUSY retransmit limit
    static constexpr uint32_t confDescOffset = 0x10;          //!< 0x0110: Configuration descriptor
    static constexpr uint32_t assocTabPtrOffset = 0x11;       //!< 0x0111: Pointer to association table
    static constexpr uint32_t commsTabPtrOffset = 0x12;       //!< 0x0112: Pointer to communication objects table
    static constexpr uint32_t usrInitPtrOffset = 0x13;        //!< 0x0113: Pointer to user initialization function
    static constexpr uint32_t usrProgPtrOffset = 0x14;        //!< 0x0114: Pointer to user program function
    static constexpr uint32_t usrSavePtrOffset = 0x15;        //!< 0x0115: Pointer to user save function (BCU1 only)
    static constexpr uint32_t addrTabSizeOffset = 0x16;       //!< 0x0116: Size of the address table
    static constexpr uint32_t addrTabOffset = 0x17;           //!< 0x0117+: Address table, 2 bytes per entry. Real array size is addrTabSize*2
    static constexpr uint32_t user230bytesStartOffset = 0x19; //!< 0x0119: User EEPROM: 230 bytes (BCU1)
    static constexpr uint32_t checksumOffset = 0xff;          //!< 0x01ff: EEPROM checksum (BCU1 only)
};

#endif /* SBLIB_KNX_USEREEPROM_BCU1_H_ */
