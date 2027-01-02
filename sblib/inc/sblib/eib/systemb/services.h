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
 * @file   services.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_SERVICES_H_
#define SBLIB_EIB_SYSTEMB_SERVICES_H_

#include "sblib/eib/apci.h"
#include "sblib/eib/systemb/host.h"
#include "sblib/eib/systemb/properties.h"
#include "sblib/eib/systemb/property_object_list.h"
#include "sblib/eib/systemb/store.h"
#include <cstdint>

/**
 * @brief How @ref SystemBServices processed a request.
 */
enum class SystemBServiceResult : uint8_t
{
    NotHandled, //!< not a service of the core, the caller processes the request
    NoResponse, //!< processed, there is no response (also a request that is ignored)
    Response    //!< processed, the response APDU is filled
};

/**
 * @brief The application layer services of a System B device: dispatches the APCI of a request, serves it with the
 *        store, the interface objects and the host, and fills the response APDU.
 * @details An APDU starts with the TPCI octet, which holds the upper bits of the APCI (the octet telegramTpciIndex()
 *          of a frame). The lengths count the octets behind the TPCI octet, like the length field of a frame and
 *          telegramSetApduLength(); the checksum is not part of the APDU. The core knows no BCU and no bus.
 *          The memory of the device is reached through the host (@ref SystemBHost::readMemory). The core has no load
 *          state machine in the memory: DMP_LoadStateMachineWrite_RCo_Mem (address 0104h) and
 *          DMP_LoadStateMachineRead_RCo_Mem are for the mask 070nh only and not for further developments (KNX 03_05_02
 *          v02.01.02 3.31.2 p. 134, 3.33.2), the load procedures of the mask 07B0h use PID_LOAD_STATE_CONTROL. An
 *          A_Memory_Read or A_Memory_Write to these addresses goes to the host like one to any other address.
 *
 *          The user memory of A_UserMemory_Read and A_UserMemory_Write (KNX 03_03_07 v02.01.01 3.5.6) is the allocation
 *          range of the store, [SystemBLayout::allocationStart, SystemBLayout::allocationEnd): the memory that the data
 *          relative allocation hands out to the tables and the application programs. Its addresses are those of
 *          A_Memory with the address extension 0, so no octet has two addresses in the user memory (3.5.6.3 Error
 *          handling). The head of the store (load states, table addresses, MCBs, keys) is not part of it.
 */
class SystemBServices final
{
public:
    /**
     * @param store           the store of the device, must outlive the services
     * @param objects         the interface objects of the device (the objects 0 to 5 first), must outlive the services
     * @param host            the host of the device, must outlive the services
     * @param maskVersion     the device descriptor type 0 (KNX 03_05_01 v01.10.01 4.1)
     */
    SystemBServices(SystemBStore& store, const PropertyObjectList& objects, SystemBHost& host, uint16_t maskVersion);
    SystemBServices(const SystemBServices&) = delete;
    SystemBServices& operator=(const SystemBServices&) = delete;

    /**
     * @brief Start of the device: hands the stored PID_MAX_RETRY_COUNT to the host (@ref SystemBHost::setMaxRetry).
     * @details A successful A_PropertyValue_Write of the property hands it over again.
     */
    void begin();

