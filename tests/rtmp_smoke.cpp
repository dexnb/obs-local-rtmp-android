#include "rtmp_server.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

int main()
{
	rtmp::Logger::getInstance().setOnLog(
		[](const std::string &message, const rtmp::LogLevel &) {
			std::fprintf(stderr, "%s\n", message.c_str());
			return true;
		});

	rtmp::RTMPServer server(19350, "127.0.0.1");
	server.enableRelay(true);
	server.enableGOPCache(true);
	server.setConnectionTimeout(30);

	bool running = false;
	if (!server.start(running) || !running) {
		std::fprintf(stderr, "RTMP test server failed to start\n");
		return 2;
	}
	std::fprintf(stderr, "RTMP_SMOKE_READY\n");
	std::this_thread::sleep_for(std::chrono::seconds(20));
	server.stop();
	return 0;
}
