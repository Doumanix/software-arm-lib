/*
 * userRam.h
 *
 *  Created on: 18.11.2021
 *      Author: dridders
 */

#ifndef SBLIB_KNX_USERRAM_H_
#define SBLIB_KNX_USERRAM_H_

#include <cstdint>
#include <sblib/eib/memory.h>

/**
 * Device control flags, for @ref deviceControl()
 */
enum DeviceControl
{
    DEVCTRL_APPLICATION_STOPPED = 0x01, //!< The application program is stopped.
    DEVCTRL_OWN_ADDRESS_IN_USE = 0x02,  //!< A telegram with our own physical address was received.
    DEVCTRL_MEM_AUTO_RESPONSE = 0x04,   //!< Send a memory-response telegram automatically on memory-write.
};

/**
 * The BCU user RAM
 * @details Can be accessed by name, like userRam.status() and as an array, like
 *          userRam[addr]. Please note that a possible  @ref startAddress is subtracted.
 *
 * @note see KNX Spec. 2.1
 *       - BCU 1 (256 bytes) : 9/4/1 3.1.10.2 p.11ff
 *       - BCU 2 (992 bytes) : 9/4/1 5.1.2.12 p.43ff
 *       - BIM112            : not in Spec. 2.1 some information in 06 Profiles 4.2.10 p.36
 */
class UserRam : public Memory
{
public:
    // Delete default and assigment constructors
    UserRam() = delete;
    UserRam(const UserRam&) = delete;
    UserRam(UserRam&&) = delete;
    UserRam& operator=(const UserRam&) = delete;
    UserRam& operator=(UserRam&&) = delete;

    /** User RAM of @p size bytes from @p start, followed by @ref ShadowSize shadow bytes outside of its range. */
    explicit UserRam(uint32_t start, uint32_t size);

    /**
     * System status. See enum @ref BcuStatus
     * @details In some modes (BCU2 in compatibility mode as BCU1) this part of the RAM
     *          is used for communication objects as well.
     *          Therefore, the status is kept outside of @ref userRamData, the absolute address 0060h reaches it,
     *          see @ref isStatusAddress.
     */
    uint8_t& status();

    static constexpr uint32_t RunStateShadowIndex = 0;      //!< Shadow byte of the run state, see @ref runState
    static constexpr uint32_t DeviceControlShadowIndex = 1; //!< Shadow byte of the device control
    static constexpr uint32_t PeiTypeShadowIndex = 2;       //!< Shadow byte of the PEI type
    static constexpr uint32_t ShadowSize = 3;               //!< Shadow bytes that every mask needs behind the user RAM
    static_assert((RunStateShadowIndex < ShadowSize) && (DeviceControlShadowIndex < ShadowSize) &&
                  (PeiTypeShadowIndex < ShadowSize), "every shadow byte must be inside of ShadowSize");

    /**
     * @brief Run state of the application program
     * @details 0 = halted, 1 = running, 2 = ready, 3 = terminated (KNX 3/5/1 4.24.2.3 Table 95). The spec stores
     *          it in volatile memory (KNX 3/5/1 4.24.2.2) and doesn't specify a memory mapped run state (4.24.3).
     *          That it is a shadow byte behind the user RAM, without a memory address, is a choice of this library.
     *
     * @return Reference to the run state byte
     */
    uint8_t& runState();

    /**
     * Device control, see enum @ref DeviceControl below
     * @details - Bit 0: set if the application program is stopped.
     *          - Bit 1: set if a telegram with our own physical address was received.
     *          - Bit 2: send a memory-response telegram automatically on memory-write.
     *
     *          Only PID_DEVICE_CONTROL reaches it (KNX 3/5/1 4.2.14), it is a shadow byte behind the user RAM.
     *
     * @return Pointer to the device control byte
     */
    [[nodiscard]] uint8_t& deviceControl() const;

    /**
     * PEI type
     * @details This is the type of the physical external interface that is connected to the device.
     *          Only PID_PEI_TYPE of the device object reaches it (KNX 3/5/1 4.2.16), it is a shadow byte behind the
     *          user RAM.
     * @warning not implemented
     */
    [[nodiscard]] uint8_t& peiType() const;

    void setUserRamStart(const uint32_t& newRamStart);

    uint8_t& operator[](uint32_t address) const override;
    uint8_t& operator[](uint32_t address) override;

    /**
     * @brief Checks, if @p address is the address of the system status
     * @details One rule for single bytes and blocks: the status is at the absolute address 0060h, for a
     *          MASK0701/0705 and System B in front of the user RAM. There, the RAM byte at offset 60h is a normal byte.
     *          KNX 3/5/1 4.26.3 names 0060h for the masks 0012h, 0020h, 0021h and 0701h; for MASK0705 and System B
     *          the same address is a choice of this library.
     * @param address Absolute address
     * @return True if @p address is the address of the system status
     */
    [[nodiscard]] bool isStatusAddress(uint32_t address) const;

    uint8_t* userRamData = nullptr;

protected:
    [[nodiscard]] virtual uint32_t statusOffset() const = 0;

    /**
     * Some BCU 1 & 2 (e.g. out8-bcu1) override the real status @ 0x060 with comObjects in RAM,
     * so we place it outside the real RAM
     */
    uint8_t _status;

    /**
     * @copydoc Memory::readBlock
     * @note The status address outside of the user RAM range works as well, see @ref isStatusAddress
     *       and @ref cpyFromUserRam.
     */
    [[nodiscard]] bool readBlock(uint32_t address, uint8_t* dst, uint32_t count) const override;

    /**
     * @copydoc Memory::writeBlock
     * @note The status address outside of the user RAM range works as well, see @ref isStatusAddress
     *       and @ref cpyToUserRam.
     */
    [[nodiscard]] bool writeBlock(uint32_t address, const uint8_t* src, uint32_t count) override;

    /** @return True if a block is accessible, inside of the user RAM range or just the status address */
    [[nodiscard]] bool blockAccessible(uint32_t address, uint32_t count) const override;

private:
    /** Copies a block that @ref blockAccessible accepts out of the user RAM, without a check of its own */
    void cpyFromUserRam(uint32_t address, unsigned char* buffer, uint32_t count) const;

    /** Copies a block that @ref blockAccessible accepts into the user RAM, without a check of its own */
    void cpyToUserRam(uint32_t address, const unsigned char* buffer, uint32_t count);
};


#endif /* SBLIB_KNX_USERRAM_H_ */
