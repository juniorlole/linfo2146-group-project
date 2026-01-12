#include "utils.h"
#include "contiki.h"
#include "lib/random.h"
#include "sys/clock.h"


#define LOG_MODULE "Util"
#define LOG_LEVEL LOG_LEVEL_INFO


// Generate a random value between a and b
int generate_random_value(int a, int b) {
    // Initialize the random number generator
    // Here, we use clock_seconds() to provide a changing seed.
    random_init(clock_seconds());
    return (random_rand() % (b - a + 1)) + a;
}


// UNICAST - Function to send a message to a single address
void send_unicast(const linkaddr_t *dest, const char *json_msg) {
    nullnet_buf = (uint8_t *) json_msg;
    nullnet_len = strlen(json_msg);

    // We copy the dest address because its being cleaned by packetbuf_clear() and packetbuf_copyfrom(json_msg, strlen(json_msg))
    static linkaddr_t dest_copy;
    linkaddr_copy(&dest_copy, dest);
    packetbuf_clear();
    packetbuf_copyfrom(json_msg, strlen(json_msg));
    dest = &dest_copy;
    packetbuf_set_addr(PACKETBUF_ADDR_RECEIVER, dest);
    NETSTACK_NETWORK.output(dest);
}


// BROADCAST - Function to send a message to all nodes
void send_broadcast(char *json_msg) {
    // Set the buffer for broadcasting
    nullnet_buf = (uint8_t *) json_msg;
    nullnet_len = strlen(json_msg);
    NETSTACK_NETWORK.output(NULL);
}


// MULTICAST - Function to send a message to a list of nodes (entries)
void send_multicast(RoutingEntry entries[], int num_entries, char *node_type, int message_type, int value) {
    // For each entry
    for (int i = 0; i < num_entries; i++) {
        char json_msg[MAX_JSON_LEN];
        char current_node_adr[20], dest_addr_str[20];
        snprintf(current_node_adr, sizeof(current_node_adr), "%02x:%02x", linkaddr_node_addr.u8[0],
                 linkaddr_node_addr.u8[1]);

        // Determine destination address
        if (linkaddr_cmp(&entries[i].first_child, &linkaddr_null)) {
            snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", entries[i].node_address.u8[0],
                     entries[i].node_address.u8[1]); // Use node address if first_child is null
        } else {
            snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", entries[i].first_child.u8[0],
                     entries[i].first_child.u8[1]); // Use first_child if it's not null
        }

        // Prepare JSON message
        memset(json_msg, 0, sizeof(json_msg));
        create_json_message(json_msg, message_type, current_node_adr, dest_addr_str, node_type, value);

        // Determine the target address
        linkaddr_t *target_addr = linkaddr_cmp(&entries[i].first_child, &linkaddr_null) ? &entries[i].node_address
                                                                                        : &entries[i].first_child;

        // Send the message
        send_unicast(target_addr, json_msg);
    }
}


// Function to create a unified JSON message
void
create_json_message(char *buffer, int message_type, const char *src_addr, const char *dest_addr, const char *node_type,
                    int value) {
    snprintf(buffer, MAX_JSON_LEN,
             "{\"message_type\": %d, \"src_addr\": \"%s\", \"dest_addr\": \"%s\", \"node_type\": \"%s\", \"value\": %d}",
             message_type, src_addr, dest_addr, node_type, value);
}


// Helper function to extract substring between two pointers (exclusive)
void extract_substring(char *dest, char *start, char *end, int max_len) {
    int len = end - start;
    if (len < 0 || len >= max_len) len = max_len - 1;
    strncpy(dest, start, len);
    dest[len] = '\0'; // Ensure null-termination
}


