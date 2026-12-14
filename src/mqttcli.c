/* HFeasy

Copyright (c) 2019 Luis Alves

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "hfeasy.h"
#include "mqttlib.h"
#include <stdarg.h>

#define MAX(a,b) (((a)>(b))?(a):(b))

#define MQTT_TX_BUF_SIZE   2048
#define MQTT_RX_BUF_SIZE   2048

#define MQTT_SYNC_DELAY    200 /* ms */
#define MQTT_PING_PERIOD   30  /* sec */
#define MQTT_PING_COUNT	   (MQTT_PING_PERIOD * (1000 / MQTT_SYNC_DELAY))
#define MQTT_STATUS_PERIOD 60  /* sec */
#define MQTT_STATUS_COUNT	 (MQTT_STATUS_PERIOD * (1000 / MQTT_SYNC_DELAY))

#define MQTT_MAX_TOPIC_LEN  100
#define MQTT_MAX_MSG_LEN    100

#define MQTTCLI_THREAD_STACK_SIZE	(1024 + 256)

const char *mqtt_discovery_switch = "{\"name\":\"%s\",\"obj_id\":\"%s\",\"unique_id\":\"%s\","\
		"\"cmd_t\": \"%s\", \"stat_t\": \"%s\", "\
		"\"avty_t\": \"%s\", \"pl_avail\": \"Online\", \"pl_not_avail\": \"Offline\","\
		"\"pl_on\": \"%s\", \"pl_off\": \"%s\","\
		"\"dev\": {\"name\":\"HFeasy\",\"sw\":\"v%d.%d\",\"mdl\":\"mod%d\",\"identifiers\":[\"%s\"],\"cu\":\"http://%s/\"}}";

const char *mqtt_discovery_dimmer = "{\"name\":\"%s\",\"obj_id\":\"%s\",\"unique_id\":\"%s\", "\
		"\"cmd_t\":\"%s\",\"stat_t\":\"%s\","\
		"\"bri_cmd_t\": \"%s\", \"bri_stat_t\": \"%s\", \"bri_scl\": \"%d\", "\
		"\"avty_t\": \"%s\", \"pl_avail\": \"Online\", \"pl_not_avail\": \"Offline\", "\
		"\"pl_on\": \"%s\", \"pl_off\":\"%s\","\
		"\"dev\": {\"name\":\"HFeasy\",\"sw\":\"v%d.%d\",\"mdl\":\"mod%d\",\"identifiers\":[\"%s\"],\"cu\":\"http://%s/\"}}";

enum {
	MQTTCLI_STATE_IDLE = 0,
	MQTTCLI_STATE_INIT,
	MQTTCLI_STATE_CONNECT,
	MQTTCLI_STATE_RUN,
	MQTTCLI_STATE_DISCONNECT,
	MQTTCLI_STATE_FREERX,
	MQTTCLI_STATE_FREETX,
	MQTTCLI_STATE_RESET
};

static struct mqtt_client mqttcli;

int USER_FUNC mqttcli_get_qos(void)
{
	struct hfeasy_state *state = config_get_state();
	int qos = state->cfg.mqtt_qos;

	switch (state->cfg.mqtt_qos) {
		default:
		case 0:
			qos = MQTT_PUBLISH_QOS_0;
			break;
		case 1:
			qos = MQTT_PUBLISH_QOS_1;
			break;
		case 2:
			qos = MQTT_PUBLISH_QOS_2;
			break;
	}
	return qos;
}


int USER_FUNC mqttcli_strsub(char *str, const char *what, char *with)
{
	char *tmp, *p, i;
	p = strstr(str, what);
	if (p == NULL)
		return -1;

	tmp = hfeasy_malloc(strlen(str) + strlen(with) + 1);
	if (tmp == NULL) {
		log_printf(LOG_ERROR, "mqttcli", "tmp@mqttcli_strsub malloc failed");
		return -1;
	}

	i = p-str;
	memcpy(tmp, str, i);
	strcpy(tmp + i, with);
	strcpy(tmp + i + strlen(with), str + i + strlen(what));
	strcpy(str, tmp);
	hfeasy_free(tmp);
	return 0;
}

