#include "../BLE_Device.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

TestSerial Serial;
uint32_t testMillis = 1000;

static void checkJson( BLE_Device& devices, const char* expected )
{
	char json[ 512 ];
	char hub[] = "AA:BB:CC:DD:EE:FF";
	assert( devices.DeviceToJson( 0, json, sizeof( json ), hub ) > 0 );
	assert( strstr( json, expected ) != nullptr );
}

static void testChangedDevices()
{
	BLE_Device devices;
	uint8_t data[] = { 'H', 0, 80 };
	char json[ 1024 ];
	char hub[] = "AA:BB:CC:DD:EE:FF";
	bool updated = false;

	bool failed = false;
	assert( !devices.AddDevice( "11:22:33:44:55:667", -50, 0, data, sizeof( data ), nullptr, 0, &updated, &failed ) );
	assert( failed && devices.GetNumberOfDevices() == 0 );
	assert( devices.AddDevice( "11:22:33:44:55:66", -50, 0, data, sizeof( data ), nullptr, 0, &updated ) );
	assert( updated && devices.HasChanged() );
	assert( devices.AllToJson( json, sizeof( json ), true, hub ) > 0 );
	assert( strstr( json, "11:22:33:44:55:66" ) != nullptr );
	assert( !devices.HasChanged() );
	assert( devices.AllToJson( json, sizeof( json ), true, hub ) == 0 );
	assert( strcmp( json, "[]" ) == 0 );
	assert( devices.AddDevice( "11:22:33:44:55:66", -50, 0, data, sizeof( data ), nullptr, 0, &updated ) );
	assert( !updated && !devices.HasChanged() );

	data[ 2 ] = 79;
	assert( devices.AddDevice( "11:22:33:44:55:66", -50, 0, data, sizeof( data ), nullptr, 0, &updated ) );
	assert( updated && devices.HasChanged() );
	assert( devices.AllToJson( json, sizeof( json ), true, hub ) > 0 );
	assert( strstr( json, "\"battery\":79" ) != nullptr );
}

static void testCallbacks()
{
	ClientCallbacks callbacks;
	char url[ 64 ];
	assert( !callbacks.Add( nullptr, 0 ) );
	assert( !callbacks.Add( "", 0 ) );
	assert( callbacks.Add( "http://one", 100 ) );
	assert( callbacks.Add( "http://two", 100 ) );
	assert( callbacks.Add( "http://one", 200 ) );
	assert( callbacks.Find( "one", url, sizeof( url ) ) );
	assert( strcmp( url, "http://one" ) == 0 );
	char shortUrl[ 5 ];
	assert( callbacks.Find( "one", shortUrl, sizeof( shortUrl ) ) );
	assert( strcmp( shortUrl, "http" ) == 0 );
	assert( callbacks.Get( 0, shortUrl, 1 ) );
	assert( shortUrl[ 0 ] == '\0' );
	callbacks.Check( 300101 );
	assert( callbacks.HasCallbacks() );
	assert( callbacks.Get( 0, url, sizeof( url ) ) );
	assert( strcmp( url, "http://one" ) == 0 );
	assert( !callbacks.Get( 1, url, sizeof( url ) ) );
	callbacks.Check( 300200 );
	assert( callbacks.HasCallbacks() );
	callbacks.Check( 300201 );
	assert( !callbacks.HasCallbacks() );

	assert( callbacks.Add( "http://one", 400000 ) );
	assert( callbacks.Add( "http://two", 400000 ) );
	for ( int i = 0; i < 11; i++ )
	{
		callbacks.addRefusal( 0 );
		callbacks.addRefusal( 1 );
	}
	callbacks.Check( 400001 );
	assert( !callbacks.HasCallbacks() );
}

