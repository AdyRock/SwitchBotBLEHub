/*
    <SwitchBotBLEHub:- Turn a ESP32 Arduio compatible board into a hub>
    Copyright (C) <2020>  <Adrian Rockall>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "Arduino.h"
#include "BLE_Device.h"
#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace
{
void CopyString( char* destination, size_t capacity, const char* source )
{
	size_t length = 0;
	while ( length + 1 < capacity && source[ length ] != '\0' )
	{
		destination[ length ] = source[ length ];
		length++;
	}
	if ( capacity > 0 )
	{
		destination[ length ] = '\0';
	}
}

class RecursiveMutexGuard
{
  public:
	explicit RecursiveMutexGuard( void* mutex )
	    : handle( mutex ), locked( false )
	{
#ifdef ARDUINO
		if ( handle != nullptr )
		{
			locked = ( xSemaphoreTakeRecursive( static_cast<SemaphoreHandle_t>( handle ), portMAX_DELAY ) == pdTRUE );
		}
#else
		(void)handle;
#endif
	}

	~RecursiveMutexGuard()
	{
#ifdef ARDUINO
		if ( locked )
		{
			xSemaphoreGiveRecursive( static_cast<SemaphoreHandle_t>( handle ) );
		}
#endif
	}

  private:
	void* handle;
	bool locked;
};
}

#define BULB_DATA_SIZE 14
#define BULB_DATA_ID 'u'

#define IOTH_DATA_SIZE 15
#define IOTH_DATA_ID 'w'
#define IOTH_DATA_ID2 'W'

#define BLIND_DATASIZE 12
#define BLIND_DATASIZE2 14
#define BLIND_DATA_ID 'x'

#define TH_I_DATA_SIZE 6
#define TH_I_DATA_ID 'i'

#define TH_T_DATA_SIZE 6
#define TH_T_DATA_ID 'T'

#define BOT_DATA_SIZE 3
#define BOT_DATA_ID 'H'

#define LOCK_DATA_SIZE 3
#define LOCK_DATA_ID 'o'
#define LOCKPRO_DATA_ID '\x11'
#define LOCKPRO_V368_DATA_ID '$'

#define CURTAIN_DATA_SIZE 6
#define CURTAIN_DATA_ID 'c'

#define CURTAIN3_DATA_SIZE 6
#define CURTAIN3_DATA_ID '{'

#define CURTAIN4_DATA_SIZE 6
#define CURTAIN4_DATA_ID '|'

#define ROLLERBLIND_DATA_SIZE 4
#define ROLLERBLIND_DATA_ID '\''
#define ROLLERBLIND2_DATA_ID ','

#define PRESENCE_DATA_SIZE 6
#define PRESENCE_DATA_ID 's'

#define CONTACT_DATA_SIZE 9
#define CONTACT_DATA_ID 'd'

#define REMOTE_DATA_SIZE 4
#define REMOTE_DATA_ID 'b'

#define WATERLEAK_DATA_SIZE 12
#define WATERLEAK_DATA_ID '&'

#define PLUG_DATA_SIZE 15
#define PLUG_DATA_ID '?'
#define PLUG_RSSI_UPDATE_MS 5000

#define METERPRO_DATA_SIZE 14
#define METERPRO_DATA_ID '4'

#define METERPROCO2_DATA_SIZE 18
#define METERPROCO2_DATA_ID '5'

#define USE_LONG_DATA_ID 0

#define PRESENCE2_DATA_SIZE 14
uint8_t PRESENCE2_DATA_LONG_ID1[ 3 ] = { 0x00, 0xcc, 0xc8 };
uint8_t PRESENCE2_DATA_LONG_ID2[ 3 ] = { 0x10, 0xcc, 0xc8 };
static const uint8_t CURTAIN4_LONG_ID[ 3 ] = { 0x10, 0xc8, 0xe0 };
static const uint8_t LOCK_ULTRA_LONG_ID[ 3 ] = { 0x10, 0xa5, 0xb8 };
static const uint8_t LOCK_ULTRA_MAX_LONG_ID[ 3 ] = { 0x11, 0x9f, 0xb8 };
static const uint8_t LOCK_ULTRA_MAX_JP_LONG_ID[ 3 ] = { 0x12, 0x72, 0xa8 };
static const uint8_t LOCK_VISION_PRO_LONG_ID[ 3 ] = { 0x11, 0x69, 0x09 };

static bool MatchesLongId( const uint8_t* id, const uint8_t* expected )
{
	return memcmp( id, expected, 3 ) == 0;
}

static bool IsLockUltraMax( const uint8_t* id )
{
	return MatchesLongId( id, LOCK_ULTRA_MAX_LONG_ID ) ||
	       MatchesLongId( id, LOCK_ULTRA_MAX_JP_LONG_ID );
}

static bool IsExtendedLock( const uint8_t* id )
{
	return MatchesLongId( id, LOCK_ULTRA_LONG_ID ) || IsLockUltraMax( id ) ||
	       MatchesLongId( id, LOCK_VISION_PRO_LONG_ID );
}

static uint8_t DeviceType( const uint8_t* data, uint8_t size )
{
	uint8_t type = data[ 0 ] & 0x7F;
	if ( type == 0x4f ) return LOCK_DATA_ID;
	if ( type == 0x04 ) return LOCKPRO_V368_DATA_ID;
	if ( type == 1 && size >= 7 ) return USE_LONG_DATA_ID;
	return type;
}

void printHex( uint8_t* data, uint8_t len )
{
	char buf[ 100 ];
	int dataSize = 0;
	for ( uint8_t i = 0; ( i < len ) && ( dataSize < 94 ); i++ )
	{
		dataSize += sprintf( buf + dataSize, "%02X ", data[ i ] );
	}

	buf[ dataSize ] = 0;

	Serial.println( buf );
}

bool ValidateData( uint8_t Type, uint8_t* BLEData, uint16_t BLEDataSize, uint8_t* ManufactureData, uint16_t ManufactureDataSize, bool* unknownType = nullptr )
{
	if ( BLEData == nullptr )
	{
		Serial.println( "Invalid BLEData pointer" );
		return false;
	}

	if ( BLEDataSize < 3 )
	{
		static bool loggedShortData = false;
		static uint32_t lastShortDataLogMs = 0;
		uint32_t now = millis();
		if ( !loggedShortData || ( uint32_t )( now - lastShortDataLogMs ) >= 60000 )
		{
			Serial.printf( "Short BLE service data (%u bytes), rejected; further reports limited to once per minute\n", ( unsigned )BLEDataSize );
			loggedShortData = true;
			lastShortDataLogMs = now;
		}
		return false;
	}

	if ( ManufactureData == nullptr && ManufactureDataSize > 0 )
	{
		Serial.println( "Invalid ManufactureData size" );
		return false;
	}

	int expected_size = 0;
	uint8_t normalizedType = DeviceType( BLEData, BLEDataSize );
	size_t capacity = sizeof( BLE_DEVICE::Data );
	if ( normalizedType == USE_LONG_DATA_ID || normalizedType == LOCK_DATA_ID ||
	     normalizedType == LOCKPRO_DATA_ID || normalizedType == LOCKPRO_V368_DATA_ID )
	{
		if ( ManufactureDataSize > capacity - 4 )
		{
			Serial.println( "Manufacturer data exceeds device storage" );
			return false;
		}
	}
	else if ( normalizedType == BULB_DATA_ID || normalizedType == IOTH_DATA_ID ||
	          normalizedType == IOTH_DATA_ID2 || normalizedType == BLIND_DATA_ID ||
	          normalizedType == WATERLEAK_DATA_ID || normalizedType == PLUG_DATA_ID ||
	          normalizedType == METERPRO_DATA_ID || normalizedType == METERPROCO2_DATA_ID )
	{
		if ( ManufactureDataSize > capacity - 1 )
		{
			Serial.println( "Manufacturer data exceeds device storage" );
			return false;
		}
	}
	else if ( BLEDataSize > capacity )
	{
		Serial.println( "BLE data exceeds device storage" );
		return false;
	}

	switch ( normalizedType )
	{
	case BULB_DATA_ID:
		if ( ManufactureDataSize >= BULB_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = BULB_DATA_SIZE - 1;
		break;

	case IOTH_DATA_ID:
	case IOTH_DATA_ID2:
		if ( ManufactureDataSize >= IOTH_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = IOTH_DATA_SIZE - 1;
		break;

	case BLIND_DATA_ID:
		if ( BLEDataSize >= 3 &&
		     ( ManufactureDataSize == BLIND_DATASIZE - 1 ||
		       ManufactureDataSize == BLIND_DATASIZE2 - 1 ) )
		{
			return true;
		}
		expected_size = BLIND_DATASIZE - 1;
		break;

	case WATERLEAK_DATA_ID:
		if ( ManufactureDataSize >= WATERLEAK_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = WATERLEAK_DATA_SIZE - 1;
		break;

	case PLUG_DATA_ID:
		if ( ManufactureDataSize >= PLUG_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = PLUG_DATA_SIZE - 1;
		break;

	case METERPRO_DATA_ID:
		if ( ManufactureDataSize >= METERPRO_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = METERPRO_DATA_SIZE - 1;
		break;

	case METERPROCO2_DATA_ID:
		if ( ManufactureDataSize >= METERPROCO2_DATA_SIZE - 1 )
		{
			return true;
		}
		expected_size = METERPROCO2_DATA_SIZE - 1;
		break;

	case USE_LONG_DATA_ID:
		if ( BLEDataSize >= 7 )
		{
			if ( MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ||
			     IsExtendedLock( BLEData + 4 ) )
			{
				const size_t required = MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ? 15 : 14;
				if ( ManufactureData && ManufactureDataSize >= required &&
				     ManufactureData[ 0 ] == 0x69 && ManufactureData[ 1 ] == 0x09 ) return true;
				expected_size = required;
				break;
			}
			if ( ( ( PRESENCE2_DATA_LONG_ID1[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 2 ] == BLEData[ 6 ] ) ) ||
			     ( ( PRESENCE2_DATA_LONG_ID2[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 2 ] == BLEData[ 6 ] ) ) )
			{
				if ( ManufactureDataSize >= PRESENCE2_DATA_SIZE )
				{
					return true;
				}
				expected_size = PRESENCE2_DATA_SIZE;
			}
			else
			{
				// Serial.printf( "Unknown tribyte type %X, %X, %X\n", BLEData[4], BLEData[5], BLEData[6] );
				// printHex( BLEData, BLEDataSize );
				if ( unknownType != nullptr )
				{
					*unknownType = true;
				}
				return false;
			}
		}
		break;

	default:
		switch ( normalizedType )
		{
		case TH_I_DATA_ID:
			if ( BLEDataSize >= TH_I_DATA_SIZE )
			{
				return true;
			}
			expected_size = TH_I_DATA_SIZE;
			break;

		case TH_T_DATA_ID:
			if ( BLEDataSize >= TH_T_DATA_SIZE )
			{
				return true;
			}
			expected_size = TH_T_DATA_SIZE;
			break;

		case BOT_DATA_ID:
			if ( BLEDataSize >= BOT_DATA_SIZE )
			{
				return true;
			}
			expected_size = BOT_DATA_SIZE;
			break;

		case LOCK_DATA_ID:
		case LOCKPRO_DATA_ID:
		case LOCKPRO_V368_DATA_ID:
			if ( BLEDataSize >= LOCK_DATA_SIZE && ManufactureData &&
			     ManufactureDataSize >= ( normalizedType == LOCK_DATA_ID ? 11 : 14 ) &&
			     ManufactureData[ 0 ] == 0x69 && ManufactureData[ 1 ] == 0x09 )
			{
				return true;
			}
			expected_size = LOCK_DATA_SIZE;
			break;

		case CURTAIN_DATA_ID:
			if ( BLEDataSize >= CURTAIN_DATA_SIZE )
			{
				return true;
			}
			expected_size = CURTAIN_DATA_SIZE;
			break;

		case CURTAIN3_DATA_ID:
			if ( BLEDataSize >= CURTAIN3_DATA_SIZE )
			{
				return true;
			}
			expected_size = CURTAIN3_DATA_SIZE;
			break;

		case CURTAIN4_DATA_ID:
			if ( BLEDataSize >= CURTAIN4_DATA_SIZE )
			{
				return true;
			}
			expected_size = CURTAIN4_DATA_SIZE;
			break;

		case ROLLERBLIND_DATA_ID:
		case ROLLERBLIND2_DATA_ID:
			if ( BLEDataSize >= ROLLERBLIND_DATA_SIZE )
			{
				return true;
			}
			expected_size = ROLLERBLIND_DATA_SIZE;
			break;

		case PRESENCE_DATA_ID:
			if ( BLEDataSize >= PRESENCE_DATA_SIZE )
			{
				return true;
			}
			expected_size = PRESENCE_DATA_SIZE;
			break;

		case CONTACT_DATA_ID:
			if ( BLEDataSize >= CONTACT_DATA_SIZE )
			{
				return true;
			}
			expected_size = PRESENCE_DATA_SIZE;
			break;

		case REMOTE_DATA_ID:
			if ( BLEDataSize >= REMOTE_DATA_SIZE )
			{
				return true;
			}
			expected_size = PRESENCE_DATA_SIZE;
			break;

		default:
			// Serial.printf( "Unknown type %c\n", Type );
			// printHex( BLEData, BLEDataSize );
			if ( unknownType != nullptr )
			{
				*unknownType = true;
			}
			return false;
		}

		Serial.printf( "Invalid %c BLE data: expect size = %i, size = %i\n",
		               Type, expected_size, BLEDataSize );
		printHex( BLEData, BLEDataSize );
		return false;
	}

	Serial.printf( "Invalid %c Manufacture data: expect size = %i, size = %i\n",
	               Type, expected_size, ManufactureDataSize );
	printHex( ManufactureData, ManufactureDataSize );
	return false;
}

bool strcmpnc( const char* s1, const char* s2 )
{
	while ( *s1 && *s2 )
	{
		if ( tolower( *s1 ) != tolower( *s2 ) )
		{
			return false;
		}

		s1++;
		s2++;
	}

	return true;
}

static void toUpperInPlace( char* s )
{
	if ( s == nullptr )
	{
		return;
	}

	while ( *s )
	{
		*s = ( char )toupper( ( unsigned char )*s );
		s++;
	}
}

static int AppendJsonf( char* buf, int bufSize, int pos, bool& truncated, const char* fmt, ... )
{
	if ( truncated || buf == nullptr || fmt == nullptr || bufSize <= 0 )
	{
		return pos;
	}

	if ( pos < 0 )
	{
		pos = 0;
	}

	if ( pos >= bufSize )
	{
		buf[ bufSize - 1 ] = 0;
		truncated = true;
		return bufSize - 1;
	}

	int rem = bufSize - pos;
	va_list args;
	va_start( args, fmt );
	int written = vsnprintf( buf + pos, rem, fmt, args );
	va_end( args );

	if ( written < 0 )
	{
		buf[ pos ] = 0;
		truncated = true;
		return pos;
	}

	if ( written >= rem )
	{
		buf[ bufSize - 1 ] = 0;
		truncated = true;
		return bufSize - 1;
	}

	return pos + written;
}

BLE_Device::BLE_Device()
{
#ifdef ARDUINO
	StateMutex = xSemaphoreCreateRecursiveMutex();
#else
	StateMutex = nullptr;
#endif
	NumDevices = 0;
	Changed = false;

	memset( BLE_devices, 0, sizeof( BLE_DEVICE ) * 50 );
	// Serial.println( "BLE Device Class initialised" );
}

BLE_Device::~BLE_Device()
{
#ifdef ARDUINO
	if ( StateMutex != nullptr )
	{
		vSemaphoreDelete( static_cast<SemaphoreHandle_t>( StateMutex ) );
	}
#endif
}

bool BLE_Device::HasChanged()
{
	RecursiveMutexGuard guard( StateMutex );
	return Changed;
}

int BLE_Device::FindDevice( const char* MAC )
{
	RecursiveMutexGuard guard( StateMutex );
	for ( uint8_t i = 0; i < NumDevices; i++ )
	{
		if ( strcmpnc( BLE_devices[ i ].MAC, MAC ) == true )
		{
			// Serial.printf( "Found %s @ %i\n", MAC, i );

			return i;
		}
	}

	return -1;
}

bool BLE_Device::AddDevice( const char* MAC, int rssi, uint8_t addrType, uint8_t* BLEData,
                            uint8_t BLEDataSize, uint8_t* ManufactureData,
                            uint8_t ManufactureDataSize, bool* dataUpdated,
                            bool* failedValidation, bool* unknownType, uint16_t serviceUuid )
{
	RecursiveMutexGuard guard( StateMutex );
	if ( dataUpdated != nullptr )
	{
		*dataUpdated = false;
	}
	if ( failedValidation != nullptr )
	{
		*failedValidation = false;
	}
	if ( unknownType != nullptr )
	{
		*unknownType = false;
	}

	if ( MAC == nullptr || strlen( MAC ) >= sizeof( BLE_devices[ 0 ].MAC ) )
	{
		Serial.println( "Failed to add device: invalid MAC address length" );
		if ( failedValidation != nullptr )
		{
			*failedValidation = true;
		}
		return false;
	}

	uint8_t normalizedUltraMax[ 7 ] = { 0, 0, 0, 0, 0x11, 0x9f, 0xb8 };
	if ( serviceUuid == 0xfd3d && BLEData != nullptr && BLEDataSize >= 4 &&
	     ( ( BLEData[ 0 ] & 0x7f ) == 0 || ( BLEData[ 0 ] & 0x7f ) == 1 ) )
	{
		const bool knownFixedId = BLEDataSize >= 7 &&
			( MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ||
			  IsExtendedLock( BLEData + 4 ) ||
			  MatchesLongId( BLEData + 4, PRESENCE2_DATA_LONG_ID1 ) ||
			  MatchesLongId( BLEData + 4, PRESENCE2_DATA_LONG_ID2 ) );
		for ( uint8_t trailing = 0; !knownFixedId && trailing <= 1 && BLEDataSize >= 4 + trailing; trailing++ )
		{
			const uint8_t* product = BLEData + BLEDataSize - 4 - trailing;
			if ( ( product[ 0 ] == 0 || product[ 0 ] == 1 ) &&
			     MatchesLongId( product + 1, LOCK_ULTRA_MAX_LONG_ID ) )
			{
				BLEData = normalizedUltraMax;
				BLEDataSize = sizeof( normalizedUltraMax );
				break;
			}
		}
	}

	if ( BLEData == nullptr || BLEDataSize == 0 ||
	     !ValidateData( BLEData[ 0 ], BLEData, BLEDataSize, ManufactureData, ManufactureDataSize, unknownType ) )
	{
		// Wrong type or wrong data size
		if ( failedValidation != nullptr )
		{
			*failedValidation = true;
		}
		return false;
	}

	uint8_t modelType = DeviceType( BLEData, BLEDataSize );
	int i = FindDevice( MAC );

	if ( i >= 0 )
	{
		// Device already in the array so just update it
		if ( CompareDevice( i, rssi, BLEData, BLEDataSize, ManufactureData, ManufactureDataSize ) )
		{
			// They are the same
			//            Serial.printf( "Matched %s\n", MAC );
			return true;
		}

		// Update the existing device
		bool updated = UpdateDevice( i, rssi, BLEData, BLEDataSize, ManufactureData, ManufactureDataSize );
		if ( updated && dataUpdated != nullptr )
		{
			*dataUpdated = true;
		}
		return updated;
	}

	if ( NumDevices >= 50 )
	{
		return false;
	}

	// Serial.printf( "Added %s @ %i\n", MAC, NumDevices );

	CopyString( BLE_devices[ NumDevices ].MAC, sizeof( BLE_devices[ NumDevices ].MAC ), MAC );
	toUpperInPlace( BLE_devices[ NumDevices ].MAC );

	switch ( modelType )
	{
	case BULB_DATA_ID: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = BULB_DATA_ID;
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case IOTH_DATA_ID:
	case IOTH_DATA_ID2: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = BLEData[ 0 ];
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case BLIND_DATA_ID: {
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = BLIND_DATA_ID;
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case WATERLEAK_DATA_ID: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = WATERLEAK_DATA_ID;
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case PLUG_DATA_ID: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = PLUG_DATA_ID;
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case METERPRO_DATA_ID: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = METERPRO_DATA_ID;
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case METERPROCO2_DATA_ID: {
		// use manufacture data
		memcpy( BLE_devices[ NumDevices ].Data + 1, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].Data[ 0 ] = METERPROCO2_DATA_ID;
		BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 1;
		break;
	}

	case LOCK_DATA_ID:
	case LOCKPRO_DATA_ID:
	case LOCKPRO_V368_DATA_ID: {
		// Keep lock service bytes in fixed positions for v4-style parsing.
		BLE_devices[ NumDevices ].Data[ 0 ] = modelType;
		BLE_devices[ NumDevices ].Data[ 1 ] = ( BLEDataSize > 1 ) ? BLEData[ 1 ] : 0;
		if ( BLEDataSize > 2 )
		{
			BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 2 ];
		}
		BLE_devices[ NumDevices ].Data[ 3 ] = ( BLEDataSize > 3 ) ? BLEData[ 3 ] : 0;
		memcpy( BLE_devices[ NumDevices ].Data + 4, ManufactureData, ManufactureDataSize );
		BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 4;
		break;
	}

	default: {
		// Check for 3 byte identifier
		if ( BLEDataSize >= 7 )
		{
			if ( modelType == USE_LONG_DATA_ID &&
			     ( MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ||
			       IsExtendedLock( BLEData + 4 ) ) )
			{
				BLE_devices[ NumDevices ].Data[ 0 ] = USE_LONG_DATA_ID;
				memcpy( BLE_devices[ NumDevices ].Data + 1, BLEData + 4, 3 );
				memcpy( BLE_devices[ NumDevices ].Data + 4, ManufactureData, ManufactureDataSize );
				BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 4;
				break;
			}
			if ( ( ( PRESENCE2_DATA_LONG_ID1[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 2 ] == BLEData[ 6 ] ) ) ||
			     ( ( PRESENCE2_DATA_LONG_ID2[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 2 ] == BLEData[ 6 ] ) ) )
			{
				// Presence (mmWave)
				memcpy( BLE_devices[ NumDevices ].Data + 4, ManufactureData, ManufactureDataSize );

				// The first 4 bytes store the device tri-byte type and tr-byte identifier
				BLE_devices[ NumDevices ].Data[ 0 ] = USE_LONG_DATA_ID;
				BLE_devices[ NumDevices ].Data[ 1 ] = BLEData[ 4 ];
				BLE_devices[ NumDevices ].Data[ 2 ] = BLEData[ 5 ];
				BLE_devices[ NumDevices ].Data[ 3 ] = BLEData[ 6 ];
				BLE_devices[ NumDevices ].DataSize = ManufactureDataSize + 4;
				printf( "added presence mm: Data size = %i\n", BLE_devices[ NumDevices ].DataSize );
				break;
			}
		}
		memcpy( BLE_devices[ NumDevices ].Data, BLEData, BLEDataSize );
		BLE_devices[ NumDevices ].DataSize = BLEDataSize;
	}
	}

	BLE_devices[ NumDevices ].Changed = true;
	BLE_devices[ NumDevices ].rssi = rssi;
	BLE_devices[ NumDevices ].LastRssiUpdateMs = millis();
	BLE_devices[ NumDevices ].addrType = addrType;

	// Serial.printf("Added %s @ %i = %c\n",  BLE_devices[ NumDevices ].MAC,
	// NumDevices, BLEData[ 0 ] );

	Changed = true;
	NumDevices++;
	if ( dataUpdated != nullptr )
	{
		*dataUpdated = true;
	}

	return true;
}

uint8_t BLE_Device::GetDeviceAddressType( const char* MAC )
{
	RecursiveMutexGuard guard( StateMutex );
	int i = FindDevice( MAC );
	if ( i >= 0 )
	{
		return BLE_devices[ i ].addrType;
	}
	return 0; // default to public if not found
}

// Return true if the device data is the same
bool BLE_Device::CompareDevice( uint8_t Index, int rssi, uint8_t* BLEData,
                                uint8_t BLEDataSize, uint8_t* ManufactureData,
                                uint8_t ManufactureDataSize )
{
	RecursiveMutexGuard guard( StateMutex );
	uint8_t modelType = DeviceType( BLEData, BLEDataSize );
	switch ( modelType )
	{
	case BULB_DATA_ID:
	case IOTH_DATA_ID:
	case IOTH_DATA_ID2:
	case BLIND_DATA_ID:
	case WATERLEAK_DATA_ID:
	case PLUG_DATA_ID:
	case METERPRO_DATA_ID:
	case METERPROCO2_DATA_ID: {
		if ( ManufactureDataSize != BLE_devices[ Index ].DataSize - 1 )
		{
			// Different manufacture data size
			return false;
		}
		break;
	}
	case LOCK_DATA_ID:
	case LOCKPRO_DATA_ID:
	case LOCKPRO_V368_DATA_ID: {
		if ( ManufactureDataSize != BLE_devices[ Index ].DataSize - 4 )
		{
			return false;
		}
		break;
	}
	case USE_LONG_DATA_ID: {
		if ( ManufactureDataSize != BLE_devices[ Index ].DataSize - 4 )
		{
			// Different manufacture data size
			return false;
		}
		break;
	}
	default: {
		if ( BLEDataSize != BLE_devices[ Index ].DataSize )
		{
			// Different service data size
			return false;
		}
		break;
	}
	}

	switch ( modelType )
	{
	case PRESENCE_DATA_ID: {
		// Compare the presence sensor differently as there are bytes that
		// change continuosly
		if ( ( BLEData[ 1 ] != BLE_devices[ Index ].Data[ 1 ] ) ||
		     ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( BLEData[ 5 ] != BLE_devices[ Index ].Data[ 5 ] ) )
		{
			return false;
		}

		break;
	}

	case CONTACT_DATA_ID: {
		// Compare the contact sensor differently as there are bytes that change
		// continuosly
		if ( ( BLEData[ 1 ] != BLE_devices[ Index ].Data[ 1 ] ) ||
		     ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( BLEData[ 3 ] != BLE_devices[ Index ].Data[ 3 ] ) ||
		     ( BLEData[ 8 ] != BLE_devices[ Index ].Data[ 8 ] ) )
		{
			return false;
		}

		break;
	}

	case BULB_DATA_ID: {
		// Compare the bulb sensor differently as it uses manufacture data
		if ( ( ManufactureData[ 8 ] != BLE_devices[ Index ].Data[ 9 ] ) ||
		     ( ManufactureData[ 9 ] != BLE_devices[ Index ].Data[ 10 ] ) ||
		     ( ManufactureData[ 10 ] != BLE_devices[ Index ].Data[ 11 ] ) )
		{
			return false;
		}

		break;
	}

	case IOTH_DATA_ID:
	case IOTH_DATA_ID2:
	case METERPRO_DATA_ID: {
		// Compare the IO TH sensor differently as it uses manufacture data
		if ( ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( ManufactureData[ 10 ] != BLE_devices[ Index ].Data[ 11 ] ) ||
		     ( ManufactureData[ 11 ] != BLE_devices[ Index ].Data[ 12 ] ) ||
		     ( ManufactureData[ 12 ] != BLE_devices[ Index ].Data[ 13 ] ) )
		{
			return false;
		}

		break;
	}

	case BLIND_DATA_ID: {
		// Compare the blind / tilt differently as it uses manufacture data
		const uint8_t positionIndex = ( ManufactureDataSize == BLIND_DATASIZE2 - 1 ) ? 10 : 8;
		if ( ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( ManufactureData[ positionIndex ] != BLE_devices[ Index ].Data[ positionIndex + 1 ] ) )
		{
			return false;
		}

		break;
	}

	case WATERLEAK_DATA_ID: {
		// Compare the Water Leak sensor differently as it uses manufacture data
		if ( ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( ManufactureData[ 10 ] != BLE_devices[ Index ].Data[ 11 ] ) )
		{
			return false;
		}

		break;
	}

	case PLUG_DATA_ID: {
		// Compare the plug differently - ignore wifiRSSI (ManufactureData[11])
		// as it fluctuates constantly and would cause push notifications on every scan
		if ( ( ManufactureData[ 9 ] != BLE_devices[ Index ].Data[ 10 ] ) ||
		     ( ManufactureData[ 12 ] != BLE_devices[ Index ].Data[ 13 ] ) ||
		     ( ManufactureData[ 13 ] != BLE_devices[ Index ].Data[ 14 ] ) )
		{
			return false;
		}

		break;
	}

	case METERPROCO2_DATA_ID: {
		// Compare the Meter Pro differently as it uses manufacture data
		if ( ( BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] ) ||
		     ( ManufactureData[ 10 ] != BLE_devices[ Index ].Data[ 11 ] ) ||
		     ( ManufactureData[ 11 ] != BLE_devices[ Index ].Data[ 12 ] ) ||
		     ( ManufactureData[ 12 ] != BLE_devices[ Index ].Data[ 13 ] ) ||
		     ( ManufactureData[ 15 ] != BLE_devices[ Index ].Data[ 16 ] ) ||
		     ( ManufactureData[ 16 ] != BLE_devices[ Index ].Data[ 17 ] ) )
		{
			return false;
		}

		break;
	}

	case LOCK_DATA_ID: {
		if ( BLEDataSize < 3 || BLE_devices[ Index ].DataSize < 4 )
		{
			return false;
		}

		if ( BLEData[ 1 ] != BLE_devices[ Index ].Data[ 1 ] ||
		     BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] )
		{
			return false;
		}

		if ( BLEDataSize > 3 && BLEData[ 3 ] != BLE_devices[ Index ].Data[ 3 ] )
		{
			return false;
		}

		return ManufactureDataSize == BLE_devices[ Index ].DataSize - 4 &&
		       memcmp( ManufactureData, BLE_devices[ Index ].Data + 4, ManufactureDataSize ) == 0;
	}

	case LOCKPRO_DATA_ID: {
		if ( BLEDataSize < 3 || BLE_devices[ Index ].DataSize < 4 )
		{
			return false;
		}

		if ( BLEData[ 1 ] != BLE_devices[ Index ].Data[ 1 ] ||
		     BLEData[ 2 ] != BLE_devices[ Index ].Data[ 2 ] )
		{
			return false;
		}

		if ( BLEDataSize > 3 && BLEData[ 3 ] != BLE_devices[ Index ].Data[ 3 ] )
		{
			return false;
		}

		// Modern Lock Pro state bits live in manufacturer data, so compare it too.
		if ( ManufactureDataSize == 0 ||
		     ( BLE_devices[ Index ].DataSize - 4 ) != ManufactureDataSize )
		{
			return false;
		}

		if ( memcmp( ManufactureData, BLE_devices[ Index ].Data + 4,
		             ManufactureDataSize ) != 0 )
		{
			return false;
		}

		break;
	}

	case LOCKPRO_V368_DATA_ID: {
		return ManufactureDataSize == BLE_devices[ Index ].DataSize - 4 &&
		       memcmp( ManufactureData, BLE_devices[ Index ].Data + 4, ManufactureDataSize ) == 0;
	}

	case USE_LONG_DATA_ID: {
		if ( BLEDataSize >= 7 &&
		     ( MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ||
		       IsExtendedLock( BLEData + 4 ) ) )
		{
			return memcmp( BLEData + 4, BLE_devices[ Index ].Data + 1, 3 ) == 0 &&
			       memcmp( ManufactureData, BLE_devices[ Index ].Data + 4, ManufactureDataSize ) == 0;
		}
		if ( BLEDataSize >= 7 &&
		     ( MatchesLongId( BLEData + 4, PRESENCE2_DATA_LONG_ID1 ) ||
		       MatchesLongId( BLEData + 4, PRESENCE2_DATA_LONG_ID2 ) ) )
		{
			if ( ( ManufactureData[ 9 ] != BLE_devices[ Index ].Data[ 9 + 4 ] ) ||
			     ( ManufactureData[ 10 ] != BLE_devices[ Index ].Data[ 10 + 4 ] ) ||
			     ( ManufactureData[ 12 ] != BLE_devices[ Index ].Data[ 12 + 4 ] ) ||
			     ( ManufactureData[ 13 ] != BLE_devices[ Index ].Data[ 13 + 4 ] ) ) return false;
		}
		break;
	}

	default:
		return ( memcmp( BLE_devices[ Index ].Data, BLEData,
		                 BLE_devices[ Index ].DataSize ) == 0 );
	}

	return true;
}

bool BLE_Device::UpdateDevice( uint8_t Index, int rssi, uint8_t* BLEData,
                               uint8_t BLEDataSize, uint8_t* ManufactureData,
                               uint8_t ManufactureDataSize )
{
	RecursiveMutexGuard guard( StateMutex );
	if ( !ValidateData( BLEData[ 0 ], BLEData, BLEDataSize, ManufactureData,
	                    ManufactureDataSize ) )
	{
		return false;
	}

	uint8_t modelType = DeviceType( BLEData, BLEDataSize );
	switch ( modelType )
	{
	case BULB_DATA_ID:
	case IOTH_DATA_ID:
	case IOTH_DATA_ID2:
	case BLIND_DATA_ID:
	case WATERLEAK_DATA_ID:
	case PLUG_DATA_ID:
	case METERPRO_DATA_ID:
	case METERPROCO2_DATA_ID: {
		memcpy( BLE_devices[ Index ].Data + 1, ManufactureData,
		        ManufactureDataSize );
		BLE_devices[ Index ].Data[ 2 ] = BLEData[ 2 ];
		BLE_devices[ Index ].DataSize = ManufactureDataSize + 1;

		break;
	}

	case LOCK_DATA_ID:
	case LOCKPRO_DATA_ID:
	case LOCKPRO_V368_DATA_ID: {
		BLE_devices[ Index ].Data[ 1 ] = ( BLEDataSize > 1 ) ? BLEData[ 1 ] : 0;
		if ( BLEDataSize > 2 )
		{
			BLE_devices[ Index ].Data[ 2 ] = BLEData[ 2 ];
		}
		BLE_devices[ Index ].Data[ 3 ] = ( BLEDataSize > 3 ) ? BLEData[ 3 ] : 0;
		memcpy( BLE_devices[ Index ].Data + 4, ManufactureData,
		        ManufactureDataSize );
		BLE_devices[ Index ].DataSize = ManufactureDataSize + 4;
		break;
	}

	case USE_LONG_DATA_ID: {
		if ( BLEDataSize >= 7 )
		{
			if ( MatchesLongId( BLEData + 4, CURTAIN4_LONG_ID ) ||
			     IsExtendedLock( BLEData + 4 ) )
			{
				memcpy( BLE_devices[ Index ].Data + 1, BLEData + 4, 3 );
				memcpy( BLE_devices[ Index ].Data + 4, ManufactureData, ManufactureDataSize );
				BLE_devices[ Index ].DataSize = ManufactureDataSize + 4;
				break;
			}
			if ( ( ( PRESENCE2_DATA_LONG_ID1[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 2 ] == BLEData[ 6 ] ) ) ||
			     ( ( PRESENCE2_DATA_LONG_ID2[ 0 ] == BLEData[ 4 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 1 ] == BLEData[ 5 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 2 ] == BLEData[ 6 ] ) ) )
			{
				memcpy( BLE_devices[ Index ].Data + 4, ManufactureData, ManufactureDataSize );
				BLE_devices[ Index ].DataSize = ManufactureDataSize + 4;
				break;
			}
		}
	}

	default: {
		memcpy( BLE_devices[ Index ].Data, BLEData, BLEDataSize );
		BLE_devices[ Index ].DataSize = BLEDataSize;

		break;
	}
	}

	if ( BLEData[ 0 ] == PLUG_DATA_ID )
	{
		// Rate-limit RSSI updates for the plug, but always signal Changed so that
		// meaningful data changes (state, overload, power) push immediately.
		// RSSI-only fluctuations are already filtered out in CompareDevice, so
		// UpdateDevice is only called here when something meaningful has changed.
		uint32_t now = millis();
		if ( ( uint32_t )( now - BLE_devices[ Index ].LastRssiUpdateMs ) >=
		     PLUG_RSSI_UPDATE_MS )
		{
			BLE_devices[ Index ].rssi = rssi;
			BLE_devices[ Index ].LastRssiUpdateMs = now;
		}
	}
	else
	{
		BLE_devices[ Index ].rssi = rssi;
		BLE_devices[ Index ].LastRssiUpdateMs = millis();
	}
	BLE_devices[ Index ].Changed = true;
	Changed = true;

	return true;

	// Serial.printf( "Updated %s @ %i = %c\n", BLE_devices[ Index ].MAC, Index, BLEData[ 0 ] );
	// printHex( BLE_devices[ Index ].Data, BLE_devices[ Index ].DataSize );
}

// Returns false if Index is beyond the last entry
bool BLE_Device::GetSWDevice( uint8_t Index, SWITCHBOT& Device )
{
	RecursiveMutexGuard guard( StateMutex );
	if ( Index < NumDevices )
	{
		if ( !parseDevice( BLE_devices[ Index ], Device ) )
		{
			Serial.printf( "Failed to parse device %i\n", Index );
			return false;
		}
		return true;
	}
	return false;
}

static int AppendLockJson( char* buf, int size, int pos, bool& truncated,
                           const SWITCHBOT& device, const char* model, const char* name )
{
	static const char* states[] = { "locked", "unlocked", "locking", "unlocking",
	                               "locking_stop", "unlocking_stop", "not_fully_locked", "half_locked" };
	const char* state = device.Lock.calibration && device.Lock.status < 8 ? states[ device.Lock.status ] : "unknown";
	return AppendJsonf( buf, size, pos, truncated,
	                    "{\"model\":\"%s\",\"modelName\":\"%s\",\"encrypted\":true,"
	                    "\"battery\":%u,\"calibration\":%s,\"lockStatus\":%u,\"status\":%u,"
	                    "\"lockState\":\"%s\",\"doorOpen\":%s,\"locked\":%s,\"sequence\":%u}}",
	                    model, name, device.Lock.battery, device.Lock.calibration ? "true" : "false",
	                    device.Lock.status, device.Lock.status, state,
	                    device.Lock.doorOpen ? "true" : "false",
	                    device.Lock.calibration && device.Lock.status == 0 ? "true" : "false",
	                    device.Lock.sequence );
}

int BLE_Device::DeviceToJson( uint8_t Index, char* Buf, int BufSize,
                              char* macAddress )
{
	RecursiveMutexGuard guard( StateMutex );
	SWITCHBOT Device;
	if ( GetSWDevice( Index, Device ) )
	{
		bool truncated = false;
		int bytes = AppendJsonf( Buf, BufSize, 0, truncated,
		                        "{\"hubMAC\":\"%s\",\"address\":\"%s\",\"rssi\":%"
		                        "i,\"serviceData\":",
		                        macAddress, Device.MAC, Device.rssi );
		if ( truncated )
		{
			return 0;
		}

		int rem = BufSize - bytes;
		if ( rem < 64 )
		{
			// Not enough room left for the device-specific JSON — bail cleanly
			return 0;
		}

		switch ( Device.model )
		{
		case CURTAIN_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoCurtain\",\"calibration\":"
			    "%s,\"battery\":%i,\"position\":%i,\"lightLevel\":%i}}",
			    Device.model, ( Device.curtain.calibration ? "true" : "false" ),
			    Device.curtain.battery, Device.curtain.position,
			    Device.curtain.lightLevel );

			break;
		}

		case CURTAIN3_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoCurtain3\","
			    "\"calibration\":%s,\"battery\":%i,\"position\":%i,"
			    "\"lightLevel\":%i}}",
			    Device.model, ( Device.curtain.calibration ? "true" : "false" ),
			    Device.curtain.battery, Device.curtain.position,
			    Device.curtain.lightLevel );

			break;
		}

		case CURTAIN4_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoCurtain4\","
			    "\"calibration\":%s,\"battery\":%i,\"position\":%i,"
			    "\"lightLevel\":%i}}",
			    Device.model, ( Device.curtain.calibration ? "true" : "false" ),
			    Device.curtain.battery, Device.curtain.position,
			    Device.curtain.lightLevel );

			break;
		}

		case ROLLERBLIND_DATA_ID:
		case ROLLERBLIND2_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoRollerBlind\","
			    "\"calibration\":%s,\"battery\":%i,\"position\":%i}}",
			    ROLLERBLIND_DATA_ID, ( Device.curtain.calibration ? "true" : "false" ),
			    Device.curtain.battery, Device.curtain.position );

			break;
		}

		case BLIND_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoBlindTilt\","
			                     "\"battery\":%i,\"position\":%i,\"version\":%i}}",
			                     Device.model, Device.blind.battery,
			                     Device.blind.position, Device.blind.version );

			break;
		}

		case BOT_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoHand\",\"mode\":"
			                     "%s,\"battery\":%i,\"state\":%i}}",
			                     Device.model, ( Device.bot.mode ? "true" : "false" ),
			                     Device.bot.battery, Device.bot.state );

			break;
		}

		case LOCK_DATA_ID:
		case LOCKPRO_DATA_ID:
		case LOCKPRO_V368_DATA_ID: {
			if ( Device.model != LOCKPRO_DATA_ID )
			{
				bytes = AppendLockJson( Buf, BufSize, bytes, truncated, Device,
				                        Device.model == LOCK_DATA_ID ? "o" : "$",
				                        Device.model == LOCK_DATA_ID ? "WoLock" : "WoLockPro" );
				break;
			}
			const bool isLockProModel = ( Device.model == LOCKPRO_DATA_ID ) || ( Device.model == LOCKPRO_V368_DATA_ID );
			const bool isLegacyLockPro = ( Device.model == LOCKPRO_V368_DATA_ID );
			const char* modelName = isLockProModel ? "WoSmartLockPro" : "WoSmartLock";
			const char* lockState = "locked";
			if ( Device.Lock.status == 1 )
			{
				lockState = "unlocked";
			}
			else if ( isLockProModel && Device.Lock.status == 3 )
			{
				lockState = "latched";
			}
			else if ( Device.Lock.status == 2 )
			{
				lockState = "jammed";
			}
			else if ( isLegacyLockPro )
			{
				if ( Device.Lock.status == 4 )
				{
					lockState = "locking_stop";
				}
				else if ( Device.Lock.status == 5 )
				{
					lockState = "unlocking_stop";
				}
				else if ( Device.Lock.status == 6 )
				{
					lockState = "not_fully_locked";
				}
				else if ( Device.Lock.status == 255 )
				{
					lockState = "unknown";
				}
			}

			const bool isLockedState = ( Device.Lock.status == 0 ) ||
			                           ( isLockProModel && Device.Lock.status == 3 );

			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"%s\","
			    "\"battery\":%i,\"calibration\":%s,\"status\":%i,"
			    "\"lockState\":\"%s\",\"doorOpen\":%s,\"locked\":%s,"
			    "\"updateFromSecondaryLock\":%s,\"doubleLockMode\":%s,"
			    "\"unclosedAlarm\":%s,\"unlockedAlarm\":%s,"
			    "\"autoLockPaused\":%s,\"nightLatch\":%s,\"sequence\":%i}}",
			    Device.model, modelName,
			    Device.Lock.battery,
			    ( Device.Lock.calibration ? "true" : "false" ),
			    Device.Lock.status,
			    lockState,
			    ( Device.Lock.doorOpen ? "true" : "false" ),
			    ( isLockedState ? "true" : "false" ),
			    ( Device.Lock.updateFromSecondaryLock ? "true" : "false" ),
			    ( Device.Lock.doubleLockMode ? "true" : "false" ),
			    ( Device.Lock.unclosedAlarm ? "true" : "false" ),
			    ( Device.Lock.unlockedAlarm ? "true" : "false" ),
			    ( Device.Lock.autoLockPaused ? "true" : "false" ),
			    ( Device.Lock.nightLatch ? "true" : "false" ),
			    Device.Lock.sequence );

			break;
		}

		case TH_I_DATA_ID:
		case TH_T_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoSensorTH\","
			                     "\"temperature\":{\"c\": "
			                     "%0.1f},\"battery\":%i,\"humidity\":%i}}",
			                     TH_T_DATA_ID, Device.thermometer.temperature,
			                     Device.thermometer.battery,
			                     Device.thermometer.humidity );

			break;
		}

		case PRESENCE_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoPresence\","
			                     "\"motion\":%i,\"battery\":%i,\"light\":%i}}",
			                     'P', Device.Presence.motion,
			                     Device.Presence.battery, Device.Presence.light );

			break;
		}

		case CONTACT_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoContact\",\"motion\":%i,"
			    "\"battery\":%i,\"light\":%i,\"contact\":%i,\"leftOpen\":%i,"
			    "\"lastMotion\":%i,\"lastContact\":%i,\"buttonPresses\":%i,"
			    "\"entryCount\":%i,\"exitCount\":%i}}",
			    Device.model, Device.Contact.motion, Device.Contact.battery,
			    Device.Contact.light, Device.Contact.contact,
			    Device.Contact.leftOpen, Device.Contact.lastMotion,
			    Device.Contact.lastContact, Device.Contact.buttonPresses,
			    Device.Contact.entryCount, Device.Contact.exitCount );

			break;
		}

		case REMOTE_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoRemote\","
			                     "\"data1\":%i,\"data2\":%i,\"data3\":%i}}",
			                     Device.model, Device.Remote.data1,
			                     Device.Remote.data2, Device.Remote.data3 );

			break;
		}

		case BULB_DATA_ID: {
			bytes = AppendJsonf(
			    Buf, BufSize, bytes, truncated,
			    "{\"model\":\"%c\",\"modelName\":\"WoBulb\",\"sequence\":%i,"
			    "\"on_off\":%i,\"dim\":%i,\"lightState\":%i}}",
			    Device.model, Device.Bulb.sequence, Device.Bulb.on_off,
			    Device.Bulb.dim, Device.Bulb.lightState );

			break;
		}

		case IOTH_DATA_ID:
		case IOTH_DATA_ID2: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"WoIOSensor\","
			                     "\"temperature\":{\"c\": "
			                     "%0.1f},\"battery\":%i,\"humidity\":%i}}",
			                     TH_T_DATA_ID, Device.thermometer.temperature,
			                     Device.thermometer.battery,
			                     Device.thermometer.humidity );

			break;
		}

		case WATERLEAK_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":"
			                     "\"WoWaterLeak\",\"battery\":%i,\"status\":%i}}",
			                     Device.model, Device.WaterLeak.battery,
			                     Device.WaterLeak.status );

			break;
		}

		case PLUG_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"Plug\","
			                     "\"state\":%s,\"wifiRSSI\":%i,\"overload\":%s,\"power\":%i}}",
			                     Device.model,
			                     ( Device.Plug.state ? "true" : "false" ),
			                     Device.Plug.wifiRSSI,
			                     ( Device.Plug.overload ? "true" : "false" ),
			                     Device.Plug.power );

			break;
		}

		case METERPRO_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"MeterPro\","
			                     "\"temperature\":{\"c\": "
			                     "%0.1f},\"battery\":%i,\"humidity\":%i}}",
			                     Device.model, Device.thermometer.temperature,
			                     Device.thermometer.battery,
			                     Device.thermometer.humidity );

			break;
		}

		case METERPROCO2_DATA_ID: {
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"model\":\"%c\",\"modelName\":\"MeterPro(CO2)\","
			                     "\"temperature\":{\"c\": "
			                     "%0.1f},\"battery\":%i,\"humidity\":%i, \"co2\":%i}}",
			                     Device.model, Device.MeterProCO2.temperature,
			                     Device.MeterProCO2.battery,
			                     Device.MeterProCO2.humidity,
			                     Device.MeterProCO2.co2 );

			break;
		}

		case USE_LONG_DATA_ID: {
			if ( MatchesLongId( Device.modelTriByte, CURTAIN4_LONG_ID ) )
			{
				bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
				                     "{\"model\":\"c\",\"modelName\":\"WoCurtain4\",\"encrypted\":true,"
				                     "\"calibration\":%s,\"battery\":%u,\"position\":%u,\"moving\":%s,\"lightLevel\":0}}",
				                     Device.curtain.calibration ? "true" : "false", Device.curtain.battery,
				                     Device.curtain.position, Device.curtain.moving ? "true" : "false" );
				break;
			}
			if ( IsExtendedLock( Device.modelTriByte ) )
			{
				const bool ultra = MatchesLongId( Device.modelTriByte, LOCK_ULTRA_LONG_ID );
				const bool ultraMax = IsLockUltraMax( Device.modelTriByte );
				bytes = AppendLockJson( Buf, BufSize, bytes, truncated, Device,
				                        ultra ? "LockUltra" : ultraMax ? "LockUltraMax" : "LockVisionPro",
				                        ultra ? "WoLockUltra" : ultraMax ? "WoLockUltraMax" : "WoLockVisionPro" );
				break;
			}
			if ( ( ( PRESENCE2_DATA_LONG_ID1[ 0 ] == Device.modelTriByte[ 0 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 1 ] == Device.modelTriByte[ 1 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 2 ] == Device.modelTriByte[ 2 ] ) ) ||
			     ( ( PRESENCE2_DATA_LONG_ID2[ 0 ] == Device.modelTriByte[ 0 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 1 ] == Device.modelTriByte[ 1 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 2 ] == Device.modelTriByte[ 2 ] ) ) )
			{
				bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
				                     "{\"model\":\"Presence\",\"modelName\":\"Presence(mm)\","
				                     "\"presence\":%i,\"battery\":%i,\"light\":%i,\"light_level\":%i}}",
				                     Device.Presence.motion,
				                     Device.Presence.battery, Device.Presence.light, Device.Presence.light );
			}
			else
			{
				bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
				                     "{\"error\": \"Unknown model %X, %X, %X\"}}", Device.modelTriByte[ 0 ], Device.modelTriByte[ 1 ], Device.modelTriByte[ 2 ] );
			}
			break;
		}

		default:
			bytes = AppendJsonf( Buf, BufSize, bytes, truncated,
			                     "{\"error\": \"Unknown model %c\"}}", Device.model );
		}

		if ( truncated )
		{
			return 0;
		}

		return bytes;
	}

	return snprintf(
	    Buf, BufSize,
	    "{\"hubMAC\":\"%s\",\"serviceData\":{\"error\": \"Invalid index %i\"}}",
	    macAddress, Index );
}

int BLE_Device::AllToJson( char* Buf, int BufSize, bool OnlyChanged,
                           char* macAddress )
{
	RecursiveMutexGuard guard( StateMutex );

	if ( OnlyChanged )
	{
		Changed = false;
	}

	int totaleBytes = 1;
	*Buf = '[';
	for ( uint8_t i = 0; i < NumDevices; i++ )
	{
		// Leave enough room for the largest device row plus closing bracket/null.
		if ( ( BufSize - totaleBytes ) < 384 )
		{
			break;
		}

		if ( OnlyChanged )
		{
			if ( !BLE_devices[ i ].Changed )
			{
				continue;
			}

			BLE_devices[ i ].Changed = false;
		}

		int bytes = DeviceToJson( i, Buf + totaleBytes, BufSize - totaleBytes,
		                          macAddress );
		if ( bytes > 0 )
		{
			totaleBytes += bytes;
			Buf[ totaleBytes++ ] = ',';
		}
	}

	if ( totaleBytes < 3 )
	{
		Buf[ 1 ] = ']';
		Buf[ 2 ] = 0;
		return 0;
	}

	totaleBytes--;
	Buf[ totaleBytes++ ] = ']';
	Buf[ totaleBytes ] = 0;

	// Serial.println( Buf );

	return totaleBytes;
}

void BLE_Device::ClearChanged()
{
	RecursiveMutexGuard guard( StateMutex );
	for ( uint8_t i = 0; i < NumDevices; i++ )
	{
		BLE_devices[ i ].Changed = false;
	}

	Changed = false;
}

int BLE_Device::GetNumberOfDevices()
{
	RecursiveMutexGuard guard( StateMutex );
	return NumDevices;
}

// ********************************* Private functions
// ********************************************

bool BLE_Device::parseDevice( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	// Set model to 0 incase the device is not valid
	SW_Device.model = 0;

	if ( Device.DataSize < 3 )
	{
		Serial.println( "Failed to parse device: Datasize < 3" );
		return false;
	}

	SW_Device.model = ( Device.Data[ 0 ] & 0x7F );
	CopyString( SW_Device.MAC, sizeof( SW_Device.MAC ), Device.MAC );
	SW_Device.rssi = Device.rssi;

	switch ( SW_Device.model )
	{
	case TH_I_DATA_ID:
	case TH_T_DATA_ID: {
		return parseThermometer( Device, SW_Device );
	}

	case BOT_DATA_ID: {
		return parseBot( Device, SW_Device );
	}

	case LOCK_DATA_ID:
	case LOCKPRO_DATA_ID:
	case LOCKPRO_V368_DATA_ID: {
		return parseLock( Device, SW_Device );
	}

	case CURTAIN_DATA_ID:
	case CURTAIN3_DATA_ID:
	case CURTAIN4_DATA_ID:
	case ROLLERBLIND_DATA_ID:
	case ROLLERBLIND2_DATA_ID: {
		return parseCurtain( Device, SW_Device );
	}

	case PRESENCE_DATA_ID: {
		return parsePresence( Device, SW_Device );
	}

	case CONTACT_DATA_ID: {
		return parseContac( Device, SW_Device );
	}

	case REMOTE_DATA_ID: {
		return parseRemote( Device, SW_Device );
	}

	case BULB_DATA_ID: {
		return parseBulb( Device, SW_Device );
	}

	case IOTH_DATA_ID:
	case IOTH_DATA_ID2: {
		return parseIOTH( Device, SW_Device );
	}

	case BLIND_DATA_ID: {
		return parseBlind( Device, SW_Device );
	}

	case WATERLEAK_DATA_ID: {
		return parseWaterLeak( Device, SW_Device );
	}

	case PLUG_DATA_ID: {
		return parsePlug( Device, SW_Device );
	}

	case METERPRO_DATA_ID: {
		return parseMeterPro( Device, SW_Device );
	}

	case METERPROCO2_DATA_ID: {
		return parseMeterProCO2( Device, SW_Device );
	}

	case USE_LONG_DATA_ID: {
		memcpy( SW_Device.modelTriByte, Device.Data + 1, 3 );
		if ( MatchesLongId( Device.Data + 1, CURTAIN4_LONG_ID ) )
		{
			if ( Device.DataSize < 19 ) return false;
			const uint8_t* mfg = Device.Data + 6;
			SW_Device.curtain.calibration = ( mfg[ 7 ] & 1 ) != 0;
			SW_Device.curtain.position = mfg[ 8 ] & 0x7f;
			SW_Device.curtain.moving = ( mfg[ 8 ] & 0x80 ) != 0;
			SW_Device.curtain.battery = mfg[ 12 ] & 0x7f;
			SW_Device.curtain.lightLevel = 0;
			return true;
		}
		if ( IsExtendedLock( Device.Data + 1 ) )
		{
			return parseLock( Device, SW_Device );
		}
		if ( ( ( PRESENCE2_DATA_LONG_ID1[ 0 ] == Device.Data[ 1 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 1 ] == Device.Data[ 2 ] ) && ( PRESENCE2_DATA_LONG_ID1[ 2 ] == Device.Data[ 3 ] ) ) ||
		     ( ( PRESENCE2_DATA_LONG_ID2[ 0 ] == Device.Data[ 1 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 1 ] == Device.Data[ 2 ] ) && ( PRESENCE2_DATA_LONG_ID2[ 2 ] == Device.Data[ 3 ] ) ) )
		{
			return parsePresence2( Device, SW_Device );
		}
		Serial.printf( "Failed to parse device: Unrecognised device tri-type: %X, %X, %X\n", Device.Data[ 1 ], Device.Data[ 2 ], Device.Data[ 3 ] );
		return false;
	}
	}

	Serial.printf( "Failed to parse device: Unrecognised device type: %X", Device.Data[ 0 ] );
	return false;
}

bool BLE_Device::parseBot( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < BOT_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];

	SW_Device.bot.mode =
	    ( ( byte1 & 0b10000000 ) !=
	      0 ); // Whether the light switch Add-on is used or not
	SW_Device.bot.state = ( ( byte1 & 0b01000000 ) !=
	                        0 );                // Whether the switch status is ON or OFF
	SW_Device.bot.battery = byte2 & 0b01111111; // %

	// Serial.printf( "Bot: MAC = %s, state = %i, battery = %i\n", Device.MAC,
	// SW_Device.bot.state, SW_Device.bot.battery );
	return true;
}

bool BLE_Device::parseLock( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( SW_Device.model == LOCK_DATA_ID || SW_Device.model == LOCKPRO_V368_DATA_ID ||
	     SW_Device.model == USE_LONG_DATA_ID )
	{
		const bool classic = SW_Device.model == LOCK_DATA_ID;
		if ( Device.DataSize < ( classic ? 15 : 18 ) ) return false;
		const uint8_t* mfg = Device.Data + 6;
		memset( &SW_Device.Lock, 0, sizeof( SW_Device.Lock ) );
		SW_Device.Lock.sequence = mfg[ 6 ];
		SW_Device.Lock.calibration = ( mfg[ 7 ] & 0x80 ) != 0;
		SW_Device.Lock.status = classic ? ( ( mfg[ 7 ] >> 4 ) & 7 ) : ( ( mfg[ 7 ] >> 3 ) & 15 );
		SW_Device.Lock.doorOpen = classic ? ( ( mfg[ 7 ] & 4 ) != 0 ) : ( ( mfg[ 8 ] & 16 ) != 0 );
		SW_Device.Lock.battery = ( classic ? Device.Data[ 2 ] : mfg[ 9 ] ) & 0x7f;
		SW_Device.Lock.doubleLockMode = classic ? ( ( mfg[ 8 ] & 0x80 ) != 0 ) : ( ( mfg[ 10 ] & 0x80 ) != 0 );
		SW_Device.Lock.unclosedAlarm = classic ? ( ( mfg[ 8 ] & 0x20 ) != 0 ) : ( ( mfg[ 11 ] & 0x80 ) != 0 );
		SW_Device.Lock.unlockedAlarm = classic ? ( ( mfg[ 8 ] & 0x10 ) != 0 ) : ( ( mfg[ 11 ] & 0x40 ) != 0 );
		SW_Device.Lock.autoLockPaused = classic ? ( ( mfg[ 8 ] & 2 ) != 0 ) : ( ( mfg[ 8 ] & 8 ) != 0 );
		return true;
	}
	if ( Device.DataSize < LOCK_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = ( Device.DataSize > 3 ) ? Device.Data[ 3 ] : 0;
	bool isLockProModel = ( SW_Device.model == LOCKPRO_DATA_ID ) || ( SW_Device.model == LOCKPRO_V368_DATA_ID );
	bool isLegacyLockPro = ( SW_Device.model == LOCKPRO_V368_DATA_ID );
	bool hasMfgData = ( Device.DataSize >= 4 );
	uint8_t mfg7 = ( Device.DataSize >= 12 ) ? Device.Data[ 11 ] : 0;
	uint8_t mfg8 = ( Device.DataSize >= 13 ) ? Device.Data[ 12 ] : 0;
	uint8_t mfg9 = ( Device.DataSize >= 14 ) ? Device.Data[ 13 ] : 0;
	uint8_t mfg11 = ( Device.DataSize >= 16 ) ? Device.Data[ 15 ] : 0;

	SW_Device.Lock.updateFromSecondaryLock = false;
	SW_Device.Lock.doubleLockMode = false;
	SW_Device.Lock.unclosedAlarm = false;
	SW_Device.Lock.unlockedAlarm = false;
	SW_Device.Lock.autoLockPaused = false;
	SW_Device.Lock.nightLatch = false;
	SW_Device.Lock.sequence = byte3;
	SW_Device.Lock.battery = byte2 & 0x7F;

	if ( hasMfgData && isLockProModel && isLegacyLockPro )
	{
		// Lock Pro '$' model mapping: status inferred from manufacturer byte[9].
		SW_Device.Lock.calibration = ( ( mfg7 & 0x80 ) != 0 );

		uint8_t mask30 = mfg9 & 0x30;
		uint8_t mask08 = mfg9 & 0x08;
		if ( mask30 == 0x30 )
		{
			SW_Device.Lock.status = 3; // latched
			SW_Device.Lock.nightLatch = true;
		}
		else if ( mask08 == 0x08 )
		{
			SW_Device.Lock.status = 1; // unlocked
			SW_Device.Lock.nightLatch = false;
		}
		else
		{
			SW_Device.Lock.status = 0; // locked
			SW_Device.Lock.nightLatch = false;
		}

		// Door contact is decoded from service data bit4. Manufacturer byte[8]
		// changes with lock transitions and is not stable for door state.
		SW_Device.Lock.doorOpen = ( ( byte1 & 0x10 ) != 0 );
		SW_Device.Lock.autoLockPaused = ( ( mfg8 & 0x20 ) != 0 );
		SW_Device.Lock.unclosedAlarm = ( ( mfg11 & 0x80 ) != 0 );
		SW_Device.Lock.unlockedAlarm = ( ( mfg11 & 0x40 ) != 0 );
	}
	else
	{
		// Latest v4.x lock parsing from serviceData only.
		uint8_t statusCode = ( byte1 & 0x0F );
		if ( statusCode == 1 )
		{
			SW_Device.Lock.status = 1; // unlocked
		}
		else if ( statusCode == 2 )
		{
			SW_Device.Lock.status = 2; // jammed
		}
		else
		{
			SW_Device.Lock.status = 0; // locked
		}

		SW_Device.Lock.doorOpen = ( ( byte1 & 0x10 ) != 0 );
		SW_Device.Lock.calibration = ( ( byte1 & 0x80 ) != 0 );

		if ( isLockProModel && Device.DataSize >= 14 )
		{
			// Refine Lock Pro state from manufacturer byte[9]:
			// 0xB0 => latched, 0x88 => unlocked, 0x80 => locked.
			uint8_t mask30 = mfg9 & 0x30;
			uint8_t mask08 = mfg9 & 0x08;

			if ( mask30 == 0x30 )
			{
				SW_Device.Lock.status = 3; // latched
				SW_Device.Lock.nightLatch = true;
			}
			else if ( mask08 == 0x08 )
			{
				SW_Device.Lock.status = 1; // unlocked
				SW_Device.Lock.nightLatch = false;
			}
			else
			{
				SW_Device.Lock.status = 0; // locked
				SW_Device.Lock.nightLatch = false;
			}
		}
	}

	return true;
}

bool BLE_Device::parseCurtain( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( ( SW_Device.model == ROLLERBLIND_DATA_ID ) || ( SW_Device.model == ROLLERBLIND2_DATA_ID ) )
	{
		if ( Device.DataSize < ROLLERBLIND_DATA_SIZE )
		{
			return false;
		}

		uint8_t byte1 = Device.Data[ 1 ];
		uint8_t byte2 = Device.Data[ 2 ];
		uint8_t byte3 = Device.Data[ 3 ];

		SW_Device.curtain.calibration = ( ( byte1 & 0b01000000 ) != 0 );
		SW_Device.curtain.battery = ( byte2 & 0b01111111 );
		SW_Device.curtain.position = ( byte3 & 0b01111111 );
		SW_Device.curtain.moving = false;
		SW_Device.curtain.lightLevel = 0;
		return true;
	}

	if ( ( Device.DataSize < CURTAIN_DATA_SIZE ) &&
	     ( Device.DataSize < CURTAIN3_DATA_SIZE ) &&
	     ( Device.DataSize < CURTAIN4_DATA_SIZE ) )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = Device.Data[ 3 ];
	uint8_t byte4 = Device.Data[ 4 ];

	SW_Device.curtain.calibration =
	    ( ( byte1 & 0b01000000 ) !=
	      0 );                                          // Whether the calibration is completed
	SW_Device.curtain.battery = ( byte2 & 0b01111111 ); // %
	SW_Device.curtain.position =
	    ( byte3 & 0b01111111 ); // current position %
	SW_Device.curtain.moving = ( byte3 & 0b10000000 ) != 0 ? true : false;
	SW_Device.curtain.lightLevel =
	    ( byte4 >> 4 ) & 0b00001111; // light sensor level (1-10)

	// Serial.printf( "Curtain: MAC = %s, position = %i, battery = %i\n",
	// Device.MAC, SW_Device.curtain.position, SW_Device.curtain.battery );

	return true;
}

bool BLE_Device::parseBlind( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( ( Device.DataSize != BLIND_DATASIZE ) &&
	     ( Device.DataSize != BLIND_DATASIZE2 ) )
	{
		Serial.printf( "Failed to parse Blind: MAC = %s, data size = %i\n",
		               Device.MAC, Device.DataSize );
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	SW_Device.blind.battery = ( byte2 & 0b01111111 ); // %

	if ( Device.DataSize == BLIND_DATASIZE2 )
	{
		uint8_t byte11 = Device.Data[ 11 ];
		SW_Device.blind.position =
		    ( byte11 & 0b01111111 ); // current position %
		SW_Device.blind.version = 2;
	}
	else
	{
		uint8_t byte11 = Device.Data[ 9 ];
		SW_Device.blind.position =
		    ( byte11 & 0b01111111 ); // current position %
		SW_Device.blind.version = 2;
	}
	// Serial.printf( "Blind: MAC = %s, battery = %i\n", Device.MAC,
	// SW_Device.blind.battery );

	return true;
}

bool BLE_Device::parseIOTH( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < IOTH_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte10 = Device.Data[ 11 ];
	uint8_t byte11 = Device.Data[ 12 ];
	uint8_t byte12 = Device.Data[ 13 ];

	float temp_sign = ( byte11 & 0b10000000 ) ? 1 : -1;
	SW_Device.thermometer.temperature =
	    temp_sign * ( ( float )( byte11 & 0b01111111 ) +
	                  ( ( float )( byte10 & 0b01111111 ) / 10 ) );

	//    Serial.printf("W temp = %f, %f, %f, %f\n", temp_sign, (float)(byte11 &
	//    0b01111111), ((float)(byte10 & 0b01111111) / 10),
	//    SW_Device.thermometer.temperature);

	SW_Device.thermometer.humidity = ( byte12 & 0b01111111 );
	SW_Device.thermometer.battery = ( byte2 & 0b01111111 );

	// Serial.printf( "Thermometer: MAC = %s, temperature = %0.1f, humidity =
	// %i, battery = %i\n", Device.MAC, SW_Device.thermometer.temperature,
	// SW_Device.thermometer.humidity, SW_Device.thermometer.battery );

	return true;
}

bool BLE_Device::parseThermometer( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize != TH_I_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = Device.Data[ 3 ];
	uint8_t byte4 = Device.Data[ 4 ];
	uint8_t byte5 = Device.Data[ 5 ];

	int temp_sign = ( byte4 & 0b10000000 ) ? 1 : -1;
	SW_Device.thermometer.temperature =
	    temp_sign * ( ( byte4 & 0b01111111 ) + ( ( float )( byte3 & 0b01111111 ) / 10 ) );

	SW_Device.thermometer.humidity = ( byte5 & 0b01111111 );
	SW_Device.thermometer.battery = ( byte2 & 0b01111111 );

	// Serial.printf( "Thermometer: MAC = %s, temperature = %0.1f, humidity =
	// %i, battery = %i\n", Device.MAC, SW_Device.thermometer.temperature,
	// SW_Device.thermometer.humidity, SW_Device.thermometer.battery );

	return true;
}

bool BLE_Device::parsePresence( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize != PRESENCE_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = Device.Data[ 3 ];
	uint8_t byte4 = Device.Data[ 4 ];
	uint8_t byte5 = Device.Data[ 5 ];

	SW_Device.Presence.light = ( ( byte5 & 0b00000011 ) == 2 );
	SW_Device.Presence.motion = ( ( byte1 & 0b01000000 ) == 0b01000000 );
	SW_Device.Presence.battery = ( byte2 & 0b01111111 );

	// Serial.printf( "Presence: MAC = %s, motion = %i, light = %i, battery =
	// %i\n", Device.MAC, SW_Device.Presence.motion, SW_Device.Presence.light,
	// SW_Device.Presence.battery );

	return true;
}

bool BLE_Device::parsePresence2( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < PRESENCE2_DATA_SIZE + 4 )
	{
		return false;
	}
	SW_Device.modelTriByte[ 0 ] = Device.Data[ 1 ];
	SW_Device.modelTriByte[ 1 ] = Device.Data[ 2 ];
	SW_Device.modelTriByte[ 2 ] = Device.Data[ 3 ];

	uint8_t byte7 = Device.Data[ 7 + 4 + 2 ];
	uint8_t byte11 = Device.Data[ 11 + 4 + 2 ];

	SW_Device.Presence.light = ( byte11 & 0x0F );
	SW_Device.Presence.motion = ( ( byte7 & 0x40 ) != 0 );
	SW_Device.Presence.battery = ( ( byte7 >> 2 ) & 0x03 );

	// Serial.printf( "Presence: MAC = %s, motion = %i, light = %i, battery =
	// %i\n", Device.MAC, SW_Device.Presence.motion, SW_Device.Presence.light,
	// SW_Device.Presence.battery );

	return true;
}

bool BLE_Device::parseContac( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize != CONTACT_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = Device.Data[ 3 ];
	uint8_t byte4 = Device.Data[ 4 ];
	uint8_t byte5 = Device.Data[ 5 ];
	uint8_t byte6 = Device.Data[ 6 ];
	uint8_t byte7 = Device.Data[ 7 ];
	uint8_t byte8 = Device.Data[ 8 ];

	SW_Device.Contact.motion = ( ( byte1 & 0b01000000 ) == 0b01000000 );
	SW_Device.Contact.battery = ( byte2 & 0b01111111 );
	SW_Device.Contact.light = ( byte3 & 0b00000001 ) == 0b00000001;
	SW_Device.Contact.contact = ( ( byte3 & 0b00000110 ) != 0 );
	SW_Device.Contact.leftOpen = ( ( byte3 & 0b00000100 ) != 0 );
	SW_Device.Contact.lastMotion = ( byte4 * 256 ) + byte5;
	SW_Device.Contact.lastContact = ( byte6 * 256 ) + byte7;
	SW_Device.Contact.buttonPresses =
	    ( byte8 & 0b00001111 ); // Increments every time button is pressed
	SW_Device.Contact.entryCount =
	    ( ( byte8 >> 6 ) &
	      0b00000011 ); // Increments every time someone enters
	SW_Device.Contact.exitCount =
	    ( ( byte8 >> 4 ) &
	      0b00000011 ); // Increments every time someone exits

	// Serial.printf( "Contact: MAC = %s, contact = %i, motion = %i, light = %i,
	// left open = %i, button presses = %i, entry count = %i, exit count = %i,
	// battery = %i\n", Device.MAC, SW_Device.Contact.contact,
	// SW_Device.Presence.motion, SW_Device.Presence.light,
	// SW_Device.Contact.leftOpen, SW_Device.Contact.buttonPresses,
	// SW_Device.Contact.entryCount, SW_Device.Contact.exitCount,
	// SW_Device.Presence.battery );

	return true;
}

bool BLE_Device::parseRemote( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize != REMOTE_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte1 = Device.Data[ 1 ];
	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte3 = Device.Data[ 3 ];

	SW_Device.Remote.data1 = byte1;
	SW_Device.Remote.data2 = byte2;
	SW_Device.Remote.data3 = byte3;

	// Serial.printf( "Remote: MAC = %s, %02x %02x %02x\n", Device.MAC, byte1,
	// byte2, byte3 );

	return true;
}

bool BLE_Device::parseBulb( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize != BULB_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte8 = Device.Data[ 9 ];
	uint8_t byte9 = Device.Data[ 10 ];
	uint8_t byte10 = Device.Data[ 11 ];

	SW_Device.Bulb.sequence = byte8;
	SW_Device.Bulb.on_off = ( ( byte9 & 0x80 ) == 0x80 );
	SW_Device.Bulb.dim = ( byte9 & 0x7F );
	SW_Device.Bulb.lightState = ( byte10 & 0x03 );

	// Serial.printf( "Bulb: MAC = %s, Sequence = %i, On_Off = %i, Dim = %i,
	// LightState = %i\n", Device.MAC, SW_Device.Bulb.sequence,
	// SW_Device.Bulb.on_off, SW_Device.Bulb.dim, SW_Device.Bulb.lightState );

	return true;
}

bool BLE_Device::parseWaterLeak( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < WATERLEAK_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte10 = Device.Data[ 11 ];

	SW_Device.WaterLeak.status = ( byte10 & 0x01 );
	SW_Device.WaterLeak.battery = ( byte2 & 0b01111111 );

	// Serial.printf( "Water Leak: MAC = %s, StatUS = %i\n", Device.MAC,
	// SW_Device.WaterLeak.Status );

	return true;
}

bool BLE_Device::parsePlug( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < PLUG_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte9 = Device.Data[ 10 ];
	uint8_t byte11 = Device.Data[ 12 ];
	uint8_t byte12 = Device.Data[ 13 ];
	uint8_t byte13 = Device.Data[ 14 ];

	SW_Device.Plug.state = ( ( byte9 & 0b10000000 ) != 0 );
	SW_Device.Plug.wifiRSSI = byte11;
	SW_Device.Plug.overload = ( ( byte12 & 0b10000000 ) != 0 );
	SW_Device.Plug.power = ( ( byte12 & 0b01111111 ) * 256 ) + byte13;
	return true;
}

bool BLE_Device::parseMeterPro( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < METERPRO_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte10 = Device.Data[ 11 ];
	uint8_t byte11 = Device.Data[ 12 ];
	uint8_t byte12 = Device.Data[ 13 ];

	float temp_sign = ( byte11 & 0b10000000 ) ? 1 : -1;
	SW_Device.thermometer.temperature =
	    temp_sign * ( ( float )( byte11 & 0b01111111 ) +
	                  ( ( float )( byte10 & 0b01111111 ) / 10 ) );

	//    Serial.printf("W temp = %f, %f, %f, %f\n", temp_sign, (float)(byte11 &
	//    0b01111111), ((float)(byte10 & 0b01111111) / 10),
	//    SW_Device.thermometer.temperature);

	SW_Device.thermometer.humidity = ( byte12 & 0b01111111 );
	SW_Device.thermometer.battery = ( byte2 & 0b01111111 );

	// Serial.printf( "Thermometer: MAC = %s, temperature = %0.1f, humidity =
	// %i, battery = %i\n", Device.MAC, SW_Device.thermometer.temperature,
	// SW_Device.thermometer.humidity, SW_Device.thermometer.battery );

	return true;
}

bool BLE_Device::parseMeterProCO2( BLE_DEVICE& Device, SWITCHBOT& SW_Device )
{
	if ( Device.DataSize < METERPROCO2_DATA_SIZE )
	{
		return false;
	}

	uint8_t byte2 = Device.Data[ 2 ];
	uint8_t byte10 = Device.Data[ 11 ];
	uint8_t byte11 = Device.Data[ 12 ];
	uint8_t byte12 = Device.Data[ 13 ];
	uint8_t byte15 = Device.Data[ 16 ];
	uint8_t byte16 = Device.Data[ 17 ];

	float temp_sign = ( byte11 & 0b10000000 ) ? 1 : -1;
	SW_Device.MeterProCO2.temperature =
	    temp_sign * ( ( float )( byte11 & 0b01111111 ) +
	                  ( ( float )( byte10 & 0b01111111 ) / 10 ) );

	//    Serial.printf("W temp = %f, %f, %f, %f\n", temp_sign, (float)(byte11 &
	//    0b01111111), ((float)(byte10 & 0b01111111) / 10),
	//    SW_Device.MeterProCO2.temperature);

	SW_Device.MeterProCO2.humidity = ( byte12 & 0b01111111 );
	SW_Device.MeterProCO2.battery = ( byte2 & 0b01111111 );
	SW_Device.MeterProCO2.co2 = ( byte15 * 256 ) + byte16;

	// Serial.printf( "MeterProCO2: MAC = %s, temperature = %0.1f, humidity =
	// %i, battery = %i\n", Device.MAC, SW_Device.MeterProCO2.temperature,
	// SW_Device.MeterProCO2.humidity, SW_Device.MeterProCO2.battery );

	return true;
}

//=============================================================================================
// ClientCallbacks Class

ClientCallbacks::ClientCallbacks()
{
	memset( Callbacks, 0, sizeof( Callbacks ) );
	NumCallbacks = 0;
}

ClientCallbacks::~ClientCallbacks()
{
}

bool ClientCallbacks::Add( const char* url, unsigned long t )
{
	if ( ( url == nullptr ) || ( *url == 0 ) )
	{
		// Serial.println( "Request to add URI failed: URI is not defined" );
		return false;
	}

	Serial.printf( "Request to add: %s\n", url );

	for ( uint8_t i = 0; i < NumCallbacks; i++ )
	{
		if ( strcmp( Callbacks[ i ].url, url ) == 0 )
		{
			Callbacks[ i ].activatedTime = t;
			Callbacks[ i ].refusals = 0;
			// Serial.println( "Request OK, URI is already registered." );
			return true;
		}
	}

	if ( NumCallbacks >= ( int )( sizeof( Callbacks ) / sizeof( Callbacks[ 0 ] ) ) )
	{
		Serial.println( "Request failed, callback list is full." );
		return false;
	}

	Callbacks[ NumCallbacks ].activatedTime = t;
	Callbacks[ NumCallbacks ].refusals = 0;
	CopyString( Callbacks[ NumCallbacks ].url, sizeof( Callbacks[ NumCallbacks ].url ), url );
	NumCallbacks++;

	Serial.printf( "Request OK, URI %s has been added.\n", url );

	return true;
}

bool ClientCallbacks::Find( const char* base_url, char* full_url, int bufSize )
{
	if ( ( base_url == nullptr ) || ( *base_url == 0 ) )
	{
		return false;
	}

	for ( uint8_t i = 0; i < NumCallbacks; i++ )
	{
		if ( strstr( Callbacks[ i ].url, base_url ) != nullptr )
		{
			if ( bufSize <= 0 )
			{
				return false;
			}
			CopyString( full_url, bufSize, Callbacks[ i ].url );
			return true;
		}
	}

	return false;
}

bool ClientCallbacks::Get( uint8_t Index, char* buf, int BufLength )
{
	if ( Index < NumCallbacks )
	{
		if ( BufLength <= 0 )
		{
			return false;
		}
		CopyString( buf, BufLength, Callbacks[ Index ].url );
		return true;
	}

	return false;
}

bool ClientCallbacks::Remove( uint8_t Index )
{
	if ( Callbacks[ Index ].refusals > 10 )
	{
		Serial.printf( "Removing client %s as too many contiguous refusals\n", Callbacks[ Index ].url );
	}
	else
	{
		Serial.printf( "Removing expired client %s\n", Callbacks[ Index ].url );
	}

	for ( int8_t x = Index; x < NumCallbacks - 1; x++ )
	{
		Callbacks[ x ] = Callbacks[ x + 1 ];
	}

	NumCallbacks--;
	return true;
}

bool ClientCallbacks::Remove( const char* url )
{
	if ( ( url == nullptr ) || ( *url == 0 ) )
	{
		return false;
	}

	for ( uint8_t i = 0; i < NumCallbacks; i++ )
	{
		// Search for the entry
		if ( strcmp( Callbacks[ i ].url, url ) == 0 )
		{
			// Found it so remove it.
			return Remove( i );
		}
	}

	return false;
}

void ClientCallbacks::addRefusal( uint8_t Index )
{
	if ( Index < NumCallbacks )
	{
		Callbacks[ Index ].refusals++;
	}
}

void ClientCallbacks::resetRefusal( uint8_t Index )
{
	if ( Index < NumCallbacks )
	{
		Callbacks[ Index ].refusals = 0;
	}
}

void ClientCallbacks::Check( unsigned long t )
{
	const unsigned long timeoutMs = 5UL * 60UL * 1000UL;
	for ( uint8_t i = 0; i < NumCallbacks; i++ )
	{
		if ( ( ( unsigned long )( t - Callbacks[ i ].activatedTime ) > timeoutMs ) || ( Callbacks[ i ].refusals > 10 ) )
		{
			Remove( i );
			i--;
		}
	}
}

bool ClientCallbacks::HasCallbacks()
{
	return ( NumCallbacks > 0 );
}

CommandQ::CommandQ()
{
#ifdef ARDUINO
	QueueMutex = xSemaphoreCreateRecursiveMutex();
#else
	QueueMutex = nullptr;
#endif
	NumQd = 0;
	QEntry = 0;
	QExit = 0;
}

CommandQ::~CommandQ()
{
#ifdef ARDUINO
	if ( QueueMutex != nullptr )
	{
		vSemaphoreDelete( static_cast<SemaphoreHandle_t>( QueueMutex ) );
	}
#endif
}

// Searche the queue to see if that request is already there
bool CommandQ::Find( const char* Address, const uint8_t* Data, uint8_t DataLen )
{
	RecursiveMutexGuard guard( QueueMutex );
	if ( ( Address == nullptr ) || ( Data == nullptr ) || ( DataLen == 0 ) )
	{
		return false;
	}

	for ( int i = 0; i < NumQd; i++ )
	{
		int idx = QExit + i;
		if ( idx >= QSize )
		{
			idx -= QSize;
		}

		BLE_COMMAND* entry = &Callbacks[ idx ];
		if ( strncmp( entry->Address, Address, sizeof( entry->Address ) ) != 0 )
		{
			// No match so check next entry
			continue;
		}

		if ( entry->DataLen != DataLen )
		{
			continue;
		}

		if ( memcmp( entry->Data, Data, DataLen ) != 0 )
		{
			// No match so check next entry
			continue;
		}

		return true;
	}

	return false;
}

bool CommandQ::Push( const char* Address, const uint8_t* Data, uint8_t DataLen, const char* ReplyTo )
{
	RecursiveMutexGuard guard( QueueMutex );
	if ( ( Address == nullptr ) || ( Data == nullptr ) || ( ReplyTo == nullptr ) ||
	     ( DataLen == 0 ) || ( DataLen > sizeof( BLE_COMMAND::Data ) ) )
	{
		return false;
	}

	if ( NumQd < QSize )
	{
		NumQd++;

		BLE_COMMAND* entry = &Callbacks[ QEntry++ ];
		if ( QEntry == QSize )
		{
			// Wrap entry index back to the beggining
			QEntry = 0;
		}

		CopyString( entry->Address, sizeof( entry->Address ), Address );
		CopyString( entry->ReplyTo, sizeof( entry->ReplyTo ), ReplyTo );
		memcpy( entry->Data, Data, DataLen );
		entry->DataLen = DataLen;

		return true;
	}

	return false;
}

bool CommandQ::Pop( BLE_COMMAND* pBLE_Command )
{
	RecursiveMutexGuard guard( QueueMutex );
	if ( NumQd > 0 )
	{
		NumQd--;

		BLE_COMMAND* pEntry = &Callbacks[ QExit++ ];
		memcpy( pBLE_Command, pEntry, sizeof( BLE_COMMAND ) );

		if ( QExit == QSize )
		{
			// Wrap entry index back to the beggining
			QExit = 0;
		}

		return true;
	}

	return false;
}