void USER_FUNC mqttcli_get_topic(char *topic, char *prefix, char *sufix)
{
	size_t topic_len;
	const char *prefix_exp = "%prefix%";
	const char *topic_exp = "%topic%";

	struct hfeasy_state *state = config_get_state();

	topic_len = strlen(state->cfg.mqtt_full_topic) - \
		strlen(prefix_exp) - strlen(topic_exp) + strlen(sufix) + \
		MAX(strlen(state->cfg.mqtt_topic), strlen(topic_exp)) + MAX(strlen(prefix), strlen(prefix_exp)) + 1;

	if (topic_len > MQTT_MAX_TOPIC_LEN) {
		log_printf(LOG_ERROR, "mqttcli", "mqttcli_get_topic topic too long (%d)!!!", topic_len);
		return;
	}

	/* get full topic */
	strcpy(topic, state->cfg.mqtt_full_topic);
	
	/* replace %prefix% */
	mqttcli_strsub(topic, prefix_exp, prefix);
	
	/* replace %topic% */
	mqttcli_strsub(topic, topic_exp, state->cfg.mqtt_topic);
	
	/* add suffix */
	strcat(topic, sufix);
	return;
}


void publish_callback(void** unused, struct mqtt_response_publish *published) 
{
	struct hfeasy_state *state = config_get_state();
	struct hfeasy_config *cfg = &state->cfg;

	char *tmp;
	char *topic_name;
	char *msg;
	char *topic;

	tmp = hfeasy_malloc(published->topic_name_size + 1 + \
						published->application_message_size + 1 + \
						MQTT_MAX_TOPIC_LEN);
	if (tmp == NULL) {
		log_printf(LOG_ERROR, "mqttcli", "tmp@publish_callback malloc failed");
		return;
	}

	topic_name = tmp;
	msg = topic_name + published->topic_name_size + 1;
	topic = msg + published->application_message_size + 1;

	memcpy(topic_name, published->topic_name, published->topic_name_size);
	topic_name[published->topic_name_size] = '\0';
	memcpy(msg, published->application_message, published->application_message_size);
	msg[published->application_message_size] = '\0';
	log_printf(LOG_DEBUG, "mqttcli", "received message on topic '%s': %s", topic_name, msg);
	
	/* dimmer is setup */
	if (state->func_state & FUNC_DIMMER) {
		mqttcli_get_topic(topic, "cmnd", "dimmer");
		if (topic != NULL && strcmp(topic_name, topic) == 0) {
			leds_ctrl_if(LED_CONFIG_MQTT, "n1f", NULL); /* got data = 1 blink */

			int lvl = atoi(msg);
			dimmer_set(lvl, RELAY_SRC_MQTT);
		}

		mqttcli_get_topic(topic, "cmnd", "POWER");
		if (topic != NULL && strcmp(topic_name, topic) == 0) {
			leds_ctrl_if(LED_CONFIG_MQTT, "n1f", NULL); /* got data = 1 blink */
			
			/* set dimmer on/off */
			if (strcmp(cfg->mqtt_on_value, msg) == 0) {
				dimmer_set(DIMMER_ON, RELAY_SRC_MQTT);
			} else if (strcmp(cfg->mqtt_off_value, msg) == 0) {
				dimmer_set(DIMMER_OFF, RELAY_SRC_MQTT);
			}
		}
	}

	/* relay is setup */
	if (state->func_state & FUNC_RELAY) {
		mqttcli_get_topic(topic, "cmnd", "POWER");
		if (topic != NULL && strcmp(topic_name, topic) == 0) {
			leds_ctrl_if(LED_CONFIG_MQTT, "n1f", NULL); /* got data = 1 blink */

			if (strcmp(cfg->mqtt_on_value, msg) == 0) {
				relay_set(RELAY_ON, RELAY_SRC_MQTT);
			} else if (strcmp(cfg->mqtt_off_value, msg) == 0) {
				relay_set(RELAY_OFF, RELAY_SRC_MQTT);
			}
		}
	}
	
	/* leds */
	if ((state->func_state & FUNC_LED1) && 
			(state->cfg.led[0] == LED_CONFIG_TOPIC)) {
		mqttcli_get_topic(topic, "cmnd", "led1");
		if (topic != NULL && strcmp(topic_name, topic) == 0) {
			if (strcmp(cfg->mqtt_on_value, msg) == 0) {
				led_ctrl(0, "n");
			} else if (strcmp(cfg->mqtt_off_value, msg) == 0) {
				led_ctrl(0, "f");
			}
		}
	}
	if ((state->func_state & FUNC_LED2) && 
			(state->cfg.led[1] == LED_CONFIG_TOPIC)) {
		mqttcli_get_topic(topic, "cmnd", "led2");
		if (topic != NULL && strcmp(topic_name, topic) == 0) {
			if (strcmp(cfg->mqtt_on_value, msg) == 0) {
				led_ctrl(1, "n");
			} else if (strcmp(cfg->mqtt_off_value, msg) == 0) {
				led_ctrl(1, "f");
			}
		}
	}
	hfeasy_free(tmp);
}


