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
 * @file   property_object_list.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_PROPERTY_OBJECT_LIST_H_
#define SBLIB_EIB_SYSTEMB_PROPERTY_OBJECT_LIST_H_

#include <sblib/eib/property_types.h>
#include <sblib/eib/systemb/access.h>
#include <cstdint>

/**
 * @brief Octets of an element of the property data type @p type (KNX 03_07_03 v01.04.01 4), 0 for a type without a
 *        fixed size.
 * @details PDT_CONTROL has 1 octet when it is read; a write holds the 10 octets of a load event.
 */
[[nodiscard]] uint8_t propertyTypeSize(PropertyDataType type);

/**
 * @brief Interface object types (KNX 03_07_03 v01.04.01 2.2), the ones the System B core and its users need.
 */
enum class InterfaceObjectType : uint16_t
{
    Device = 0,             //!< device object
    AddressTable = 1,       //!< address table object
    AssociationTable = 2,   //!< association table object
    ApplicationProgram = 3, //!< application program object
    InterfaceProgram = 4,   //!< interface program object
    Router = 6,             //!< router object
    CemiServer = 8,         //!< cEMI server object
    GroupObjectTable = 9,   //!< group object table object
    KnxnetIpParameter = 11  //!< KNXnet/IP parameter object
};

/**
 * @brief A property of an interface object.
 * @details The list uses @ref id, @ref type, @ref access and the write enable flag of @ref control; the other bits
 *          of @ref control and @ref value belong to the handler of the object.
 */
struct PropertyEntry
{
    PropertyID id;         //!< property identifier
    PropertyDataType type; //!< data type
    uint8_t access;        //!< read level in bit 7..4, write level in bit 3..0 (KNX 03_03_07 v02.01.01 3.4.3.1)
    uint8_t control;       //!< write enable flag, see WRITABLE_Msk, and data of the handler, see HANDLER_Msk
    uint16_t value;        //!< data of the handler

    static constexpr uint8_t WRITABLE_Msk = 0x80; //!< the property can be written
    static constexpr uint8_t HANDLER_Msk = 0x7F;  //!< bits of @ref control for the handler

    /// @return true if the property can be written
    [[nodiscard]] constexpr bool writable() const
    {
        return (control & WRITABLE_Msk) != 0;
    }

    /// @return the bits of @ref control for the handler
    [[nodiscard]] constexpr uint8_t handlerControl() const
    {
        return control & HANDLER_Msk;
    }
};

/**
 * @brief The value of an A_PropertyValue_Response (KNX 03_03_07 v02.01.01 3.4.4.1).
 */
struct PropertyResponse
{
    uint8_t* data;    //!< first octet of the value
    uint8_t capacity; //!< octets that fit at @ref data
    uint8_t length;   //!< octets of the value written to @ref data
    uint8_t count;    //!< nr_of_elem of the response
};

/**
 * @brief The content of an A_PropertyDescription_Response (KNX 03_03_07 v02.01.01 3.4.3.1).
 */
struct PropertyDescription
{
    PropertyID id;        //!< property identifier
    uint8_t index;        //!< property_index, the position of the property in its object
    uint8_t type;         //!< write enable flag in bit 7 (WRITE_ENABLE_Msk), data type in bit 5..0
    uint16_t maxElements; //!< max_nr_of_elem
    uint8_t access;       //!< read level in bit 7..4, write level in bit 3..0

    static constexpr uint8_t WRITE_ENABLE_Msk = 0x80; //!< write enable flag of @ref type
    static constexpr uint8_t TYPE_Msk = 0x3F;         //!< data type of @ref type
};

/**
 * @brief Values of the properties of interface objects, see @ref PropertyObject.
 * @details The @ref PropertyObjectList checks the object, the property and its write enable flag, answers the
 *          element 0 (the current number of elements) and PID_OBJECT_TYPE, and leaves everything else to the
 *          handler of the object.
 */
class PropertyHandler
{
public:
    PropertyHandler() = default;
    PropertyHandler(const PropertyHandler&) = delete;
    PropertyHandler& operator=(const PropertyHandler&) = delete;

    /// @return the maximum number of elements of the property (max_nr_of_elem), 1 if not overridden
    [[nodiscard]] virtual uint16_t maxElements(uint8_t objectIdx, const PropertyEntry& property);

