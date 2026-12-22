#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>

using boolean = bool;

struct TestSerial
{
	int printfCount = 0;
	char lastMessage[ 256 ] = {};

	void println( const char* ) {}
	template <typename... Args>
	void printf( const char* format, Args... args )
	{
		printfCount++;
		std::snprintf( lastMessage, sizeof( lastMessage ), format, args... );
	}
};

extern TestSerial Serial;
extern uint32_t testMillis;
inline uint32_t millis() { return testMillis; }
