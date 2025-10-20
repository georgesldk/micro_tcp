/*
 * microtcp, a lightweight implementation of TCP for teaching,
 * and academic purposes.
 *
 * Copyright (C) 2015-2017  Manolis Surligas <surligas@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * You can use this file to write a test microTCP server.
 * This file is already inserted at the build system.
 */

#include "../lib/microtcp.h"
#include "stdio.h"
#include <arpa/inet.h>
#include <stdlib.h>

int
main(int argc, char **argv)
{
    // Create the socket
    printf("Starting server\n");
    microtcp_sock_t sock;
    sock = microtcp_socket(AF_INET, SOCK_STREAM, 0);
    if (sock.sd < 0) {
        printf("Error creating socket\n");
        return -1;
    }
        
    // Bind the socket to the given address
    printf("Binding Socet\n");
    struct sockaddr_in server_addr;                 // Create a structure of type struct sockaddr_in
    server_addr.sin_family = AF_INET;               // Set the address family to be of type IP
    server_addr.sin_port = htons(1234);             // Set the port number to 1234
    inet_aton("127.0.0.1", &server_addr.sin_addr);  // Set the address to localhost

    int ret = microtcp_bind(&sock, (struct sockaddr *) &server_addr, sizeof(server_addr));
    if (ret > 0) { //if bind returns a positive number, it means that an error occured
        printf("Error binding socket\n");
        return -1;
    }
    printf("Binded to %s:%d\n", inet_ntoa(server_addr.sin_addr), ntohs(server_addr.sin_port));
    printf("Waiting for client connection...\n");

    // Listen for incoming connections and accept any incoming connections
    ret = microtcp_accept(&sock, (struct sockaddr *) &server_addr, sizeof(server_addr));
    if (ret > 0) { //if accept returns a positive number, it means that an error occured
        printf("Error trying to listen for incoming connections\n");
        return -1;
    }
    printf("Connected to client %s\n", inet_ntoa(server_addr.sin_addr));

    /*
     * This is the place where the server would recieve
     * and send data using the microtcp_recv and
     * microtcp_send functions.
     * 
     * We will implement this part in the 
     * second phase of the project
     */


    // Shutdown the socket
    ret = microtcp_shutdown(&sock, SHUTDOWN_WAIT);
    if (ret > 0) { //if shutdown returns a positive number, it means that an error occured
        printf("Error shutting down socket\n");
        return -1;
    }
    printf("The socket shut down successfully\n");
}
