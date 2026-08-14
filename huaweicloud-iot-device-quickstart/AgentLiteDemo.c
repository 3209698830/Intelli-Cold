#include "stdio.h"
#include "signal.h"

#if defined(WIN32) || defined(WIN64)
#include "windows.h"
#endif

#include "pthread.h"

#include <math.h>
#include "hw_type.h"
#include "iota_init.h"
#include "iota_cfg.h"

#include "LogUtil.h"
#include "JsonUtil.h"
#include "StringUtil.h"
#include "iota_login.h"
#include "iota_datatrans.h"
#include "string.h"
#include "cJSON.h"
#include "sys/types.h"
#include "unistd.h"
#include "iota_error_type.h"
#include <malloc.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h> /* See NOTES */
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* if you want to use syslog,you should do this:
 *
 * #include "syslog.h"
 * #define _SYS_LOG
 *
 * */

#define SERVER_IP "192.168.173.50"
#define SERVER_PORT 60000

char* workPath = ".";
char* gatewayId = NULL;

int alarmValue = 0;

char* serverIp_ = "";
int port_ = 8883;

char* username_ = "600a9852942d2302db444b53_12334353";//deviceId
char* password_ = "78b662105979a77dedcd8ad351c7563f";

int disconnected_ = 0;

char *subDeviceId = "f6cd4bbb1a8ab53acbb595efd0e90199_ABC123456789";

int sleepTime = 5000;

static pthread_mutex_t board_tx_mutex = PTHREAD_MUTEX_INITIALIZER;   // 保护开发板发送相关的共享状态
static pthread_cond_t board_tx_cond = PTHREAD_COND_INITIALIZER;      // 有待发送数据时唤醒发送线程
static char board_tx_payload[2048] = {0};                             // 待发送给开发板的 JSON 数据包
static int board_tx_pending = 0;                                     // 是否存在待发送数据
static int board_clientfd = -1;                                      // 当前连接的开发板 socket
static volatile int server_running;                                  // 发送线程与服务器线程共享的运行标志

static void set_board_clientfd(int clientfd)
{
	pthread_mutex_lock(&board_tx_mutex);
	board_clientfd = clientfd;
	pthread_mutex_unlock(&board_tx_mutex);
}

static int get_board_clientfd(void)
{
	int clientfd;
	pthread_mutex_lock(&board_tx_mutex);
	clientfd = board_clientfd;
	pthread_mutex_unlock(&board_tx_mutex);
	return clientfd;
}

static void enqueue_board_payload(const char *payload)
{
	pthread_mutex_lock(&board_tx_mutex);
	snprintf(board_tx_payload, sizeof(board_tx_payload), "%s", payload);
	board_tx_pending = 1;
	pthread_cond_signal(&board_tx_cond);
	pthread_mutex_unlock(&board_tx_mutex);
}

static int send_all(int clientfd, const char *data)
{
	size_t total = 0;
	size_t len = strlen(data);

	while (total < len)
	{
		ssize_t sent = send(clientfd, data + total, len - total, 0);
		if (sent <= 0)
		{
			return -1;
		}
		total += (size_t)sent;
	}

	return 0;
}

void* board_sender_thread(void* arg)
{	
	// 只要 server_running 为真，线程就持续工作
    // 这表示：只要系统没有要求退出，这个线程就一直监听“有没有待发送的数据”
	while (server_running)
	{
		 
		// 用局部缓冲区保存本次要发送的数据
        // 这样做的好处是：取出共享数据后立刻复制到本地，避免后面共享缓冲区被其他线程修改
		char payload[2048];

		// 保存当前开发板连接的 socket fd
        // 先拷贝到局部变量，后面发送时不需要一直持有锁
		int clientfd;

		pthread_mutex_lock(&board_tx_mutex);
		while (!board_tx_pending && server_running)
		{
			pthread_cond_wait(&board_tx_cond, &board_tx_mutex);
		}

		if (!server_running)
		{
			pthread_mutex_unlock(&board_tx_mutex);
			break;
		}

		snprintf(payload, sizeof(payload), "%s", board_tx_payload);
		board_tx_pending = 0;
		clientfd = board_clientfd;
		pthread_mutex_unlock(&board_tx_mutex);

		if (clientfd < 0)
		{
			printfLog(EN_LOG_LEVEL_WARNING, "board_sender: no board connected, drop payload %s\n", payload);
			continue;
		}

		if (send_all(clientfd, payload) == 0)
		{
			printfLog(EN_LOG_LEVEL_INFO, "board_sender: send to board success: %s\n", payload);
		}
		else
		{
			printfLog(EN_LOG_LEVEL_ERROR, "board_sender: send to board failed\n");
		}
	}

	return NULL;
}

