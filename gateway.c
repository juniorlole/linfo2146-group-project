#include "contiki.h"
#include "net/netstack.h"
#include "net/nullnet/nullnet.h"
#include "sys/log.h"
#include <string.h>
#include "linkaddr.h"
#include "dev/serial-line.h"
#include "cpu/msp430/dev/uart0.h"
#include "utils.h"

#define LOG_MODULE "Gateway"
#define LOG_LEVEL LOG_LEVEL_INFO
#define BROADCAST_INTERVAL (10 * CLOCK_SECOND)  // Broadcast info every 10 seconds
#define MAX_SUB_GATEWAYS 10  // Maximal number of sub-gateways

PROCESS(gateway_process, "Gateway Process");
PROCESS(test_serial, "Serial line test process");
AUTOSTART_PROCESSES(&gateway_process, &test_serial);

// Structure to store the sub-gateways (and keep count of them)
static linkaddr_t sub_gateway_addresses[MAX_SUB_GATEWAYS];
static int num_sub_gateways = 0;
RoutingTable routing_table;


static struct etimer et_register;

void input_callback(const void *data, uint16_t len, const linkaddr_t *src, const linkaddr_t *dest) {

    const char *received_data = (const char *)data;


    // Verify if not empty message
    if (len > 0) {
        // Call parse_json and get a struct with all data
        ParsedData parsed = parse_json(received_data);

        // Type 2 - acknowledged by the sub_gateway, register it
        if (parsed.message_type == 2 && strcmp(parsed.node_type, "SG") == 0) {

            char src_addr_first_byte[3]; // Two characters + null terminator
            snprintf(src_addr_first_byte, sizeof(src_addr_first_byte), "%02x", src->u8[0]);

            // Verify if the source address matches the src_addr field from the message
            if (strncmp(parsed.src_addr_str, src_addr_first_byte, 2) == 0) {

                // Check if the sub-gateway is already registered
                bool already_registered = false;
                for (int i = 0; i < num_sub_gateways; i++) {
                    if (linkaddr_cmp(src, &sub_gateway_addresses[i])) {
                        already_registered = true;
                        break;
                    }
                }


                if (!already_registered) {
                    // Register a new sub-gateway
                    linkaddr_copy(&sub_gateway_addresses[num_sub_gateways++], src);
                    add_to_routing_table(&routing_table, src, parsed.node_type, &linkaddr_null);
                    LOG_INFO("New sub-gateway registered: ");
                    LOG_INFO_LLADDR(src);
                    LOG_INFO_("\n");
                } else {
                    LOG_INFO("Sub-gateway already registered: ");
                    LOG_INFO_LLADDR(src);
                    LOG_INFO_("\n");
                }
            } else {
                LOG_INFO("Addresses do not match - do nothing\n");
            }
        } else if (parsed.message_type == 3 && strcmp(parsed.node_type, "LS") == 0){
            // Type 3 - Sending new light sensor data
            char src_addr_first_byte[3]; // Two characters + null terminator
            snprintf(src_addr_first_byte, sizeof(src_addr_first_byte), "%02x", src->u8[0]);

            char json_msg[MAX_JSON_LEN];
            char src_addr_str[20];
            snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", src->u8[0], src->u8[1]); // Format destination address as string
            memset(json_msg, 0, sizeof(json_msg));
            create_json_message(json_msg, 3, src_addr_str, "Server", "GW", parsed.value);

            // We forward the message to the server
            LOG_INFO("Received light level: %s from ", received_data);
            LOG_INFO_LLADDR(src);
            LOG_INFO_("\n");
            printf("%s\n", json_msg);

        }else if(parsed.message_type == 9){
            // Type 9 - Irrigation system response
            char json_msg[MAX_JSON_LEN];       
            memset(json_msg, 0, sizeof(json_msg));
            create_json_message(json_msg, 9, parsed.src_addr_str, "Server", "GW", parsed.value);

            // We forward the message to the server
            LOG_INFO("Received irrigation message\n");
            printf("%s\n", json_msg);


        }else if(parsed.message_type == 15){
            // Type 15 - Update routing table
            linkaddr_t src_addr;
            string_to_linkaddr(parsed.src_addr_str, &src_addr);
            add_to_routing_table(&routing_table, &src_addr, parsed.node_type, src);
        }else if(parsed.message_type == 16){
            // Type 16 - Remove from routing table
            linkaddr_t addr_to_remove;

            string_to_linkaddr(parsed.src_addr_str, &addr_to_remove);

            // We remove from routing table
            for(int i=0; i < routing_table.num_entries; i++){
                if(linkaddr_cmp(&addr_to_remove, &routing_table.entries[i].node_address) && linkaddr_cmp(src, &routing_table.entries[i].first_child)){
                    remove_from_routing_table(&routing_table, i);
                }
            }
        // Type 17 - Reset timer of specified address
        }else if(parsed.message_type==17){
            linkaddr_t addr_to_reset;
            string_to_linkaddr(parsed.src_addr_str, &addr_to_reset);
            reset_routing_entry_timer(&routing_table, &addr_to_reset);
        }


    }
}


