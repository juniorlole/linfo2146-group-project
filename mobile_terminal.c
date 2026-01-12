#include "contiki.h"
#include "net/netstack.h"
#include "net/nullnet/nullnet.h"
#include "net/packetbuf.h"
#include "net/linkaddr.h"
#include "sys/log.h"
#include <string.h>
#include "utils.h"
#include "dev/leds.h"

#define LOG_MODULE "MobileTerminal"
#define LOG_LEVEL LOG_LEVEL_INFO
#define INTERVAL_CHECKING (10 * CLOCK_SECOND)  // 60 seconds on time = 1 minutes (Y in the project statement)
#define SEND_INTERVAL (10 * CLOCK_SECOND)
#define MSG_INTERVAL (1 * CLOCK_SECOND)
#define INITIAL_DELAY 6
#define MAX_POTENTIAL_PARENTS 20
#define PARENT_CHECK_INTERVAL (10 * CLOCK_SECOND)
#define NUMBER_MESSAGES 10
#define MSG_TIMEOUT (30 * CLOCK_SECOND)

PROCESS(mobile_terminal_process, "Mobile Terminal Process");
AUTOSTART_PROCESSES(&mobile_terminal_process);

static parent_candidate_t parent_candidates[MAX_POTENTIAL_PARENTS];
static int parent_count = 0;
static linkaddr_t parent_addr = {{0}};
static uint8_t broadcasts = 0;
static struct etimer  check_parent_timer, timer, msg_delay;
static bool has_parent = false;
static char parent_type[4];                                         // Type of the parent
static uint8_t missed_acks = 0;                                     // Counter for missed acknowledgments
static int sending_message = 0;
static int waiting_for_response = 0;
static bool received_messages[NUMBER_MESSAGES];
static struct etimer msg_timer;                                     // Timer for message timeout
static int count =0;

RoutingTable routing_table;