void timeSleep(int ms)
{
#if defined(WIN32) || defined(WIN64)
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}

//------------------------------------------------------Test  data report---------------------------------------------------------------------

void Test_messageReport()
{
	int messageId = IOTA_MessageReport(NULL, "data123", "123", "hello");
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_messageReport() failed, messageId %d\n", messageId);
	}
}

void Test_propertiesReport(double front_temp, double rear_temp, double humidity, double alarm_threshold, int alarm_status)
{
	int serviceNum = 1;//����Ҫ�ϱ���service����
	ST_IOTA_SERVICE_DATA_INFO services[serviceNum];

	
	cJSON *root;
	root = cJSON_CreateObject();
	// 将传入的参数组装成 JSON 格式的数据
    cJSON_AddNumberToObject(root, "front_temperature", front_temp);
    cJSON_AddNumberToObject(root, "rear_temperature", rear_temp);
    cJSON_AddNumberToObject(root, "humidity", humidity);
    cJSON_AddNumberToObject(root, "alarm_threshold", alarm_threshold);
    // 华为的 cJSON 库里通常带有 cJSON_AddBoolToObject
    cJSON_AddBoolToObject(root, "alarm_status", alarm_status);
	
	char *payload;
	payload = cJSON_Print(root);
	cJSON_Delete(root);

	services[0].event_time = getEventTimeStamp(); //if event_time is set to NULL, the time will be the iot-platform's time.
	services[0].service_id = "smokeDetector";
	services[0].properties = payload;

	int messageId = IOTA_PropertiesReport(services, serviceNum);
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_batchPropertiesReport() failed, messageId %d\n", messageId);
	}
	free(payload);
}

void Test_batchPropertiesReport()
{
	int deviceNum = 1;      //Ҫ�ϱ������豸�ĸ���
	ST_IOTA_DEVICE_DATA_INFO devices[deviceNum]; //���豸Ҫ�ϱ��Ľṹ������
	int serviceList[deviceNum];  //��Ӧ�洢ÿ�����豸Ҫ�ϱ��ķ������
    serviceList[0] = 2;       //���豸һҪ�ϱ���������
//	serviceList[1] = 1;		  //���豸��Ҫ�ϱ�һ������


    char *device1_service1 = "{\"Load\":\"1\",\"ImbA_strVal\":\"3\"}"; //service1Ҫ�ϱ����������ݣ�������json��ʽ

    char *device1_service2 = "{\"PhV_phsA\":\"2\",\"PhV_phsB\":\"4\"}";//service2Ҫ�ϱ����������ݣ�������json��ʽ

	devices[0].device_id = subDeviceId;
	devices[0].services[0].event_time = getEventTimeStamp();
	devices[0].services[0].service_id = "parameter";
	devices[0].services[0].properties = device1_service1;


	devices[0].services[1].event_time = getEventTimeStamp();
	devices[0].services[1].service_id = "analog";
	devices[0].services[1].properties = device1_service2;



//	char *device2_service1 = "{\"AA\":\"2\",\"BB\":\"4\"}";
//	devices[1].device_id = "subDevices22222";
//	devices[1].services[0].event_time = "d2s1";
//	devices[1].services[0].service_id = "device2_service11111111";
//	devices[1].services[0].properties = device2_service1;


	int messageId = IOTA_BatchPropertiesReport(devices, deviceNum, serviceList);
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_batchPropertiesReport() failed, messageId %d\n", messageId);
	}

}

void Test_commandResponse(char *requestId)
{
	char *pcCommandRespense = "{\"cmdRsp\":\"success\"}";  //just test response

	int result_code = 0;
	char *response_name = NULL;

	int messageId = IOTA_CommandResponse(requestId, result_code, response_name, pcCommandRespense);
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_commandResponse() failed, messageId %d\n", messageId);
	}

}

void Test_propSetResponse(char *requestId)
{
	int messageId = IOTA_PropertiesSetResponse(requestId, 0, "success");
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_propSetResponse() failed, messageId %d\n", messageId);
	}

}

void Test_propGetResponse(char *requestId)
{
	int serviceNum = 2;
	ST_IOTA_SERVICE_DATA_INFO serviceProp[serviceNum];

	char *property = "{\"Load\":\"5\",\"ImbA_strVal\":\"6\"}";

	serviceProp[0].event_time = getEventTimeStamp();
	serviceProp[0].service_id = "parameter";
	serviceProp[0].properties = property;

	char *property2 = "{\"PhV_phsA\":\"2\",\"PhV_phsB\":\"4\"}";

	serviceProp[1].event_time = getEventTimeStamp();
	serviceProp[1].service_id = "analog";
	serviceProp[1].properties = property2;

	int messageId = IOTA_PropertiesGetResponse(requestId, serviceProp, serviceNum);
	if(messageId != 0)
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: Test_propGetResponse() failed, messageId %d\n", messageId);
	}
}

