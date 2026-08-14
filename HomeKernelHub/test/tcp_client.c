#include "tcp_client.h" // TCP 客户端模块声明头文件
#include <pthread.h> // 提供线程、互斥锁和条件变量接口
#include <stdbool.h> // 提供 bool 类型，用于线程运行状态控制
#include <stdio.h> // 提供 printf 和 perror，用于输出日志
#include <stdlib.h> // 提供 malloc、free 和 srand 等基础函数
#include <string.h> // 提供 strlen 和 memcpy，用于字符串处理
#include <unistd.h> // 提供 sleep 和 close，用于 Linux 下的等待和关闭 socket
#include <sys/types.h> // 提供系统数据类型定义
#include <sys/socket.h> // 提供 socket、connect 和 send 接口
#include <netinet/in.h> // 提供 sockaddr_in 结构体定义
#include <arpa/inet.h> // 提供 inet_addr 和 htons 接口
#include "cJSON.h" // 提供 cJSON 解析 JSON 的接口
#include "cold_storage_ui.h" // 提供更新 UI 阈值的接口声明
#define TCP_SERVER_IP "192.168.173.50" // 服务器端 IP 地址，按你的实际服务器修改
#define TCP_SERVER_PORT 60000 // 服务器端端口号，按你的实际服务器修改

typedef int tcp_socket_t; // Linux 平台下的 socket 类型

static pthread_t g_tcp_thread_id; // TCP 发送线程句柄
static pthread_t g_tcp_recv_thread_id; // TCP 接收线程句柄
static bool g_tcp_thread_running = false; // TCP 线程运行标志
static tcp_socket_t g_tcp_socket_fd = -1; // TCP 套接字文件描述符
static pthread_mutex_t g_tcp_mutex = PTHREAD_MUTEX_INITIALIZER; // 线程互斥锁，用于保护待发送 JSON
static pthread_cond_t g_tcp_cond = PTHREAD_COND_INITIALIZER; // 条件变量，用于通知线程发送数据
static pthread_mutex_t g_tcp_socket_mutex = PTHREAD_MUTEX_INITIALIZER; // 保护 socket fd 的互斥锁
static pthread_mutex_t g_tcp_connect_mutex = PTHREAD_MUTEX_INITIALIZER; // 保护连接建立/重连流程的互斥锁
static char *g_pending_json = NULL; // 待发送的 JSON 字符串
static bool g_has_pending_json = false; // 是否存在待发送 JSON 标志

static int tcp_connect_server(void); // 前置声明：建立到服务器的 TCP 连接

/*
 * 函数名：process_received_json
 * 作用：用于解析从TCP服务端收到的JSON数据。
 *       提取出 "alarm_threshold" 键对应的值，并通过接口更新到UI端。
 */
void process_received_json(const char *json_string) // 传入TCP接收到的JSON数据(例如: "{\"alarm_threshold\":-13}")
{
    // 1. 调用 cJSON_Parse 解析 JSON 字符串，返回一个 cJSON 根节点对象
    cJSON *root = cJSON_Parse(json_string); 
    
    if (root != NULL) // 如果解析成功（root不为空）
    {
        // 2. 从 root 节点中查找键名为 "alarm_threshold" 的子节点
        cJSON *threshold_item = cJSON_GetObjectItem(root, "alarm_threshold"); 
        
        // 3. 判断是否找了该节点，并且该节点的值是不是数值类型
        if (threshold_item != NULL && cJSON_IsNumber(threshold_item)) 
        {
            // 4. 从该节点内部的 valuedouble 属性中获取数值，将其强制转换为 float 类型
            float new_threshold = (float)threshold_item->valuedouble; 
            
            // 5. 调用 UI 模块提供的对外接口，把解析到的新阈值更新过去
            cold_storage_ui_update_alarm_threshold(new_threshold); 
            
            // 打印调试信息，验证收到并且解析正确
            printf("Sucessfully updated alarm_threshold to: %.1f\n", new_threshold);
        }
        
        // 6. 释放 cJSON 解析占用的内存！这一步非常关键，否则会造成内存泄漏
        cJSON_Delete(root); 
    }
    else
    {
        // JSON 格式有误解析失败打印提示
        printf("Failed to parse JSON string.\n");
    }
}

