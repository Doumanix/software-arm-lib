/*
 * The acknowledge of two courses of action for the same frame, strongerAcknowledge() (sblib/eib/link_acknowledge.h)
 *
 * The expected values are the priorities of KNX 03_03_03 v02.01.01 2.4.2.4.4 Table 1 (p. 14): no acknowledge lowest,
 * ACK medium, NACK and BUSY highest. Between NACK and BUSY the specification leaves the choice to the implementation
 * (example 2), so only the documented choice of the header (BUSY) is checked there.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <sblib/eib/link_acknowledge.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

TEST_CASE("Link acknowledge: the acknowledge with the higher priority of Table 1 wins", "[KNX][linkAcknowledge]")
{
    using A = LinkAcknowledge;

    // the conditions build an OR: one ACK is enough
    CHECK(strongerAcknowledge(A::None, A::None) == A::None);
    CHECK(strongerAcknowledge(A::None, A::Ack) == A::Ack);
    CHECK(strongerAcknowledge(A::Ack, A::None) == A::Ack);

    // example 1: ACK for the local stack and BUSY for the routing, BUSY is sent
    CHECK(strongerAcknowledge(A::Ack, A::Busy) == A::Busy);
    CHECK(strongerAcknowledge(A::Busy, A::Ack) == A::Busy);
    CHECK(strongerAcknowledge(A::Ack, A::Nack) == A::Nack);
    CHECK(strongerAcknowledge(A::Nack, A::Ack) == A::Nack);
    CHECK(strongerAcknowledge(A::None, A::Nack) == A::Nack);

    // example 2, implementation dependent: BUSY
    CHECK(strongerAcknowledge(A::Nack, A::Busy) == A::Busy);
    CHECK(strongerAcknowledge(A::Busy, A::Nack) == A::Busy);
}