// Function to parse the JSON string message. Returns a struct of format ParsedData with the parsed data.
ParsedData parse_json(const char *json_string) {
    ParsedData data;
    memset(&data, 0, sizeof(data));

    char *start, *end;

    // Find "message_type"
    start = strstr(json_string, "\"message_type\":");
    if (start) {
        start += strlen("\"message_type\":");
        data.message_type = atoi(start);
    }

    // Find "src_addr"
    start = strstr(json_string, "\"src_addr\": \"");
    if (start) {
        start += strlen("\"src_addr\": \"");
        end = strchr(start, '\"');
        if (end) {
            int len = end - start;
            if (len < sizeof(data.src_addr_str)) {
                strncpy(data.src_addr_str, start, len);
                data.src_addr_str[len] = '\0';  // Ensure null termination
            }
        }
    }

    // Find "dest_addr"
    start = strstr(json_string, "\"dest_addr\": \"");
    if (start) {
        start += strlen("\"dest_addr\": \"");
        end = strchr(start, '\"');
        if (end) {
            int len = end - start;
            if (len < sizeof(data.dest_addr_str)) {
                strncpy(data.dest_addr_str, start, len);
                data.dest_addr_str[len] = '\0';  // Ensure null termination
            }
        }
    }

    // Find "node_type"
    start = strstr(json_string, "\"node_type\": \"");
    if (start) {
        start += strlen("\"node_type\": \"");
        end = strchr(start, '\"');
        if (end) {
            int len = end - start;
            if (len < sizeof(data.node_type)) {
                strncpy(data.node_type, start, len);
                data.node_type[len] = '\0';  // Ensure null termination
            }
        }
    }

    // Find "value"
    start = strstr(json_string, "\"value\":");
    if (start) {
        start += strlen("\"value\":");
        data.value = atoi(start);
    }

    return data; // Return the filled struct
}


// Function to convert address to string format "00:00"
void linkaddr_to_str(const linkaddr_t *addr, char *str, size_t size) {
    if (size < LINKADDR_SIZE * 3) { // Each byte could use up to 2 chars in hex, plus 1 char for colon
        return; // Ensure there is enough space
    }

    for (int i = 0; i < LINKADDR_SIZE; i++) {
        if (i == LINKADDR_SIZE - 1) { // Last byte
            snprintf(str + 3 * i, size - 3 * i, "%02x", addr->u8[i]);
        } else {
            snprintf(str + 3 * i, size - 3 * i, "%02x:", addr->u8[i]);
        }
    }
}


// Function to convert address from string to linkaddr_t type
void string_to_linkaddr(const char *str, linkaddr_t *addr) {
    int i, j;
    if (str == NULL || addr == NULL) {
        return; // Null pointer guard
    }

    // Zero out the address structure first
    for (i = 0; i < LINKADDR_SIZE; i++) {
        addr->u8[i] = 0;
    }

    // Convert each hexadecimal character pair to a byte
    for (i = 0, j = 0; i < LINKADDR_SIZE * 3 - 1 && str[i] != '\0'; i += 3, j++) {
        // Convert two hexadecimal digits to one byte
        unsigned int byte = 0;
        if (str[i] >= '0' && str[i] <= '9')
            byte = (str[i] - '0') * 16;
        else if (str[i] >= 'a' && str[i] <= 'f')
            byte = (str[i] - 'a' + 10) * 16;
        else if (str[i] >= 'A' && str[i] <= 'F')
            byte = (str[i] - 'A' + 10) * 16;

        if (str[i + 1] >= '0' && str[i + 1] <= '9')
            byte += (str[i + 1] - '0');
        else if (str[i + 1] >= 'a' && str[i + 1] <= 'f')
            byte += (str[i + 1] - 'a' + 10);
        else if (str[i + 1] >= 'A' && str[i + 1] <= 'F')
            byte += (str[i + 1] - 'A' + 10);

        addr->u8[j] = (uint8_t) byte;
    }
}


