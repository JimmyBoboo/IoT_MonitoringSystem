#include "web_server.h"

#include "wifi_link.h"

void web_server_start() {
    wifi_link_init();
    // TODO: HTTP server, JSON poll endpoint, and PIN check before temp_max changes.
}