    /**
     * @brief Processes a request of a point-to-point connection or connectionless (KNX 03_03_07 v02.01.01 3.4, 3.5):
     *        A_Memory_Read and A_Memory_Write with verify, A_DeviceDescriptor_Read, A_Restart (basic restart and
     *        Master Reset), A_Authorize_Request, A_Key_Write, A_PropertyValue_Read, A_PropertyValue_Write,
     *        A_PropertyDescription_Read, A_UserMemory_Read, A_UserMemory_Write with verify and
     *        A_UserManufacturerInfo_Read.
     * @details A request that is too short for its address, index or number octets is ignored like a faulty one
     *          (SystemBServiceResult::NoResponse), before these octets are read: the spec defines no response to it,
     *          and a negative response would have to repeat octets that the request doesn't hold.
     *          With the build option SBLIB_SYSTEMB_WRITE_GUARD a request that would write asks the host first
     *          (@ref SystemBHost::writeAllowed). A refused one fails like one without access: A_Memory_Write and
     *          A_UserMemory_Write like a failed write (the number 0 in verify mode, else no response),
     *          A_PropertyValue_Write with nr_of_elem 0, a Master Reset with the Error Code 01h; A_Key_Write and the
     *          basic restart are ignored.
     *          With the build option SBLIB_SYSTEMB_COUPLER_SERVICES also the coupler specific services
     *          A_FilterTable_Open, A_FilterTable_Read and A_FilterTable_Write with verify (KNX 03_03_07 v02.01.01 3.6),
     *          see filterTableService().
     *          With the build option SBLIB_SYSTEMB_EXTENDED_SERVICES also the extended services:
     *          A_PropertyExtValue_Read, _WriteCon, _WriteUnCon and _InfoReport, A_PropertyExtDescription_Read,
     *          A_FunctionPropertyExtCommand, A_FunctionPropertyExtState_Read, A_FunctionPropertyCommand,
     *          A_FunctionPropertyState_Read (3.4.3.2, 3.4.5, 3.4.7, 3.4.8) and A_MemoryExtended_Read and _Write
     *          (3.4.9). A write of them asks the host once, right before the write, and is answered E_ACCESS_DENIED
     *          if the host refuses (an unconfirmed write stays without a response); a command to a function property
     *          asks when the function would be called, a state read never asks.
     * @param apciCmd         the APCI of the request
     * @param apdu            the request
     * @param apduLength      octets of the request behind the TPCI octet
     * @param response        the response APDU, room for SBLIB_MAX_APDU_LENGTH octets behind the TPCI octet
     * @param responseLength  octets of the response behind the TPCI octet, set for SystemBServiceResult::Response
     */
    SystemBServiceResult processApci(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                     uint8_t& responseLength);

    /**
     * @brief Processes a broadcast request (KNX 03_03_07 v02.01.01 3.2): A_IndividualAddress_Read and _Write (3.2.3,
     *        3.2.2), A_IndividualAddressSerialNumber_Read and A_IndividualAddressSerialNumber_Write (3.2.4, 3.2.5);
     *        System B has to support the client initiated assignment of the individual address by the KNX Serial Number
     *        (Vol 6 Profiles v02.01.01 4.4 row 2a, page 44).
     * @details A_IndividualAddress_Read and _Write are served only in programming mode
     *          (@ref SystemBHost::programmingMode): the read is answered, the write gives the host the new individual
     *          address (@ref SystemBHost::setOwnAddress). A request shorter than
     *          APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH or APCI_INDIVIDUAL_ADDRESS_WRITE_APDU_LENGTH is ignored.
     *          Of the serial number services only a request with the serial number of the device (PID_SERIAL_NUMBER
     *          of the device object) is served, and only if the host says that its link is idle
     *          (@ref SystemBHost::linkIdle). The read is
     *          answered with the serial number, the write gives the host the new individual address
     *          (@ref SystemBHost::setOwnAddress) and has no response. A request that is too short for the serial
     *          number, or the write for the new address, is ignored; the 4 reserved octets of the write are not
     *          needed. The parameters are those of processApci(); the response is a T_Data_Broadcast with the
     *          priority system. The caller hands over only a T_Data_Broadcast-PDU (lpduIsIndividualAddressBroadcast(),
     *          as @ref SystemBTransport does). A device with a BCU serves these requests in the BCU.
     *          With the build option SBLIB_SYSTEMB_WRITE_GUARD a write that would be served asks the host last
     *          (@ref SystemBHost::writeAllowed); a refused one is ignored, the address stays.
     *          With the build option SBLIB_SYSTEMB_COUPLER_SERVICES also A_NetworkParameter_Read of the object type of
     *          the router object (KNX 03_05_01 v01.10.01 4.5.2.2), see networkParameterRead().
     */
    SystemBServiceResult processBroadcast(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                          uint8_t* response, uint8_t& responseLength);