// Parent selection function based on potential parents list
const char *select_parent(parent_candidate_t *candidates, int num_candidates, linkaddr_t *selected_parent,
                          const char *caller_type) {
    LOG_INFO("Selecting parent from %d candidates...\n", num_candidates);
    int best_sg_rssi = -128;    // Start with a very low RSSI for sub-gateways
    int best_rssi = -128;       // Start with a very low RSSI for all types
    int best_sg_index = -1;     // Index of the best sub-gateway
    int best_node_index = -1;   // Index of the best node overall

    // Loop through all parent candidates
    for (int i = 0; i < num_candidates; i++) {
        LOG_INFO("Candidate %d: Type %s, RSSI %d\n", i, candidates[i].type, candidates[i].rssi);

        if (strcmp(candidates[i].type, "SG") == 0) {
            if (candidates[i].rssi > best_sg_rssi) {
                best_sg_rssi = candidates[i].rssi;
                best_sg_index = i;
            }
        }
        if (candidates[i].rssi > best_rssi && strcmp(candidates[i].type, "MT") != 0) {
            best_rssi = candidates[i].rssi;
            best_node_index = i;
        }
    }

    // If the called is a mobile terminal, select directly from sub-gateways
    if (strcmp(caller_type, "MT") == 0 && best_sg_index != -1) {
        linkaddr_copy(selected_parent, &candidates[best_sg_index].addr);
        LOG_INFO("MT selects SG directly: ");
        LOG_INFO_LLADDR(selected_parent);
        LOG_INFO_(" with RSSI: %d\n", candidates[best_sg_index].rssi);
        return candidates[best_sg_index].type;
    }

    // For other node types, first select the closest SG. If none, select the closest node
    if (best_sg_index != -1) {
        linkaddr_copy(selected_parent, &candidates[best_sg_index].addr);
        LOG_INFO("Selected sub-gateway parent: ");
        LOG_INFO_LLADDR(selected_parent); // Return parent type
        LOG_INFO_(" with RSSI: %d\n", candidates[best_sg_index].rssi);
        return candidates[best_sg_index].type;
    } else if (best_node_index != -1) {
        // If there are no SG in the list, select another node
        linkaddr_copy(selected_parent, &candidates[best_node_index].addr);
        LOG_INFO("Selected node parent: ");
        LOG_INFO_LLADDR(selected_parent);
        LOG_INFO_(" with RSSI: %d\n", candidates[best_node_index].rssi);
        return candidates[best_node_index].type; // Return parent type
    } else {
        LOG_INFO("No suitable parent node found.\n");
        return NULL;
    }
}


// Verify if a parent is already in the list of potential parents
int find_parent_candidate(const linkaddr_t *addr, const parent_candidate_t *candidates, int num_candidates) {
    for (int i = 0; i < num_candidates; i++) {
        if (linkaddr_cmp(&candidates[i].addr, addr)) {
            // LOG_INFO("Parent already in table: ");
            // LOG_INFO_LLADDR(addr);
            // LOG_INFO_("\n");
            return i;  // Return index if found
        }
    }
    return -1;  // Return -1 if not found
}


// Format the address to "XX:XX"
void format_addr(char *buf, size_t buf_size, const uint8_t *addr) {
    char *ptr = buf;
    snprintf(ptr, buf_size, "%02x:%02x", addr[0], addr[1]);
}


// Function to send a parent search message
void handle_parent_search(const linkaddr_t *src, const char *node_type) {
    char json_msg[MAX_JSON_LEN], node_adr[20], dest_addr_str[20];
    format_addr(node_adr, sizeof(node_adr), linkaddr_node_addr.u8);
    format_addr(dest_addr_str, sizeof(dest_addr_str), src->u8);
    create_json_message(json_msg, 6, node_adr, dest_addr_str, node_type, 0);
    send_unicast(src, json_msg);
}


// Add a parent candidate to the list of potential parents
void add_parent_candidate(const linkaddr_t *src, const char *node_type, int rssi, parent_candidate_t *candidates,
                          int *parent_count) {
    linkaddr_copy(&candidates[*parent_count].addr, src);
    strcpy(candidates[*parent_count].type, node_type);
    candidates[*parent_count].rssi = rssi;
    (*parent_count)++;
    LOG_INFO("New parent added: Type %s, RSSI %d\n", node_type, rssi);
}


// Replying to a parent alive check by sending back a parent ACK
void handle_parent_alive_check(const linkaddr_t *src, const char *node_type) {
    char json_msg[MAX_JSON_LEN];
    char current_node_adr[20], dest_addr_str[20];

    format_addr(current_node_adr, sizeof(current_node_adr), linkaddr_node_addr.u8);
    format_addr(dest_addr_str, sizeof(dest_addr_str), src->u8);
    create_json_message(json_msg, 10, current_node_adr, dest_addr_str, node_type, 1);

    // Send the message directly back to the source address
    send_unicast(src, json_msg);

    // LOG_INFO("Parent ACK - alive\n");
}


// Function to update addresses of children
void update_child_addresses(const linkaddr_t *src, const char *node_type, linkaddr_t *addresses, int count) {
    bool already_registered = false;
    for (int i = 0; i < count; i++) {
        if (linkaddr_cmp(src, &addresses[i])) {
            already_registered = true;
            break;
        }
    }
    if (!already_registered) {
        linkaddr_copy(&addresses[count++], src);
    }
}


