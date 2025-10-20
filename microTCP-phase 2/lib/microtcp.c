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

#include "microtcp.h"
#include "../utils/crc32.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/select.h>

#include <arpa/inet.h>

//-------------------------------------additions phase b
#include <assert.h>


// ------------------------ Utility functions ------------------------

// Print error messages in red color
void
error (const char *message)
{
    printf("\033[41m\033[30mERROR:");
    printf("\033[0m");
    printf("\033[1;31m");
    printf("%s",message);
    printf("\033[0m\n");
    if (errno != 0) {
        printf("\033[31mError code: %d\033[0m\n", errno);
    }
}


// ------------------------ microTCP API functions ------------------------

/*
 * microtcp_socket - creates a new microtcp socket
 *
 * @param domain: the domain of the socket (AF_INET)
 * @param type: the type of the socket (SOCK_DGRAM)
 * @param protocol: the protocol of the socket (0)
 * @return: a microtcp socket
 *
 * Returns: a microtcp socket
 */
microtcp_sock_t
microtcp_socket (int domain, int type, int protocol)
{
    microtcp_sock_t sock;

    // Only allow UDP sockets
    if (type != SOCK_DGRAM) {
        type = SOCK_DGRAM;
    }

    // Initialize the socket struct and set all fields to 0
    memset(&sock, 0, sizeof(sock));

    // Create a socket
    sock.sd = socket(domain, type, protocol);
    if (sock.sd == -1) {
        // Handle error: you can set an error state in your struct or print an error message
        error("Socket creation failed");
        exit(EXIT_FAILURE);
    }

    sock.state = CLOSED;
    sock.init_win_size = 1024;  // Default initial window size
    sock.curr_win_size = sock.init_win_size;
    sock.recvbuf = NULL;  // Buffer will be allocated when needed
    sock.cwnd = MICROTCP_INIT_CWND;  // Default congestion window size
    sock.ssthresh = MICROTCP_INIT_SSTHRESH;  // Default slow start threshold
    sock.peer_addr = NULL;  // Peer address will be assigned when needed

    return sock;
}

/*
 * microtcp_bind - binds a microtcp socket to a local address
 *
 * @param socket: the microtcp socket
 * @param address: the local address to bind to
 * @param address_len: the length of the address
 * @return: 0 on success, -1 on failure
 *
 * Returns: 0 on success, -1 on failure
 */
int
microtcp_bind (microtcp_sock_t *socket, const struct sockaddr *address,
               socklen_t address_len)
{
    // The socket and the address cannot be NULL
    if (socket == NULL || address == NULL) {
        error("microtcp_bind: Invalid argument");
        return EXIT_FAILURE; // Error: invalid argument
    }

    // Bind the socket to the specified local address
    int result = bind(socket->sd, address, address_len);

    if (result == 0) {
        // Bind was successful
        return EXIT_SUCCESS;
    } else {
        // Bind failed, you can handle the error as per your requirement
        error("Bind failed");
        return EXIT_FAILURE;
    }
}

/*
 * microtcp_connect - connects a microtcp socket to a remote address
 *
 * @param socket: the microtcp socket
 * @param address: the remote address to connect to
 * @param address_len: the length of the address
 * @return: 0 on success, -1 on failure
 *
 * Returns: 0 on success, -1 on failure
 */