int USER_FUNC mqttcli_connect(void)
{
	struct hfeasy_state *state = config_get_state();
	struct sockaddr_in addr;
	ip_addr_t server_addr;
	int fd, tmp;
	
	/* try ip */
	if (inet_aton(state->cfg.mqtt_server_hostname, &server_addr) == 0) {
		/* try dns */
		if (hfnet_gethostbyname(state->cfg.mqtt_server_hostname, &server_addr) != HF_SUCCESS) {
			log_printf(LOG_ERROR, "mqttcli", "failed to resolve hostname %s", state->cfg.mqtt_server_hostname);
			return -1;
		}
	}
	
	memset((char*)&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(state->cfg.mqtt_server_port);
	addr.sin_addr.s_addr = server_addr.addr;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return fd;
	
	tmp = 1;
	if (setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &tmp, sizeof(tmp)) < 0)
		log_printf(LOG_DEBUG, "mqttcli", "set SO_KEEPALIVE fail");

	tmp = 60;
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &tmp, sizeof(tmp)) < 0)
		log_printf(LOG_DEBUG, "mqttcli", "set TCP_KEEPIDLE fail");

	tmp = 6;
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &tmp, sizeof(tmp)) < 0)
		log_printf(LOG_DEBUG, "mqttcli", "set TCP_KEEPINTVL fail");

	tmp = 5;
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &tmp, sizeof(tmp)) < 0)
		log_printf(LOG_DEBUG, "mqttcli", "set TCP_KEEPCNT fail");

	if (connect(fd, (struct sockaddr *) &addr, sizeof(addr)) < 0) {
		log_printf(LOG_DEBUG, "mqttcli", "failed to connect to %s:%d", state->cfg.mqtt_server_hostname, state->cfg.mqtt_server_port);
		close(fd);
		return -1;
	}

	/* set non-blocking */
	tmp = 1;
	ioctlsocket(fd, FIONBIO, &tmp);

	return fd;
}

