#include "contiki.h"
#include "net/netstack.h"
#include "net/nullnet/nullnet.h"
#include "net/packetbuf.h"
#include "net/linkaddr.h"
#include "sys/log.h"
#include <string.h>
#include "utils.h"
#include "dev/leds.h"

#define LOG_MODULE "Irrigation"
#define LOG_LEVEL LOG_LEVEL_INFO
#define IRRIGATION_ON_DURATION (60 * CLOCK_SECOND)  // 60 seconds on time = 1 minutes (Y in the project statement)
#define SEND_INTERVAL (10 * CLOCK_SECOND)
#define INITIAL_DELAY 6
#define MAX_POTENTIAL_PARENTS 20
#define PARENT_CHECK_INTERVAL (10 * CLOCK_SECOND)

PROCESS(irrigation_process, "Irrigation Process");
AUTOSTART_PROCESSES(&irrigation_process);

static parent_candidate_t parent_candidates[MAX_POTENTIAL_PARENTS];
static int parent_count = 0;
static linkaddr_t parent_addr = {{0}};
static uint8_t broadcasts = 0;
static char gateway_addr_str[20];                                   // Address of the main gateway
static struct etimer irrigation_timer, check_parent_timer, timer;
static process_event_t event_irrigation_on;
static bool has_parent = false;
static char parent_type[4];                                         // Type of the parent
static uint8_t missed_acks = 0;                                     // Counter for missed acknowledgments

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
    char current_node_adr[20]; 
    snprintf(current_node_adr, sizeof(current_node_adr), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
    if (strncmp(parsed.dest_addr_str, current_node_adr, strlen(current_node_adr)) == 0 || strncmp(parsed.dest_addr_str, "00:00", strlen(current_node_adr)) == 0) {


        switch (parsed.message_type) {

            // Type 5 - Parent search request received
            case 5:
                LOG_INFO("Sending parent validation message\n");

                handle_parent_search(src, "IR");
                break;

                // Type 6 - Potential parent ack received
            case 6:
                if (find_parent_candidate(src, parent_candidates, parent_count) == -1 &&
                    parent_count < MAX_POTENTIAL_PARENTS)
                    add_parent_candidate(src, parsed.node_type, packetbuf_attr(PACKETBUF_ATTR_RSSI), parent_candidates,
                                         &parent_count);
                break;


            // Type 10 - Parent status
            case 10:
                if (parsed.value == 0){
                    string_to_linkaddr(parsed.src_addr_str, &addr_to_reset);
                    handle_parent_alive_check(src, "IR");

                    reset_routing_entry_timer(&routing_table, &addr_to_reset);

                    //Type 17 - Tell parent to reset timer of src
                    char json_msg[MAX_JSON_LEN];
                    char dest_addr_str[20];
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 17, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                    send_unicast(&parent_addr, json_msg);
                    }
                if(parsed.value == 1){
                    missed_acks = 0;
                }
                break;  

            // Type 11 - Command from server
            case 11:
                // Send LIGHT ON command to all light bulbs
                if(parsed.value == 0){
                    RoutingEntry lb_entries[MAX_LIGHT_BULBS];
                    int num_lb_entries = get_entries(&routing_table, lb_entries, MAX_LIGHT_BULBS, "LB");
                    if(num_lb_entries >0){
                        LOG_INFO("Commanding light bulbs to turn on the light\n");
                        send_multicast(lb_entries, num_lb_entries, "IR", 11, 0);
                    }  
                }
                // Send IRRIGATION ON command to all irrigation devices
                else if(parsed.value == 1){
                    process_post(&irrigation_process, event_irrigation_on, NULL);
                    RoutingEntry ir_entries[MAX_IRRIGATION];
                    int num_ir_entries = get_entries(&routing_table, ir_entries, MAX_IRRIGATION, "IR");
                    if(num_ir_entries >0){
                        LOG_INFO("Commanding irrigation to turn on\n");
                        send_multicast(ir_entries, num_ir_entries, "IR", 11, 1);
                    }
                    // Type 9 with value 1 - We send an ack to the server
                    char json_msg[MAX_JSON_LEN];
                    char dst_addr_str[20];

                    snprintf(dst_addr_str, sizeof(dst_addr_str), "%02x:%02x", parent_addr.u8[0],
                                parent_addr.u8[1]);
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 9, current_node_adr, dst_addr_str, "IR", 1);

                    send_unicast(&parent_addr, json_msg);  
                }
                break;           

            // Type 12 - Selected as parent by child
            case 12:
                linkaddr_copy(&src_copy, src);
                LOG_INFO("Selected as parent by: %s\n", parsed.node_type);
                char json_msg[MAX_JSON_LEN];
                char src_addr[20], dest_addr_str[20];
                snprintf(src_addr, sizeof(src_addr), "%02x:%02x", src -> u8[0], src -> u8[1]);
                snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 15, src_addr, dest_addr_str, parsed.node_type, parsed.value);
                LOG_INFO("Forwarding child address %s to %s\n", src_addr, dest_addr_str);
                if(parsed.value == 0){
                    // Update routing table
                    if(has_parent){
                        send_unicast(&parent_addr, json_msg);
                        add_to_routing_table(&routing_table, &src_copy, parsed.node_type, &linkaddr_null);
                    }
                    else{
                        // Type 14 - Wait for me to have a parent
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, parsed.message_type, parsed.dest_addr_str, parsed.src_addr_str, parsed.node_type, 1);
                        send_unicast(&src_copy, json_msg);
                    } 
                }
                else if(parsed.value == 1){
                    // Resend  Type 12 - Selected as parent by child to parent
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, parsed.message_type, parsed.dest_addr_str, parsed.src_addr_str, parsed.node_type, 0);
                    send_unicast(src, json_msg);
                }
                break;
            // Type 13 - Mobile terminal checking
            case 13:{
                // Send message to light sensors
                RoutingEntry ls_entries[MAX_LIGHT_SENSORS];
                int num_ls_entries = get_entries(&routing_table, ls_entries,MAX_LIGHT_SENSORS, "LS");
                send_multicast(ls_entries,num_ls_entries, "MT", 13, parsed.value);  
                break;
            }
            // Type 14 - Answer for Mobile Terminal message
            case 14:
                send_unicast(&parent_addr, received_data);
                break;
            // Type 15 - Update routing table
            case 15:
                // We tell the parent to update his routing table
                linkaddr_copy(&src_copy, src);


                snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]); // Format destination address as string
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 15, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                send_unicast(&parent_addr, json_msg);

                // Update routing table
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

                // We tell the parent to do the same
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
PROCESS_THREAD(irrigation_process, ev, data) {

    PROCESS_BEGIN();

    // Set the callback for incoming data
    nullnet_set_input_callback(input_callback);

    event_irrigation_on = process_alloc_event();

    etimer_set(&timer, SEND_INTERVAL);
    etimer_set(&check_parent_timer, PARENT_CHECK_INTERVAL);

    while (1) {
        PROCESS_WAIT_EVENT();

        check_and_remove_dead_routing_entries(&routing_table, &parent_addr, "IR", 0);

        char json_msg[MAX_JSON_LEN];
        char src_addr_str[20], dest_addr_str[20];

        snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);

        // Turn on the irrigation when receiving event_irrigation_on
        if(ev == event_irrigation_on) {
            if(!etimer_expired(&irrigation_timer)){
                etimer_stop(&irrigation_timer);
            }
            leds_on(LEDS_GREEN);
            etimer_set(&irrigation_timer, IRRIGATION_ON_DURATION);
            LOG_INFO("Irrigation turned ON\n");
        }

        if (ev == PROCESS_EVENT_TIMER) {

            if (data == &timer) {

                // If it has no parent yet (not transmitting), broadcast parent search message
                if (!has_parent) {

                    // If we are in the search phase
                    if (broadcasts < INITIAL_DELAY) {

                        snprintf(dest_addr_str, sizeof(linkaddr_null), "%02x:%02x", linkaddr_null.u8[0], linkaddr_null.u8[1]);

                        // Message type 5 for broadcasting sensor presence
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 5, src_addr_str, dest_addr_str, "IR", 0);

                        send_broadcast(json_msg);
                        broadcasts++;

                    } else if (broadcasts == INITIAL_DELAY) { // If search phase finished and parent selection has to be done

                        has_parent = true;
                        strcpy(parent_type, select_parent(parent_candidates, parent_count, &parent_addr,"IR"));

                        snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr.u8[0], parent_addr.u8[1]);

                        // Message type 12 for inform parent that it has been selected
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 12, src_addr_str, dest_addr_str, "IR", 0);
                        send_unicast(&parent_addr, json_msg);
                    }
                    etimer_reset(&check_parent_timer);
                }
                etimer_reset(&timer);
            }

            // Turn off the irrigation after the irrigation delay and send situation to server
            if (has_parent && data == &irrigation_timer) {
                LOG_INFO("Irrigation system turned OFF after %d minutes\n", 1);
                leds_off(LEDS_GREEN);
                // Message type 9 with value 0 - signal end of irrigation cycle
                memset(json_msg, 0, sizeof(json_msg));
                create_json_message(json_msg, 9, src_addr_str, gateway_addr_str, "IR", 0);

                send_unicast(&parent_addr, json_msg);

                etimer_stop(&irrigation_timer);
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
                    create_json_message(json_msg, 10, src_addr_str, dest_addr_str, "IR", 0);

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