PROCESS_THREAD(gateway_process, ev, data) {

    PROCESS_BEGIN();

    nullnet_set_input_callback(input_callback);

    etimer_set(&et_register, BROADCAST_INTERVAL);

    while(1) {
        PROCESS_WAIT_EVENT_UNTIL(etimer_expired(&et_register));

        // Broadcasting request for sub-gateway registration
        LOG_INFO("Broadcasting request for sub-gateway registration\n");

        char json_msg[MAX_JSON_LEN];
        char src_addr_str[20], dest_addr_str[20];

        snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
        snprintf(dest_addr_str, sizeof(linkaddr_null), "%02x:%02x", linkaddr_null.u8[0], linkaddr_null.u8[1]);

        // Message type 1 for broadcasting gateway presence
        memset(json_msg, 0, sizeof(json_msg));
        create_json_message(json_msg, 1, src_addr_str, dest_addr_str, "GW", 0);
        send_broadcast(json_msg); // Broadcast to all nodes

        etimer_reset(&et_register);
    }

    PROCESS_END();
}


/*---------------------------------------------------------------------------*/

PROCESS_THREAD(test_serial, ev, data) {

    PROCESS_BEGIN();
    serial_line_init();
    uart0_set_input(serial_line_input_byte);

    printf("Starting process\n");
    while(1) {
        PROCESS_YIELD();
        if(ev==serial_line_event_message){
            const char *received_data = (const char *)data;
            if(strlen(received_data) > 0){
                ParsedData parsed = parse_json(received_data);
                // If light_on command
                if(parsed.value == 0){
                    // Send command to targeted sub-network
                    linkaddr_t dest_addr;
                    string_to_linkaddr(parsed.dest_addr_str, &dest_addr);
                    // If the gateway contains the address of the subgateway
                    if (contains_direct_child(&routing_table, &dest_addr)){
                        char json_msg[MAX_JSON_LEN];
                        char src_addr_str[20];

                        snprintf(src_addr_str, sizeof(src_addr_str), "%02x:%02x", linkaddr_node_addr.u8[0], linkaddr_node_addr.u8[1]);
                        // Message type 11 for server command forwarding
                        memset(json_msg, 0, sizeof(json_msg));
                        create_json_message(json_msg, 11, src_addr_str, parsed.dest_addr_str, "GW", parsed.value);                   
                        send_unicast(&dest_addr, json_msg);
                    }  
                }
                // If irrigation_on command
                else if(parsed.value == 1){
                    // Send command to all irrigation device
                    RoutingEntry sg_entries[MAX_LIGHT_BULBS];
                    int num_sg_entries = get_entries(&routing_table, sg_entries,MAX_SUB_GATEWAYS, "SG");
                    if(num_sg_entries>0){
                        send_multicast(sg_entries, num_sg_entries, "GW", 11, 1);
                    }
                }
            }
        }
    }

    PROCESS_END();
}