    /**
     * @brief Checks the Erase Code and the Channel Number of a Master Reset (KNX 03_05_02 v02.01.02 3.7.1.2.3.1 Table
     *        4) and remembers the reset, which @ref afterResponseSent executes.
     * @details Vol 6 Profiles v02.01.01 4.2 (row 11c) makes the Master Reset optional for System B. The Erase Codes
     *          that the core supports (an implementation decision) are:
     *          - 01h Confirmed Restart: no Resource is reset.
     *          - 07h Factory Reset without IA: see resetToDefaultState().
     *          - 02h Factory Reset: like 07h, in addition the IA is reset (Table 6) to the default IA FFFFh,
     *            15.15.255 (2.18).
     *          02h and 07h allow a Channel Number (Table 4). System B has no application channels, so a Channel
     *          Number other than 00h is answered with the Error Code 03h (Table 5, exception handling (4)) and nothing
     *          is reset. The other Erase Codes are answered with the Error Code 02h. Vol 6 Profiles v02.01.01 9.1.2.5.1
     *          (the table of the KNX Secure profile) lists 01h, 02h, 07h as mandatory and serves only as orientation.
     *          With the write guard a supported Erase Code with a valid Channel Number asks the host before anything
     *          is remembered (@ref SystemBHost::writeAllowed); a refused one is answered with the Error Code 01h and
     *          leaves a reset that is remembered already.
     * @return the Error Code of the A_Restart_Response
     */
    RestartPDUErrorcode masterResetErase(uint8_t eraseCode, uint8_t channelNumber);