//--------------------------------------------------------------------------------------------------------------------------------------------------

void handleAuthSuccess(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleConnectSuccess(), login success\n");
    disconnected_ = 0;
}

void handleAuthFailure(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: handleConnectFailure() error, messageId %d, code %d, messsage %s\n", messageId, code, message);
    //judge if the network is available etc. and login again
    //...
    printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: handleConnectFailure() login again\n");
    int ret = IOTA_Connect();
    if (ret != 0)
    {
        printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: handleConnectionLost() error, login again failed, result %d\n", ret);
    }
}

void handleConnectionLost(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_WARNING, "AgentLiteDemo: handleConnectionLost() warning, messageId, code %d, messsage %s\n",messageId, code, message);
    //judge if the network is available etc. and login again
    //...
    int ret = IOTA_Connect();
    if (ret != 0)
    {
        printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: handleConnectionLost() error, login again failed, result %d\n", ret);
    }
}

void handleDisAuthSuccess(void* context, int messageId, int code, char *message)
{
    disconnected_ = 1;

    printf("AgentLiteDemo: handleLogoutSuccess, login again\n");
    printf("AgentLiteDemo: handleDisAuthSuccess(), messageId %d, code %d, messsage %s\n", messageId, code, message);
}

void handleDisAuthFailure(void* context, int messageId, int code, char *message)
{
    printf("AgentLiteDemo: handleLogoutFailure, login again\n");
    int ret = IOTA_Connect();
    if (ret != 0)
    {
        printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: handleConnectionLost() error, login again failed, result %d\n", ret);
    }
    printf("AgentLiteDemo: handleDisAuthFailure(), messageId %d, code %d, messsage %s\n", messageId, code, message);
}

void handleSubscribesuccess(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleSubscribesuccess() messageId %d\n", messageId);
}

void handleSubscribeFailure(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_WARNING, "AgentLiteDemo: handleSubscribeFailure() warning, messageId %d, code %d, messsage %s\n", messageId, code, message);
}

void handlePublishSuccess(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePublishSuccess() messageId %d\n", messageId);
}

void handlePublishFailure(void* context, int messageId, int code, char *message)
{
    printfLog(EN_LOG_LEVEL_WARNING, "AgentLiteDemo: handlePublishFailure() warning, messageId %d, code %d, messsage %s\n", messageId, code, message);
}

//-------------------------------------------handle  message   arrived------------------------------------------------------------------------------

void handleMessageDown(void* context, int messageId, int code, char *message)
{
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleMessageDown(), messageId %d, code %d, messsage %s\n", messageId, code, message);

	JSON * root =  JSON_Parse(message);  //Convert string to JSON

	char* content = JSON_GetStringFromObject(root, "content", "-1");     //get value of content
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleMessageDown(), content %s\n", content);

	char* object_device_id = JSON_GetStringFromObject(root, "object_device_id", "-1");     //get value of object_device_id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleMessageDown(), object_device_id %s\n", object_device_id);

	char* name = JSON_GetStringFromObject(root, "name", "-1");     //get value of name
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleMessageDown(), name %s\n", name);

	char* id = JSON_GetStringFromObject(root, "id", "-1");        //get value of id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleMessageDown(), id %s\n", id);

	JSON_Delete(root);

}

