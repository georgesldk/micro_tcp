# MicroTCP: Reliable Transport Protocol over UDP

## Overview
This project involves the development of a custom `microTCP` library in C, designed to provide reliable data transfer capabilities over the unreliable UDP protocol. It's tailored for environments with limited computational resources, such as IoT devices, where a full TCP stack might be impractical.

*   Developed a custom `microTCP` library in C, enabling reliable data transfer over UDP with a tailored packet structure and full connection lifecycle management (handshake, termination).
*   Engineered robust data integrity and ordered delivery mechanisms, utilizing CRC32 checksums, sequence numbers, and retransmission protocols (timeouts, duplicate ACKs).
*   Implemented advanced network performance optimization through sliding window flow control and adaptive congestion control algorithms (Slow Start, Congestion Avoidance).

## Key Features

The `microTCP` library implements a subset of TCP functionalities, including:

*   **Custom Packet Header:** A simplified fixed-size header for `microTCP` packets, including sequence numbers, ACK numbers, control flags (SYN, ACK, FIN), window size, data length, and CRC32 checksum.
*   **3-Way Handshake:** Robust connection establishment between client and server, exchanging initial sequence numbers and window sizes.
*   **Connection Termination:** A graceful connection shutdown process initiated by either peer using FIN packets.
*   **Reliable Data Transfer:**
    *   **Error Checking:** Utilizes CRC32 checksums to detect corrupted packets, which are then discarded or trigger retransmissions.
    *   **Ordered Delivery:** Ensures data segments are delivered in the correct order using sequence numbers.
    *   **Retransmissions:** Implements automatic retransmission of lost or unacknowledged packets, triggered by ACK timeouts or the reception of three duplicate ACKs (Fast Retransmit).
*   **Flow Control:** Employs a sliding window mechanism to prevent a fast sender from overwhelming a slow receiver, adapting to the receiver's available buffer space.
*   **Congestion Control:** Integrates algorithms such as Slow Start and Congestion Avoidance to dynamically adjust the sending rate based on network conditions, mitigating congestion.
*   **Bandwidth Test Tool:** Includes a utility to measure and compare the achieved bandwidth of `microTCP` against standard TCP implementations.