static void USER_FUNC mqttcli_send_autodiscovery(void)
{
	struct hfeasy_state *state = config_get_state();
	char *msg, *topic;
	char *cmnd_t, *stat_t, *avail_t, *bri_cmnd_t, *bri_stat_t;
	char ip_addr[20];
	
	msg = hfeasy_malloc(500 + MQTT_MAX_TOPIC_LEN * 6);
	if (msg == NULL) {
		log_printf(LOG_ERROR, "mqttcli", "msg@mqttcli_send_autodiscovery malloc failed");
		return;
	}

	get_ip_addr(ip_addr);

	topic = &msg[500];
	cmnd_t = topic + MQTT_MAX_TOPIC_LEN;
	stat_t = cmnd_t + MQTT_MAX_TOPIC_LEN;
	avail_t = stat_t + MQTT_MAX_TOPIC_LEN;
	bri_cmnd_t = avail_t + MQTT_MAX_TOPIC_LEN;
	bri_stat_t = bri_cmnd_t + MQTT_MAX_TOPIC_LEN;

	mqttcli_get_topic(avail_t, "tele", "LWT");

	if (state->func_state & FUNC_RELAY) {
		mqttcli_get_topic(cmnd_t, "cmnd", "POWER");
		mqttcli_get_topic(stat_t, "stat", "POWER");
		sprintf(topic, "homeassistant/%s/%s/config", "switch", state->mac_addr_s);
		snprintf(msg, 500, mqtt_discovery_switch,
			state->cfg.friendly_name, state->module_name, state->mac_addr_s,
			cmnd_t, stat_t,
			avail_t, state->cfg.mqtt_on_value, state->cfg.mqtt_off_value,
			(int)HFEASY_VERSION_MAJOR, (int)HFEASY_VERSION_MINOR,
			state->cfg.device, state->mac_addr_s, ip_addr);
		hfeasy_mqtt_publish(&mqttcli, topic, msg, strlen(msg), MQTT_PUBLISH_RETAIN | mqttcli_get_qos());
		log_printf(LOG_DEBUG, "mqttcli", "%d:%s", strlen(msg), msg);
	}
	if (state->func_state & FUNC_DIMMER) {
		mqttcli_get_topic(cmnd_t, "cmnd", "POWER");
		mqttcli_get_topic(stat_t, "stat", "POWER");
		mqttcli_get_topic(bri_cmnd_t, "cmnd", "dimmer");
		mqttcli_get_topic(bri_stat_t, "stat", "dimmer");
		sprintf(topic, "homeassistant/%s/%s/config", "light", state->mac_addr_s);
		snprintf(msg, 500, mqtt_discovery_dimmer,
			state->cfg.friendly_name, state->module_name, state->mac_addr_s,
			cmnd_t, stat_t, bri_cmnd_t, bri_stat_t, (int)DIMMER_MAX_LEVEL,
			avail_t, state->cfg.mqtt_on_value, state->cfg.mqtt_off_value,
			(int)HFEASY_VERSION_MAJOR, (int)HFEASY_VERSION_MINOR,
			state->cfg.device, state->mac_addr_s, ip_addr);
		hfeasy_mqtt_publish(&mqttcli, topic, msg, strlen(msg), MQTT_PUBLISH_RETAIN | mqttcli_get_qos());
		log_printf(LOG_DEBUG, "mqttcli", "%d:%s", strlen(msg), msg);
	}
	hfeasy_free(msg);
}