void handleCommandRequest(void* context, int messageId, int code, char *message, char *requestId)
{
	/* 打印收到的命令回调信息，便于调试平台是否成功触发了这个函数 */
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), messageId %d, code %d, messsage %s, requestId %s\n", messageId, code, message, requestId);

	/* 将云端下发的字符串消息解析成 JSON 对象，后续才能按字段读取 */
	JSON * root =  JSON_Parse(message);  //Convert string to JSON

	/* 读取 object_device_id，用于确认命令对应的设备 */
	char* object_device_id = JSON_GetStringFromObject(root, "object_device_id", "-1");     //get value of object_device_id
	/* 打印 object_device_id，方便确认下发目标 */
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), object_device_id %s\n", object_device_id);

	/* 读取 service_id，表示命令所属的服务 */
	char* service_id = JSON_GetStringFromObject(root, "service_id", "-1");     //get value of service_id
	/* 打印 service_id，确认服务名称 */
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), content %s\n", service_id);

	/* 读取 command_name，表示平台下发的具体命令名 */
	char* command_name = JSON_GetStringFromObject(root, "command_name", "-1");     //get value of command_name
	/* 打印 command_name，确认命令类型 */
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), name %s\n", command_name);

	/* 读取 paras 对象，命令参数通常都放在这里 */
	JSON* paras = JSON_GetObjectFromObject(root, "paras");       //get value of data
	/* 打印 paras 指针地址，帮助排查参数对象是否成功解析 */
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), paras ptr %p\n", (void*)paras);

	/* 如果参数对象存在，继续处理具体命令 */
	if (paras)
	{
		/* 判断是否是你配置的 setAlarm_Threshold 命令 */
		if (strcmp(command_name, "setAlarm_Threshold") == 0)
		{
			/* 仅处理数值类型 alarm_threshold（支持小数） */
			double alarm_threshold_value = JSON_GetDoubleFromObject(paras, "alarm_threshold", 0.0);
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: alarm_threshold(num) = %.2f\n", alarm_threshold_value);

			/* 把云端命令重新打包成精简版 JSON，只包含业务参数，发送给开发板 */
			cJSON *forward_root = cJSON_CreateObject();
			cJSON_AddNumberToObject(forward_root, "alarm_threshold", alarm_threshold_value);

			char *forward_payload = cJSON_PrintUnformatted(forward_root);
			if (forward_payload)
			{
				enqueue_board_payload(forward_payload);
				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: enqueue board payload %s\n", forward_payload);
				free(forward_payload);
			}
			cJSON_Delete(forward_root);
		}

		/* 保留原来的 value 读取逻辑，兼容平台下发 value 参数的情况 */
		sleepTime = JSON_GetIntFromObject(paras, "value", 1) * 1000;
		/* 打印 sleepTime，确认 value 参数是否被正确读取 */
		printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleCommandRequest(), sleepTime %d\n", sleepTime);
	}

	/* 向平台返回命令执行结果，表示已经收到并处理 */
	Test_commandResponse(requestId);     //command reponse

	/* 释放 JSON 对象，避免内存泄漏 */
	JSON_Delete(root);

}

void handlePropertiesSet(void* context, int messageId, int code, char *message, char *requestId)
{
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), messageId %d, code %d, messsage %s, requestId %s\n", messageId, code, message, requestId);

	JSON * root =  JSON_Parse(message);  //Convert string to JSON

	char* object_device_id = JSON_GetStringFromObject(root, "object_device_id", "-1");     //get value of object_device_id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), object_device_id %s\n", object_device_id);

	JSON* services = JSON_GetObjectFromObject(root, "services");                            //get  services array
 	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), services %s\n", services);

	int dataSize = JSON_GetArraySize(services);                                            //get length of services array
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), dataSize %d\n", dataSize);


	if (dataSize > 0)
	{
		JSON* service = JSON_GetObjectFromArray(services, 0);                //only get the first one to demonstrate
		printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleSubDeviceMessageDown(), service %s\n", service);
		if (service)
		{
			char *service_id = JSON_GetStringFromObject(service, "service_id", NULL);

			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), service_id %s\n", service_id);

			JSON* properties = JSON_GetObjectFromObject(service, "properties");

			alarmValue = JSON_GetIntFromObject(properties, "alarm", NULL);
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesSet(), alarmValue %d\n", alarmValue);
		}
	}

	Test_propSetResponse(requestId);  //command response

	JSON_Delete(root);
}

void handlePropertiesGet(void* context, int messageId, int code, char *message, char *requestId)
{
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesGet(), messageId %d, code %d, messsage %s, requestId %s\n", messageId, code, message, requestId);

	JSON * root =  JSON_Parse(message);

	char* object_device_id = JSON_GetStringFromObject(root, "object_device_id", "-1");     //get value of object_device_id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesGet(), object_device_id %s\n", object_device_id);

	char* service_id = JSON_GetStringFromObject(root, "service_id", "-1");     //get value of service_id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handlePropertiesGet(), service_id %s\n", service_id);

	Test_propGetResponse(requestId);  //command response

	JSON_Delete(root);
}

void handleDeviceProGetResp(void* context, int messageId, int code, char *message, char *requestId)
{
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleDeviceProGetResp(), messageId %d, code %d, messsage %s, requestId %s\n", messageId, code, message, requestId);
	//start to reponse  command  by the topic  of $oc/devices/{device_id}/sys/commands/response/request_id={request_id}
}