    /// @return the current number of elements of the property (element 0), maxElements() if not overridden
    [[nodiscard]] virtual uint16_t currentElements(uint8_t objectIdx, const PropertyEntry& property);

    /**
     * @brief Reads @p count elements from the element @p start on (at least 1) into @p response.
     * @details @ref PropertyResponse::count holds @p count, @ref PropertyResponse::length 0 on the call.
     * @return false if the elements can't be read, the response then has no elements (KNX 03_03_07 v02.01.01 3.4.4.1)
     */
    virtual bool read(uint8_t objectIdx, const PropertyEntry& property, uint8_t count, uint16_t start,
                      PropertyResponse& response) = 0;

    /**
     * @brief Writes @p count elements from the element @p start on with the value of the request.
     * @details The property is write enabled. The response holds the value read back (KNX 03_03_07 v02.01.01 3.4.4.2);
     *          @ref PropertyResponse::count holds @p count, @ref PropertyResponse::length 0 on the call.
     * @param data        the value of the request
     * @param dataLength  octets of the value, less than 0 for a request that is too short
     * @return false if the elements are not written, the response then has no elements
     */
    virtual bool write(uint8_t objectIdx, const PropertyEntry& property, uint8_t count, uint16_t start,
                       const uint8_t* data, int dataLength, PropertyResponse& response) = 0;

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
    /**
     * @brief The Return Code of a write() that returned false (KNX 03_03_07 v02.01.01 3.4.5.5), asked by the extended
     *        property services.
     * @details The services check the object, the property, its write enable flag, the number and the start index of
     *          the elements and the length of the data themselves; the handler names what only it can judge, the
     *          value: SystemBReturnCode::DataMin, DataMax or DataVoid (Figure 55). The default is
     *          SystemBReturnCode::DataVoid, "the data is not valid for this receiver". The arguments are those of the
     *          write that failed.
     */
    [[nodiscard]] virtual SystemBReturnCode writeFailure(uint8_t objectIdx, const PropertyEntry& property,
                                                         uint8_t count, uint16_t start, const uint8_t* data,
                                                         int dataLength);

    /**
     * @brief Calls the function property or reads its state (KNX 03_03_07 v02.01.01 3.4.8.1, 3.4.8.2), asked by the
     *        extended function property services for a property of the data type PDT_FUNCTION.
     * @details The services check the object, the property and its data type themselves; the handler does the
     *          function and names the Return Code, which is function specific and can be any value (3.4.8.3, Note 12).
     *          It writes the output data to @ref PropertyResponse::data and sets @ref PropertyResponse::length, with
     *          a Return Code that is an error too: a function can answer an error with data. It must not write more
     *          than @ref PropertyResponse::capacity octets, a larger length is answered as
     *          SystemBReturnCode::LengthExceedsMaxApduLength without data. The default does nothing and is
     *          SystemBReturnCode::CommandInvalid, "the command is not supported by this server".
     * @param access      whether the function is called or its state is read
     * @param data        the input data of the request
     * @param dataLength  octets of @p data, 0 if the request has none
     * @param response    the output data, @ref PropertyResponse::length is 0 on the call
     * @return the Return Code of the function
     */
    [[nodiscard]] virtual SystemBReturnCode functionProperty(uint8_t objectIdx, const PropertyEntry& property,
                                                             SystemBFunctionAccess access, const uint8_t* data,
                                                             int dataLength, PropertyResponse& response);
#endif

protected:
    ~PropertyHandler() = default;
};

/**
 * @brief An interface object: object type, property table and the handler of the values.
 */
struct PropertyObject
{
    InterfaceObjectType objectType;  //!< object type, the value of PID_OBJECT_TYPE
    const PropertyEntry* properties; //!< property table, usually static constexpr in the flash
    uint8_t propertyCount;           //!< entries of @ref properties
    PropertyHandler* handler;        //!< handler of the values
};

/**
 * @brief The interface objects of a device, addressed by their index (KNX 03_03_07 v02.01.01 3.4).
 * @details The list serves A_PropertyValue_Read, A_PropertyValue_Write and A_PropertyDescription_Read. It holds no
 *          copy of the objects; a user lists the objects of the System B core first and appends own ones, e.g. a
 *          cEMI server or a KNXnet/IP parameter object.
 *          An object without a handler (PropertyObject::handler nullptr) counts as not there.
 */