static void USER_FUNC mqttcli_thread(void* client)
{
	struct hfeasy_state *state = config_get_state();
	struct mqtt_client *c = (struct mqtt_client*) client;
	uint8_t STATE = MQTTCLI_STATE_IDLE;
	unsigned int status_update_cnt = 0;
	char *topic;
	char lwm[8];
	uint8_t *txbuf = NULL; /* should be large enough to hold multiple whole mqtt messages */
	uint8_t *rxbuf = NULL; /* should be large enough any whole mqtt message expected to be received */
	mqtt_init_reconnect(c, NULL, NULL, publish_callback);
	while(1) {
		STACK_MONITOR("mqttcli", MQTTCLI_THREAD_STACK_SIZE);
		switch(STATE) {
			case MQTTCLI_STATE_IDLE:
			default:
				/* disconnected */
				if (state->has_ip && (state->cfg.mqtt_server_port != 0))
					STATE = MQTTCLI_STATE_INIT;
				msleep(1000);
				break;
				
			case MQTTCLI_STATE_INIT:
				STATE = MQTTCLI_STATE_CONNECT;
				/* alloc rx/tx buffers */
				txbuf = hfeasy_malloc(MQTT_TX_BUF_SIZE);
				if (txbuf == NULL) {
					log_printf(LOG_ERROR, "mqttcli", "txbuf@mqttcli_thread malloc fail");
					STATE = MQTTCLI_STATE_RESET;
					break;
				}
				rxbuf = hfeasy_malloc(MQTT_RX_BUF_SIZE);
				if (rxbuf == NULL) {
					log_printf(LOG_ERROR, "mqttcli", "rxbuf@mqttcli_thread malloc fail");
					STATE = MQTTCLI_STATE_FREETX;
				}
				break;
				
			case MQTTCLI_STATE_CONNECT:
				/* connect to server */
				{
					log_printf(LOG_INFO, "mqttcli", "connecting to %s:%d", state->cfg.mqtt_server_hostname, state->cfg.mqtt_server_port);
					int fd = mqttcli_connect();
					if (fd >= 0) {
						char *user = strlen(state->cfg.mqtt_server_user) == 0 ? NULL : state->cfg.mqtt_server_user;
						char *pass = strlen(state->cfg.mqtt_server_pass) == 0 ? NULL : state->cfg.mqtt_server_pass;
						
						topic = hfeasy_malloc(MQTT_MAX_TOPIC_LEN);
						if (topic == NULL) {
							log_printf(LOG_ERROR, "mqttcli", "topic@mqttcli_thread malloc failed");
							close(fd);
							STATE = MQTTCLI_STATE_FREERX;
							break;
						}

						/* Reuse the client's mutex across reconnects. */
						mqtt_reinit(c, fd, txbuf, MQTT_TX_BUF_SIZE,
									rxbuf, MQTT_RX_BUF_SIZE);
						MQTT_PAL_MUTEX_LOCK(&c->mutex);
						
						mqttcli_get_topic(topic, "tele", "LWT");
						strcpy(lwm, "Offline");
						hfeasy_mqtt_connect(client, state->mac_addr_s, topic, lwm, strlen(lwm), user, pass, MQTT_CONNECT_WILL_RETAIN | MQTT_CONNECT_WILL_QOS_2, 60);
						if (c->error != MQTT_OK) {
							STATE = MQTTCLI_STATE_DISCONNECT;
							log_printf(LOG_ERROR, "mqttcli", "%s", mqtt_error_str(c->error));
						} else {
							STATE = MQTTCLI_STATE_RUN;
							state->mqtt_ready = 1;

							/* send online to the LWT topic */
							strcpy(lwm, "Online");
							hfeasy_mqtt_publish(&mqttcli, topic, lwm, strlen(lwm), MQTT_PUBLISH_QOS_2 | MQTT_PUBLISH_RETAIN);

							/* subscribe to 'cmnd' topic */
							mqttcli_get_topic(topic, "cmnd", "#");
							hfeasy_mqtt_subscribe(&mqttcli, topic, state->cfg.mqtt_qos);
							
							/* send auto-discovery msg */
							mqttcli_send_autodiscovery();
							if (mqtt_sync(c) != MQTT_OK)
								log_printf(LOG_ERROR, "mqttcli", "mqtt_sync error: %s", mqtt_error_str(c->error));

							/* status update timer (first update in 5 seconds) */
							status_update_cnt = MQTT_STATUS_COUNT - (5 * 1000 / MQTT_SYNC_DELAY);
							
							log_printf(LOG_INFO, "mqttcli", "mqtt_connected");
						}
						hfeasy_free(topic);
					} else {
						log_printf(LOG_INFO, "mqttcli", "failed to connect to %s:%d retrying in 5 seconds...",
								state->cfg.mqtt_server_hostname, state->cfg.mqtt_server_port);
						msleep(5000);
					}
				}
				break;
				
			case MQTTCLI_STATE_RUN:
				/* running state */
				{
					if (state->mqtt_ready == 0) {
						log_printf(LOG_INFO, "mqttcli", "disconnected");
						/* disconnect */
						leds_ctrl_if(LED_CONFIG_MQTT, "n1f1n1fsr", NULL); /* disconnected = 2 blinks, 1sec interval */
						STATE = MQTTCLI_STATE_DISCONNECT;
					} else if (++state->mqtt_ready == MQTT_PING_COUNT) {
						/* mqtt ping */
						leds_ctrl_if(LED_CONFIG_MQTT, "n1f1n1f1n1f", NULL); /* ping = 3 blinks */
						state->mqtt_ready = 1;
						hfeasy_mqtt_ping(&mqttcli);
					}
					
					if (++status_update_cnt == MQTT_STATUS_COUNT) {

						/* publish current state */
							if (state->func_state & FUNC_RELAY)
								relay_publish_state();
							if (state->func_state & FUNC_DIMMER) {
								dimmer_publish_state(0); /* dim lvl */
								dimmer_publish_state(1); /* power */
							}
							status_update_cnt = 0;
					}
					if (mqtt_sync(c) != MQTT_OK) {
						log_printf(LOG_ERROR, "mqttcli", "mqtt thread sync error: %s", mqtt_error_str(c->error));
						STATE = MQTTCLI_STATE_DISCONNECT;
					}
					msleep(MQTT_SYNC_DELAY);
				}
				break;
			
			case MQTTCLI_STATE_DISCONNECT:
				mqtt_disconnect(&mqttcli);
				close(c->socketfd);
				/* fall through */
			case MQTTCLI_STATE_FREERX:
				hfeasy_free(rxbuf);
				/* fall through */
			case MQTTCLI_STATE_FREETX:
				hfeasy_free(txbuf);
				/* fall through */
			case MQTTCLI_STATE_RESET:
				state->mqtt_ready = 0;
				STATE = 0;
				msleep(1000);
				break;
		}
	}
}



