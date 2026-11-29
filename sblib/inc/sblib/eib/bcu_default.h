/*
 *  bcu_default.h - BCU specific stuff.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_BCUDEFAULT_H_
#define SBLIB_KNX_BCUDEFAULT_H_

#include <sblib/mem_mapper.h>
#include <sblib/usr_callback.h>
#include <sblib/eib/userEeprom.h>
#include <sblib/eib/bcu_base.h>

/**
 * Class for controlling all BCU related things.
 *
 * In order to use the EIB bus, you need to call bcu.begin() once in your application's
 * setup() function.
 */
class BcuDefault : public BcuBase
{
public:
    BcuDefault(UserRam* userRam, UserEeprom* userEeprom, ComObjects* comObjects, AddrTables* addrTables);
    BcuDefault() = delete;

    /**
     * End using the EIB bus coupling unit.
     */
    void end() override;

    /**
     * Set our own physical address. Normally the physical address is set by ETS when
     * programming the device.
     *
     * @param addr - the physical address
     */
    void setOwnAddress(uint16_t addr) override;

    /**
     * Get the mask version.
     * Usually 0x0012 for BCU1, 0x0020 for BCU2.
     */
    virtual uint16_t getMaskVersion() const = 0;

    /**
     * The BCU's main processing loop. This is like the application's loop() function,
     * and is called automatically by main() when the BCU is activated with bcu.begin().
     * A modified user EEPROM is flushed once its write delay elapsed, after a failure see
     * @ref flushUserMemoryFromLoop.
     */
    void loop() override;

    /**
     * Process a APCI_MEMORY_WRITE_PDU
     * see KNX Spec. 3/3/7 �3.5.4 p.73 A_Memory_Write-service
     *
     * @param addressStart - memory start address
     * @param payLoad - data to write into the memory
     * @param lengthPayLoad - length of data/payload
     *
     * @return true if successfully written, otherwise false
     */
    virtual bool processApciMemoryWritePDU(int addressStart, uint8_t* payLoad, int lengthPayLoad);

    /**
     * Process a APCI_MEMORY_READ_PDU
     * see KNX Spec. 3/3/7 �3.5.3 p.71 A_Memory_Read-service
     *
     * @param addressStart - memory start address
     * @param payLoad - buffer to write data read from memory
     * @param lengthPayLoad - length of data/payload to read
     *
     * @return true if successfully read, otherwise false
     */
    virtual bool processApciMemoryReadPDU(int addressStart, uint8_t* payLoad, int lengthPayLoad);

    /**
     * Process a APCI_MEMORY_READ_PDU or APCI_MEMORY_WRITE_PDU depending on
     *
     * @param addressStart - memory start address
     * @param payLoad - data to write into the memory
     * @param lengthPayLoad - length of data/payload
     * @param readMem - operation mode, if true memory will be read, if false memory will be written
     *
     * @return true if successfully, otherwise false
     */
    bool processApciMemoryOperation(unsigned int addressStart, uint8_t* payLoad, unsigned int lengthPayLoad, const bool& readMem) const;

    /**
     * Process a APCI_MASTER_RESET_PDU
     * see KNX Spec. 3/5/2 §3.7.1.2 p.64 A_Restart
     *
     * @param sendBuffer    Buffer to write the (potential) response into
     * @param eraseCode     eraseCode of the @ref APCI_MASTER_RESET_PDU telegram
     * @param channelNumber channelNumber of the @ref APCI_MASTER_RESET_PDU telegram
     *
     * @return true if a response message should be sent, otherwise false
     */
    bool processApciMasterResetPDU(uint8_t* sendBuffer, uint8_t eraseCode, uint8_t channelNumber);

    /**
     * Checks the Erase Code of a Master Reset, see KNX Spec. 3/5/2 3.7.1.2.3.1 Table 4.
     *
     * Called by @ref processApciMasterResetPDU for the Erase Codes 01h to 07h, before the response is created. The
     * bootloader magic word and a Channel Number other than 00h for the Erase Code 01h do not call it. The Channel
     * Number of the request is in @ref masterResetChannel.
     *
     * The function returns whether the Erase Code is supported and will be executed with the restart. It must not
     * reset any Resource, because the Master Reset is executed only after the response was sent (3.7.1.2.2). A mask
     * that resets Resources remembers the Erase Code and resets them when the restart is executed, e.g. in an
     * override of @ref softSystemReset. The device restarts only if this function returns @ref T_RESTART_NO_ERROR,
     * after any other value it answers negatively with Process Time 0 and does not restart.
     * The base class supports only the Erase Code 01h (Confirmed Restart), which resets no Resource.
     *
     * @param eraseCode     eraseCode of the @ref APCI_MASTER_RESET_PDU telegram
     *
     * @return @ref T_RESTART_NO_ERROR if the Erase Code is supported and will be executed with the restart,
     *         otherwise the Error Code of the response, e.g. @ref T_RESTART_UNSUPPORTED_ERASE_CODE or
     *         @ref T_RESTART_INVALID_CHANNEL_NUMBER
     */
    virtual RestartPDUErrorcode masterResetErase(uint8_t eraseCode);