    /**
     * @brief Executes a Master Reset that masterResetErase() remembered; the device calls it when the response is
     *        sent, before it restarts (KNX 03_05_02 v02.01.02 3.7.1.2.2).
     * @details With the build option SBLIB_SYSTEMB_COUPLER_SERVICES the host resets its own resources as well
     *          (@ref SystemBHost::resetToDefault), after the core and before the default individual address.
     */
    void afterResponseSent();

private:
    /// A_Memory_Read and A_Memory_Write (KNX 03_03_07 v02.01.01 3.5.3, 3.5.4) with verify (KNX 03_05_01 v01.10.01
    /// 4.2.14)
    SystemBServiceResult memoryService(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                       uint8_t& responseLength);
    /// A_Memory_Write, see memoryService()
    SystemBServiceResult memoryWrite(uint16_t address, const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                     uint8_t& responseLength);
    /// A_Memory_Response with @p count octets read from @p address, the number 0 if they are not readable
    SystemBServiceResult memoryResponse(uint16_t address, uint8_t count, uint8_t* response, uint8_t& responseLength);
    /// A_Restart with a Master Reset (KNX 03_03_07 v02.01.01 3.4.2.2, 03_05_02 v02.01.02 3.7.1.2)
    SystemBServiceResult masterReset(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                     uint8_t& responseLength);
    /// A_Authorize_Request (KNX 03_03_07 v02.01.01 3.5.7), only T_Data_Connected (Table 1)
    SystemBServiceResult authorizeRequest(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                          uint8_t& responseLength);
    /// A_Key_Write (KNX 03_03_07 v02.01.01 3.5.8), only T_Data_Connected (Table 1)
    SystemBServiceResult keyWrite(const uint8_t* apdu, uint8_t apduLength, uint8_t* response, uint8_t& responseLength);
    /// A_PropertyValue_Read and A_PropertyValue_Write (KNX 03_03_07 v02.01.01 3.4.4)
    SystemBServiceResult propertyValue(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                       uint8_t& responseLength);
    /**
     * @return true if the property @p id of the object @p objectIdx is write enabled and the host refuses the write
     *         (@ref writeAllowed); always false without the write guard
     * @details Inline, so that without the write guard, where propertyValue() doesn't call it, no code is generated.
     */
    [[nodiscard]] bool propertyWriteRefused(const uint8_t objectIdx, const PropertyID id)
    {
        if constexpr (!WRITE_GUARD)
        {
            return false;
        }
        // a property that is not there or not write enabled fails without the host, nothing would be written
        const PropertyEntry* property = objects.property(objectIdx, id);
        return (property != nullptr) && property->writable() && !writeAllowed();
    }
    /**
     * @return true if @p access is a command and the host refuses it (@ref writeAllowed); always false without the
     *         write guard. A state read never asks.
     * @details Inline, so that without the write guard, where the function services don't call it, no code is
     *          generated.
     */
    [[nodiscard]] bool functionRefused(const SystemBFunctionAccess access)
    {
        if constexpr (!WRITE_GUARD)
        {
            return false;
        }
        return (access == SystemBFunctionAccess::Command) && !writeAllowed();
    }
    /// A_PropertyDescription_Read (KNX 03_03_07 v02.01.01 3.4.3)
    SystemBServiceResult propertyDescription(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                             uint8_t& responseLength);
    /**
     * @brief The extended property services (KNX 03_03_07 v02.01.01 3.4.5 and 3.4.3.2), defined in
     *        systemb_services_extended.cpp, which the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES builds.
     * @return SystemBServiceResult::NotHandled if @p apciCmd is not one of them
     */
    SystemBServiceResult extendedService(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                         uint8_t* response, uint8_t& responseLength);
    /// A_PropertyExtValue_Read (KNX 03_03_07 v02.01.01 3.4.5.1)
    SystemBServiceResult propertyExtValueRead(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                              uint8_t& responseLength);
    /// A_PropertyExtValue_WriteCon and A_PropertyExtValue_WriteUnCon (KNX 03_03_07 v02.01.01 3.4.5.2, 3.4.5.3)
    SystemBServiceResult propertyExtValueWrite(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                               uint8_t* response, uint8_t& responseLength);
    /**
     * @brief The write of both services: finds the property, writes the elements and does what a write of the
     *        property triggers.
     * @details With the write guard the host is asked after the property was found and is write enabled, a refusal
     *          is E_ACCESS_DENIED.
     * @param value  the value read back, nr_of_elem of the request in @ref PropertyResponse::count on the call
     * @return the Return Code of the request
     */
    SystemBReturnCode propertyExtWrite(const uint8_t* apdu, uint8_t apduLength, PropertyResponse& value);
    /// A_PropertyExtDescription_Read (KNX 03_03_07 v02.01.01 3.4.3.2)
    SystemBServiceResult propertyExtDescription(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                                uint8_t& responseLength);
    /**
     * @brief A_FunctionPropertyExtCommand and A_FunctionPropertyExtState_Read (KNX 03_03_07 v02.01.01 3.4.8.1,
     *        3.4.8.2): the response is an A_FunctionPropertyExtState_Response with the Return Code and the output data.
     * @details With the write guard a command asks the host when the function would be called, a refusal is
     *          E_ACCESS_DENIED without output data; the state read never asks.
     */
    SystemBServiceResult functionPropertyExt(SystemBFunctionAccess access, const uint8_t* apdu, uint8_t apduLength,
                                             uint8_t* response, uint8_t& responseLength);
    /**
     * @brief A_FunctionPropertyCommand and A_FunctionPropertyState_Read (KNX 03_03_07 v02.01.01 3.4.7.1, 3.4.7.2): the
     *        response is an A_FunctionPropertyState_Response, built as the one of the extended services.
     * @details The object is addressed by its index and the property by its id; the id 0 selects nothing here. An
     *          object or a property that is not there, or one that is not PDT_FUNCTION (a PDT_CONTROL property too),
     *          is answered with the object index and the property id only (3.4.7.3). With the write guard a command
     *          asks the host when the function would be called, as in the extended service.
     */
    SystemBServiceResult functionProperty(SystemBFunctionAccess access, const uint8_t* apdu, uint8_t apduLength,
                                          uint8_t* response, uint8_t& responseLength);
    /**
     * @brief What both function services have in common: the call of the function and the Return Code and the output
     *        data of the response.
     * @param located         the result of finding the property; the function is only called for
     *                        SystemBReturnCode::Success, any other code is the Return Code, without output data
     * @param returnCodeOffset  the octet of the Return Code in the response, counted from the TPCI octet; the output
     *                          data follow it
     * @return the length of the response behind the TPCI octet
     */
    [[nodiscard]] uint8_t functionOutput(SystemBReturnCode located, SystemBFunctionAccess access, uint8_t objectIdx,
                                         PropertyID id, const uint8_t* input, int inputLength, uint8_t* response,
                                         uint8_t returnCodeOffset);
    /**
     * @brief The extended memory services (KNX 03_03_07 v02.01.01 3.4.9), defined in
     *        systemb_services_extended_memory.cpp, which the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES builds.
     * @return SystemBServiceResult::NotHandled if @p apciCmd is not one of them
     */
    SystemBServiceResult extendedMemoryService(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                               uint8_t* response, uint8_t& responseLength);
    /// A_MemoryExtended_Read (KNX 03_03_07 v02.01.01 3.4.9.1)
    SystemBServiceResult memoryExtRead(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                       uint8_t& responseLength);
    /// A_MemoryExtended_Write (KNX 03_03_07 v02.01.01 3.4.9.2); with the write guard the host is asked for a range that
    /// it allowed, a refusal is E_ACCESS_DENIED and nothing is written
    SystemBServiceResult memoryExtWrite(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                        uint8_t& responseLength);
    /**
     * @brief The range of a request of the extended memory services.
     * @return the Return Code of the request: E_ERROR for a number of 0, E_ADDRESS_VOID if the range ends behind the
     *         24 bit address space, otherwise what SystemBHost::memoryAccess() answers
     */
    [[nodiscard]] SystemBReturnCode memoryExtRange(uint32_t address, uint8_t count, SystemBMemoryAccess access);
    /**
     * @brief A_UserMemory_Read and A_UserMemory_Write (KNX 03_03_07 v02.01.01 3.5.6.2, 3.5.6.3) with verify (KNX
     *        03_05_01 v01.10.01 4.2.14), only T_Data_Connected (03_03_07 v02.01.01 Table 1); see the user memory in the
     *        description of the class.
     */
    SystemBServiceResult userMemoryService(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                           uint8_t* response, uint8_t& responseLength);
    /// A_UserMemory_Response with @p count octets read from @p address, the number 0 if they are not all readable
    SystemBServiceResult userMemoryResponse(uint32_t address, uint8_t count, uint8_t* response,
                                            uint8_t& responseLength);
    /// @return true if the @p count octets from @p address are user memory, at least one
    [[nodiscard]] bool inUserMemory(uint32_t address, uint32_t count) const;
    /**
     * @brief A_UserManufacturerInfo_Read (KNX 03_03_07 v02.01.01 3.5.6.5), only T_Data_Connected (Table 1): the
     *        response holds the low octet of PID_MANUFACTURER_ID of the device object and
     *        SystemBHost::manufacturerSpecificInfo().
     * @details A manufacturer code above 255 doesn't fit into the one octet (3.5.6.5 Limitations), the request is
     *          ignored then, like a connectionless one.
     */
    SystemBServiceResult userManufacturerInfo(const uint8_t* apdu, uint8_t* response, uint8_t& responseLength);
    /// Hands busy_retry and nak_retry of PID_MAX_RETRY_COUNT to the host
    void setMaxRetry();

#   ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
    /**
     * @brief A_FilterTable_Open, A_FilterTable_Read and A_FilterTable_Write (KNX 03_03_07 v02.01.01 3.6.1 to 3.6.3)
     *        with verify (KNX 03_05_01 v01.10.01 4.2.14), only T_Data_Connected (03_03_07 v02.01.01 Table 1) and
     *        only in systemb_services_coupler.cpp (build option SBLIB_SYSTEMB_COUPLER_SERVICES).
     * @details The checks in this order: the connection, the structure and the length of the request, the address
     *          range of the table, the room of the response, with the write guard @ref SystemBHost::writeAllowed,
     *          then the effect. A request that fails a check is not passed on to the next one.
     *          - A_FilterTable_Open has no response (3.6.1) and changes nothing: the spec allows new implementations
     *            to ignore it (footnotes 26 and 29), the load state of the table belongs to the host.
     *          - A_FilterTable_Read is answered with the octets of the table, with the number 0 and no data if they
     *            are not all in the table, not all readable or more than fit into the response (3.6.2 Error handling).
     *          - A_FilterTable_Write writes all octets or none, a request whose number doesn't match its data is
     *            ignored. In verify mode it is answered with the octets read back, a write that failed or was not
     *            made with the number 0 (3.6.3); else it has no response.
     *          The table is the Filter Table Realisation Type 2 at the addresses 0200h to 21FFh (KNX 03_05_01
     *          v01.10.01 5.2.1.2), the host gets the octet in the table (@ref SystemBHost::readFilterTable).
     */
    SystemBServiceResult filterTableService(ApciCommand apciCmd, const uint8_t* apdu, uint8_t apduLength,
                                            uint8_t* response, uint8_t& responseLength);
    /// A_FilterTable_Write, see filterTableService()
    SystemBServiceResult filterTableWrite(uint16_t address, uint8_t count, const uint8_t* apdu, uint8_t apduLength,
                                          uint8_t* response, uint8_t& responseLength);
    /// A_FilterTable_Response with @p count octets read from @p address, the number 0 if they are not all readable
    SystemBServiceResult filterTableResponse(uint16_t address, uint8_t count, uint8_t* response,
                                             uint8_t& responseLength);
    /**
     * @brief A_NetworkParameter_Read (KNX 03_03_07 v02.01.01 3.2.6) as a broadcast, only in
     *        systemb_services_coupler.cpp (build option SBLIB_SYSTEMB_COUPLER_SERVICES).
     * @details Served is only the object type of the router object (KNX 03_05_01 v01.10.01 4.5.2.2): the object_type
     *          0006h, the PID PID_OBJECT_TYPE and the test_info 00h, and only if the list holds an object of that type.
     *          The response has the same service parameters and the property value as the test_result. Any other
     *          request has no reaction, also one with another test_info or another length. The transport sends the
     *          response with the hop count of the request if it had 7 (@ref SystemBTransport).
     */
    SystemBServiceResult networkParameterRead(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                              uint8_t& responseLength);
    /// @return true if the list holds an object of the type of the router object; its PID_OBJECT_TYPE at @p value
    [[nodiscard]] bool readRouterObjectType(uint8_t* value) const;
#   endif