static void testCommandQueue()
{
	CommandQ queue;
	BLE_COMMAND command;
	uint8_t data[] = { 0x57, 0x01 };
	const char* mac = "11:22:33:44:55:66";
	assert( !queue.Pop( &command ) );
	assert( !queue.Push( mac, data, 0, "client" ) );
	assert( !queue.Push( mac, nullptr, sizeof( data ), "client" ) );
	for ( int i = 0; i < 20; i++ )
	{
		data[ 1 ] = static_cast<uint8_t>( i );
		assert( queue.Push( mac, data, sizeof( data ), "client" ) );
	}
	assert( !queue.Push( mac, data, sizeof( data ), "client" ) );
	for ( int i = 0; i < 10; i++ )
	{
		assert( queue.Pop( &command ) );
		assert( command.DataLen == 2 && command.Data[ 1 ] == i );
		assert( strcmp( command.Address, mac ) == 0 );
		assert( strcmp( command.ReplyTo, "client" ) == 0 );
	}
	for ( int i = 20; i < 30; i++ )
	{
		data[ 1 ] = static_cast<uint8_t>( i );
		assert( queue.Push( mac, data, sizeof( data ), "client" ) );
	}
	data[ 1 ] = 25;
	assert( queue.Find( mac, data, sizeof( data ) ) );
	data[ 1 ] = 5;
	assert( !queue.Find( mac, data, sizeof( data ) ) );
	for ( int i = 10; i < 30; i++ )
	{
		assert( queue.Pop( &command ) );
		assert( command.DataLen == 2 && command.Data[ 1 ] == i );
	}
	assert( !queue.Pop( &command ) );
	assert( queue.Push( "11:22:33:44:55:667", data, sizeof( data ),
	                    "123456789012345678901234567890123456789012345678901" ) );
	assert( queue.Pop( &command ) );
	assert( strcmp( command.Address, mac ) == 0 );
	assert( strlen( command.ReplyTo ) == sizeof( command.ReplyTo ) - 1 );
}

