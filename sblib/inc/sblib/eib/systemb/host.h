/**************************************************************************//**
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX
 * @ingroup SBLIB_MAIN_GROUP
 * @brief
 * @details
 *
 *
 * @{
 *
 * @file   host.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_HOST_H_
#define SBLIB_EIB_SYSTEMB_HOST_H_

#include "sblib/eib/apci.h"
#include "sblib/eib/systemb/access.h"
#include <cstdint>

/**
 * @brief Volatile values of a System B device that the interface objects show, see @ref SystemBHost::ramValue.
 */
enum class SystemBRamValue : uint8_t
{
    /// run state of the application program 1 (PID_RUN_STATE_CONTROL, KNX 03_05_01 v01.10.01 4.24.2.3 Table 95)
    RunState,
    DeviceControl, //!< device control (PID_DEVICE_CONTROL, KNX 03_05_01 v01.10.01 4.2.14)
    PeiType        //!< PEI type of the device object (PID_PEI_TYPE, KNX 03_05_01 v01.10.01 4.2.16)
};

/**
 * @brief Effects of the System B core outside of its store, implemented by the device that uses the core.
 * @details The interface objects of the core keep their data in a @ref SystemBStore. Everything else they need goes
 *          through this interface: the load states with what the device keeps in RAM, the programming mode, a
 *          restart, the volatile values, the tables of the group communication and the handling of a failed write
 *          of the non-volatile memory. The services of the core (@ref SystemBServices) add the memory of the device,
 *          the individual address and the repetitions; these methods do nothing without an override, so a device
 *          implements only what it has.
 */
class SystemBHost
{
public:
    SystemBHost() = default;
    SystemBHost(const SystemBHost&) = delete;
    SystemBHost& operator=(const SystemBHost&) = delete;

    /**
     * @brief Load state of the interface object @p objectIdx (KNX 03_05_01 v01.10.01 4.23.2.3.1 Table 92).
     * @details Also a load state Error that the device keeps in RAM, because it couldn't be written.
     */
    [[nodiscard]] virtual uint8_t loadState(uint8_t objectIdx) const = 0;

    /**
     * @brief Stores the load state @p state that a load event of the interface object @p objectIdx resulted in.
     * @return the stored load state, Error if the non-volatile memory can't be written
     */
    virtual uint8_t storeLoadState(uint8_t objectIdx, uint8_t state) = 0;

    /// @return true if the application program 1 is loaded
    [[nodiscard]] virtual bool applicationLoaded() const = 0;

    /**
     * @brief A write of the non-volatile memory failed during the load process.
     * @details Every load state machine in Loading goes to Error (KNX 03_05_01 v01.10.01 4.23.2.3.2).
     */
    virtual void userMemoryWriteFailed() const = 0;

    /// @return true if the device is in programming mode
    [[nodiscard]] virtual bool programmingMode() = 0;

    /// Sets the programming mode like the programming button, @return false if the device can't set it
    virtual bool setProgrammingMode(bool newMode) = 0;

    /// Restarts the device after the response to the current request is sent
    virtual void requestRestart(RestartType type) = 0;

    /// @return the volatile value @p value
    [[nodiscard]] virtual uint8_t ramValue(SystemBRamValue value) const = 0;

    /// Sets the volatile value @p value to @p octet
    virtual void setRamValue(SystemBRamValue value, uint8_t octet) = 0;

    /**
     * @brief Reads a part of the table of the interface object @p objectIdx: the address table (1), the
     *        association table (2) or the group object table (3).
     * @param offset  offset of the first octet, 0 is the length field
     * @return false if the octets are not readable or the object has no such table
     */
    [[nodiscard]] virtual bool readTable(uint8_t objectIdx, uint32_t offset, uint8_t* buffer, uint32_t length) = 0;

    /**
     * @brief Reads @p count octets of the memory of the device from @p address for A_Memory_Read (KNX 03_03_07
     *        v02.01.01 3.5.3).
     * @details The device decides which addresses it serves; the core does not take any address itself. Without an
     *          override the device has no such memory.
     * @return false if not all octets are readable
     */
    [[nodiscard]] virtual bool readMemory(uint32_t /* address */, uint8_t* /* dst */, uint32_t /* count */)
    {
        return false;
    }