class PropertyObjectList final
{
public:
    /// A_PropertyDescription_Read selects the property by its index (KNX 03_03_07 v02.01.01 3.4.3.1)
    static constexpr PropertyID SELECT_BY_INDEX = static_cast<PropertyID>(0);

    /**
     * @param objects  the interface objects, the index in this array is the object index; must outlive the list
     * @param count    number of objects
     */
    PropertyObjectList(const PropertyObject* objects, uint8_t count);
    PropertyObjectList(const PropertyObjectList&) = delete;
    PropertyObjectList& operator=(const PropertyObjectList&) = delete;

    /// @return the property @p id of the object @p objectIdx, nullptr if there is none
    [[nodiscard]] const PropertyEntry* property(uint8_t objectIdx, PropertyID id) const;

    /**
     * @brief Finds an interface object by its type and its instance (KNX 03_03_07 v02.01.01 3.4.5.1, the addressing
     *        of the extended property services).
     * @details The instance is the position among the objects of the type in the order of the list, the first one has
     *          the instance 1. An object without a handler counts as not there and has no instance.
     *          Defined in systemb_property_object_list_extended.cpp, which the CMake option
     *          SBLIB_SYSTEMB_EXTENDED_SERVICES builds.
     * @param objectType  the object type, any value of the 16 bit field of the request
     * @param instance    the object instance, 12 bit in the request
     * @param objectIdx   the index of the object, only set if it is found
     * @return false if the instance is 0 or the list has fewer objects of the type
     */
    [[nodiscard]] bool objectIndex(InterfaceObjectType objectType, uint16_t instance, uint8_t& objectIdx) const;

    /**
     * @brief A_PropertyValue_Read (KNX 03_03_07 v02.01.01 3.4.4.1).
     * @details The start index 0 reads the current number of elements as one element of 2 octets, also for a
     *          larger @p count.
     * @return false if the object, the property or the elements are not there, the response then has no elements
     */
    bool valueRead(uint8_t objectIdx, PropertyID id, uint8_t count, uint16_t start, PropertyResponse& response) const;

    /**
     * @brief A_PropertyValue_Write (KNX 03_03_07 v02.01.01 3.4.4.2) with the value @p data of the request.
     * @return false if the object or the property are not there, the property is not write enabled or the handler
     *         rejects the write; the response then has no elements
     */
    bool valueWrite(uint8_t objectIdx, PropertyID id, uint8_t count, uint16_t start, const uint8_t* data,
                    int dataLength, PropertyResponse& response) const;

    /**
     * @brief A_PropertyDescription_Read (KNX 03_03_07 v02.01.01 3.4.3.1) of the property @p id, or of the property at
     *        the index @p index if @p id is SELECT_BY_INDEX.
     * @details A property that is not write enabled has the write level 0. The description holds the index of the
     *          property also if it is selected by @p id: the spec allows the index of the request in the response,
     *          but asks new implementations for the correct one (3.4.3.1).
     * @return false if the object or the property are not there
     */
    bool descriptionRead(uint8_t objectIdx, PropertyID id, uint8_t index, PropertyDescription& description) const;

    /**
     * @brief Tells whether the property is a function property, which the data property services answer as any other
     *        error (KNX 03_03_07 v02.01.01 3.4.7.3: A_PropertyValue_Read and _Write).
     * @return true if the property of the object is of the data type PDT_FUNCTION, false if it is of another type or
     *         not there
     */
    [[nodiscard]] bool isFunctionProperty(const uint8_t objectIdx, const PropertyID id) const
    {
        const PropertyEntry* const entry = property(objectIdx, id);
        return (entry != nullptr) && (entry->type == PDT_FUNCTION);
    }

    /**
     * @brief Sets max_nr_of_elem of the description of a function property to 1 (KNX 03_03_07 v02.01.01 3.4.7.3,
     *        3.4.8.3).
     * @param description  the description of a property that is there
     * @param control      the description of a PDT_CONTROL property too: the extended service names it (3.4.8.3), the
     *                     old one PDT_FUNCTION only
     */
    static void describeFunctionAsOneElement(PropertyDescription& description, const bool control)
    {
        // A PDT_FUNCTION and a PDT_CONTROL property have one element in their description (3.4.7.3, 3.4.8.3)
        constexpr uint16_t FUNCTION_ELEMENTS = 1;
        const auto type = static_cast<PropertyDataType>(description.type & PropertyDescription::TYPE_Msk);
        if ((type == PDT_FUNCTION) || (control && (type == PDT_CONTROL)))
        {
            description.maxElements = FUNCTION_ELEMENTS;
        }
    }

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
    // The extended property services: defined in systemb_property_object_list_extended.cpp, which the CMake option
    // SBLIB_SYSTEMB_EXTENDED_SERVICES builds

