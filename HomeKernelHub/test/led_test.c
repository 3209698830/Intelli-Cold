#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TEST_MAGIC 'x'                    //定义幻数

#define LED1 _IO(TEST_MAGIC, 0)              
#define LED2 _IO(TEST_MAGIC, 1)
#define LED3 _IO(TEST_MAGIC, 2)
#define LED4 _IO(TEST_MAGIC, 3) 

#define LED_ON  	0	//灯亮
#define LED_OFF		1   //灯灭

int led_test_on()
{
	//1.在程序执行前必须确保你的驱动已经安装驱动
	//2.访问驱动设备
	int fd = open("/dev/Led",O_RDWR);
	
	
	ioctl(fd,LED1,LED_ON);
	ioctl(fd,LED2,LED_ON);
	ioctl(fd,LED3,LED_ON);
	ioctl(fd,LED4,LED_ON);
	
	//4. 关闭设备文件
	close(fd);
	
	return 0;
}


int led_test_off()
{
	//1.在程序执行前必须确保你的驱动已经安装驱动
	//2.访问驱动设备
	int fd = open("/dev/Led",O_RDWR);
	
	
	ioctl(fd,LED1,LED_OFF);
	ioctl(fd,LED2,LED_OFF);
	ioctl(fd,LED3,LED_OFF);
	ioctl(fd,LED4,LED_OFF);
	
	//4. 关闭设备文件
	close(fd);
	
	return 0;
}