static char *string_duplicate(const char * text) // 复制一份字符串，供线程异步发送使用
{
	size_t length = strlen(text); // 计算字符串长度
	char *copy = (char *)malloc(length + 1); // 为字符串副本分配内存
	if (copy == NULL) // 如果内存分配失败
	{
		return NULL; // 直接返回空指针
	}
	memcpy(copy, text, length + 1); // 将原字符串内容复制到新内存中
	return copy; // 返回字符串副本
}

static int tcp_send_all(int socket_fd, const char * buffer, size_t length) // 循环发送完整数据，防止一次 send 没发完
{
	size_t sent_total = 0; // 已发送的字节数
	while (sent_total < length) // 只要还有数据没发完就继续
	{
		ssize_t sent_now = send(socket_fd, buffer + sent_total, length - sent_total, MSG_NOSIGNAL); // 向服务器发送剩余数据
		if (sent_now <= 0) // 如果发送失败或者连接断开
		{
			return -1; // 返回错误
		}
		sent_total += (size_t)sent_now; // 累加本次发送成功的字节数
	}
	return 0; // 所有数据发送完成
}

static tcp_socket_t tcp_get_socket_fd(void) // 安全读取当前 socket
{
	tcp_socket_t socket_fd;
	pthread_mutex_lock(&g_tcp_socket_mutex);
	socket_fd = g_tcp_socket_fd;
	pthread_mutex_unlock(&g_tcp_socket_mutex);
	return socket_fd;
}

static void tcp_set_socket_fd(tcp_socket_t socket_fd) // 安全设置当前 socket
{
	pthread_mutex_lock(&g_tcp_socket_mutex);
	g_tcp_socket_fd = socket_fd;
	pthread_mutex_unlock(&g_tcp_socket_mutex);
}

static void tcp_close_socket_fd(void) // 安全关闭当前 socket
{
	pthread_mutex_lock(&g_tcp_socket_mutex);
	if (g_tcp_socket_fd != -1)
	{
		shutdown(g_tcp_socket_fd, SHUT_RDWR);
		close(g_tcp_socket_fd);
		g_tcp_socket_fd = -1;
	}
	pthread_mutex_unlock(&g_tcp_socket_mutex);
}

static int tcp_ensure_connected(void) // 确保当前已经与服务器建立连接
{
	int result;

	pthread_mutex_lock(&g_tcp_connect_mutex);
	if (tcp_get_socket_fd() != -1)
	{
		pthread_mutex_unlock(&g_tcp_connect_mutex);
		return 0;
	}

	result = tcp_connect_server();
	pthread_mutex_unlock(&g_tcp_connect_mutex);
	return result;
}