// Callback function to handle incoming data
void input_callback(const void *data, uint16_t len, const linkaddr_t *src, const linkaddr_t *dest) {
    // Call parse_json and get a struct with all data
    const char *received_data = (const char *)data;
    ParsedData parsed = parse_json(received_data);
    static linkaddr_t src_copy;
    linkaddr_t addr_to_remove;
    linkaddr_t addr_to_reset;


    // Verify if the destination address matches the address of this node (and it is not a broadcast message)
    char json_msg[MAX_JSON_LEN];
    char current_node_adr[20], dest_addr_str[20]; 
    snprintf(current_node_adr, sizeof(current_node_adr), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
    if (strncmp(parsed.dest_addr_str, current_node_adr, strlen(current_node_adr)) == 0 || strncmp(parsed.dest_addr_str, "00:00", strlen(current_node_adr)) == 0) {


        switch (parsed.message_type) {

            // Type 5 - Parent search request received
            case 5:
                LOG_INFO("Sending parent validation message\n");
                handle_parent_search(src, "MT");
                break;

                // Type 6 - Potential parent ack received
            case 6:
                if (find_parent_candidate(src, parent_candidates, parent_count) == -1 &&
                    parent_count < MAX_POTENTIAL_PARENTS)
                    add_parent_candidate(src, parsed.node_type, packetbuf_attr(PACKETBUF_ATTR_RSSI), parent_candidates,
                                         &parent_count);
                break;
            case 10:
                if(parsed.value == 1){
                    missed_acks = 0;
                }  
                break;
            case 14:
                // Answer for Mobile Terminal message
                if(waiting_for_response == 1){
                    // We update the table when a reponse is received
                    if(parsed.value >= 0 && parsed.value < NUMBER_MESSAGES){
                        received_messages[parsed.value] = true;
                        LOG_INFO("Received answer to example message number %d.\n", parsed.value);
                    }
                    int nb_received = 0;
                    // We compute the number of message received
                    for(int i=0; i<NUMBER_MESSAGES; i++){
                        if(received_messages[i]){
                            nb_received++;
                        }
                    }
                    // When all messages are received
                    if(nb_received == NUMBER_MESSAGES){
                        LOG_INFO("Received all messages.\n");
                        etimer_stop(&msg_timer);
                        memset(received_messages, 0, sizeof(received_messages));
                        waiting_for_response = 0;
                    }
                }
                break;
            // Type 15 - Update routing table
            case 15:
                // We tell the parent to update his routing table
                linkaddr_copy(&src_copy, src);


                snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 15, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                send_unicast(&parent_addr, json_msg);

                // Update the routing table
                linkaddr_t src_addr_;
                string_to_linkaddr(parsed.src_addr_str, &src_addr_);

                add_to_routing_table(&routing_table, &src_addr_, parsed.node_type,&src_copy);
                break;   

            // Type 16 - Remove an entry in the routing table    
            case 16:

                string_to_linkaddr(parsed.src_addr_str, &addr_to_remove);

                // We remove from routing table
                for(int i=0; i < routing_table.num_entries; i++){
                    if(linkaddr_cmp(&addr_to_remove, &routing_table.entries[i].node_address) && linkaddr_cmp(src, &routing_table.entries[i].first_child)){
                        remove_from_routing_table(&routing_table, i);
                    }
                }

                // We tell parent to do the same
                snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 16, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                send_unicast(&parent_addr, json_msg);
                break;  

            // Type 17 - Reset timer of specified address
            case 17:
                string_to_linkaddr(parsed.src_addr_str, &addr_to_reset);
                reset_routing_entry_timer(&routing_table, &addr_to_reset);
                snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 17, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                send_unicast(&parent_addr, json_msg);      
                break;           
        }
    } else {
        // If the destination address does not math the address of this node, then it has to be transferred to the parent
        LOG_INFO("Addresses do not match - Transfer the message to the parent\n");

        memset(json_msg, 0, sizeof(json_msg));
        create_json_message(json_msg, parsed.message_type, parsed.src_addr_str, parsed.dest_addr_str, parsed.node_type, parsed.value);

        send_unicast(&parent_addr, json_msg);
    }
}


// Main process for the irrigation node
PROCESS_THREAD(mobile_terminal_process, ev, data) {

    PROCESS_BEGIN();

    // Set the callback for incoming data
    nullnet_set_input_callback(input_callback);

    etimer_set(&timer, SEND_INTERVAL);
    etimer_set(&msg_delay, MSG_INTERVAL);
    etimer_set(&check_parent_timer, PARENT_CHECK_INTERVAL);

    while (1) {
        PROCESS_WAIT_EVENT();

        check_and_remove_dead_routing_entries(&routing_table, &parent_addr, "MT", 0);

        char json_msg[MAX_JSON_LEN];
        char src_addr_str[20], dest_addr_str[20];

        snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
        if (ev == PROCESS_EVENT_TIMER) {

            if(data == &msg_delay){
                // When the MT has to send messages
                if(has_parent && sending_message == 1){
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]);
                    memset(json_msg, 0, sizeof(json_msg));
                    LOG_INFO("Example message number %d was sent.\n", count);
                    create_json_message(json_msg, 13, src_addr_str, dest_addr_str, "MT", count);
                    //We send the message to the sub-network sub-gateway
                    send_unicast(&parent_addr, json_msg);
                    count++;
                    etimer_set(&msg_timer, MSG_TIMEOUT);                       
                    // Initialize the received_messages array
                    if(count == NUMBER_MESSAGES){
                        sending_message = 0;
                    }
                }
                etimer_reset(&msg_delay); 
            }

            if(data == &msg_timer) {
                // Timer expired, check which messages were not received
                for(int i = 0; i < NUMBER_MESSAGES; i++) {
                    if(!received_messages[i]) {
                        LOG_INFO("Message %d was not received.\n", i);
                    }
                }
                memset(received_messages, 0, sizeof(received_messages));
                waiting_for_response = 0;
                etimer_stop(&msg_timer);
            }

            if (data == &timer) {
                // If it has no parent yet (not transmitting), broadcast parent search message
                if (!has_parent) {

                    // If we are in the search phase
                    if (broadcasts < INITIAL_DELAY) {

                        snprintf(dest_addr_str, sizeof(linkaddr_null), "%02x:%02x", linkaddr_null.u8[0], linkaddr_null.u8[1]);

                        // Message type 5 for broadcasting sensor presence
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 5, src_addr_str, dest_addr_str, "MT", 0);

                        send_broadcast(json_msg);
                        broadcasts++;

                    } else if (broadcasts == INITIAL_DELAY) { // If search phase finished and parent selection has to be done
                        // When a parent is selected, we activate message sending
                        has_parent = true;
                        strcpy(parent_type, select_parent(parent_candidates, parent_count, &parent_addr,"MT"));

                        snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]);

                        // Message type 12 for inform parent that it has been selected
                        sending_message = 1;
                        waiting_for_response = 1;
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 12, src_addr_str, dest_addr_str, "MT", 0);
                        send_unicast(&parent_addr, json_msg);
                    }
                    etimer_reset(&check_parent_timer);
                }
                etimer_reset(&timer);
            }
            // Verify if the parent is still alive (only if parent is other than sub-gateway)
            if (has_parent && data == &check_parent_timer){

                LOG_INFO("Checking parent status\n");

                if (missed_acks >= MAX_MISSED_ACKS) {
                    LOG_INFO("Parent disappeared, starting parent search once again...\n");
                    has_parent = false;
                    broadcasts = 0;
                    missed_acks = 0;

                    // Clear the parent candidates array and reset the parent count
                    memset(parent_candidates, 0, sizeof(parent_candidates));
                    parent_count = 0;

                } else {

                    LOG_INFO("Challenging parent\n");


                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]);

                    // Send Type 10 - verify is parent is still there (value 0 to ask "is active?")
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 10, src_addr_str, dest_addr_str, "MT", 0);

                    send_unicast(&parent_addr, json_msg);

                    LOG_INFO("Missed acks : %d\n", missed_acks);
                    missed_acks++;

                }
            }
            etimer_reset(&check_parent_timer);
        }
    }
    PROCESS_END();
}