// Update the routing table by adding a new node
void add_to_routing_table(RoutingTable *routing_table, const linkaddr_t *addr, const char *type,
                          const linkaddr_t *first_child) {
    int i;
    // Check if the entry already exists
    for (i = 0; i < routing_table->num_entries; i++) {
        if (linkaddr_cmp(&routing_table->entries[i].node_address, addr)) {
            // Entry exists, update this entry
            linkaddr_copy(&routing_table->entries[i].first_child, first_child);
            strncpy(routing_table->entries[i].node_type, type, sizeof(routing_table->entries[i].node_type) - 1);
            etimer_set(&routing_table->entries[i].timer, CHILD_TIMEOUT); // Reset timer
            LOG_INFO("Updated entry %d\n", i);
            return; // Exit the function after updating
        }
    }

    // No existing entry found, add a new entry if there's space
    if (routing_table->num_entries < MAX_CHILD_NODES) {
        linkaddr_copy(&routing_table->entries[routing_table->num_entries].node_address, addr);
        linkaddr_copy(&routing_table->entries[routing_table->num_entries].first_child, first_child);
        strncpy(routing_table->entries[routing_table->num_entries].node_type, type,
                sizeof(routing_table->entries[routing_table->num_entries].node_type) - 1);
        etimer_set(&routing_table->entries[routing_table->num_entries].timer, CHILD_TIMEOUT); // Start timer
        routing_table->num_entries++;
        LOG_INFO("Added new entry at index %d\n", routing_table->num_entries - 1);
    } else {
        LOG_INFO("Routing table is full. Cannot add new entry.\n");
    }
}


// If the node disappear remove it
void remove_from_routing_table(RoutingTable *routing_table, int index) {
    if (index >= 0 && index < routing_table->num_entries) {
        // Shift all entries after the index one position left
        memmove(&routing_table->entries[index], &routing_table->entries[index + 1],
                sizeof(RoutingEntry) * (routing_table->num_entries - index - 1));
        routing_table->num_entries--;  // Decrease the count of entries
        LOG_INFO("Removed routing entry at index %d, new total entries: %d\n", index, routing_table->num_entries);
    }
}


// Function to reset the keep-alive timer
void reset_routing_entry_timer(RoutingTable *routing_table, const linkaddr_t *addr) {
    for (int i = 0; i < routing_table->num_entries; i++) {
        if (linkaddr_cmp(&routing_table->entries[i].node_address, addr)) {
            //LOG_INFO("Resetting timer for node %02x:%02x\n", addr->u8[0], addr->u8[1]);
            etimer_set(&routing_table->entries[i].timer, CHILD_TIMEOUT);
            //LOG_INFO("Timer set for %d seconds.\n", (int) (CHILD_TIMEOUT / CLOCK_SECOND));
        }
    }
}

// Used to display the remaining time left in a timer
void print_etimer_remaining(struct etimer *et) {
    if (!etimer_expired(et)) {  // Changed to check if this specific timer expired
        clock_time_t now = clock_time();
        clock_time_t expiration = etimer_expiration_time(et);
        clock_time_t remaining = expiration > now ? expiration - now : 0;

        // Convert clock ticks to seconds, assuming CLOCK_SECOND is the number of ticks per second
        unsigned long remaining_seconds = remaining / CLOCK_SECOND;
        unsigned long remaining_milliseconds = (remaining % CLOCK_SECOND) * 1000 / CLOCK_SECOND;

        LOG_INFO("Timer has %lu seconds and %lu milliseconds remaining.\n", remaining_seconds, remaining_milliseconds);
    } else {
        LOG_INFO("Timer is not active or expired.\n");
    }
}