    /**
     * Processes @ref APCI_ADC_READ_PDU,
     *           @ref APCI_MEMORY_READ_PDU,
     *           @ref APCI_MEMORY_WRITE_PDU,
     *           @ref APCI_DEVICEDESCRIPTOR_READ_PDU,
     *           @ref APCI_MASTER_RESET_PDU,
     *           @ref APCI_AUTHORIZE_REQUEST_PDU telegrams.
     *
     * For all other telegrams @ref BcuBase::processApci is invoked.
     *
     * @param apciCmd       @ref ApciCommand of the telegram
     * @param telegram      The APCI-telegram
     * @param telLength     Telegram length
     * @param sendBuffer    Pointer to the buffer for a potential response telegram
     * @return True if a response telegram was prepared, otherwise false
     */
    bool processApci(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength,
                     uint8_t* sendBuffer) override;

    /**
      * @brief Performs a system reset by calling @ref NVIC_SystemReset
      * @details Before the reset a USR_CALLBACK_RESET is send to the application,
      *          the UserEprom and memMapper are written to flash.
      * @warning This function will never return.
      */
    void softSystemReset() override;

    UserEeprom* userEeprom;

    uint8_t* userMemoryPtr(unsigned int addr) const;

    /**
     * Read bytes of the user memory (user EEPROM or user RAM) by virtual address, without a pointer into the memory.
     * The pointer free counterpart of @ref userMemoryPtr: the memory is chosen by @p virtAddress like there.
     *
     * @param virtAddress Virtual address of the first byte.
     * @param buffer      Buffer of at least @p length bytes, provided by the caller.
     * @param length      Number of bytes to read.
     * @return true if all bytes were read, false if they are not in one of the two memories.
     */
    [[nodiscard]] bool readUserMemory(uint32_t virtAddress, uint8_t* buffer, uint32_t length) const;

    /**
     * Write bytes of the user memory (user EEPROM or user RAM) by virtual address, without a pointer into the memory.
     * The memory is chosen by @p virtAddress like in @ref userMemoryPtr.
     *
     * @param virtAddress Virtual address of the first byte.
     * @param buffer      Bytes to write, at least @p length bytes.
     * @param length      Number of bytes to write.
     * @return true if all bytes were written, false if they are not in one of the two memories.
     * @note Writing the user EEPROM marks it as modified only if a byte really changes.
     */
    bool writeUserMemory(uint32_t virtAddress, const uint8_t* buffer, uint32_t length);

    /**
     * Returns a pointer to the instance of the MemMapper object of the BCU
     * @return a pointer to the instance of the MemMapper object, in case of error return is nullptr
     */
    MemMapper* getMemMapper() const;

    /**
     * Allow an user provided memory mapper to store parameter data via memory write / read
     * @param mapper - a pointer to an instance of a MemMapper object
     */
    void setMemMapper(MemMapper* mapper);


    /**
     * Set a callback class to notify the user program of some events
     */
    void setUsrCallback(UsrCallback* callback);

    /**
     * Enable/Disable sending of group write or group response telegrams.
     * Useful if the device wants to implement transmission delays
     * after bus voltage recovery.
     * Transmission is enabled by default.
     */
    void enableGroupTelSend(bool enable);

    /**
     * Set a limit for group telegram transmissions per second.
     * If the parameter is not zero, there is a minimum delay
     * of 1/limit (in seconds) between subsequent group telegram
     * transmissions.
     *
     * @param limit - the maximum number of telegrams per second.
     */
    void setGroupTelRateLimit(unsigned int limit);

    uint8_t& layerStatus() override;

protected:
    /*
     * Special initialization for the BCU
     */
    void _begin() override;
    /**
     * Begin using the EIB bus coupling unit, and set the manufacturer-ID, device type, program version
     *
     * @param manufacturer - the manufacturer ID (16 bit)
     * @param deviceType - the device type (16 bit)
     * @param version - the version of the application program (8 bit)
     */
    virtual void begin(int manufacturer, int deviceType, int version);

    /**
     * Process a group address (T_Data_Group) telegram.
     */
    bool processGroupAddressTelegram(ApciCommand apciCmd, uint16_t groupAddress, unsigned char* telegram,
                                     TelegramLength telLength) override;

    /**
     * Process a broadcast telegram.
     */
    bool processBroadCastTelegram(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength) override;

