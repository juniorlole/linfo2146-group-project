#include "contiki.h"
#include "net/netstack.h"
#include "net/nullnet/nullnet.h"
#include "sys/log.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "utils.h"


#define LOG_MODULE "Sub-Gateway"
#define LOG_LEVEL LOG_LEVEL_INFO
#define BROADCAST_INTERVAL (10 * CLOCK_SECOND)


PROCESS(sub_gateway_process, "Sub-Gateway Process");
AUTOSTART_PROCESSES(&sub_gateway_process);

static bool is_registered = false;
static linkaddr_t gateway_addr = {{0}};
static RoutingTable routing_table;


void input_callback(const void *data, uint16_t len, const linkaddr_t *src, const linkaddr_t *dest) {

    // Call parse_json and get a struct with all data
    const char *received_data = (const char *)data;
    ParsedData parsed = parse_json(received_data);

    static linkaddr_t src_copy;
    linkaddr_t addr_to_remove;
    linkaddr_t addr_to_reset;

    char json_msg[MAX_JSON_LEN];
    char current_node_adr[20], dest_addr_str[20];
    snprintf(current_node_adr, sizeof(current_node_adr), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);

    // Process registration parent requests and values only if already registered
    if (is_registered) {

        // Verify if the destination address matches the address of this node
        if (strncmp(parsed.dest_addr_str, current_node_adr, strlen(current_node_adr)) == 0 || strncmp(parsed.dest_addr_str, "00:00", strlen(current_node_adr)) == 0) {

            switch (parsed.message_type) {

                // Type 5 - Parent search request received
                case 5:
                    handle_parent_search(src, "SG");
                    break;

                // Type 9 - Irrigation system response
                case 9:
                    // We forward it to the gateway
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0],
                                gateway_addr.u8[1]);
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 9, parsed.src_addr_str, dest_addr_str, "SG", parsed.value);

                    send_unicast(&gateway_addr, json_msg);

                // Type 10 - Parent status (In sub-gateway, used only for the mobile terminal)
                case 10:
                    if (parsed.value == 0){
                        string_to_linkaddr(parsed.src_addr_str, &addr_to_reset);
                        handle_parent_alive_check(src, "SG");
                        
                        // We reset the timer of src in the routing table
                        reset_routing_entry_timer(&routing_table, &addr_to_reset);
                        display_routing_table(&routing_table);

                        //Type 17 - Tell parent to reset timer of src
                        char json_msg[MAX_JSON_LEN];
                        char dest_addr_str[20];
                        snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]); // Format destination address as string
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 17, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                        send_unicast(&gateway_addr, json_msg);
                    }
                    break;                    

                // Type 11 - Command from Server
                case 11:
                    // Send LIGHT ON command to all light bulbs
                    if(parsed.value == 0){
                        LOG_INFO("Commanding light bulbs to turn on the light\n");
                        RoutingEntry lb_entries[MAX_LIGHT_BULBS];
                        int num_lb_entries = get_entries(&routing_table, lb_entries,MAX_LIGHT_BULBS, "LB");
                        if(num_lb_entries > 0){
                            send_multicast(lb_entries, num_lb_entries, "SG", 11, 0);
                        }
                    }
                    // Send IRRIGATION ON command to all irrigation devices
                    else if(parsed.value == 1){
                        RoutingEntry ir_entries[MAX_IRRIGATION];
                        int num_ir_entries = get_entries(&routing_table, ir_entries, MAX_IRRIGATION, "IR");
                        if(num_ir_entries >0){
                            LOG_INFO("Commanding irrigation to turn on\n");
                            send_multicast(ir_entries, num_ir_entries, "SG", 11, 1);
                        }                             
                    }
                    break;

                // Type 12 - Selected as parent by child
                case 12:
                    linkaddr_copy(&src_copy, src);
                    LOG_INFO("Selected as parent by: %s\n", parsed.node_type);
                    // Type 15 - Update parent routing table
                    char json_msg[MAX_JSON_LEN];
                    char src_addr[20], dest_addr_str[20];
                    snprintf(src_addr, sizeof(src_addr), "%02x:%02x", src -> u8[0], src -> u8[1]);
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]); // Format destination address as string
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 15, src_addr, dest_addr_str, parsed.node_type, parsed.value);
                    send_unicast(&gateway_addr, json_msg);
                    // Update routing table
                    add_to_routing_table(&routing_table, &src_copy, parsed.node_type, &linkaddr_null);
                    break;
                // Type 13 - Mobile terminal checking
                case 13:{
                    // Send message to light sensors
                    RoutingEntry ls_entries[MAX_LIGHT_SENSORS];
                    int num_ls_entries = get_entries(&routing_table, ls_entries,MAX_LIGHT_SENSORS, "LS");
                    send_multicast(ls_entries,num_ls_entries, "MT", 13, parsed.value);
                    break;
                }
                // Type 14 - Answer for mobile terminal checking
                case 14:
                    // Forward received data to specific mobile terminals
                    LOG_INFO("Sending back to MT");
                    RoutingEntry mt_entries[MAX_MOBILE_TERMINALS];
                    int num_mt_entries = get_entries(&routing_table, mt_entries,MAX_MOBILE_TERMINALS, "MT");
                    send_multicast(mt_entries, num_mt_entries,"LS", 14, parsed.value);
                    break;
                // Type 15 - Update routing table
                case 15:
                    // We tell the parent to update his routing table
                    linkaddr_copy(&src_copy, src);
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]); // Format destination address as string
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 15, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                    send_unicast(&gateway_addr, json_msg);
                    linkaddr_t src_addr_;
                    string_to_linkaddr(parsed.src_addr_str, &src_addr_);

                    // Update routing table
                    add_to_routing_table(&routing_table, &src_addr_, parsed.node_type,&src_copy);
                    break;
                
                // Type 16 - Remove src address from routing table
                case 16:
                    string_to_linkaddr(parsed.src_addr_str, &addr_to_remove);

                    // We remove src address from routing table
                    for(int i=0; i < routing_table.num_entries; i++){
                        if(linkaddr_cmp(&addr_to_remove, &routing_table.entries[i].node_address) && linkaddr_cmp(src, &routing_table.entries[i].first_child)){
                            remove_from_routing_table(&routing_table, i);
                        }
                    }

                    // We tell the parent to do the same
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]); // Format destination address as string
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 16, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                    send_unicast(&gateway_addr, json_msg);
                    break;
                
                // Type 17 - Reset timer of specified address
                case 17:
                    string_to_linkaddr(parsed.src_addr_str, &addr_to_reset);
                    LOG_INFO("Resetting address: %s\n", parsed.src_addr_str);
                    reset_routing_entry_timer(&routing_table, &addr_to_reset);
                    // We tell the parent to do the same;
                    snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]); // Format destination address as string
                    memset(json_msg, 0, sizeof(json_msg));
                    create_json_message(json_msg, 17, parsed.src_addr_str, dest_addr_str, parsed.node_type, parsed.value);
                    send_unicast(&gateway_addr, json_msg);
                    break;
            }

        } else {
            // If the destination address does not math the address of this node, then it has to be transferred to the parent
            LOG_INFO("Addresses do not match - Transfer the message to the parent\n");
            LOG_INFO("Data received: %.*s, Length: %d\n", len, (char *)data, len);

            memset(json_msg, 0, sizeof(json_msg));
            create_json_message(json_msg, parsed.message_type, parsed.src_addr_str, parsed.dest_addr_str, parsed.node_type, parsed.value);

            // In this case, the parent is the main gateway
            send_unicast(&gateway_addr, json_msg);
        }

    } else {
        // Not yet connected to the gateway

        // Type 1 - Broadcasting signal from gateway received
        if (parsed.message_type == 1) {
            LOG_INFO("Received registration request from the Gateway\n");

            // Reply with the acknowledgement message
            LOG_INFO("Sending acknowledgment to the Gateway\n");

            // Create the JSON message of type 2 - Acknowledgment for gateway registration
            snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", src->u8[0], src->u8[1]); // Format destination address as string
            memset(json_msg, 0, sizeof(json_msg));
            create_json_message(json_msg, 2, current_node_adr, dest_addr_str, "SG", 0);

            linkaddr_copy(&gateway_addr, src);

            // Send directly back to the source address
            send_unicast(src, json_msg);

            // Mark as registered and set the gateway address for later
            is_registered = true;

        }
    }

}