    /**
     * @brief Finds the property of an extended property request and checks what the request needs of it (KNX
     *        03_03_07 v02.01.01 3.4.5.5 Figure 55, up to the access rights, which are not checked).
     * @details The property id has 12 bit in the request and is never cut to the 8 bit of PropertyID: an id above
     *          255 is not there. A PDT_CONTROL property is no type conflict, deviating from Figure 55: TSSJ v1.11 4.2.1
     *          writes the 10 octets of a load event to it, 3.8.7.1, 3.8.7.4 and 3.8.13.2 read its state. extValueRead()
     *          and extValueWrite() check the elements. A PDT_FUNCTION property is a data type conflict.
     *          The access rights of the property, @ref PropertyEntry::access, are not checked, as in the old services
     *          (Figure 55 checks them after this call).
     * @param objectType  the object type of the request
     * @param instance    the object instance of the request
     * @param propertyId  the property id of the request
     * @param access      whether the request reads or writes the elements
     * @param objectIdx   the index of the object, only set for SystemBReturnCode::Success
     * @param id          the property id of the object, only set for SystemBReturnCode::Success
     * @return SystemBReturnCode::Success, AddressVoid (the object or the property is not there), DataTypeConflict (a
     *         PDT_FUNCTION property) or AccessReadOnly (a write to a property that is not write enabled)
     */
    [[nodiscard]] SystemBReturnCode extLocate(InterfaceObjectType objectType, uint16_t instance, uint16_t propertyId,
                                              SystemBPropertyAccess access, uint8_t& objectIdx, PropertyID& id) const;

    /**
     * @brief A_PropertyExtValue_Read (KNX 03_03_07 v02.01.01 3.4.5.1) of the property that extLocate() found.
     * @details Checks the number and the start index of the elements against the current number of elements and the
     *          length against @ref PropertyResponse::capacity, and reads with valueRead(). The start index 0 reads
     *          the current number of elements as one element, whatever nr_of_elem is (3.4.5.1). A PDT_CONTROL property
     *          is read as its state, the element 1 with nr_of_elem 1; any other read of it is a type conflict (Figure
     *          55).
     * @return SystemBReturnCode::Success (the response holds the elements), AddressVoid (no element or elements that
     *         are not there), DataTypeConflict (a PDT_CONTROL property read other than as its state),
     *         LengthExceedsMaxApduLength (the elements do not fit into the response) or Error (the handler can't read
     *         the elements)
     */
    [[nodiscard]] SystemBReturnCode extValueRead(uint8_t objectIdx, PropertyID id, uint8_t count, uint16_t start,
                                                 PropertyResponse& response) const;

    /**
     * @brief A_PropertyExtValue_WriteCon and _WriteUnCon (KNX 03_03_07 v02.01.01 3.4.5.2, 3.4.5.3) to the property that
     *        extLocate() found, with valueWrite().
     * @details Checks the number and the start index of the elements against max_nr_of_elem and the length of the data:
     *          nr_of_elem * the size of the element (the 2 octets of the element 0, the 10 octets of a PDT_CONTROL
     *          property, a type without a size is left to the handler). The handler of a write that fails names the
     *          Return Code with PropertyHandler::writeFailure(). @ref PropertyResponse::count of @p response is
     *          @p count if the write succeeds. A PDT_CONTROL property is written as a load event only, the element 1
     *          with nr_of_elem 1; any other write to it is a type conflict, before the number of elements is looked at
     *          (Figure 55). The element 0 of another property is written with nr_of_elem 1 only.
     * @return SystemBReturnCode::Success, AddressVoid (no element or elements that are not there), DataTypeConflict
     *         (the data have not the length of the elements, a write to a PDT_CONTROL property other than the element
     *         1 with nr_of_elem 1, or the start index 0 with nr_of_elem above 1) or the Return Code of the handler
     */
    [[nodiscard]] SystemBReturnCode extValueWrite(uint8_t objectIdx, PropertyID id, uint8_t count, uint16_t start,
                                                  const uint8_t* data, int dataLength,
                                                  PropertyResponse& response) const;

