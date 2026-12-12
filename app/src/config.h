/* Everything that names a place outside the app. Change the domain here and nowhere else. */
#pragma once

#ifndef HUB_VERSION
#define HUB_VERSION "dev"
#endif

#define HUB_URL "https://psvita-ua-hub.bolgar-maxym.workers.dev"
#define HUB_USER_AGENT "PSVitaUAHub/" HUB_VERSION
#define HUB_CA_FILE "app0:cacert.pem"
#define HUB_TELEGRAM "t.me/side_quest_ua"

#define HUB_DATA_DIR "ux0:data/uahub"
/* For testing against a Worker on a computer: one line, a base URL. Absent on users' consoles. */
#define HUB_SERVER_OVERRIDE HUB_DATA_DIR "/server.txt"