PROCESS_THREAD(sub_gateway_process, ev, data) {
    static struct etimer broadcast_timer;

    PROCESS_BEGIN();

    nullnet_set_input_callback(input_callback);

    etimer_set(&broadcast_timer, BROADCAST_INTERVAL);
    while(1) {

        PROCESS_WAIT_EVENT_UNTIL(etimer_expired(&broadcast_timer));


        char json_msg[MAX_JSON_LEN];
        char src_addr_str[20], dest_addr_str[20];

        snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
        snprintf(dest_addr_str, sizeof(linkaddr_null), "%02x:%02x", linkaddr_null.u8[0], linkaddr_null.u8[1]);

        // Message type 4 for broadcasting sub-gateway presence
        memset(json_msg, 0, sizeof(json_msg));
        create_json_message(json_msg, 4, src_addr_str, dest_addr_str, "SG", 0);

        // Set the buffer for broadcasting
        send_broadcast(json_msg);

        // Verify that all direct childs are alive
        check_and_remove_dead_routing_entries(&routing_table, &gateway_addr, "SG", 0);

        if(is_registered){
            // Message type 17 for parent to know this node is alive
            memset(json_msg, 0, sizeof(json_msg));
            snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", gateway_addr.u8[0], gateway_addr.u8[1]);
            create_json_message(json_msg, 17, src_addr_str, dest_addr_str, "SG", 0);
            send_unicast(&gateway_addr, json_msg);
        }
        etimer_reset(&broadcast_timer);

    }

    PROCESS_END();
}