void handleEventsDown(void* context, int messageId, int code, char *message)
{
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleSubDeviceMessageDown(), messageId %d, code %d, messsage %s\n", messageId, code, message);


	// the demo of how to get the parameter
	JSON * root =  JSON_Parse(message);

	char* object_device_id = JSON_GetStringFromObject(root, "object_device_id", "-1");           //get value of object_device_id
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), object_device_id %s\n", object_device_id);

	JSON* service = JSON_GetObjectFromObject(root, "services");                                 //get object of services
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), services %s\n", service);

	int dataSize = JSON_GetArraySize(service);                                                 //get size of services
	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), dataSize %d\n", dataSize);

	if (dataSize > 0)
	{
		JSON* serviceEvent = JSON_GetObjectFromArray(service, 0);                              //get object of ServiceEvent
		printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), serviceEvent %s\n", serviceEvent);
		if (serviceEvent)
		{
			char * service_id = JSON_GetStringFromObject(serviceEvent, "service_id", NULL);    //get value of service_id
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), service_id %s\n", service_id);

			char *event_type = NULL; //To determine whether to add or delete a sub device
			event_type = JSON_GetStringFromObject(serviceEvent, "event_type", NULL);    //get value of event_type
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), event_type %s\n", event_type);

			char * event_time = JSON_GetStringFromObject(serviceEvent, "event_time", NULL);    //get value of event_time
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), event_time %s\n", event_time);

			JSON* paras = JSON_GetObjectFromObject(serviceEvent, "paras");                              //get object of paras
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), paras %s\n", paras);

			JSON* devices = JSON_GetObjectFromObject(paras, "devices");                                 //get object of devices
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), devices %s\n", devices);

			int version = JSON_GetIntFromObject(paras, "version", -1);                             //get value of version
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), version %d\n", version);

			int devicesSize = JSON_GetArraySize(devices);                                                 //get size of devicesSize
			printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), devicesSize %d\n", devicesSize);

			if (devicesSize > 0)
			{
				JSON* deviceInfo = JSON_GetObjectFromArray(devices, 0);                                 //get object of deviceInfo
				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), deviceInfo %s\n", deviceInfo);

				char * parent_device_id = JSON_GetStringFromObject(serviceEvent, "parent_device_id", NULL);    //get value of parent_device_id
				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), parent_device_id %s\n", parent_device_id);

				char * node_id = JSON_GetStringFromObject(serviceEvent, "node_id", NULL);    //get value of node_id
				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), node_id %s\n", node_id);

				subDeviceId = JSON_GetStringFromObject(serviceEvent, "device_id", NULL);    //get value of device_id
				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), device_id %s\n", subDeviceId);

                if (!strcmp(event_type, "add_sub_device_notify"))          //add a sub device
                {
    				char * name = JSON_GetStringFromObject(serviceEvent, "name", NULL);    //get value of name
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), name %s\n", name);

    				char * description = JSON_GetStringFromObject(serviceEvent, "description", NULL);    //get value of description
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), description %s\n", description);

    				char * manufacturer_id = JSON_GetStringFromObject(serviceEvent, "manufacturer_id", NULL);    //get value of manufacturer_id
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), manufacturer_id %s\n", manufacturer_id);

    				char * model = JSON_GetStringFromObject(serviceEvent, "model", NULL);    //get value of model
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), model %s\n", model);

    				char * product_id = JSON_GetStringFromObject(serviceEvent, "product_id", NULL);    //get value of product_id
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), product_id %s\n", product_id);

    				char * fw_version = JSON_GetStringFromObject(serviceEvent, "fw_version", NULL);    //get value of fw_version
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), fw_version %s\n", fw_version);

    				char * sw_version = JSON_GetStringFromObject(serviceEvent, "sw_version", NULL);    //get value of sw_version
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), sw_version %s\n", sw_version);

    				char * status = JSON_GetStringFromObject(serviceEvent, "status", NULL);    //get value of status
    				printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), status %s\n", status);


    				Test_batchPropertiesReport(); //command response

                }
                else if(!strcmp(event_type, "delete_sub_device_notify"))    //delete a sub device
                {
                	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), delete a sub device.\n");
                }
                else
                {
                	printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: handleEventsDown(), default.\n");
                }

			}

		}
	}

	JSON_Delete(root);
}

void setConnectConfig(){

	FILE *file;
	long length;
	char *content;
	cJSON *json;

	file=fopen("./ClientConf.json","rb");
	fseek(file,0,SEEK_END);
	length = ftell(file);
	fseek(file,0,SEEK_SET);
	content = (char*)malloc(length+1);
	fread(content,1,length,file);
	fclose(file);

	json = cJSON_Parse(content);

	username_ = JSON_GetStringFromObject(json, "deviceId", NULL);
	password_ = JSON_GetStringFromObject(json, "secret", NULL);
	char *url = JSON_GetStringFromObject(json, "serverUri", NULL);

	deleteSubStr(url,"ssl://");
	deleteSubStr(url,":8883");

	serverIp_ = url;
}