int
microtcp_connect (microtcp_sock_t *socket, const struct sockaddr *address,
                  socklen_t address_len)
{
    // The socket and the address cannot be NULL
    if (socket == NULL || address == NULL) {
        error("microtcp_connect: Invalid argument");
        return EXIT_FAILURE; // Error: invalid argument
    }

    // Assign the peer address to the socket
    socket->peer_addr = address;
    socket->peer_addr_len = address_len;

    // Prepare the SYN packet
    microtcp_header_t syn_header;
    memset(&syn_header, 0, sizeof(syn_header));
    syn_header.seq_number   = htonl(socket->seq_number);    // Set initial sequence number
    syn_header.control      = htons(SYN_FLAG);              // Set the SYN flag in the control field
    syn_header.window       = htons(MICROTCP_RECVBUF_LEN);  // Set initial window size

    // Send the SYN packet
    if (sendto(socket->sd, &syn_header, sizeof(syn_header), 0, address, address_len) < 0) {
        error("microtcp_connect: Failed to send SYN");
        return EXIT_FAILURE;
    }

    // Receive the SYN-ACK packet
    microtcp_header_t syn_ack_header;
    struct sockaddr *recv_address = malloc(sizeof(struct sockaddr));
    socklen_t *recv_address_len = malloc(sizeof(socklen_t));
    if (recvfrom(socket->sd, &syn_ack_header, sizeof(syn_ack_header), 0, recv_address, recv_address_len) < 0) {
        error("microtcp_connect: Failed to receive SYN-ACK");
        return EXIT_FAILURE;
    }

    // Check if the SYN-ACK flag is set in the received packet
    if (ntohs(syn_ack_header.control) != (SYN_FLAG | ACK_FLAG)) {
        error("microtcp_connect: Invalid SYN-ACK packet");
        return EXIT_FAILURE;
    }

    // Increment the sequence number
    socket->seq_number++;

    // Prepare the ACK packet
    microtcp_header_t ack_header;
    memset(&ack_header, 0, sizeof(ack_header));
    ack_header.seq_number   = htonl(socket->seq_number);            // Set sequence number
    ack_header.ack_number   = htonl(syn_ack_header.seq_number + 1); // Set ack number
    ack_header.control      = htons(ACK_FLAG);                      // Set the ACK flag in the control field
    ack_header.window       = htons(MICROTCP_RECVBUF_LEN);          // Set initial window size

    // Send the ACK packet
    if (sendto(socket->sd, &ack_header, sizeof(ack_header), 0, address, address_len) < 0) {
        error("microtcp_connect: Failed to send ACK");
        return EXIT_FAILURE;
    }

    // Update the state of the socket to ESTABLISHED
    socket->state = ESTABLISHED;

    // Free the memory allocated for the recv_address
    free(recv_address);
    free(recv_address_len);

    return EXIT_SUCCESS; // Connection established successfully
}

/*
 * microtcp_accept - blocks waiting for a new connection from a remote peer
 *
 * @param socket: the microtcp socket
 * @param address: pointer to store the address information of the connected peer
 * @param address_len: the length of the address structure
 * @return: 0 on success, -1 on failure
 *
 * Returns: 0 on success, -1 on failure
 */
int
microtcp_accept (microtcp_sock_t *socket, struct sockaddr *address,
                 socklen_t address_len)
{
    // The socket and the address cannot be NULL
    if (socket == NULL || address == NULL) {
        error("microtcp_accept: Invalid argument");
        return EXIT_FAILURE; // Error: invalid argument
    }

    // Receive the SYN packet
    microtcp_header_t syn_header;
    if (recvfrom(socket->sd, &syn_header, sizeof(syn_header), 0, address, &address_len) < 0) {
        error("microtcp_accept: Failed to receive SYN");
        return EXIT_FAILURE;
    }

    // Assign the peer address to the socket
    socket->peer_addr = address;
    socket->peer_addr_len = address_len;

    // Check if the SYN flag is set in the received packet
    if (htons(syn_header.control) != SYN_FLAG) {
        printf("microtcp_accept: Invalid SYN packet\n");
        return EXIT_FAILURE;
    }

    // Send the SYN-ACK packet
    microtcp_header_t syn_ack_header;
    memset(&syn_ack_header, 0, sizeof(syn_ack_header));
    syn_ack_header.seq_number   = htonl(socket->seq_number); // Set sequence number
    syn_ack_header.ack_number   = htonl(syn_header.seq_number + 1);
    syn_ack_header.control      = htons(SYN_FLAG | ACK_FLAG);

    // Send the SYN-ACK packet
    if (sendto(socket->sd, &syn_ack_header, sizeof(syn_ack_header), 0, address, address_len) < 0) {
        error("microtcp_accept: Failed to send SYN-ACK");
        return EXIT_FAILURE;
    }

    // Receive the ACK packet
    microtcp_header_t ack_header;
    struct sockaddr *recv_address = malloc(sizeof(struct sockaddr));
    socklen_t *recv_address_len = malloc(sizeof(socklen_t));
    if (recvfrom(socket->sd, &ack_header, sizeof(ack_header), 0, recv_address, recv_address_len) < 0) {
        error("microtcp_accept: Failed to receive ACK");
        return EXIT_FAILURE;
    }

    // Check if the ACK flag is set in the received packet
    if (ntohs(ack_header.control) != ACK_FLAG) {
        error("microtcp_accept: Invalid ACK packet");
        return EXIT_FAILURE;
    }

    // Update the state of the socket to ESTABLISHED
    socket->state = ESTABLISHED;

    // Free the memory allocated for the recv_address
    free(recv_address);
    free(recv_address_len);

    return EXIT_SUCCESS; // Connection established successfully
}

