#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#define ON  0
#define OFF 1

int buz_test_on(void)
{
	// 打开蜂鸣器
	int fd = open("/dev/beep", O_RDWR);
	if(fd == -1)
	{
		perror("open:");
		exit(0);
	}
	
	
	ioctl(fd, ON, 1);
	
	
	close(fd);
	return 0;
}

int buz_test_off(void)
{
	// 打开蜂鸣器
	int fd = open("/dev/beep", O_RDWR);
	if(fd == -1)
	{
		perror("open:");
		exit(0);
	}
	
	
	ioctl(fd, OFF, 1);
	
	
	close(fd);
	return 0;
}