    // The write guard (build option SBLIB_SYSTEMB_WRITE_GUARD): the services ask writeAllowed() right before a write.
    // Each question is written as WRITE_GUARD && ... (or !WRITE_GUARD || ...): a constexpr function is still called
    // without optimization, the constant folds the question away, so without the option the services are built as
    // before and the host has no further virtual method.
#   ifdef SBLIB_SYSTEMB_WRITE_GUARD
    static constexpr bool WRITE_GUARD = true;

    /// @return true if the current request may change the device, see @ref SystemBHost::writeAllowed
    [[nodiscard]] bool writeAllowed() { return host.writeAllowed(); }
#   else
    static constexpr bool WRITE_GUARD = false;

    /// @return true, without the write guard every request may change the device
    [[nodiscard]] static constexpr bool writeAllowed() { return true; }
#   endif

    // The extended services (build option SBLIB_SYSTEMB_EXTENDED_SERVICES): the changes in the services that exist
    // without the option are made under this constant with `if constexpr`, so without the option they are built as
    // before.
#   ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
    static constexpr bool EXTENDED_SERVICES = true;
#   else
    static constexpr bool EXTENDED_SERVICES = false;
#   endif

    /**
     * @return true if the property is a function property, which the data property services answer as any other
     *         error (KNX 03_03_07 v02.01.01 3.4.7.3); always false without the extended services
     * @details Inline, so that without the extended services, where the list has no such function, no code is
     *          generated.
     */
    [[nodiscard]] bool isFunctionProperty(const uint8_t objectIdx, const PropertyID id) const
    {
        if constexpr (!EXTENDED_SERVICES)
        {
            return false;
        }
        else
        {
            return objects.isFunctionProperty(objectIdx, id);
        }
    }