/*
 * microtcp_shutdown - shuts down a microtcp socket
 *
 * @param socket: the microtcp socket
 * @param how: the shutdown mode (SHUTDOWN_REQ or SHUTDOWN_WAIT)
 * @return: 0 on success, -1 on failure
 *
 * Returns: 0 on success, -1 on failure
 */
int
microtcp_shutdown (microtcp_sock_t *socket, int how)
{
    if (socket == NULL || (how != SHUTDOWN_REQ && how != SHUTDOWN_WAIT) || socket->peer_addr == NULL) {
        return EXIT_FAILURE; // Error: invalid argument
    }

    if (how == SHUTDOWN_REQ) {

        // Check the current state of the socket to decide how to proceed
        if (socket->state != ESTABLISHED) {
            error("microtcp_shutdown: Socket is not in a state that allows shutdown");
            return EXIT_FAILURE;
        }

        // Prepare the FIN packet
        microtcp_header_t fin_header;
        memset(&fin_header, 0, sizeof(fin_header));
        fin_header.seq_number   = htonl(socket->seq_number);    
        fin_header.ack_number   = htonl(socket->ack_number + 1);
        fin_header.control      = htons(FIN_FLAG); 

        // Send the FIN packet
        if (sendto(socket->sd, &fin_header, sizeof(fin_header), 0, socket->peer_addr, socket->peer_addr_len) < 0) {
            error("microtcp_shutdown: Failed to send FIN packet");
            return EXIT_FAILURE;
        }

        // Watch out for the ACK of the FIN packet
        struct sockaddr *recv_address = malloc(sizeof(struct sockaddr));
        socklen_t *recv_address_len = malloc(sizeof(socklen_t));
        if (recvfrom(socket->sd, &fin_header, sizeof(fin_header), 0, recv_address, recv_address_len) < 0) {
            error("microtcp_shutdown: Failed to receive ACK for FIN packet");
            return EXIT_FAILURE;
        }

        // Check if the ACK flag is set in the received packet
        if (ntohs(fin_header.control) != ACK_FLAG) {
            error("microtcp_shutdown: Invalid ACK packet");
            return EXIT_FAILURE;
        }

        socket->state = CLOSING_BY_HOST;
        
        // Wait for the FIN packet from the peer
        if (recvfrom(socket->sd, &fin_header, sizeof(fin_header), 0, recv_address, recv_address_len) < 0) {
            error("microtcp_shutdown: Failed to receive FIN packet");
            return EXIT_FAILURE;
        }

        // Check if the FIN flag is set in the received packet
        if (ntohs(fin_header.control) != FIN_FLAG) {
            error("microtcp_shutdown: Invalid FIN packet");
            return EXIT_FAILURE;
        }

        // Send the ACK packet
        memset(&fin_header, 0, sizeof(fin_header));
        fin_header.seq_number   = htonl(socket->seq_number);
        fin_header.ack_number   = htonl(socket->ack_number + 1);
        fin_header.control      = htons(ACK_FLAG);

        if (sendto(socket->sd, &fin_header, sizeof(fin_header), 0, socket->peer_addr, socket->peer_addr_len) < 0) {
            error("microtcp_shutdown: Failed to send ACK packet");
            return EXIT_FAILURE;
        }

        // Update the state of the socket
        socket->state = CLOSED;

        return EXIT_SUCCESS;
    }else if (how == SHUTDOWN_WAIT) {
        
        // Check the current state of the socket to decide how to proceed
        if (socket->state != ESTABLISHED) {
            error("microtcp_shutdown: Socket is not in a state that allows shutdown");
            return EXIT_FAILURE;
        }

        // Wait for the FIN packet from the peer
        microtcp_header_t fin_header;
        struct sockaddr *recv_address = malloc(sizeof(struct sockaddr));
        socklen_t *recv_address_len = malloc(sizeof(socklen_t));
        if (recvfrom(socket->sd, &fin_header, sizeof(fin_header), 0, recv_address, recv_address_len) < 0) {
            error("microtcp_shutdown: Failed to receive FIN packet");
            return EXIT_FAILURE;
        }

        // Check if the FIN flag is set in the received packet
        if (ntohs(fin_header.control) != FIN_FLAG) {
            error("microtcp_shutdown: Invalid FIN packet");
            return EXIT_FAILURE;
        }

        // Send the ACK packet
        memset(&fin_header, 0, sizeof(fin_header));
        fin_header.seq_number   = htonl(socket->seq_number);
        fin_header.ack_number   = htonl(socket->ack_number + 1);
        fin_header.control      = htons(ACK_FLAG);
        
        if (sendto(socket->sd, &fin_header, sizeof(fin_header), 0, socket->peer_addr, socket->peer_addr_len) < 0) {
            error("microtcp_shutdown: Failed to send ACK packet");
            return EXIT_FAILURE;
        }

        // Update the state of the socket
        socket->state = CLOSING_BY_PEER;

        // Send the FIN packet
        memset(&fin_header, 0, sizeof(fin_header));
        fin_header.seq_number   = htonl(socket->seq_number);
        fin_header.ack_number   = htonl(socket->ack_number + 1);
        fin_header.control      = htons(FIN_FLAG); 

        // Send the FIN packet
        if (sendto(socket->sd, &fin_header, sizeof(fin_header), 0, socket->peer_addr, socket->peer_addr_len) < 0) {
            error("microtcp_shutdown: Failed to send FIN packet");
            return EXIT_FAILURE;
        }

        // Watch out for the ACK of the FIN packet
        if (recvfrom(socket->sd, &fin_header, sizeof(fin_header), 0, recv_address, recv_address_len) < 0) {
            error("microtcp_shutdown: Failed to receive ACK for FIN packet");
            return EXIT_FAILURE;
        }

        // Check if the ACK flag is set in the received packet
        if (ntohs(fin_header.control) != ACK_FLAG) {
            error("microtcp_shutdown: Invalid ACK packet");
            return EXIT_FAILURE;
        }

        // Update the state of the socket
        socket->state = CLOSED;

        return EXIT_SUCCESS;
    }
}