    /**
     * @brief Writes @p count octets into the memory of the device from @p address for A_Memory_Write (KNX 03_03_07
     *        v02.01.01 3.5.4), see @ref readMemory.
     * @return false if not all octets are written
     */
    virtual bool writeMemory(uint32_t /* address */, const uint8_t* /* src */, uint32_t /* count */) { return false; }
    /// The last address that A_Memory_Read and A_Memory_Write reach, they have a 16 bit address (KNX 03_03_07
    /// v02.01.01 3.5.3, 3.5.4)
    static constexpr uint32_t MEMORY_ADDRESS_16_BIT_MAX = 0xFFFF;

    // The CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES guards only what changes the layout or the vtable of a class
    // (virtual functions, data members). Declarations of other functions, constants and types are always there.
#   ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
    /**
     * @brief Tells whether the memory of the device accepts a request of the extended memory services (KNX 03_03_07
     *        v02.01.01 3.4.9) for @p count octets from @p address, before the core calls @ref readMemory or
     *        @ref writeMemory.
     * @details The address has 24 bit. The answer is the Return Code of the request: Success if the whole range is
     *          there and allowed, AddressVoid if an octet is not there, AccessWriteOnly for a read and
     *          AccessReadOnly for a write of an octet that doesn't allow it. For a range with several faults the
     *          fault of the first octet counts. A write is only served after Success, so a range that is partly
     *          not allowed is not written at all. @ref readMemory and @ref writeMemory don't change.
     *
     *          Without an override the device reaches what A_Memory_Read and A_Memory_Write reach: a range up to
     *          FFFFh is Success, so @ref readMemory and @ref writeMemory decide (the core answers Memory Error if
     *          they fail), a range with an address above FFFFh is AddressVoid. Their addresses are 32 bit, but a
     *          device written for the 16 bit address of those services could cut a larger one and serve a wrong
     *          memory, so a device overrides this method before it serves more.
     * @param count  the number of octets, at least 1
     * @param access the direction of the request
     */
    [[nodiscard]] virtual SystemBReturnCode memoryAccess(const uint32_t address, const uint32_t count,
                                                         const SystemBMemoryAccess /* access */)
    {
        if ((address > MEMORY_ADDRESS_16_BIT_MAX) || (count > MEMORY_ADDRESS_16_BIT_MAX + 1 - address))
        {
            return SystemBReturnCode::AddressVoid;
        }
        return SystemBReturnCode::Success;
    }
#   endif

    /// Sets the individual address of the device; without an override the device keeps its address
    virtual void setOwnAddress(uint16_t /* address */) {}

    /**
     * @brief Asks whether the link of the device has finished the frame in flight, e.g. the link layer acknowledge
     *        of the request, before the core serves an A_IndividualAddressSerialNumber_Read or _Write that names its
     *        serial number (KNX 03_03_07 v02.01.01 3.2.4, 3.2.5).
     * @details Serving it sends a response or gives the device a new individual address, which the device writes
     *          into its non-volatile memory; on the TP line that write pauses the link, so the BCU 2 waits for the
     *          frame in flight first. The core doesn't wait: a device that can wait waits here and returns true; a
     *          device that can't returns false, and the core ignores the request like one it didn't receive (no
     *          response, the address stays). Without an override the link is idle.
     * @return true if the link is idle and the core serves the request
     */
    [[nodiscard]] virtual bool linkIdle() { return true; }

    /**
     * @brief The two manufacturer specific octets of the manufacturer information of A_UserManufacturerInfo_Read
     *        (KNX 03_03_07 v02.01.01 3.5.6.5 Figure 85), the first one in bit 15..8.
     * @details The octet in front of them, the manufacturer identification, is PID_MANUFACTURER_ID of the device
     *          object. Without an override the device has no manufacturer specific information, both octets are 00h.
     */
    [[nodiscard]] virtual uint16_t manufacturerSpecificInfo() const { return 0; }

