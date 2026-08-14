#ifndef __TCP_CLIENT_H // 防止头文件重复包含
#define __TCP_CLIENT_H // 防止头文件重复包含

void tcp_json_client_start(void); // 启动 TCP 客户端线程并连接服务器

void tcp_json_client_stop(void); // 停止 TCP 客户端线程并关闭连接

void tcp_json_client_submit(const char * json_text); // 将 JSON 数据提交给 TCP 线程发送

#endif // __TCP_CLIENT_H // 结束头文件保护