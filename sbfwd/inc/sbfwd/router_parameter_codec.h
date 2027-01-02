/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   router_parameter_codec.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_ROUTER_PARAMETER_CODEC_H_
#define SBFWD_ROUTER_PARAMETER_CODEC_H_

#include "sbfwd/coupler_network_layer.h"
#include <cstdint>

/**
 * @brief The octets of the parameter properties of the Router Object and the parameters of one side of the coupler.
 *
 * @details PID_MAIN_LCCONFIG (52) and PID_SUB_LCCONFIG (53) have the bits of KNX 03_05_01 v01.10.01 4.5.5 (p. 92-93),
 *          PID_MAIN_LCGRPCONFIG (54) and PID_SUB_LCGRPCONFIG (55) those of 4.5.6 (p. 93-94); PID_MAIN_* belong to
 *          @ref CouplerNetworkLayer::Parameters::fromPrimary, PID_SUB_* to fromSecondary. An octet with the value
 *          0 ("not used") in a field of two bits is refused: the caller answers the write with nr_of_elem 0 and the
 *          value stays (KNX 03_03_07 v02.01.01 3.4.4.2).
 */
class RouterParameterCodec
{
public:
    /**
     * @brief The octet of PID_MAIN_LCCONFIG or PID_SUB_LCCONFIG for the parameters @p side.
     * @param side - The parameters of the side of the property.
     * @return The octet.
     */
    [[nodiscard]] static uint8_t encodeConfig(const CouplerNetworkLayer::SideParameters& side);

    /**
     * @brief Take the octet of PID_MAIN_LCCONFIG or PID_SUB_LCCONFIG into the parameters @p side.
     * @param octet - The octet written to the property.
     * @param side  - The parameters of the side of the property; unchanged if the octet is refused.
     * @return True if taken, false if PHYS_FRAME or PHYS_IACK is 0 ("not used").
     */
    [[nodiscard]] static bool decodeConfig(uint8_t octet, CouplerNetworkLayer::SideParameters& side);

    /**
     * @brief The octet of PID_MAIN_LCGRPCONFIG or PID_SUB_LCGRPCONFIG for the parameters @p side.
     * @details The bits 5-7 are 0 ("Shall be 0", p. 94).
     * @param side - The parameters of the side of the property.
     * @return The octet.
     */
    [[nodiscard]] static uint8_t encodeGroupConfig(const CouplerNetworkLayer::SideParameters& side);

    /**
     * @brief Take the octet of PID_MAIN_LCGRPCONFIG or PID_SUB_LCGRPCONFIG into the parameters @p side.
     * @details The bits 5-7 are not used and not evaluated.
     * @param octet - The octet written to the property.
     * @param side  - The parameters of the side of the property; unchanged if the octet is refused.
     * @return True if taken, false if GROUP_6FFF or GROUP_7000 is 0 ("not used").
     */
    [[nodiscard]] static bool decodeGroupConfig(uint8_t octet, CouplerNetworkLayer::SideParameters& side);
};

#endif /* SBFWD_ROUTER_PARAMETER_CODEC_H_ */
/** @}*/