    /**
     * Process a device-descriptor-read request.
     *
     * @param sendBuffer - Buffer to write the response into
     * @param id - the device-descriptor type ID
     *
     * @return True on success, false on failure
     */
    bool processDeviceDescriptorReadTelegram(uint8_t* sendBuffer, int id) const;

    /**
     * Flushes all pending write operations to user memory (eeprom, memmapper) and sends a callback to the user
     *
     * @param reason    The reason, why the memory is flushed
     * @return  True if the user EEPROM was flushed or unmodified, false if its backend failed (it stays modified)
     */
    bool flushUserMemory(UsrCallbackType reason) const;

    /**
     * Flushes the user memory before the device stops (@ref end, @ref softSystemReset), where no @ref loop follows:
     * tries a second time if writing fails, then calls @ref fatalError() instead of losing the changes silently.
     *
     * @param reason    The reason, why the memory is flushed
     */
    void flushUserMemoryBeforeStop(UsrCallbackType reason) const;

    /**
     * Flushes the user memory from @ref loop (@ref flushUserMemory), but not too often after a failure: the next
     * attempt waits @ref FLUSH_RETRY_MS, every further failure in a row doubles the wait up to 64 s. A success
     * resets the wait. The user EEPROM and an extension of the user memory (@ref BCU2::loop) share the count, they
     * are flushed together.
     * After @ref FLUSH_ATTEMPTS failures in a row (about two minutes) it gives up: no further attempt until the
     * user memory changes (@ref UserEeprom::flushHeld, @ref UserMemoryExtension::flushHeld) or the device restarts.
     * Until then the changes are only in RAM; @ref flushUserMemoryBeforeStop still tries before a stop.
     *
     * @param held true if the memory to flush didn't change since its last failed flush
     */
    void flushUserMemoryFromLoop(bool held);

    /**
     * @return true if @ref flushUserMemoryFromLoop gave up, see there. Meanwhile the configuration services change
     *         neither the user EEPROM nor an extension of the user memory, so they start no new series: a
     *         Memory_Write to them fails (@ref processApciMemoryOperation, @ref BCU2), a PropertyValue_Write of a
     *         property in the user EEPROM fails like one of a property that isn't writable, and a load event is
     *         answered with the load state Error without storing anything
     *         (@ref PropertiesBCU2::propertyValueWriteTelegram, @ref MASK0701::processApciMemoryWritePDU).
     *         The way back is a restart or a change of the user memory by the application (@ref UserEeprom::modified).
     *         A new individual address changes the user EEPROM like the application and starts a new series as
     *         well: A_IndividualAddress_Write (@ref setOwnAddress) and A_IndividualAddress_SerialNumber_Write
     *         (@ref BCU2, which also calls @ref flushUserMemory at once).
     */
    [[nodiscard]] bool flushGivenUp() const { return flushFailures >= FLUSH_ATTEMPTS; }

    static constexpr uint32_t FLUSH_RETRY_MS = 1000; //!< wait after the first failed flush from @ref loop
    static constexpr uint8_t FLUSH_ATTEMPTS = 8;     //!< failed flushes in a row until @ref loop gives up

    /**
     * Called by @ref flushUserMemory with the bus paused, before the user EEPROM is written: a mask with further
     * configuration memory makes it persistent there (@ref BCU2::setUserMemoryExtension).
     *
     * @return true if the further memory is persistent or there is none. false lets @ref flushUserMemory fail
     *         without writing the user EEPROM: its load states must not reach the flash before the data.
     */
    [[nodiscard]] virtual bool flushUserMemoryExtension() const { return true; }

    uint8_t masterResetChannel = 0; //!< Channel Number of the A_Restart that calls masterResetErase()

    MemMapper* memMapper;
    UsrCallback* usrCallback;
    bool sendGrpTelEnabled; //!< Sending of group telegrams is enabled. Usually set, but can be disabled.
    uint8_t flushFailures = 0; //!< failed flushes from @ref loop in a row, see @ref flushUserMemoryFromLoop
    unsigned int groupTelWaitMillis;
    unsigned int groupTelSent;
    uint32_t flushFailTime = 0; //!< millis() of the last failed flush from @ref loop
};

#define  MAX_GROUP_TEL_PER_SECOND  28
#define  DEFAULT_GROUP_TEL_WAIT_MILLIS  1000/MAX_GROUP_TEL_PER_SECOND

#ifdef IAP_EMULATION
/**
 * Host tests only: while true, @ref BcuDefault::flushUserMemory pauses the bus like on the device. false by default,
 * the emulated bus has no interrupt that ends a pause. Defined in test/sblib/cpu-emu/system_lpc11xx.cpp.
 */
extern bool testFlushPauseEnabled;
#endif

#endif /* SBLIB_KNX_BCUDEFAULT_H_ */