    /// A_IndividualAddress_Read (KNX 03_03_07 v02.01.01 3.2.3), see processBroadcast()
    SystemBServiceResult individualAddressRead(uint8_t apduLength, uint8_t* response, uint8_t& responseLength);
    /// A_IndividualAddress_Write (KNX 03_03_07 v02.01.01 3.2.2), see processBroadcast()
    SystemBServiceResult individualAddressWrite(const uint8_t* apdu, uint8_t apduLength);
    /// A_IndividualAddressSerialNumber_Read (KNX 03_03_07 v02.01.01 3.2.4), see processBroadcast()
    SystemBServiceResult serialNumberRead(const uint8_t* apdu, uint8_t apduLength, uint8_t* response,
                                          uint8_t& responseLength);
    /// A_IndividualAddressSerialNumber_Write (KNX 03_03_07 v02.01.01 3.2.5), see processBroadcast()
    SystemBServiceResult serialNumberWrite(const uint8_t* apdu, uint8_t apduLength);
    /// @return true if the @ref KNX_SERIAL_NUMBER_LENGTH octets at @p serialNumber are the serial number of the device
    [[nodiscard]] bool ownSerialNumber(const uint8_t* serialNumber) const;

    /**
     * @brief Reset to default state: all five interface objects get the load state Unloaded (the application is
     *        reset to the default application, which is none) and the error code 0.
     * @details The size and the CRC in the MCB are cleared. The address table and the association table (GrAT and
     *          GrOAT, 03_05_01 v01.10.01 4.16.1 and 4.17.1) are set to the empty default state, that is Unloaded and
     *          length 0. The table addresses of all five objects are set to 0 like after an Unload, no memory is
     *          allocated (03_05_03 v02.01.01 3.5.1.2 p. 39, 03_05_01 v01.10.01 4.20.3.3.6). So the whole allocation
     *          range is unused and set to 00h (03_05_02 v02.01.02 3.7.1.2.3.2.2), whichever table held the data and
     *          also after an Unload. All Authorisation Keys get their default FFFFFFFFh (03_05_02 v02.01.02
     *          3.7.1.2.3.2.3). The Erase Codes 02h and 07h reset the device to its ex-factory state, which Resources
     *          are reset is implementation dependent (03_05_02 v02.01.02 3.7.1.2.3.1 Table 4 p. 82).
     */
    void resetToDefaultState();

