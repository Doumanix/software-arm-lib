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
 * @file   systemb_property_object_list_extended.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The part of the PropertyObjectList that the extended property services need (CMake option
// SBLIB_SYSTEMB_EXTENDED_SERVICES): the object by its type and instance and the Return Code of a request (KNX
// 03_03_07 v02.01.01 3.4.5.5, Figure 55); reading, writing and the description are left to the functions of
// property_object_list.cpp. It lives in a file of its own, and not in property_object_list.cpp, so that the library
// without the option stays as it was.
//
// The file is in the source list of every build, the IDE projects compile every file of the folder; without the
// option it is empty.

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES

#include "sblib/eib/systemb/property_object_list.h"

bool PropertyObjectList::objectIndex(const InterfaceObjectType objectType, const uint16_t instance,
                                     uint8_t& objectIdx) const
{
    uint16_t seen = 0;
    for (uint8_t idx = 0; idx < count; idx++)
    {
        const PropertyObject* const candidate = object(idx);
        if ((candidate == nullptr) || (candidate->objectType != objectType))
        {
            continue;
        }

        seen++;
        if (seen == instance)
        {
            objectIdx = idx;
            return true;
        }
    }
    return false;
}

#endif /* SBLIB_SYSTEMB_EXTENDED_SERVICES */
/** @}*/