/*
 * microtcp_send - sends data to a remote peer
 * 
 * @param socket: the microtcp socket
 * @param buffer: the buffer containing the data to send
 * @param length: the length of the data to send
 * @param flags: flags to control the behavior of the function
 * @return: the number of bytes sent on success, -1 on failure
 *   
 * Returns: the number of bytes sent on success, -1 on failure
 */
ssize_t
microtcp_send (microtcp_sock_t *socket, const void *buffer, size_t length,
               int flags)
{
	size_t remaining;
	size_t data_sent, bytes_to_send;
	size_t verified_data_sent;
	size_t data_sent_on_loop;
	size_t chunks;
	size_t semiPackSize;	
	
	//data to be send
	microtcp_header_t header2send;
	void *buffer2send;
	size_t seq_number=socket->seq_number;				//initializing seq numbers from socket saved info
	
	//checking tmp vars
	uint32_t tmpCheckSum0;
	uint32_t tmpCheckSum1;
	
	//4 acks
	ssize_t tmp_recvfrom;
	microtcp_header_t *recv_head_pack=(microtcp_header_t *)malloc(sizeof(microtcp_header_t));
	microtcp_header_t check_head_pack;
	void *buffer4rcved=malloc(sizeof(check_head_pack));;
	size_t ack_number_rcvd=0;
	int dupCount;
	
	//retransmit vars
	int retransmit=0;
	
	//etc
	int i;
	int x;
	
	//assert buffers
	assert(buffer2send);
	assert(buffer4rcved);
	
	//Timeout timer for socket
	struct timeval tv;
	tv.tv_sec = 0;
	tv.tv_usec = MICROTCP_ACK_TIMEOUT_US;
	
	if(buffer==NULL){
		perror("\nBuffer is null");
		return 0;	//no data sent
	}
	
	data_sent=0;
	remaining=length;
	
	while(data_sent<length){
		verified_data_sent=0;
		data_sent_on_loop=0;
		retransmit=0;
		
		buffer2send=malloc(MICROTCP_MSS);
		assert(buffer2send);
		
		bytes_to_send = (socket->curr_win_size < socket->cwnd) ? 
                    (socket->curr_win_size < remaining ? socket->curr_win_size : remaining) :
                    (socket->cwnd < remaining ? socket->cwnd : remaining);


		chunks=bytes_to_send/(MICROTCP_MSS -sizeof(microtcp_header_t));
		
		for(size_t i=0;i<chunks;i++){
			//init header first
			seq_number++;
			
			InsertionACK(seq_number+1);					//insert seq+1 for ack checking
			
			header2send.seq_number=htonl(seq_number);
			header2send.ack_number=0;
			header2send.control=0;
			header2send.window=0;
			header2send.data_len=htonl(MICROTCP_MSS -sizeof(microtcp_header_t));
			header2send.future_use0=0;
			header2send.future_use1=0;
			header2send.future_use2=0;
			header2send.checksum=0;
			
			//init data to be sent
			memcpy(buffer2send, &header2send, sizeof(microtcp_header_t));
			memcpy(buffer2send +sizeof(microtcp_header_t), buffer +data_sent, MICROTCP_MSS -sizeof(microtcp_header_t));
      
			//create checksum
			tmpCheckSum0=crc32(buffer2send,sizeof(buffer2send));
			header2send.checksum=htonl(tmpCheckSum0);
			
			//insert checksum inside buffer2send
			memcpy(buffer2send, &header2send, sizeof(microtcp_header_t));
			memcpy(buffer2send +sizeof(microtcp_header_t), buffer +data_sent, MICROTCP_MSS -sizeof(microtcp_header_t));
			
			//Now this chunk is ready to be sent
            if (sendto(socket->sd, buffer2send, MICROTCP_MSS, 0, (struct sockaddr *)socket->peer_addr, socket->peer_addr_len) < 0) {
				socket->state=INVALID;
				perror("microTCP Send  - while trying to send");
				free(buffer2send);
				return -1;
			}
			data_sent = data_sent + MICROTCP_MSS - sizeof(microtcp_header_t);		//updating data_sent value
			data_sent_on_loop = data_sent_on_loop + MICROTCP_MSS - sizeof(microtcp_header_t);
		}
		free(buffer2send);
		/*Semi-filled chunk check*/
		if( bytes_to_send%(MICROTCP_MSS-sizeof(microtcp_header_t)) ){
			
			chunks++;																		//we will this info for the acks, we'll wait
			semiPackSize=bytes_to_send%(MICROTCP_MSS-sizeof(microtcp_header_t));			//datalen for this packet
			//MALLOC FOR THE BUFFER
			buffer2send=malloc(semiPackSize+sizeof(microtcp_header_t));
			assert(buffer2send);
			
			//init header
			seq_number++;
			InsertionACK(seq_number+1);				//insert seq+1 for ack checking
			header2send.seq_number=htonl(seq_number);
			header2send.ack_number=0;
			header2send.control=0;
			header2send.window=0;
			header2send.data_len=htonl(semiPackSize);
			header2send.future_use0=0;
			header2send.future_use1=0;
			header2send.future_use2=0;
			header2send.checksum=0;
			
			//init data to be sent
			memcpy(buffer2send, &header2send, sizeof(microtcp_header_t));
			memcpy(buffer2send +sizeof(microtcp_header_t), buffer +data_sent, semiPackSize);
      
			//create checksum
			tmpCheckSum0=crc32(buffer2send,sizeof(buffer2send));
			header2send.checksum=htonl(tmpCheckSum0);
			
			//insert checksum inside buffer2send
			memcpy(buffer2send, &header2send, sizeof(microtcp_header_t));
			memcpy(buffer2send +sizeof(microtcp_header_t), buffer +data_sent,semiPackSize);
			
			//Now this chunk is ready to be sent
			if (sendto(socket->sd,buffer2send, semiPackSize+sizeof(microtcp_header_t),0,(struct sockaddr *)socket->peer_addr, socket->peer_addr_len) <0){
				socket->state=INVALID;
				perror("microTCP Send  - while trying to send for the first time");
				free(buffer2send);
				exit(EXIT_FAILURE);
			}
			data_sent = data_sent + semiPackSize;
			data_sent_on_loop = data_sent_on_loop + semiPackSize;
			free(buffer2send);
		}
		
		/*Now waiting for acks*/
        
		for(size_t i=0;i<chunks;i++){
			if(setsockopt(socket->sd , SOL_SOCKET ,SO_RCVTIMEO , &tv, sizeof(struct timeval)) < 0) {
				perror("Set Timeout\n");
				socket->state = INVALID;
				return 0;
			}
			tmp_recvfrom=recvfrom(socket->sd,recv_head_pack,sizeof(microtcp_header_t),0,(struct sockaddr *)socket->peer_addr, &socket->peer_addr_len);
			if(tmp_recvfrom == -1){
				printf("\nmicroTCP send timeout - ack recv timeout");
				retransmit=1;	//timeout
				//empty queue
				while(RemoveACK()!=0){}   
				break;
			}
			//I got an ack packet.
			//first lets check checksum
			tmpCheckSum0=ntohl(recv_head_pack->checksum);
			check_head_pack.seq_number = recv_head_pack->seq_number;
			check_head_pack.ack_number = recv_head_pack->ack_number;
			check_head_pack.control = recv_head_pack->control;
			check_head_pack.window = recv_head_pack->window;
			check_head_pack.data_len = recv_head_pack->data_len;
			check_head_pack.future_use0 = 0;
			check_head_pack.future_use1 = 0;
			check_head_pack.future_use2 = 0;
			check_head_pack.checksum = 0;
			
			
			memcpy(buffer4rcved,&check_head_pack,sizeof(check_head_pack));
			tmpCheckSum1=crc32(buffer4rcved,sizeof(buffer4rcved));
			if(tmpCheckSum0!=tmpCheckSum1){	//error on checksum
				perror("microTCP send warning - Packet recved w checksum error - We can ignore it");
				i--;
				continue;
			}
			
			//We check if its an ACK
			if(ntohs(check_head_pack.control)!= ACK_FLAG){	//we will have to ignore it
				perror("microTCP send warning - Packet recved but its not an ACK - We can ignore it");
				i--;				//give another chance for an ack
			}
			else{	//Surely we can not ignore it.
				//Time to refresh current window size
				socket->curr_win_size = ntohs(check_head_pack.window);	
				
				//We check the ack number now
				//First if it is the same as before it is an DUP ACK and we have to update dup counter
				if(ack_number_rcvd==ntohl(check_head_pack.ack_number)){	//dub_ack
					dupCount++;
					if(dupCount == 3){	//3 DUP ACK is not good
						retransmit = 2;		//dub ack
						dupCount=0;
						break;
					}
					i--;			//give another chance for an ack
				}
				else{
					ack_number_rcvd=ntohl(check_head_pack.ack_number);
					if(ack_number_rcvd==head->ACK){
						verified_data_sent=verified_data_sent+ntohl(check_head_pack.data_len);
						if(socket->cwnd <= socket->ssthresh) //slow start state and we have a verif ack
							socket->cwnd = socket->cwnd + MICROTCP_MSS;
						else								//congestion avoidance and we have a verif ack
							socket->cwnd = socket->cwnd + 1;
						RemoveACK();
						dupCount=0;
						retransmit=0;
					}
				}
			}
			
		}
		//We have to check if we got all acks. Check the list and if it is empty we are ok.
		//else we have to do another kind of retransmit
		//if all acks are ok we have to cwnd etc...
			
		if(retransmit==1){	//timeout 
			/*
			 * We had a timeout while waiting for acks. There are two situations. First we got no ack, second we got some acks.
			 * Either way, we have to retransmit some packets or all.
			 */
			socket->ssthresh = socket->cwnd/2;
			socket->cwnd = (MICROTCP_MSS < socket->ssthresh) ? 
                    (MICROTCP_MSS < MICROTCP_RECVBUF_LEN ? MICROTCP_MSS : MICROTCP_RECVBUF_LEN) :
                    (socket->ssthresh < MICROTCP_RECVBUF_LEN ? socket->ssthresh : MICROTCP_RECVBUF_LEN);
                    //the 3rd one is junk. when timeout cwnd=min(MICRO_MSS,ssthress), but min need 3 args
			
			//Now we have to update some values so we can start send again the packets we have to
			seq_number = ntohl(header2send.seq_number) - chunks + i + 1;
			data_sent= data_sent - data_sent_on_loop + verified_data_sent;
			remaining-=verified_data_sent;
			if(socket->cwnd == 0){//to never stop
				socket->cwnd = 1;
			}
		}
		else if(retransmit==2){	//3dupacks
			socket->ssthresh = socket->cwnd/2;
			socket->cwnd = socket->cwnd/2 + 1;
			
			//Now we have to update some values so we can start send again the packets we have to
			seq_number = ntohl(header2send.seq_number) - chunks + i + 1;
			data_sent= data_sent - data_sent_on_loop + verified_data_sent;
			remaining-=verified_data_sent;
		}
		else if(retransmit==0){						//everything is fine or not at all
			
				if(data_sent_on_loop == verified_data_sent){
				  remaining = remaining - data_sent_on_loop;	//only here the remaining decreases its value
				  seq_number = ntohl(check_head_pack.ack_number)-1;
				}
				else{
				  seq_number = ntohl(header2send.seq_number) - chunks;	//seq_number palia		
				  data_sent = data_sent - data_sent_on_loop;
				}
			
		}else{
			
		}
		socket->seq_number=seq_number;
        while(RemoveACK()!=0){}
    }
	free(buffer4rcved);
	return data_sent;
}