static int tcp_connect_server(void) // 建立到服务器的 TCP 连接
{
	struct sockaddr_in server_addr; // 服务器地址结构体

	if (tcp_get_socket_fd() != -1) // 如果旧连接还存在
	{
		tcp_close_socket_fd(); // 先关闭旧连接
	}

	tcp_socket_t socket_fd = socket(AF_INET, SOCK_STREAM, 0); // 创建 TCP socket
	if (socket_fd == -1) // 如果 socket 创建失败
	{
		perror("socket fail"); // 打印错误原因
		return -1; // 返回失败
	}

	server_addr.sin_family = AF_INET; // 指定 IPv4 协议族
	server_addr.sin_port = htons(TCP_SERVER_PORT); // 将端口转换为网络字节序
	server_addr.sin_addr.s_addr = inet_addr(TCP_SERVER_IP); // 将 IP 地址转换为网络字节序
	if (connect(socket_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) // 连接服务器
	{
		perror("connect server fail"); // 打印连接失败原因
		close(socket_fd); // 连接失败后关闭 socket
		return -1; // 返回失败
	}

	tcp_set_socket_fd(socket_fd); // 连接成功后保存 socket
	printf("tcp client connected to server %s:%d\n", TCP_SERVER_IP, TCP_SERVER_PORT); // 打印连接成功日志
	fflush(stdout); // 立即刷新输出，避免日志延迟显示

	return 0; // 连接成功
}

static void *tcp_recv_thread(void * arg) // TCP 后台接收线程函数
{
	(void)arg; // 显式忽略线程参数
	printf("tcp recv thread started\n"); // 打印接收线程已启动日志
	fflush(stdout); // 立即刷新输出，避免日志延迟显示

	while (g_tcp_thread_running) // 只要线程运行标志为真就持续工作
	{
		tcp_socket_t socket_fd = tcp_get_socket_fd(); // 读取当前 socket
		if (socket_fd == -1) // 如果还没有连接成功
		{
			if (tcp_ensure_connected() != 0) // 尝试建立连接
			{
				usleep(200 * 1000); // 短暂等待，避免空转
				continue; // 继续等待连接建立
			}
			socket_fd = tcp_get_socket_fd(); // 重新读取连接成功后的 socket
			if (socket_fd == -1)
			{
				usleep(200 * 1000); // 连接状态未就绪时稍等
				continue; // 继续下一轮
			}
		}

		char recv_buf[2048]; // 接收缓冲区
		ssize_t recv_len = recv(socket_fd, recv_buf, sizeof(recv_buf) - 1, 0); // 接收服务器数据
		if (recv_len > 0) // 如果成功收到数据
		{
			recv_buf[recv_len] = '\0'; // 补充字符串结束符
			printf("tcp recv from server (%zd bytes): %s\n", recv_len, recv_buf); // 打印服务器下发的数据
			fflush(stdout); // 立即刷新输出，避免日志延迟显示
			
			/* 这里可以继续扩展：对 recv_buf 做 JSON 解析，然后转给你的业务逻辑 */
			
			process_received_json(recv_buf); // 调用解析函数处理接收到的 JSON 数据
			continue; // 继续等待下一条数据
		}

		if (recv_len == 0) // 如果服务器关闭了连接
		{
			printf("tcp server closed connection\n"); // 打印连接断开信息
			fflush(stdout); // 立即刷新输出，避免日志延迟显示
			tcp_close_socket_fd(); // 关闭本地 socket 并清空状态
			usleep(200 * 1000); // 短暂等待后重连
			continue; // 进入下一轮循环
		}

		perror("tcp recv fail"); // recv 出错
		tcp_close_socket_fd(); // 关闭本地 socket 并清空状态
		usleep(200 * 1000); // 等待后再尝试
	}

	return NULL; // 线程函数结束
}

static void *tcp_json_thread(void * arg) // TCP 后台发送线程函数
{
	(void)arg; // 显式忽略线程参数

	while (g_tcp_thread_running) // 只要线程运行标志为真就持续工作
	{
		char *json_to_send = NULL; // 当前要发送的 JSON 字符串

		pthread_mutex_lock(&g_tcp_mutex); // 加锁保护共享资源
		while (g_tcp_thread_running && !g_has_pending_json) // 如果没有待发送数据就等待
		{
			pthread_cond_wait(&g_tcp_cond, &g_tcp_mutex); // 等待新 JSON 到来
		}
		if (!g_tcp_thread_running) // 如果线程已经被要求停止
		{
			pthread_mutex_unlock(&g_tcp_mutex); // 先释放互斥锁
			break; // 跳出线程循环
		}
		json_to_send = g_pending_json; // 取出待发送 JSON
		g_pending_json = NULL; // 清空共享指针，避免重复发送
		g_has_pending_json = false; // 清除待发送标志
		pthread_mutex_unlock(&g_tcp_mutex); // 解锁共享资源

		if (json_to_send == NULL) // 如果拿到的 JSON 为空
		{
			continue; // 直接进入下一轮循环
		}

		tcp_socket_t socket_fd = tcp_get_socket_fd(); // 读取当前可用的 socket
		if (socket_fd == -1) // 如果当前还没有 TCP 连接
		{
			if (tcp_ensure_connected() != 0) // 尝试连接服务器
			{
				printf("connect server retry failed\n"); // 打印连接失败信息
				free(json_to_send); // 释放本次要发送的 JSON
				sleep(1); // 等待 1 秒后再尝试
				continue; // 进入下一轮循环
			}
			socket_fd = tcp_get_socket_fd(); // 重新获取连接成功后的 socket
		}

		if (tcp_send_all(socket_fd, json_to_send, strlen(json_to_send)) != 0) // 发送 JSON 正文
		{
			printf("tcp send json fail\n"); // 打印发送失败信息
			tcp_close_socket_fd(); // 发送失败后关闭连接
			free(json_to_send); // 释放 JSON 内存
			continue; // 进入下一轮循环
		}

		if (tcp_send_all(socket_fd, "\n", 1) != 0) // 再发送一个换行符，便于服务器按行分包
		{
			printf("tcp send newline fail\n"); // 打印换行发送失败信息
			tcp_close_socket_fd(); // 关闭连接
			free(json_to_send); // 释放 JSON 内存
			continue; // 进入下一轮循环
		}

		printf("tcp send success: %s\n", json_to_send); // 打印发送成功的 JSON
		free(json_to_send); // 释放本次发送的 JSON
	}

	if (tcp_get_socket_fd() != -1) // 如果线程退出前 socket 仍然打开
	{
		tcp_close_socket_fd(); // 关闭 socket
	}

	return NULL; // 线程函数结束
}

void tcp_json_client_start(void) // 启动 TCP 客户端线程并连接服务器
{
	if (g_tcp_thread_running) // 如果线程已经在运行
	{
		return; // 直接返回，避免重复启动
	}

	g_tcp_thread_running = true; // 设置线程运行标志
	if (tcp_ensure_connected() != 0) // 先建立一次连接，保证接收线程可以立即收数据
	{
		printf("initial connect server fail\n"); // 打印连接失败信息
	}
	if (pthread_create(&g_tcp_thread_id, NULL, tcp_json_thread, NULL) != 0) // 创建后台 TCP 线程
	{
		g_tcp_thread_running = false; // 如果创建失败则撤销运行标志
		printf("create tcp thread fail\n"); // 打印线程创建失败信息
		fflush(stdout); // 立即刷新输出，避免日志延迟显示
		return; // 退出，避免接收线程也启动
	}
	if (pthread_create(&g_tcp_recv_thread_id, NULL, tcp_recv_thread, NULL) != 0) // 创建后台 TCP 接收线程
	{
		g_tcp_thread_running = false; // 如果创建失败则撤销运行标志
		pthread_cond_signal(&g_tcp_cond); // 唤醒发送线程退出
		pthread_join(g_tcp_thread_id, NULL); // 回收发送线程
		printf("create tcp recv thread fail\n"); // 打印线程创建失败信息
		fflush(stdout); // 立即刷新输出，避免日志延迟显示
		return;
	}

	printf("tcp client start done (send thread + recv thread)\n"); // 打印客户端线程启动完成日志
	fflush(stdout); // 立即刷新输出，避免日志延迟显示
}

void tcp_json_client_stop(void) // 停止 TCP 客户端线程并关闭连接
{
	if (!g_tcp_thread_running) // 如果线程本来就没有运行
	{
		return; // 直接返回
	}

	pthread_mutex_lock(&g_tcp_mutex); // 加锁保护共享状态
	g_tcp_thread_running = false; // 清除运行标志，通知线程退出
	if (g_pending_json != NULL) // 如果还有未发送的 JSON
	{
		free(g_pending_json); // 释放未发送的 JSON
		g_pending_json = NULL; // 清空待发送指针
	}
	g_has_pending_json = false; // 清除待发送标志
	pthread_cond_signal(&g_tcp_cond); // 唤醒可能正在等待的线程
	pthread_mutex_unlock(&g_tcp_mutex); // 解锁共享状态
	tcp_close_socket_fd(); // 主动关闭 socket，打断接收线程的阻塞 recv
	pthread_join(g_tcp_thread_id, NULL); // 等待线程结束
	pthread_join(g_tcp_recv_thread_id, NULL); // 等待接收线程结束
}

void tcp_json_client_submit(const char * json_text) // 将 JSON 数据提交给 TCP 线程发送
{
	char *json_copy = NULL; // JSON 字符串副本

	if (json_text == NULL) // 如果传入的 JSON 为空
	{
		return; // 直接返回
	}

	json_copy = string_duplicate(json_text); // 复制一份 JSON，交给线程异步发送
	if (json_copy == NULL) // 如果复制失败
	{
		return; // 直接返回
	}

	pthread_mutex_lock(&g_tcp_mutex); // 加锁保护待发送队列
	if (g_pending_json != NULL) // 如果之前已经有未发送的 JSON
	{
		free(g_pending_json); // 先释放旧的 JSON，保留最新数据
		g_pending_json = NULL; // 清空旧指针
	}
	g_pending_json = json_copy; // 放入新的 JSON 副本
	g_has_pending_json = true; // 设置“有待发送数据”标志
	pthread_cond_signal(&g_tcp_cond); // 通知 TCP 线程立即发送
	pthread_mutex_unlock(&g_tcp_mutex); // 解锁共享资源
}