//----------------------------------------------------------------------------------------------------------------------------------------------

void setAuthConfig()
{
    IOTA_ConfigSetStr(EN_IOTA_CFG_MQTT_ADDR, serverIp_);
    IOTA_ConfigSetUint(EN_IOTA_CFG_MQTT_PORT, port_);
    IOTA_ConfigSetStr(EN_IOTA_CFG_DEVICEID, username_);
    IOTA_ConfigSetStr(EN_IOTA_CFG_DEVICESECRET, password_);

#ifdef _SYS_LOG
    IOTA_ConfigSetUint(EN_IOTA_CFG_LOG_LOCAL_NUMBER, LOG_LOCAL7);
    IOTA_ConfigSetUint(EN_IOTA_CFG_LOG_LEVEL, LOG_INFO);
#endif
}

void setMyCallbacks()
{
    IOTA_SetCallback(EN_IOTA_CALLBACK_CONNECT_SUCCESS, handleAuthSuccess);
    IOTA_SetCallback(EN_IOTA_CALLBACK_CONNECT_FAILURE, handleAuthFailure);
    IOTA_SetCallback(EN_IOTA_CALLBACK_CONNECTION_LOST, handleConnectionLost);

    IOTA_SetCallback(EN_IOTA_CALLBACK_DISCONNECT_SUCCESS, handleDisAuthSuccess);
    IOTA_SetCallback(EN_IOTA_CALLBACK_DISCONNECT_FAILURE, handleDisAuthFailure);

    IOTA_SetCallback(EN_IOTA_CALLBACK_SUBSCRIBE_SUCCESS, handleSubscribesuccess);
    IOTA_SetCallback(EN_IOTA_CALLBACK_SUBSCRIBE_FAILURE, handleSubscribeFailure);

    IOTA_SetCallback(EN_IOTA_CALLBACK_PUBLISH_SUCCESS, handlePublishSuccess);
    IOTA_SetCallback(EN_IOTA_CALLBACK_PUBLISH_FAILURE, handlePublishFailure);


    IOTA_SetCallback(EN_IOTA_CALLBACK_MESSAGE_DOWN, handleMessageDown);
    IOTA_SetCallbackWithTopic(EN_IOTA_CALLBACK_COMMAND_REQUEST, handleCommandRequest);
    IOTA_SetCallbackWithTopic(EN_IOTA_CALLBACK_PROPERTIES_SET, handlePropertiesSet);
    IOTA_SetCallbackWithTopic(EN_IOTA_CALLBACK_PROPERTIES_GET, handlePropertiesGet);
    IOTA_SetCallback(EN_IOTA_CALLBACK_SUB_DEVICE_MESSAGE_DOWN, handleEventsDown);

}

/*
 * server_running: 全局控制标志，用于在需要时停止 TCP 服务器线程。
 * 1 表示服务器线程应继续运行，设置为 0 可通知线程退出。
 */
static volatile int server_running = 1; // 线程运行控制标志

/*
 * tcp_server_thread: 启动一个 TCP 服务器并循环接受客户端连接和数据。
 * 功能：
 *  - 在指定 `SERVER_IP:SERVER_PORT` 上创建、绑定并监听 TCP 套接字。
 *  - 在循环中 accept 客户端连接，对每个连接循环 recv 数据。
 *  - 将收到的数据尝试解析为 JSON（使用项目内的 JSON_Parse），并记录或处理 `content` 字段。
 *  - 在客户端断开或发生错误时关闭 clientfd 并继续等待下一个连接。
 * 参数：
 *  - arg: 未使用（保留为 pthread 兼容签名）。
 * 返回值：
 *  - 线程结束返回 NULL。
 */