/*
 * microtcp_recv - receives data from a remote peer
 * 
 * @param socket: the microtcp socket
 * @param buffer: the buffer to store the received data
 * @param length: the length of the data to receive
 * @param flags: flags to control the behavior of the function
 * @return: the number of bytes received on success, -1 on failure
 *   
 * Returns: the number of bytes received on success, -1 on failure
 */
ssize_t
microtcp_recv (microtcp_sock_t *socket, void *buffer, size_t length, int flags)
{
    microtcp_header_t *recv_head_pack=(microtcp_header_t *)malloc(sizeof(microtcp_header_t));
	microtcp_header_t send_head_pack;
	microtcp_header_t check_head_pack;
	uint32_t tmpCheckSum0;
	uint32_t tmpCheckSum1;
	
	//buffers for send n recv
	void *buffer2send=malloc(sizeof(send_head_pack));
	void *buffer4recv=malloc(MICROTCP_MSS);
	void *buffer4check=malloc(MICROTCP_MSS);
	void *dataFromClient;
	void *recvBuff=malloc(MICROTCP_RECVBUF_LEN);
	int indexRecvBuff=0;
	int indexBuffer=0;
	
	//some vers to help
	size_t seq_number2send=socket->ack_number;
	size_t seq_number4recv=socket->seq_number;
	int tmp_recvfrom;		//tmp for recvfrom
	
	//var for info to be returned
	ssize_t total_data_recvd=0;
	
	//assert buffer 4 received data
	assert(buffer4recv);
	
	//Timeout timer for socket
	struct timeval tv;
	tv.tv_sec = 0;
	tv.tv_usec = MICROTCP_ACK_TIMEOUT_US;
	
	//ssize_t WHOLE_SIZE;
	
	int i=0;
	while(1){
		i++;
		if(setsockopt(socket->sd , SOL_SOCKET ,SO_RCVTIMEO , &tv, sizeof(struct timeval)) < 0) {
				perror("Set Timeout\n");
				socket->state = INVALID;
				return 0;
			}
		tmp_recvfrom=recvfrom(socket->sd,buffer4recv,MICROTCP_MSS,0,(struct sockaddr *)&socket->peer_addr, &socket->peer_addr_len);
		if(tmp_recvfrom == -1){
			//error at waiting for a connection
			perror("microTCP recv connection timeout or fail\n");
			//we update the window and send an ack
			send_head_pack.window=htons(MICROTCP_RECVBUF_LEN-indexRecvBuff);
			send_head_pack.control=htons(ACK_FLAG);
			send_head_pack.seq_number=htonl(seq_number2send++);
						
			send_head_pack.seq_number=0;
			send_head_pack.data_len=0;
			send_head_pack.future_use0=0;
			send_head_pack.future_use1=0;
			send_head_pack.future_use2=0;
			send_head_pack.checksum=0;
			//create checksum
			memcpy(buffer2send,&send_head_pack,sizeof(send_head_pack));
			tmpCheckSum0=crc32(buffer2send,sizeof(buffer2send));
			send_head_pack.checksum=htonl(tmpCheckSum0);
			//time to send
			if (sendto(socket->sd,(void *)&send_head_pack,sizeof(microtcp_header_t),0,(struct sockaddr *)&socket->peer_addr, socket->peer_addr_len) <0){
				socket->state=INVALID;
				perror("microTCP rcv connection error - While trying to send ACK\n");
			}
		}
		else{	//some thing recvd
			
			//first lets check checksum and then perform the rest checksum
			recv_head_pack=(microtcp_header_t *)buffer4recv;		//header
			dataFromClient=buffer4recv+sizeof(microtcp_header_t);	//data
			
			tmpCheckSum0=ntohl(recv_head_pack->checksum);		//we keep checksum
			check_head_pack.seq_number = recv_head_pack->seq_number;
			check_head_pack.ack_number = recv_head_pack->ack_number;
			check_head_pack.control = recv_head_pack->control;
			check_head_pack.window = recv_head_pack->window;
			check_head_pack.data_len = recv_head_pack->data_len;
			check_head_pack.future_use0 = 0;
			check_head_pack.future_use1 = 0;
			check_head_pack.future_use2 = 0;
			check_head_pack.checksum = 0;
			
			//we check if it is a FIN ACK packet
			if(ntohs(recv_head_pack->control)==FIN_FLAG){
				socket->seq_number=ntohl(recv_head_pack->seq_number);
				socket->state=CLOSING_BY_PEER;
				//check recvBUff if empty or not
				if(indexRecvBuff!=0)
					memcpy(buffer+indexBuffer,recvBuff,indexRecvBuff);
				return total_data_recvd;
			}
			
			//rebuild this buffer-packet
			memcpy(buffer4check, &check_head_pack, sizeof(microtcp_header_t));
			memcpy(buffer4check +sizeof(microtcp_header_t), dataFromClient, ntohl(recv_head_pack->data_len));
      
			tmpCheckSum1=crc32(buffer4check,sizeof(buffer4check));
			if(tmpCheckSum0!=tmpCheckSum1){	//error on checksum
				perror("microTCP recv warning - Packet recved w checksum error - We can ignore it\n");
			}else{
				//we check the seq_number
				if(ntohl(recv_head_pack->seq_number)==seq_number4recv){
					recv_head_pack->data_len = ntohl(recv_head_pack->data_len);
					//Store data to buffer
					memcpy(recvBuff + indexRecvBuff, dataFromClient, recv_head_pack->data_len);
					
					total_data_recvd = total_data_recvd + recv_head_pack->data_len;		//updating total data received
					indexRecvBuff=indexRecvBuff + recv_head_pack->data_len;				//updating my recvbuffers index
					
					seq_number4recv++;	//next recv we wait for the next one!
					
				}
				
					//send ack! This ack will have updated ack number or the previous one
					//time to send an ack packet
					send_head_pack.seq_number=htonl(seq_number2send++);
					
					send_head_pack.ack_number=htonl(seq_number4recv);
					send_head_pack.control=htons(ACK_FLAG);
					send_head_pack.window=htons(MICROTCP_RECVBUF_LEN-indexRecvBuff);
					send_head_pack.data_len=check_head_pack.data_len;					//it is still on network edian and we will need it in send for verif
					send_head_pack.future_use0=0;
					send_head_pack.future_use1=0;
					send_head_pack.future_use2=0;
					send_head_pack.checksum=0;
					//Lets create checksum
					
					memcpy(buffer2send,&send_head_pack,sizeof(send_head_pack));
					tmpCheckSum0=crc32(buffer2send,sizeof(buffer2send));
					send_head_pack.checksum=htonl(tmpCheckSum0);
					//time to send the ACK Packet
					if (sendto(socket->sd,(void *)&send_head_pack,sizeof(microtcp_header_t),0,(struct sockaddr *)&socket->peer_addr, socket->peer_addr_len) <0){
						socket->state=INVALID;
						perror("microTCP rcv connection error - While trying to send ACK\n");
					}
			}
			if(MICROTCP_RECVBUF_LEN - indexRecvBuff  <= 1500){	//checkin my buffer free space. congestion controll 1222 is the 15% of the vuffer
				memcpy(buffer + indexBuffer, recvBuff, indexRecvBuff);
				indexBuffer = indexBuffer + indexRecvBuff;
				indexRecvBuff = 0;
				break;
			}
			
		}
	}
	socket->seq_number=seq_number4recv;
	//check recvBUff if empty or not
	if(indexRecvBuff!=0)
		memcpy(buffer+indexBuffer,recvBuff,indexRecvBuff);
	
	return total_data_recvd;
}


/*ADDITIONAL METHODS*/
void InsertionACK(size_t x){
	struct LIST *new=(struct LIST *)malloc(sizeof(struct LIST));
	struct LIST *tmp=head;
	new->ACK=x;
	new->next=NULL;
	if(head==NULL){
		head=new;
	}else{
		while(tmp->next!=NULL)
			tmp=tmp->next;
		tmp->next=new;
	}
}

int RemoveACK(){
	struct LIST *tmp;
	if(head != NULL){
		tmp = head->next;
		free(head);
		head = tmp;
		return 1;
  }
  return 0;
}