int main()
{
	const char* mac = "11:22:33:44:55:66";
	{
		BLE_Device devices;
		uint8_t data[] = { 'H', 0, 80 };
		bool failed = false;
		assert( !devices.AddDevice( mac, -50, 0, data, 1, nullptr, 0, nullptr, &failed ) );
		assert( failed && Serial.printfCount == 1 );
		assert( strstr( Serial.lastMessage, "1 bytes" ) != nullptr );
		testMillis += 59999;
		assert( !devices.AddDevice( mac, -50, 0, data, 2, nullptr, 0, nullptr, &failed ) );
		assert( failed && Serial.printfCount == 1 );
		testMillis++;
		assert( !devices.AddDevice( mac, -50, 0, data, 2, nullptr, 0, nullptr, &failed ) );
		assert( failed && Serial.printfCount == 2 );
		assert( strstr( Serial.lastMessage, "2 bytes" ) != nullptr );
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), nullptr, 0, nullptr, &failed ) );
		assert( !failed );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 's', 0x40, 80, 0, 0, 2 };
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), nullptr, 0 ) );
		checkJson( devices, "\"model\":\"P\",\"modelName\":\"WoPresence\"" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 'i', 0, 80, 0x85, 2, 50 };
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), nullptr, 0 ) );
		checkJson( devices, "\"model\":\"T\",\"modelName\":\"WoSensorTH\"" );
		checkJson( devices, "-2.5" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 'w', 0, 80 };
		uint8_t manufacturer[ 14 ] = {};
		manufacturer[ 10 ] = 5;
		manufacturer[ 11 ] = 0x82;
		manufacturer[ 12 ] = 50;
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"T\",\"modelName\":\"WoIOSensor\"" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { ',', 0x40, 75, 35 };
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), nullptr, 0 ) );
		checkJson( devices, "\"model\":\"'\",\"modelName\":\"WoRollerBlind\"" );
	}
	for ( int length : { 11, 13 } )
	{
		BLE_Device devices;
		uint8_t data[] = { 'x', 0, 78 };
		uint8_t manufacturer[ 13 ] = {};
		int positionIndex = length == 11 ? 8 : 10;
		manufacturer[ positionIndex ] = 40;
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, length ) );
		checkJson( devices, "\"battery\":78,\"position\":40" );
		manufacturer[ positionIndex ] = 60;
		bool updated = false;
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, length, &updated ) );
		assert( updated );
		checkJson( devices, "\"battery\":78,\"position\":60" );
	}
	for ( int length : { 11, 21 } )
	{
		BLE_Device devices;
		uint8_t data[] = { '&', 0, 80 };
		uint8_t manufacturer[ 21 ] = {};
		manufacturer[ 10 ] = 1;
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, length ) );
		checkJson( devices, "\"modelName\":\"WoWaterLeak\",\"battery\":80,\"status\":1" );
	}
	for ( uint8_t id : { uint8_t( 0 ), uint8_t( 0x10 ) } )
	{
		BLE_Device devices;
		uint8_t data[] = { 0, 0, 0, 0, id, 0xcc, 0xc8 };
		uint8_t manufacturer[ 14 ] = {};
		manufacturer[ 9 ] = 0x48;
		manufacturer[ 13 ] = 0x1a;
		assert( !devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, 13 ) );
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"Presence\",\"modelName\":\"Presence(mm)\"" );
		checkJson( devices, "\"presence\":1,\"battery\":2,\"light\":10,\"light_level\":10" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { '4', 0, 80 };
		uint8_t manufacturer[ 13 ] = {};
		manufacturer[ 10 ] = 5;
		manufacturer[ 11 ] = 0x96;
		manufacturer[ 12 ] = 45;
		assert( !devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, 12 ) );
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"4\",\"modelName\":\"MeterPro\"" );
		checkJson( devices, "22.5" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { '5', 0, 80 };
		uint8_t manufacturer[ 17 ] = {};
		manufacturer[ 11 ] = 0x96;
		manufacturer[ 12 ] = 45;
		manufacturer[ 15 ] = 2;
		manufacturer[ 16 ] = 88;
		assert( !devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, 16 ) );
		assert( devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"co2\":600" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { '&', 0, 80 };
		uint8_t manufacturer[ 32 ] = {};
		assert( !devices.AddDevice( mac, -50, 0, nullptr, 0, nullptr, 0 ) );
		assert( !devices.AddDevice( mac, -50, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
	}
	for ( uint8_t model : { uint8_t( 'o' ), uint8_t( 'O' ) } )
	{
		BLE_Device devices;
		uint8_t data[] = { model, 0x80, 100 };
		uint8_t manufacturer[] = { 0x69, 0x09, 0xcf, 0xdf, 0x0f, 0x52, 0x8f, 0x4b, 9, 0x87, 8, 0x20 };
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"o\",\"modelName\":\"WoLock\"" );
		checkJson( devices, "\"lockStatus\":0,\"status\":0,\"lockState\":\"locked\",\"doorOpen\":true" );
		manufacturer[ 8 ] = 11;
		manufacturer[ 9 ] = 0x97;
		bool updated = false;
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), &updated ) );
		assert( updated );
		checkJson( devices, "\"lockStatus\":1,\"status\":1,\"lockState\":\"unlocked\"" );
	}
	for ( uint8_t model : { uint8_t( '$' ), uint8_t( 0x04 ) } )
	{
		BLE_Device devices;
		uint8_t data[] = { model, 0, 80 };
		uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"$\",\"modelName\":\"WoLockPro\"" );
		checkJson( devices, "\"battery\":82,\"calibration\":true,\"lockStatus\":1" );
	}
	for ( int model = 0; model < 2; model++ )
	{
		BLE_Device devices;
		uint8_t data[] = { 0, 0x20, 80, 0, uint8_t( model ? 0x11 : 0x10 ), uint8_t( model ? 0x69 : 0xa5 ), uint8_t( model ? 0x09 : 0xb8 ) };
		uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
		assert( !devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, 13 ) );
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, model ? "\"model\":\"LockVisionPro\",\"modelName\":\"WoLockVisionPro\"" : "\"model\":\"LockUltra\",\"modelName\":\"WoLockUltra\"" );
		checkJson( devices, "\"battery\":82,\"calibration\":true,\"lockStatus\":1" );
		manufacturer[ 9 ] = 0x80;
		bool updated = false;
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), &updated ) );
		assert( updated );
		checkJson( devices, "\"lockStatus\":0" );
	}
	for ( int model = 0; model < 2; model++ )
	{
		for ( uint8_t mode : { uint8_t( 0 ), uint8_t( 1 ) } )
		{
			BLE_Device devices;
			uint8_t data[] = { mode, 0x80, 0x47, 1, uint8_t( model ? 0x12 : 0x11 ), uint8_t( model ? 0x72 : 0x9f ), uint8_t( model ? 0xa8 : 0xb8 ) };
			uint8_t manufacturer[] = { 0x69, 0x09, 0xb0, 0xe9, 0xfe, 0x6c, 0x77, 0xfa, 0x36, 0x88, 0x00, 0x47, 0x80, 0x08, 0x00 };
			assert( !devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, 13 ) );
			assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
			checkJson( devices, "\"model\":\"LockUltraMax\",\"modelName\":\"WoLockUltraMax\"" );
			checkJson( devices, "\"battery\":71,\"calibration\":true,\"lockStatus\":1" );
			manufacturer[ 9 ] = 0x80;
			bool updated = false;
			assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), &updated ) );
			assert( updated );
			checkJson( devices, "\"lockStatus\":0" );
		}
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 0x00, 0x80, 0x3d, 0x00, 0x11, 0x9f, 0xb8 };
		uint8_t manufacturer[] = { 0x69, 0x09, 0xb0, 0xe9, 0xfe, 0xde, 0x75, 0x1e, 0x2a, 0xb0, 0x00, 0x3d, 0x84, 0x00 };
		assert( devices.AddDevice( "B0:E9:FE:DE:75:1E", -66, 0, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"LockUltraMax\",\"modelName\":\"WoLockUltraMax\"" );
		checkJson( devices, "\"battery\":61,\"calibration\":true,\"lockStatus\":6" );
	}
	for ( uint8_t mode : { uint8_t( 0 ), uint8_t( 1 ) } )
	{
		for ( uint8_t productMode : { uint8_t( 0 ), uint8_t( 1 ) } )
		{
			for ( uint8_t trailing : { uint8_t( 0 ), uint8_t( 1 ) } )
			{
				BLE_Device devices;
				uint8_t data[] = { mode, 0, productMode, 0x11, 0x9f, 0xb8, 0x42 };
				uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
				const uint8_t length = 6 + trailing;
				assert( !devices.AddDevice( mac, -50, 1, data, length, manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0x0d00 ) );
				assert( !devices.AddDevice( mac, -50, 1, data, length, nullptr, 0, nullptr, nullptr, nullptr, 0xfd3d ) );
				assert( !devices.AddDevice( mac, -50, 1, data, length, manufacturer, 13, nullptr, nullptr, nullptr, 0xfd3d ) );
				manufacturer[ 0 ] = 0;
				assert( !devices.AddDevice( mac, -50, 1, data, length, manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0xfd3d ) );
				manufacturer[ 0 ] = 0x69;
				bool updated = false;
				assert( devices.AddDevice( mac, -50, 1, data, length, manufacturer, sizeof( manufacturer ), &updated, nullptr, nullptr, 0xfd3d ) );
				assert( updated );
				checkJson( devices, "\"model\":\"LockUltraMax\",\"modelName\":\"WoLockUltraMax\"" );
				checkJson( devices, "\"battery\":82,\"calibration\":true,\"lockStatus\":1" );
				assert( devices.AddDevice( mac, -50, 1, data, length, manufacturer, sizeof( manufacturer ), &updated, nullptr, nullptr, 0xfd3d ) );
				assert( !updated );
				uint8_t fixedData[] = { 0, 0x80, 82, 0, 0x11, 0x9f, 0xb8 };
				assert( devices.AddDevice( mac, -50, 1, fixedData, sizeof( fixedData ), manufacturer, sizeof( manufacturer ), &updated, nullptr, nullptr, 0xfd3d ) );
				assert( !updated );
				manufacturer[ 9 ] = 0x80;
				assert( devices.AddDevice( mac, -50, 1, data, length, manufacturer, sizeof( manufacturer ), &updated, nullptr, nullptr, 0xfd3d ) );
				assert( updated );
				checkJson( devices, "\"lockStatus\":0" );
			}
		}
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 0, 0, 0, 0x11, 0x9f, 0xb8, 0x42, 0x43 };
		uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
		assert( !devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0xfd3d ) );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 1, 0x11, 0x9f, 0xb8, 0x42 };
		uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
		assert( devices.AddDevice( mac, -50, 1, data, 4, manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0xfd3d ) );
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0xfd3d ) );
		checkJson( devices, "\"model\":\"LockUltraMax\",\"modelName\":\"WoLockUltraMax\"" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 0, 0, 0, 0, 0x11, 0x69, 0x09, 0x42, 0, 0x11, 0x9f, 0xb8 };
		uint8_t manufacturer[] = { 0x69, 0x09, 1, 2, 3, 4, 5, 6, 1, 0x88, 0x10, 82, 0, 0 };
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), nullptr, nullptr, nullptr, 0xfd3d ) );
		checkJson( devices, "\"model\":\"LockVisionPro\",\"modelName\":\"WoLockVisionPro\"" );
	}
	{
		BLE_Device devices;
		uint8_t data[] = { 0, 0x20, 0x47, 0, 0x10, 0xc8, 0xe0 };
		uint8_t manufacturer[] = { 0x69, 0x09, 0xb0, 0xe9, 0xfe, 0x88, 0xb1, 0xc9, 0x1b, 0x0b, 0x10, 0x12, 0x05, 0x20, 0x47, 0xb5 };
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ) ) );
		checkJson( devices, "\"model\":\"c\",\"modelName\":\"WoCurtain4\"" );
		checkJson( devices, "\"battery\":71,\"position\":16" );
		manufacturer[ 10 ] = 0x20;
		bool updated = false;
		assert( devices.AddDevice( mac, -50, 1, data, sizeof( data ), manufacturer, sizeof( manufacturer ), &updated ) );
		assert( updated );
		checkJson( devices, "\"position\":32" );
	}
	testChangedDevices();
	testCallbacks();
	testCommandQueue();
}