    /**
     * @brief A_PropertyExtDescription_Read (KNX 03_03_07 v02.01.01 3.4.3.2) of the property @p propertyId, or of the
     *        property at the index @p index if @p propertyId is 0, with descriptionRead().
     * @details The property id and the property index have 12 bit in the request and are never cut to the 8 bit of
     *          PropertyID and of descriptionRead(): an id or an index above 255 is not there. The index is ignored
     *          if @p propertyId is not 0.
     * @return false if the object or the property are not there
     */
    [[nodiscard]] bool extDescriptionRead(InterfaceObjectType objectType, uint16_t instance, uint16_t propertyId,
                                          uint16_t index, PropertyDescription& description) const;

    /**
     * @brief Finds the property of an extended function property request and checks its data type (KNX 03_03_07
     *        v02.01.01 3.4.8.3 Figure 65, up to the access rights, which are not checked).
     * @details Finds the object and the property like extLocate(), the property id has 12 bit and is never cut. The
     *          property must have the data type PDT_FUNCTION or PDT_CONTROL. The text of 3.4.8.3 is followed, not the
     *          branch of Figure 65 for the data type, which has Yes and No swapped. The access rights of the property
     *          are not checked, as in the old services (Figure 65 checks them after this call).
     * @param objectIdx  the index of the object, only set for SystemBReturnCode::Success
     * @param id         the property id of the object, only set for SystemBReturnCode::Success
     * @return SystemBReturnCode::Success, AddressVoid (the object or the property is not there) or DataTypeConflict
     *         (the property is of another data type)
     */
    [[nodiscard]] SystemBReturnCode extFunctionLocate(InterfaceObjectType objectType, uint16_t instance,
                                                      uint16_t propertyId, uint8_t& objectIdx, PropertyID& id) const;

    /**
     * @brief A_FunctionPropertyExtCommand and A_FunctionPropertyExtState_Read (KNX 03_03_07 v02.01.01 3.4.8.1,
     *        3.4.8.2) of the property that extFunctionLocate() found.
     * @details A PDT_FUNCTION property is left to PropertyHandler::functionProperty(). A PDT_CONTROL property
     *          (3.4.8.4) is written with extValueWrite(): the command takes exactly the 10 octets of a write, the
     *          response holds the state that the write returns; the state read takes no data and reads the property
     *          with extValueRead(). A PDT_CONTROL property that fails has no output data.
     * @param response  @ref PropertyResponse::capacity is the room for the output data; @ref PropertyResponse::length
     *                  is the length of the output data, also for a Return Code that is an error
     * @return the Return Code of the function, SystemBReturnCode::DataVoid (the data of a PDT_CONTROL property are not
     *         what 3.4.8.4 names), LengthExceedsMaxApduLength (the output data do not fit), AccessReadOnly (a
     *         command to a PDT_CONTROL property that is not write enabled) or what extValueWrite() and extValueRead()
     *         return
     */
    [[nodiscard]] SystemBReturnCode extFunction(uint8_t objectIdx, PropertyID id, SystemBFunctionAccess access,
                                                const uint8_t* data, int dataLength, PropertyResponse& response) const;
#endif

private:
    /// @return the object @p objectIdx, nullptr if there is none or it has no handler
    [[nodiscard]] const PropertyObject* object(uint8_t objectIdx) const;

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
    /// @return the property of an extended request, nullptr if the object or the property is not there
    [[nodiscard]] const PropertyEntry* extProperty(InterfaceObjectType objectType, uint16_t instance,
                                                   uint16_t propertyId, uint8_t& objectIdx) const;

    /// @return the current number of elements of the property @p entry of the object @p objectIdx
    [[nodiscard]] uint16_t currentElementsOf(uint8_t objectIdx, const PropertyEntry& entry) const;
#endif

    const PropertyObject* const objects;
    const uint8_t count;
};

#endif /* SBLIB_EIB_SYSTEMB_PROPERTY_OBJECT_LIST_H_ */
/** @}*/