    /**
     * @brief Sets the repetitions of a frame that is not acknowledged: @p busy after a BUSY, @p nak after a NACK, an
     *        invalid acknowledge or none (PID_MAX_RETRY_COUNT, KNX 03_05_01 v01.10.01 4.3.3, 03_02_02 v01.03.03 2.4.2).
     * @details Each value is 0 to 7 as in the property; a device limits them to what its link layer supports. The
     *          new values apply from the next frame on, never to a frame that is being sent. Without an override the
     *          device keeps its repetitions.
     */
    virtual void setMaxRetry(uint8_t /* busy */, uint8_t /* nak */) {}

#   ifdef SBLIB_SYSTEMB_WRITE_GUARD
    /**
     * @brief Asks whether the current request may change the device (build option SBLIB_SYSTEMB_WRITE_GUARD), e.g.
     *        while a write protection of the device is released.
     * @details The core asks at most once per request, and only for a request that is well formed and would change
     *          the device otherwise, after the checks of its structure and length, right before the effect: a write
     *          of the memory, the user memory, a key, a write enabled property or the individual address, a command to
     *          a function property, a restart. A read and a state read never ask. So the host may count the calls, e.g.
     *          extend a write window with each allowed one and count the refused ones. A refused request fails like
     *          one that the device refuses for its access rights (E_ACCESS_DENIED in the extended services, an
     *          unconfirmed write stays without a response); the services of @ref SystemBServices name the response.
     *          A check that only the handler of a property or of a function makes (the length or the range of a value)
     *          comes after the question, so the host can be asked for a request that then writes nothing. Without an
     *          override every request may write.
     * @return true if the request may change the device
     */
    [[nodiscard]] virtual bool writeAllowed() { return true; }
#   endif

#   ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
    /**
     * @brief Reads @p count octets of the filter table from the octet @p offset for A_FilterTable_Read (KNX 03_03_07
     *        v02.01.01 3.6.2) and for the verify of A_FilterTable_Write (build option SBLIB_SYSTEMB_COUPLER_SERVICES).
     * @details The offset is the octet of the table: the core takes the filter_table_address of the request in the
     *          range of the table and hands over the octet it names (KNX 03_05_01 v01.10.01 5.2.1.2). The octet n holds
     *          the group addresses 8 * n to 8 * n + 7, the bit (address mod 8) each (5.2.1.3). Without an override the
     *          device has no filter table.
     * @return false if not all octets are readable
     */
    [[nodiscard]] virtual bool readFilterTable(uint32_t /* offset */, uint8_t* /* dst */, uint32_t /* count */)
    {
        return false;
    }

    /**
     * @brief Writes @p count octets into the filter table from the octet @p offset for A_FilterTable_Write (KNX
     *        03_03_07 v02.01.01 3.6.3), see @ref readFilterTable.
     * @details The core calls it only for a request that may write (@ref writeAllowed with the write guard) and whose
     *          response fits, so the host writes only what the core answers.
     * @return false if not all octets are written
     */
    virtual bool writeFilterTable(uint32_t /* offset */, const uint8_t* /* src */, uint32_t /* count */)
    {
        return false;
    }

    /**
     * @brief Resets what the device keeps outside of the core, e.g. the filter table and the parameters of a router,
     *        to its ex-factory state after a Master Reset with the Erase Code @p eraseCode: 02h Factory Reset or 07h
     *        Factory Reset without IA (KNX 03_05_02 v02.01.02 3.7.1.2.3.1 Table 4), build option
     *        SBLIB_SYSTEMB_COUPLER_SERVICES.
     * @details The core calls it once per reset in SystemBServices::afterResponseSent(), so after the response: when
     *          it has reset its own resources and before it gives the device the default individual address (02h).
     *          The Erase Code 01h and a refused Master Reset don't call it. Without an override the device has
     *          nothing to reset.
     */
    virtual void resetToDefault(uint8_t /* eraseCode */) {}
#   endif

protected:
    ~SystemBHost() = default;
};

#endif /* SBLIB_EIB_SYSTEMB_HOST_H_ */
/** @}*/
