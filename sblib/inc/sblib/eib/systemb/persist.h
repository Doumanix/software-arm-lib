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
 * @file   persist.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_PERSIST_H_
#define SBLIB_EIB_SYSTEMB_PERSIST_H_

#include <cstdint>

/**
 * @brief Keeps the RAM mirror of a @ref SystemBStore in non-volatile memory.
 * @details The store keeps all octets in the RAM mirror, because tables and properties point into it. Every change
 *          of the store goes through @ref write, so a persist that has to see each write (e.g. to start a write
 *          delay or to reject a write) sees it; @ref save copies the whole mirror into the non-volatile memory.
 */
class SystemBPersist
{
public:
    SystemBPersist() = default;
    SystemBPersist(const SystemBPersist&) = delete;
    SystemBPersist& operator=(const SystemBPersist&) = delete;

    /**
     * @brief Fills the mirror from the non-volatile memory.
     * @param mirror  RAM mirror of @p size octets
     * @param size    number of octets
     * @return true if the mirror holds the saved octets
     */
    virtual bool load(uint8_t* mirror, uint32_t size) = 0;

    /**
     * @brief Copies @p count octets into the mirror.
     * @param mirror  RAM mirror of the store
     * @param offset  offset of the first octet in the mirror, the range is checked by the store
     * @param src     octets to write
     * @param count   number of octets
     * @return true if the octets are in the mirror, false if the write is rejected
     */
    virtual bool write(uint8_t* mirror, uint32_t offset, const uint8_t* src, uint32_t count) = 0;

    /**
     * @brief Copies the whole mirror into the non-volatile memory.
     * @param mirror  RAM mirror of @p size octets
     * @param size    number of octets
     * @return true if the mirror is saved
     */
    virtual bool save(const uint8_t* mirror, uint32_t size) = 0;

protected:
    ~SystemBPersist() = default;
};

#endif /* SBLIB_EIB_SYSTEMB_PERSIST_H_ */
/** @}*/