void USER_FUNC mqttcli_publish(char *value, char *sufix)
{
	struct hfeasy_state *state = config_get_state();
	char *topic;

	if (! state->mqtt_ready)
		return;

	topic = hfeasy_malloc(MQTT_MAX_TOPIC_LEN);
	if (topic == NULL) {
		log_printf(LOG_ERROR, "mqttcli", "topic@mqttcli_publish malloc failed");
		return;
	}

	mqttcli_get_topic(topic, "stat", sufix);
	hfeasy_mqtt_publish(&mqttcli, topic, value, strlen(value), mqttcli_get_qos());
	leds_ctrl_if(LED_CONFIG_MQTT, "n1f1n1f", NULL); /* publish = 2 blinks */
	hfeasy_free(topic);
}


void USER_FUNC mqttcli_initcfg(void)
{
	struct hfeasy_state *state = config_get_state();

	sprintf(state->cfg.mqtt_topic, "hfeasy_%s", &state->mac_addr_s[6]);
	sprintf(state->cfg.mqtt_full_topic, "%%prefix%%/%%topic%%/");
	sprintf(state->cfg.mqtt_on_value, "ON");
	sprintf(state->cfg.mqtt_off_value, "OFF");
}


void USER_FUNC mqttcli_init(void)
{
	/* start mqtt thread */
	if (hfthread_create((PHFTHREAD_START_ROUTINE) mqttcli_thread,
					"mqttcli", MQTTCLI_THREAD_STACK_SIZE / 4, &mqttcli, HFTHREAD_PRIORITIES_LOW, NULL, NULL) != HF_SUCCESS) {
		log_printf(LOG_ERROR, "mqttcli", "mqtt sync thread create failed!");
	} else {
		log_printf(LOG_INFO, "mqttcli", "mqtt sync thread created");
	}
	return;
}