    /// @return the octets that remain for data behind @p fixedOctets of a response of @p limit octets, 0 if even the
    ///         fixed ones do not fit
    [[nodiscard]] static constexpr uint8_t roomBehind(const uint8_t limit, const uint8_t fixedOctets)
    {
        if (limit < fixedOctets)
        {
            return 0;
        }
        return static_cast<uint8_t>(limit - fixedOctets);
    }

    // The services ask these functions for the limit of the response, octets behind the TPCI octet: a response is
    // never longer than SBLIB_MAX_APDU_LENGTH
    /// @return the octets that the response may have
    [[nodiscard]] static constexpr uint8_t responseLimit() { return SBLIB_MAX_APDU_LENGTH; }

    /// @return the octets that remain for data behind @p fixedOctets of the response, 0 if even these do not fit
    [[nodiscard]] static constexpr uint8_t responseRoom(const uint8_t fixedOctets)
    {
        return roomBehind(responseLimit(), fixedOctets);
    }

    SystemBStore& store;
    const PropertyObjectList& objects;
    SystemBHost& host;
    const uint16_t maskVersion;

    /// Erase Code 02h or 07h remembered by masterResetErase(), executed in afterResponseSent(), 0 for none
    uint8_t pendingEraseCode = 0;
};

#endif /* SBLIB_EIB_SYSTEMB_SERVICES_H_ */
/** @}*/