// Function to check and remove dead entries in the routing table
void check_and_remove_dead_routing_entries(RoutingTable *routing_table, linkaddr_t *parent_addr, char *node_type,
                                           int value) {
    for (int i = routing_table->num_entries - 1; i >= 0; i--) {
        if (etimer_expired(&routing_table->entries[i].timer)) {
            LOG_INFO("Routing entry for node %02x:%02x is considered dead and will be removed.\n",
                     routing_table->entries[i].node_address.u8[0],
                     routing_table->entries[i].node_address.u8[1]);
            // Tell parent to remove from his table
            char json_msg[MAX_JSON_LEN];
            char src_addr[20], dest_addr_str[20];
            snprintf(src_addr, sizeof(src_addr), "%02x:%02x", routing_table->entries[i].node_address.u8[0],
                     routing_table->entries[i].node_address.u8[1]);
            snprintf(dest_addr_str, sizeof(dest_addr_str), "%02x:%02x", parent_addr->u8[0],
                     parent_addr->u8[1]); // Format destination address as string
            memset(json_msg, 0, sizeof(json_msg));
            // Type 16 - Remove from route table
            create_json_message(json_msg, 16, src_addr, dest_addr_str, node_type, value);

            remove_from_routing_table(routing_table, i);

            send_unicast(parent_addr, json_msg);
        }
    }
}


// Function to display the routing table
void display_routing_table(RoutingTable *table) {
    for (int i = 0; i < table->num_entries; i++) {
        RoutingEntry entry = table->entries[i];

        // Calculate remaining time
        clock_time_t now = clock_time();
        clock_time_t expiration = etimer_expiration_time(&entry.timer);
        clock_time_t remaining = expiration > now ? expiration - now : 0;

        // Convert clock ticks to seconds and milliseconds
        unsigned long remaining_seconds = remaining / CLOCK_SECOND;
        unsigned long remaining_mseconds = (remaining % CLOCK_SECOND) * 1000 / CLOCK_SECOND;

        LOG_INFO("Entry %d: Node Address: %02x:%02x, Type: %s, First Child: %02x:%02x, Remaining Time: %lu s %lu ms\n",
                 i,
                 entry.node_address.u8[0], entry.node_address.u8[1],
                 entry.node_type,
                 entry.first_child.u8[0], entry.first_child.u8[1],
                 remaining_seconds, remaining_mseconds);
    }
}


// Function to check if linkaddr_t is linkaddr_null
int is_linkaddr_null(const linkaddr_t *addr) {
    const linkaddr_t null_addr = {{0}}; // Assuming linkaddr_t is initialized with zero for NULL
    return linkaddr_cmp(addr, &null_addr) ? 1 : 0;
}


// Function to check if a node with a specific address exists where first_child is linkaddr_null
int contains_direct_child(const RoutingTable *table, const linkaddr_t *node_address) {
    for (int i = 0; i < table->num_entries; i++) {
        if (linkaddr_cmp(&table->entries[i].node_address, node_address) &&
            is_linkaddr_null(&table->entries[i].first_child)) {
            return 1; // Found an entry with the specified node_address and first_child is linkaddr_null
        }
    }
    return 0; // No such entry found
}


// Function to get all entries with the node type "LB"
int get_entries(const RoutingTable *table, RoutingEntry entries[], int max_entries, char *node_type) {
    int count = 0;
    for (int i = 0; i < table->num_entries && count < max_entries; i++) {
        if (strcmp(table->entries[i].node_type, node_type) == 0) {
            entries[count++] = table->entries[i];
        }
    }
    return count; // Returns the number of LB entries filled in the array
}


// Function to get the current light level as an integer between 0 and 100
int get_light_level(int speed) {
    clock_time_t now = clock_time();
    float time_in_seconds = now / (float) CLOCK_SECOND;
    float time_in_hours = fmod(time_in_seconds / 3600.0, 24.0); // Looping back after 24 hours

    // Normalize between 0 and 100
    float light_intensity = 50 * (sin((time_in_hours - 6) * M_PI * speed) + 1);

    return (int) (light_intensity + 0.5); // Round to the nearest integer
}


// Function used to change the value instead of having a random one as the light sensor readout
int oscillatingValue(int increment) {
    static int value = 0;         // Current value, initialized only once.
    static int incrementing = 1;  // Direction of increment: 1 for up, 0 for down.

    if (incrementing) {
        if (value < 100) {
            value += increment;  // Increment the value
        } else {
            incrementing = 0;  // Change direction to decrementing
            value -= increment;
        }
    } else {
        if (value > 0) {
            value -= increment;  // Decrement the value
        } else {
            incrementing = 1;  // Change direction to incrementing
            value += increment;
        }
    }

    return value;
}