void* tcp_server_thread(void* arg)
{
	int listenfd; // 监听套接字描述符
	struct sockaddr_in server_addr; // 服务器地址结构

	/* 创建 TCP 套接字 */
	listenfd = socket(AF_INET, SOCK_STREAM, 0); // AF_INET: IPv4, SOCK_STREAM: TCP
	if (listenfd < 0)
	{
		perror("socket fail"); // 打印错误并返回
		return NULL;
	}

	/* 设置套接字选项：允许端口复用 */
	int optval = 1; // 选项值
	setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)); // 允许地址复用

	/* 填充服务器地址信息并绑定 */
	memset(&server_addr, 0, sizeof(server_addr)); // 清零结构体
	server_addr.sin_family = AF_INET; // IPv4
	server_addr.sin_port = htons(SERVER_PORT); // 端口（主机字节序转网络字节序）
	server_addr.sin_addr.s_addr = inet_addr(SERVER_IP); // 服务器 IP 地址

	if (bind(listenfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
	{
		perror("bind fail"); // 绑定失败
		close(listenfd); // 关闭监听套接字
		return NULL;
	}
	printfLog(EN_LOG_LEVEL_INFO, "tcp_server: bind success[%s][%d]\n", SERVER_IP, SERVER_PORT); // 记录绑定成功

	/* 开始监听 */
	if (listen(listenfd, 20) < 0)
	{
		perror("listen fail"); // 监听失败
		close(listenfd);
		return NULL;
	}

	/* 主循环：只要 server_running 为真就接受连接 */
	while (server_running)
	{
		struct sockaddr_in client_addr; // 客户端地址结构
		socklen_t addrlen = sizeof(client_addr); // 地址长度

		/* accept 阻塞等待客户端连接 */
		int clientfd = accept(listenfd, (struct sockaddr *)&client_addr, &addrlen);
		if (clientfd < 0)
		{
			perror("accept fail");
			timeSleep(1000); // 出错时短暂休眠后继续
			continue; // 继续循环接受下一次连接
		}

		/* 记录客户端地址信息 */
		char ipbuf[INET_ADDRSTRLEN] = {0}; // 存放点分十进制 IP 的缓冲
		inet_ntop(AF_INET, &client_addr.sin_addr, ipbuf, sizeof(ipbuf)); // 将网络地址转换为字符串
		int port = ntohs(client_addr.sin_port); // 将端口从网络字节序转为主机字节序
		printfLog(EN_LOG_LEVEL_INFO, "tcp_server: new client [%s][%d]\n", ipbuf, port); // 打印新连接
		set_board_clientfd(clientfd); // 记录当前开发板连接，供发送线程使用

		/* 循环接收来自该客户端的数据直到断开 */
		char buf[2048]; // 接收缓冲
		ssize_t n; // recv 返回的字节数
		while ((n = recv(clientfd, buf, sizeof(buf)-1, 0)) > 0)
		{
			buf[n] = '\0'; // 确保字符串终止
			if (n <= 2 && (buf[0] == '\r' || buf[0] == '\n' || buf[0] == '\0'))
			{
				continue;
			}
			if (n <= 2 && (buf[0] == '\r' || buf[0] == '\n' || buf[0] == '\0'))
			{
				continue;
			}
			printfLog(EN_LOG_LEVEL_INFO, "tcp_server recv from [%s][%d]: %s\n", ipbuf, port, buf); // 打印接收到的数据

			/* 将接收到的字符串缓冲区 buf 解析为 cJSON 对象 */
			cJSON *root = cJSON_Parse(buf); 
			/* 判断是否成功解析出 JSON 对象（如果不为 NULL 表示解析成功） */
			if (root)
			{
				/* 从 JSON 对象 root 中获取键名为 "front_temperature" 的节点 */
				cJSON *front_temp_node = cJSON_GetObjectItem(root, "front_temperature");
				/* 从 JSON 对象 root 中获取键名为 "rear_temperature" 的节点 */
				cJSON *rear_temp_node = cJSON_GetObjectItem(root, "rear_temperature");
				/* 从 JSON 对象 root 中获取键名为 "humidity" 的节点 */
				cJSON *humidity_node = cJSON_GetObjectItem(root, "humidity");
				/* 从 JSON 对象 root 中获取键名为 "alarm_threshold" 的节点 */
				cJSON *alarm_threshold_node = cJSON_GetObjectItem(root, "alarm_threshold");
				/* 从 JSON 对象 root 中获取键名为 "alarm_status" 的节点 */
				cJSON *alarm_status_node = cJSON_GetObjectItem(root, "alarm_status");

				/* 检查所有需要的节点是否都成功获取到了（都不为 NULL），确保数据完整性 */
				if (front_temp_node && rear_temp_node && humidity_node && alarm_threshold_node && alarm_status_node)
				{
					/* 提取前部温度的浮点型数值 */
					double f_temp = front_temp_node->valuedouble;
					/* 提取后部温度的浮点型数值 */
					double r_temp = rear_temp_node->valuedouble;
					/* 提取湿度的浮点型数值 */
					double hum = humidity_node->valuedouble;
					/* 提取报警阈值的浮点型数值 */
					double a_threshold = alarm_threshold_node->valuedouble;
					/* 判断报警状态节点的类型是否为 cJSON_True，如果是则赋整型值 1（真），否则为 0（假） */
					int a_status = (alarm_status_node->type == cJSON_True) ? 1 : 0;

					/* 调用自定义的上报函数，将提取到的各数值上报到华为云平台 */
					Test_propertiesReport(f_temp, r_temp, hum, a_threshold, a_status);
					/* 打印日志：记录属性已成功提取并触发了上报云端的操作 */
					printfLog(EN_LOG_LEVEL_INFO, "tcp_server: properties reported to cloud\n");
				}
				else
				{
					/* 打印警告日志：提示 JSON 数据中缺少某些关键字段 */
					printfLog(EN_LOG_LEVEL_WARNING, "tcp_server: missing some JSON fields\n");
				}
				/* 释放 cJSON 对象占用的内存，防止内存泄漏（非常重要） */
				cJSON_Delete(root); 
			}
			else
			{
				/* 打印警告日志：提示 cJSON_Parse 解析失败（接收到的纯文本内容不符合合法的 JSON 格式） */
				printfLog(EN_LOG_LEVEL_WARNING, "tcp_server: received invalid JSON\n"); 
			}
		}

		/* 关闭与该客户端的连接，并记录断开信息 */
		close(clientfd); // 关闭客户端套接字
		if (get_board_clientfd() == clientfd)
		{
			set_board_clientfd(-1); // 当前开发板断开连接，清空 socket
		}
		printfLog(EN_LOG_LEVEL_INFO, "tcp_server: client disconnected [%s][%d]\n", ipbuf, port); // 客户端断开日志
	}

	/* 线程退出前关闭监听套接字 */
	close(listenfd);
	return NULL; // 线程退出
}

void myPrintLog(int level, char* format, va_list args)
{
    vprintf(format, args); //��־��ӡ�ڿ���̨
/*if you want to printf log in system log files,you can do this:
 *
 * vsyslog(level, format, args);
 * */
}

int main(int argc, char **argv)
{
#if defined(_DEBUG)
    setvbuf(stdout, NULL, _IONBF, 0); //in order to make the console log printed immediately at debug mode
#endif


    IOTA_SetPrintLogCallback(myPrintLog);

    setConnectConfig();

    printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: start test ===================>\n");

    if (IOTA_Init(workPath) > 0)
    {
        printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: IOTA_Init() error, init failed\n");
        return 1;
    }

    setAuthConfig();
    setMyCallbacks();

    //see handleLoginSuccess and handleLoginFailure for login result
    int ret = IOTA_Connect();
    if (ret != 0)
    {
        printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: IOTA_Auth() error, Auth failed, result %d\n", ret);
    }

	// 启动 TCP 服务器线程（循环接受并解析 JSON 数据）
	pthread_t srv_tid; // 线程 ID 变量
	if (pthread_create(&srv_tid, NULL, tcp_server_thread, NULL) == 0) // 创建线程，entry 为 tcp_server_thread
	{
		pthread_detach(srv_tid); // 分离线程，主线程不等待其结束
		printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: tcp_server_thread started\n"); // 打印线程启动成功
	}
	else
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: failed to start tcp_server_thread\n"); // 线程创建失败日志
	}

	/* 启动开发板发送线程，负责把云端命令封装成 JSON 并发送出去 */
	pthread_t tx_tid; // 发送线程 ID 变量
	if (pthread_create(&tx_tid, NULL, board_sender_thread, NULL) == 0)
	{
		pthread_detach(tx_tid); // 分离线程，主线程不等待其结束
		printfLog(EN_LOG_LEVEL_INFO, "AgentLiteDemo: board_sender_thread started\n");
	}
	else
	{
		printfLog(EN_LOG_LEVEL_ERROR, "AgentLiteDemo: failed to start board_sender_thread\n");
	}
	timeSleep(1500); // 主线程短暂休眠，给服务器线程一点启动时间
//     int count = 0;
//     while(count < 10000)
//     {

// //        //message up
// //        Test_messageReport();

//         //properties report
//         //Test_propertiesReport();

// //        //batchProperties report
// //        Test_batchPropertiesReport();
// //
// //        //command response
// //        Test_commandResponse("1005");
// //
// //        timeSleep(1500);
// //
// //        //propSetResponse
// //        Test_propSetResponse("1006");
// //
// //        timeSleep(1500);
// //
// //        //propSetResponse
// //        Test_propGetResponse("1007");





//         timeSleep(sleepTime);

//         count++;
//     }

    while (1)
	{
		timeSleep(50);
	}

    return 0;
}

